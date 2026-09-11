# PLS 路线图 v3：渲染演进 + 工程深化

> **状态（2026-09-10）：已结束 / 归档。** 里程碑 E（E.0~E.4，含 E.1.5 拆分与 ST 场景变换插入项）
> 已全部交付，验收汇总见 §2.3。未决与新增工作承接至 **v4**（`docs/planning/roadmap_v4.md`，主线：GL 与
> 现代化的分离）：
> - **E.3 尾部扩展**（`Material.sampler` 接入 / emissive / double_sided）→ v4；
> - **中文路径 a/b/c**（§6）→ 移交 `docs/decisions/backlog.md` 随手项（d 已随 E.2 完成）；
> - **CommandGraph** → **结案：不恢复**（见 §3 D2）；
> - **后端策略分叉（§3 D8）** → **v4 主线**。
> 本文件正文作为 v3 历史存档保留，除必要的过时状态行修订外不再修改。

> 本路线图接续 v2（`docs/planning/archive/roadmap_v2.md`，里程碑 B/C/D 与「完整 core」对齐**已交付并存档**）。
> v3 聚焦：
> 1. **里程碑 E：后端渲染演进**——多线程 command 录制 → HLSL 资源外置 → 材质系统 → 光照；
> 2. **收编 v2 未决项**——Trackball 技术债（§4.4）、core 尾项（§9）、随里程碑触发的搁置项。
>
> 先验决策引用（不再重复论证）：
> - `docs/decisions/architecture.md` **ADR-010**：DG 组件采用决策（Core 内 GraphicsTools/ShaderTools；
>   Tools 仅 Imgui / TextureLoader 触发；FX 留画面质量里程碑）；
> - `docs/troubleshooting/gl_backend.md` **§8.4**：texture array 统一纹理路线（单 SRB + 顶点 slice，
>   录制期零纹理绑定竞争，为多线程铺路）；
> - 代码现状：全后端已收敛**单一 HLSL**（`record_traversal.cpp`，2026-09-07）。

---

## 0. 背景与范围

B/C/D 之后工程基础能力齐备：多后端渲染、真实模型加载、纹理（texture array）统一、四后端
对比工具（`model_viewer --quad`）。v3 进入**渲染深度**：CPU 侧把"遍历即画"升级为可并行的
录制-回放；把贴图纹理由"固定 slice"扩展为材质；引入光照着色；并把 shader 从 C++ 字符串
迁移到资源文件以支撑高频迭代。

范围边界（明确不做，随里程碑再评估）：CommandGraph 恢复与否（E.1 形态决策）、动画、
DatabasePager、PBR/IBL 全部、DiligentFX 引入。

---

## 1. v2 承接清单

| 来源 | 项 | v3 处置 | 状态 |
|---|---|---|---|
| v2 §4.4 | Trackball 债① 惯性 throw/视点动画 | 随动画系统出现再排（暂缓） | ⬜ 未排期 |
| v2 §4.4 | Trackball 债② 键盘 auto-repeat | 同上 | ⬜ 未排期 |
| v2 §4.4 | Trackball 债③ LookAt cast 不缓存 | 引入第二个 ViewMatrix 子类前必须还 | ⬜ 待触发 |
| v2 §4.4 | Trackball 债⑤ 渲染区域判定 | 引入多 view/viewport 时还 | ⬜ 待触发 |
| v2 §3.2 | 多线程提交 / `threading` | **里程碑 E.1**（本 v3 主目标） | ✅ 2026-09-08（E.1a~c） |
| v2 §3.2 | StateGroup / 材质 | **里程碑 E.3** 触发评估 | ✅ 2026-09-09（Material 落地；D3 决议不引入 StateGroup，尾部扩展移交 v4） |
| v2 §3.2 | CommandGraph | 由 E.1 形态决策触发评估 | ✅ 2026-09-10 **结案：不恢复**（见 §3 D2） |
| v2 §9 | Object 自定义内存分配 + 类外工具 | 无消费者，按需补 | ⬜ 未排期 |
| v2 §3.2 | 视锥剔除 / bin 排序 / LOD、动画 / DatabasePager、触摸 | 继续搁置 | ⬜ 搁置 |
| v2 §3.2 | CompileTraversal / 独立 threading 域 | 维持不做 | — |

---

## 2. 里程碑 E：后端渲染演进（主目标）

### 2.1 总览与依赖

```
E.0 基线与回归基线（半天，先行）
   ↓
E.1 多线程 command 录制（deferred + GL 单线程回退）   ← 需先定「形态决策」（§3）
   ↓
E.2 HLSL 资源外置（shader 搬出 C++，资源管线一次建好） ← 在材质/光照高频改 shader 前
   ↓
E.3 材质系统（slice + sampler 索引 + 着色参数；参数走顶点属性 attribute 路线——
    DG GL 后端无法按 draw 改 uniform/绑定，见 docs/troubleshooting/gl_backend.md §8.5）
   ↓
E.4 光照（先简单 diffuse/spec + 平行光；PBR/IBL 明确不做）
```

- E.1 不依赖材质：录制期"绑定固化"先按现状 slice 落地，E.3 再把参数加入录制逻辑；
- E.2 独立，但应早于 E.3/E.4（后两者高频改 shader，外置后无需重编 C++）。

### 2.2 步骤明细

| # | 步骤 | 域 | 内容 | 依赖 | 验收 | 状态 |
|---|------|----|------|------|------|:---:|
| E.0 | 性能基线 | backend/app | `record()` 每帧 CPU 耗时 + Present 间隔记录；`--quad` 留档 baseline；ctest 全绿基线 | 无 | baseline 数据见 §2.3 | ✅ 2026-09-07 |
| E.1a | 提交函数 context 参数化 | backend | 单 draw 提交（draw_geometry）改为 `ctx` 参数（Tutorial09 RenderSubset 同款），为 deferred/immediate 共用；collector 经 DrawPass{impl,ctx} 传递 | E.0 | 纯重构，四后端画面与基线一致（回归 --quad） | ✅ 2026-09-08 |
| E.1b | deferred context 集合 | backend/app | RenderEngine/RecordTraversal 支持 worker 数：创建 `NumDeferredContexts` 与每线程 ctx；GL 报错回退单线程 | E.1a | VK/D3D 可拿到 N 个 deferred ctx；GL 回退日志明确 | ✅ 2026-09-08 |
| E.1c | worker 并行录制 | backend | worker 池对场景子集并行录制 → 主线程 ExecuteCommandLists；`threads=0` 即现行为 | E.1b | 四后端画面与单线程一致；多线程下 CPU 帧耗时下降可测（对照 E.0 baseline） | ✅ 2026-09-08 |
| E.1.5 | record_traversal 拆分 | backend | `record_traversal.cpp`（~950 行）按职责拆 backend 内部组件：`texture_array.*`（array 构建/resample/slice 映射）、`geometry_cache.*`（interleaved VB/IB 打包缓存）、`scene_pipeline.*`（shader/PSO/SRB/MVP，随 E.2 shader 外置同步）；RecordTraversal 回归"薄编排器"。**对齐 VSG = 责任边界对齐，不恢复 Commands/StateGroup**（v2/D1 决策） | E.1c | 拆分后功能/画面不变；文件均 backend 私有、不新增公共 API | ✅ 2026-09-08 |
| E.2 | HLSL 资源外置 | backend/构建 | shader 源码移出 C++ 字符串 → `resources/shaders/record_{vs,ps}.hlsl`；examples POST_BUILD `pls_deploy_shaders` 拷贝到 exe 旁 `shaders/`；ScenePipeline 运行期**经 pls io 读文本**再喂 `CreateShader`（三级解析：`PLS_SHADER_PATH` → exe 同目录 `shaders/` → cwd `shaders/`，**不用 DG 默认 stream factory**——窄文件系统与路径体系不符） | E.1.5 | shader 文件可改不重编 C++；四后端一致；中文路径安全（roadmap §6.d） | ✅ 2026-09-08 |
| E.3 | 材质系统 | nodes/state/backend | 材质对象（贴图 slice + sampler 索引 + 参数）；**着色参数经顶点属性（attribute 路线）折入顶点**——DG GL 无法按 draw 改 uniform/绑定（docs/troubleshooting/gl_backend.md §8.5），per-draw uniform 方案已回退；GL/VK 一致 | E.1/E.2 | 模型可按材质改参数（base_color_factor 颜色等），四后端一致 | ✅ 2026-09-09 验收达标（E3-s-a / E3-b / E3-v 落地）；**尾部扩展**（sampler 接入 / emissive / double_sided）移交 v4 |
| E.4 | 光照 | nodes/state/backend | 简单前向光照（环境 + 平行光 diffuse/spec）；`normal_array` 回补；顶点法线；灯光数据（`state/light.h`，View 持有，见 D7） | E.3 | 模型有光影、四后端一致 | ✅ 2026-09-09 |

### 2.3 里程碑验收汇总

- 四后端（含 GL）同场景同视角渲染一致（回归 `--quad`）；
- 多线程收益有数据支撑（对比 E.0 baseline），GL 端行为不回归；
- ctest 全绿；无新增 lint。

**E.0 结果（2026-09-07）**：
single-thread 下 female02 单窗渲染提交 ≈ D3D11 0.30 / D3D12 0.24 / OpenGL 0.14 /
Vulkan 0.30 ms/帧。当前场景 CPU 提交开销极小（远低于 vsync 预算），**E.1 收益预期
应设在大场景吞吐/关 vsync 高刷上限，而非本场景毫秒级下降**。

**E.1 结果（2026-09-08，数据落档 CHANGELOG 里程碑 E）**：
- Vulkan 小场景（15 mesh）`threads0≈0.42ms / threads1≈0.42ms / threads4≈1.05ms`——
  deferred 路线零劣化，小场景 spawn/join 倒挂属预期；
- `examples/mt_stress`（程序化 N 独立立方体 draw）Vulkan `cpu_submit`：
  count=1500 → threads4/0 ≈ 5.4/9.2 ms（**~1.7×**）；count=10000 → ≈34/63 ms（**~1.9×**）；
  threads8 ≈ threads4（并行 draw 段 4 worker 近饱和，主线程 `collect`+缓存 `warm-up`
  与 spawn/join 为残余串行瓶颈，见 E.1.5/遗留）。
- GL 无 deferred，`--threads` 忽略并 warn（immediate 回退，行为不回归）。

---

## 3. 关键技术决策（需在里程碑内逐项确认）

> ⚠️ 本表编号（`D1~D8`）为**里程碑内局部编号**，与 `docs/decisions/decisions.md` 的
> **项目级决策编号**（`D1~D73`）**无关**，引用时须注明来源，勿混引。

| # | 决策 | 选项 | 参考/约束 |
|---|------|------|-----------|
| D1 | E.1 多线程形态 | (A) DG deferred context（VK/D3D12/D3D11 用，GL **不支持** → GL 走 immediate）<br>(B) 自建轻量 draw-list（worker 并行构建指令，各后端顺序回放；GL 也可复用并行构建收益） | **决议（2026-09-07）选 (A)**：未来主力为 VK/D3D12/D3D11 高吞吐，deferred 是唯一官方真并行路径且随 DG 演进；GL 保底可用（immediate 回退，不追性能）。约束：GL 后端 `CreateDeferredContext` 直接报错（已查源码）；**单 draw 提交抽成以 context 为参数的统一函数**（Tutorial09 `RenderSubset` 同款），杜绝双路径代码；参考源限定 DG Tutorial06/09，OSG 的窗口级并行仅留作"未来多后端各自线程"备查 |
| D2 | CommandGraph 是否恢复 | 依赖 D1：选 (B) 即接近"轻量命令图"，评估是否对齐 vsg::Commands 命名/结构 | **决议（2026-09-10 结案）：不恢复**。D1 已选 (A) DG deferred context，并行录制经 deferred/`ExecuteCommandLists` 达成，无"自建轻量 draw-list"需求；PLS 无 Commands/编译遍历体系（与 D3 取向一致），恢复会引入与 deferred 路线重叠的第二套录制机制。v2 §3.2"继续搁置"至此终止 |
| D3 | 材质数据模型 | 材质 = slice/sampler/参数放哪（Geometry 上对象 vs 独立 Material 节点/引用）；如何对齐 VSG（StateGroup/MaterialStateGroup?） | **决议（2026-09-09，随 E.3）**：state 域纯数据 `Material`，显式挂 `Geometry.material`；**不引入 VSG StateGroup/状态栈**（PLS 无 Command/编译遍历，状态遍历现取现绑）。obj/glTF 材质语义均 per-mesh，无需子树继承；若未来出现"子树共享材质"需求，再新增极薄 `MaterialGroup`（StateGroup 切片：仅 material 引用 + 遍历 tip 继承，渲染侧只影响 slice/参数解析），届时另行决议。**2026-09-09 修正（随 E3-s-b 回退）**：per-draw uniform 在 DG GL 后端按 draw 不生效（实测 `SetBufferOffset`/`SetBufferRange`/inline constants 均失效，docs/troubleshooting/gl_backend.md §8.5）→ 材质着色参数改走**顶点属性 attribute 路线**（per-geometry 常量按顶点冗余，DG Tutorial05 同款）；渲染侧 geometry_cache 打包时把 `base_color_factor` 折进顶点色 |
| D4 | shader 外置资源布局 | 目录位置、拷贝机制（每 example vs 公共 helper）、HLSL 单一源文件拆分（vs/ps 两文件 vs 两 entry 一文件） | **决议（2026-09-08，随 E.2）**：`resources/shaders/record_{vs,ps}.hlsl` 两文件；公共 `pls_deploy_shaders(target)` helper 拷贝到 `$<TARGET_FILE_DIR>/shaders`；加载经 pls io 读文本（勿让 DG 自读，见 §6.d） |
| D5 | 光照范围 | E.4 内先 diffuse/spec+平行光；法线从哪来（obj `vn` 现在被丢弃 → bridge 回补 normal_array） | v2 §3.3 已明示法线留光照里程碑 |
| D6 | E.1b 线程数入口 | `WindowTraits::num_worker_threads`（默认 0 = 现行为）；`model_viewer --threads N` 透传 | **已决议（2026-09-07）**：GL 后端无 deferred context，忽略 threads 并 warn |
| D7 | 延迟/多 pass 预留约束（随 E.4 记录） | E.4 前向实现与未来延迟（FX Hydrogent）如何共存 | **约束（2026-09-09）**：① 灯光/材质等只入**数据域与遍历收集**，不假设单 pass；② `ScenePipeline` 不在公共约定里写死"唯一 PSO"——内部保留按 pass 扩展形状（多 PSO/RT 组是 backend 增量，非推翻）；③ 若走 DiligentFX 延迟，需另立「多 pass + offscreen RT」backend 里程碑（E.4 不需要，不建）；④ FX 官方重心为 VK/D3D11/D3D12，GL 仅保留前向兜底——"四端一致"验收口径届时切换 |
| D8 | 后端策略分叉（GL 不再否决全后端架构） | DG GL 官方 legacy、按 draw 状态变化不重放且无修复预期 → 全后端被逼走 attribute+单 array 路线。现代端（VK/D3D11/D3D12）vs GL 第二实现如何共存 | **决议（2026-09-09，随 backlog 记档，下一里程碑正式排期）**：**一套渲染语义、两套提交策略**——共享层（场景遍历/材质/光照纯数据）不变，分叉层（per-draw uniform vs 折顶点、独立纹理 vs array、SRB）按后端切；现代端走标准 descriptor/per-draw uniform + mip 恢复性能与结构，GL 保留 attribute 路线复刻效果但**不再否决架构**。实施三步见 `docs/decisions/backlog.md` 2026-09-09 条：先文档口径 → 自动对拍基建 → 以 emissive 贴图为真实需求切开 backend。WebGPU 记远期，触发条件＝DG WebGPU 后端达可用稳定性 + 出现明确 Web 部署需求，两者满足再评估（不做僵尸项） |

---

## 4. 排期/并行建议

1. **首个里程碑内容 = E.0 + E.1**（含 D1/D2 决策落定），一次只推一段；
2. E.1 验收通过后：E.2（HLSL 外置，基建）+ 回归；
3. 再 E.3（材质，含 D3）→ E.4（光照，含 D5）；
4. 并行低优先级：Trackball 债偿还（③⑤ 随触发里程碑）、core 尾项按需；
5. 每个 E 步完成即更新本文件状态列与 CHANGELOG。

---

## 5. 决策与映射归档

- 各步完成后将"关键差异/坑"记入对应 `docs/reference/vsg_migration/`（16_backend_mapping 等）与
  `docs/decisions/architecture.md`（新增 ADR 或在 ADR-010 旁补渲染决策）；
- GL 后端能力边界事实（deferred 不支持等）如需引用集中在 bug log / ADR 一处维护。

**（2026-09-10 归档）** v3 全部决策 D1~D8 已结案；渲染侧关键事实集中在
`docs/troubleshooting/gl_backend.md` §8.3~§8.5；后续由 **v4（`docs/planning/roadmap_v4.md`）** 接续，
主线＝后端策略分叉（GL 与现代化分离）。

---

## 6. 中文路径 / 中文资产支持（发现清单，随 E.2 与数据桥排期）

**背景（2026-09-08 调研）**：核心 io 层已为中文环境设计——`pls::Path` Windows 内部为
UTF-16（`wchar_t`），`file_system` 全走宽 API（`_wfopen_s`/`_wstat64`/`_wmkdir`/
`FindFirstFileW`），`convert_utf` 提供 UTF-8 ↔ UTF-16。凡经 `pls::read(Path)` + pls io
的链路中文文件名无碍。但以下三处边界在中文路径/中文资产（模型目录、mtl 贴图名含中文）
时会暴露，现无处理：

| # | 边界点 | 问题 | 建议做法 | 建议随里程碑 |
|---|---|---|---|---|
| a | exe `main(int, char* argv[])` | CRT 按本地代码页（GBK）转 argv，`Path(const char*)` 按 UTF-8 解码 → 中文参数乱码 | Windows 用 `__wargv`/`CommandLineToArgvW` 取宽参数转 `Path` | E.2 或独立小条目 |
| b | assimp 主文件导入 | `importer.ReadFile(utf8)` 内部窄 fopen 按本地代码页，中文目录/名打不开 | 给 assimp 挂自定义 `aiFileIO`，内部走 pls 宽 fopen | 数据桥随手项 |
| c | stb 贴图加载 | `stbi_load(utf8)` 窄 fopen；未开 `STBI_WINDOWS_UTF8` | 版本支持则定义 `STBI_WINDOWS_UTF8`，或 `stbi_load_from_callbacks` 走 pls io | 数据桥随手项 |
| d | E.2 shader 外置 | 若让 DG 按文件名自读（窄字符、不进 pls 搜索规则）中文路径同样失败 | shader **经 pls io 读文本**再喂 `CreateShader.Source`；加载统一走 `Options::paths`/`find_file`（顺带实现"资源位置解耦"） | **E.2 必做** |

**结论（2026-09-10 归档）**：d 已随 E.2 完成（shader 经 pls io 读文本，宽字符 fopen 中文路径安全）。
**a/b/c 三项移交 `docs/decisions/backlog.md`**（随手项，触发场景＝真实中文路径/中文资产需求），v3 不再挂 🚧。
全部项均不影响已交付的 ASCII 资产路径回归。
