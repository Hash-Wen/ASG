# 远期想法 / Backlog

> 这里只记录"方向性想法"（可能永远不实施），不做排期与步骤细化。
> 规划状态历史上以 `docs/planning/roadmap_v4.md` 为准（**v4 已于 2026-09-12 收官**；下一里程碑 =
> 四库拆分 **D80**，本期不做实现 → **当前无「现行 roadmap」**）；本文件避免把未成熟想法写进 roadmap。

---

## 2026-09-08：资产格式与工程配置化方向（备忘）

**背景**：讨论中提到环境变量（`PLS_BENCH` / `PLS_DG_INFO` / `PLS_SHADER_PATH`）散落各处，
延伸出两个远期方向。当时判断"较遥远、未到规划实施时"，故先记档。

### A. 模型资产对外格式对齐 glTF2（json + bin），不再自造 .pls 模型格式
- 资产/落盘层 = glTF2；内存仍是 pls 场景图（Node/Geometry/Image），两者解耦。
- 读侧：assimp 已支持 glTF；写侧待定（assimp `aiExportScene` 或自写 glTF writer，
  或引入 tinygltf）——建议在材质系统（E.3）稳定后评估，避免材质语义两头维护。
- 注意：pls 通用 Object 的 ASCII/Binary 序列化（io read/write，tests 在用）服务于不同
  目标（Object 持久化/测试），不与"模型格式"冲突，不因该方向而删除。

### B. 配置化：Options/设置统一 JSON 化 + pls::Application 收口
- 目标形态：
  - 所有"带 option/设置"的东西（io::Options、渲染/日志/资源运行开关、WindowTraits 字段）
    收敛为纯数据 Configuration，支持 JSON 互转；
  - 读取优先级：本地配置文件 > 环境变量 > 默认值；
  - 抽象 pls::Application，收口配置来源/合成/注入与各 example 主循环样板。
- 依赖选型：rapidjson 已在 vcpkg（assimp 传递依赖），采用时需在 `vcpkg.json` 显式声明；
- 试点：三个散 env（bench/dg info/shader path）先收敛为 Config 访问器，再支持 json 覆盖；
- 现有 ASCII/Binary 序列化保留（向后兼容，tests 依赖）。

**状态**：未规划、未排期。实施时机另行评估（可能与 roadmap_v3 E 系列正交，穿插进行）。

---

## 2026-09-09：nodes 域场景变换（Transform 族）缺口（备忘）

- VSG nodes 域有 `Transform`/`MatrixTransform`/`AbsoluteTransform`/`CoordinateFrame`；PLS
  原仅 `Node/Group/Geometry/MatrixTransform/geometry_builder`。
- 现状影响：拼场景靠直接改顶点数据（如早期 mt_stress 平移写死进顶点），模型层级带动矩阵、
  实例摆放等真实场景不便；对 E.4 光照（法线变换）与多实例化是前置。
- **状态：✅ 2026-09-09 已落地（ST 里程碑）**：`MatrixTransform : Inherit<Group,...>`
  （纯数据切片，列主序 mat4）；backend `collect_draw_items` 沿 MT 子树累乘世界矩阵，
  geometry_cache 打包时把世界矩阵烘焙进位置/法线（attribute 路线、GL 安全）；缓存键含
  矩阵值。数据桥已把每个 `aiNode` 包成 `MatrixTransform`（row-major→列主序转置），
  glTF/FBX 层级导入正确性前提具备。
- **遗留收尾：✅ 2026-09-09**：① 法线在非均匀缩放下改乘世界矩阵 3x3 的**逆转置**
  （`geometry_cache.cpp`，A/B 对照验证：非均匀拉伸下直接线性法线明暗错位、逆转置正确，
  四端回归一致）；② 非单位层级变换经真实 glTF 实测（ToyCar scale=1e-4，`model_viewer`
  相机适配补世界空间 AABB 收集）。仍遗留：`AbsoluteTransform`/`CoordinateFrame` 未做。

---

## 2026-09-09：动态场景分级策略（备忘）

**背景**：讨论"后期实时变化模型如何处理"。结论是**按变化性质分级治理**，勿全塞"动态顶点"：

- **A. 变换/参数每帧变**（位移/骨骼矩阵/材质参数）：顶点静态，只更新 uniform / dynamic-buffer 槽
  —— 由 v4 现代端 per-draw uniform **槽位通道**（D8 第 2 步）覆盖。⚠️ 原引用「E3-s 槽位通道」
  已随 E3-s-b 回退作废（该通道当前不存在，勿当既有能力引用）。
- **C. 蒙皮/实例（大 mesh，主流路径）**：顶点保持 IMMUTABLE/STATIC，VS 用每帧 bone/instance
  参数槽做变换（GPU skinning / instance transform）；同是 v4 槽位通道的容量扩展。
- **B. 拓扑/顶点形状每帧变**（CPU 蒙皮、软体、编辑器改 mesh、粒子重建）：顶点缓冲切
  `USAGE_DYNAMIC` 按需 Map 上传；并须给 GeometryCache 顶点路径补 **modified 判定**（现在
  顶点打包只看 key、不看 Data 变化；索引路径已有 modified 重建）。大 mesh 全 CPU 重传是反模式。
- 纹理运行时更新：走 `images_dirty` 重建（现成），高频再评估 `UpdateData` 通道。
- 约束：CPU 打包/上传放主线程"预热/预填"段（worker 只读），与并行录制兼容。

**状态**：未规划、未排期（先记档，实施随 E3-s 槽通道成熟后评估）。

---

## 2026-09-09：后端「现代化 / GL 分道」里程碑（备忘，下次正式排期）

**背景**：DG OpenGL 后端是官方定位的 legacy 模拟后端；实测同一 PSO 连续 draw 间的任何
变化（换 SRB/纹理、per-draw uniform 三种机制、inline constants）均不按 draw 重放
（`docs/troubleshooting/gl_backend.md` §8.3/§8.5，master 分支仍复现，官方无修复预期）。为保
GL 画面一致，PLS 被逼成「一切每几何常量折进顶点 attribute + 单 Texture2DArray + slice」
的统一路线（E3-s-b 回退），材质/纹理/变换的**架构自由持续被 legacy 后端否决**。

**方向决策（2026-09-09 对齐）**：目标是「一套渲染语义、两套提交策略」——

- 现代端（**Vulkan / D3D11 / D3D12** 为主，WebGPU 记远期待 DG 成熟）：标准 per-draw
  uniform / descriptor、per-material SRB、正常 mipmap，结构合理、性能可发挥；
- OpenGL 端：**保留为第二实现**（attribute 折入 + array + slice 沿用现状），复刻同一
  视觉效果但不与 VK 等共享渲染路径——**不再让 GL 的能力边界否决全后端架构**。

**划界**：共享层＝场景遍历/collect_draw_items、材质纯数据（state/material.h）、光照等
纯数据语义；分叉层＝「每 draw 可变状态如何送达 shader」（UBO/descriptor vs 折顶点）、
纹理组织（独立 mip 纹理 vs array）、PSO/SRB 绑定。

**实施路线（三步，下次排期）**：
1. **第 0 步**：roadmap_v3 声明后端策略分叉 + GL 降为 dev-only 调试窗/第二实现（今天只动
   文档，已随本条落档）。GL 保留**显式 dev 入口**（如 `--backend=gl-dev`），默认构建/验收
   排除 GL——日常开发不被 GL 拖累，需要快速验证 shader/无 validation 噪音时仍有低摩擦窗口；
2. **第 1 步**：自动对拍基建——model_viewer 离屏渲染三端各出 PNG + 像素 diff（双轨对齐的
   验证地基，否则后续全裸奔）。**容差三级提前定死**，否则对拍会变噪声源：
   - `exact`：≤1/255——GL attribute 折入的归一化/量化精度损失 vs 现代端 UBO 浮点，本就有
     细微差异，exact 只用于同端回归；
   - `perceptual`：≤3/255——视觉无差异，跨端对拍主档；
   - `structural`：SSIM 阈值——仅确认整体光照/材质方向一致（feature 级宽松档）。
   **对拍场景集固定**：① ToyCar（emissive 真实需求）；② 纯材质球矩阵（roughness/metalness
   扫描，验证材质参数带宽）；③ 动态变换压力场景（验证 per-draw uniform 槽位路径吞吐）。
3. **第 2 步**：以 emissive 贴图（ToyCar 实测资产自带 emissive texture）为真实需求，把
   backend 在分叉层切开：现代端恢复 per-draw uniform + 独立纹理 + mip；GL 保留现有路线。
   ⚠️ **陷阱：勿退回"每 draw 一个独立小 UBO 创建/更新→绑定→提交"的旧路**。现代端正确
   形态是**槽位通道**：
   ```
   槽位通道（环形/持久映射）→ 每 draw 写入槽位 → SRB 引用槽位 offset
   ```
   而非"每 draw 新建/更新独立 UBO"。前者才真正吃到现代 API descriptor 红利，且与既有
   E3-s 槽位设计对齐。**两条路径共享同一槽位填充逻辑**，分叉只在"槽位内容如何抵达
   shader"（现代端 offset 引用 vs GL 折顶点）——共享槽位逻辑 = 双轨只维护一份填充代码。

**约束/教训**：不搞"为删而删"的空转架构翻新，须以真实需求（如 emissive/法线贴图）驱动；
现代端性能收益在当前演示场景不可感知，价值在结构健康与未来能力；E3-s 槽位通道（见上
一条动态场景备忘）是 per-draw 数据自然归宿，勿与之脱节。

**WebGPU**：记远期，但给**触发条件**而非纯时间点，避免变僵尸项——"DG WebGPU 后端达到
可用稳定性（feature 覆盖/无 blocker）+ 出现明确的 Web 端部署需求"两个条件同时满足再评估，
否则不投入。

**状态**：**已启动（2026-09-11）**，落地为 `docs/planning/roadmap_v4.md` 里程碑 F。
- 现状（2026-09-11 决议）：第 0 步的「GL 降为 dev-only + `--backend=gl-dev` + 默认构建/验收
  排除 GL」**被取代**——GL 保留为一等复刻实现，四端由 `-m` 运行期自动切换、不做构建期排除；
  对拍改为双轨（现代三端同源档 + GL↔VK 跨实现档，以 VK 为基准）；离屏渲染走 backend 自建
  `RenderTarget` 抽象（不引入 DG `GraphicsTools`）。原文保留以存决策演进痕迹。

---

## 2026-09-10：v3 归档移交项（来自 `docs/planning/archive/roadmap_v3.md` 收口）

- **E.3 尾部扩展**（v3 E.3 验收已达标，扩展未排）：
  - `Material.sampler` 接入渲染——当前 backend 硬编码 immutable linear sampler（`scene_pipeline.cpp`），
    字段有而未消费；
  - `emissive`（`emissiveFactor` + emissive 贴图）未实现——ToyCar 自带真实需求；
  - `double_sided` 仅留槽未消费。
  - **建议**：随 v4 主线 F.2「以 emissive 切开 backend」一并落地（现代端 per-draw uniform 承载，
    见下方 backend「现代化 / GL 分道」第 2 步）。
- **中文路径 a/b/c**（原 `roadmap_v3.md` §6，d 已随 E.2 完成）：
  - a) exe `argv` 转宽（`__wargv` / `CommandLineToArgvW`）——独立小条目，成本最低；
  - b) assimp 自定义 `aiFileIO` 走 pls 宽 fopen（数据桥）；
  - c) stb 开 `STBI_WINDOWS_UTF8` 或改 `stbi_load_from_callbacks` 走 pls io（数据桥）。
  - 均为随手项，触发场景＝真实中文路径/中文资产需求。
- **CommandGraph 结案**：v3 决策 D2 定为**不恢复**（D1 选 DG deferred context 路线，无轻量命令图
  收益），结论落档于 `roadmap_v3.md` §3 D2，不再挂"待决策"。

---

## 2026-09-11：槽位通道容量无界化（备忘）

**背景**：v4 F.3 落地的槽位通道容量是**硬上限 16384 draw/路径**（`k_draw_item_max_blocks=64` × 每块
256 槽；超限报错并截断后面的 draw）。上限是约束链的必然结果：一个槽 256B + D3D11 constant buffer
硬顶 64KB → 每块只能装 256 个 draw；而 D3D11 deferred 的 `Map` 只接受 `DISCARD`、且不能重写已被本帧
命令引用的块（`gl_backend.md` §8.9 的约束②③）→ **帧内每块只能写一次**。

**两条无界化路线**：

- **A. 帧内分批提交（真无界、内存恒定）**：录满 N 块 → `FinishCommandList` + `ExecuteCommandLists`
  提交 → 该批块解绑 → 再用 `DISCARD` 重写继续录。代价：每帧多次提交；并行 worker 需"录制中途交出"并由
  immediate context 提交/同步；每条新 command list 要重设 RT/viewport/scissor/PSO 状态；
  **须先实测确认 D3D11 deferred「提交后 DISCARD 同一块」的行为**（本项目 D3D11 结论均来自实测，不可推理）。
- **B. 抬高块数上限（廉价版"够大"）**：只改常量 + 同步放大 VK `DynamicHeapSize`；内存按
  **每 draw 256B/路径**线性增长（512 块 = 32MB，4096 块 = 256MB）。

**暂缓理由**：① 16384 draw/路径远超项目场景规模（压力场景 1600），目前是病态场景的**安全阀**而非真实
瓶颈；② 真要冲十万级 draw，瓶颈顺序首先是**每 draw 的 CPU 提交**（实测 ≈10.8µs/draw → 10 万 draw
≈ 1 秒/帧），槽位容量排在其后；③ 路线 A 会改帧结构，值得**独立里程碑 + 独立验证**，不适合挂在 F.3 尾部。

**将来推进顺序**：先做 draw 排序/合批（降 CPU 提交）→ 再看容量 → 确需无界则走路线 A，首验
D3D11「提交后 DISCARD 同一块」。

**状态**：未规划、未排期（结论与理由已记档，勿重复讨论）。

---

## 2026-09-11：`examples/` 独立成工程（前置清单，已"试抽"探明）

**背景**：`examples/` 将来要独立成工程（对齐 VSG：库仓只含 `include`/`src`，示例与集成程序在
独立仓 `vsgExamples` 的 `examples/` + `tests/`）。第 1 步**已完成**——仓内分家：验证/基准/排障
工具迁至 `tools/`（`decisions.md` D79）。同时做了**"试抽"实测**：以 install 产物为唯一依赖建
独立探针工程（`.ai_scratch/external-probe/`，临时产物不入库），编译 / 链接 / 运行三关全通。

**已完成的前置**（`pls` / `pls_data_bridge` 的库发布能力，详见 `CHANGELOG.md` 同日三条基建记录）：

- `install(EXPORT)` + `pls-config.cmake` → `find_package(pls CONFIG REQUIRED)` 可用；
- 头文件路径改 `$<BUILD_INTERFACE>` / `$<INSTALL_INTERFACE>`（原 `${CMAKE_SOURCE_DIR}` 写法
  假定 pls 是顶层工程，外部消费即失效——**这是原清单第 2 条，已修**）；
- shader 契约资产装到 `share/pls/shaders`，经 `pls_SHADER_DIR` 暴露（**原清单第 3 条，已修**）；
- `pls.dll` 的运行期依赖随库安装，install 产物自包含（**新发现，原清单没有**）；
- **`pls_data_bridge` 包导出**（**原清单第 4 条，已修**）——STATIC + PRIVATE(pls, assimp)，导出接口
  带 `$<LINK_ONLY:pls::pls>;$<LINK_ONLY:assimp::assimp>`，故其配置文件 `find_dependency` 两者；
  stb 无需处理（header-only，实现已编译进静态库，公开头不泄漏）。

**剩余前置（真正迁出前必须补齐）**：

1. **消费方必带 `/utf-8`**（**新发现**）——pls 头文件是 UTF-8；MSVC 默认按系统代码页解读会让
   CJK 注释的字节对解出末尾 `\` → 行连接、吞掉下一行（实测报错行号比实际少 2 行）。须写进
   独立工程的 CMake 模板与 README；
2. **`$<TARGET_RUNTIME_DLLS:>` 不递归**（**新发现**）——消费方拷 DLL 要么整目录拷
   `pls_RUNTIME_DIR`、要么自带 vcpkg 环境（`VCPKG_APPLOCAL_DEPS`），否则加载期 `0xC0000135`
   且无任何可读报错；
3. **多配置生成器下"未安装配置"致生成期失败**（**新发现**）——`$<CONFIG>` 分目录安装 →
   `install(EXPORT)` 只为已装配置写 `IMPORTED_LOCATION`；VS 默认含 MinSizeRel / RelWithDebInfo
   → 消费方报 `IMPORTED_IMPLIB not set ... "MinSizeRel"`。**触发需「find_package」×「vcpkg
   toolchain」两者同时**，故仓内与不带 vcpkg 的探针都看不到。修法：包配置给导入目标挂
   `MAP_IMPORTED_CONFIG_<配置>`——**必须用目标属性**（变量方式太晚，实测无效）；
4. **vcpkg 依赖**——独立工程需自己的 `vcpkg.json`（assimp + stb，并让 applocal deps 生效）；
5. **`gl_minimal` 的特殊性**（原清单第 6 条）——它直链 Diligent 四后端、不走 pls 封装，迁出后
   需自带 `DILIGENT_INSTALL_DIR` 一类 DG install 路径配置；
6. **`git mv` 搬迁本身**——机械操作，成本小。

**建议时机**：v4 F 系列收官后。当前契约 shader 仍在高频改动，迁出会把每次验证变成
"改库 → 装库 → 编 examples"三段摩擦，收益最小、摩擦最大。

**状态**：方向已定、第 1 步完成、库侧前置已探明并修好；**已转入 `planning/roadmap_v5.md`（2026-09-12
立项；MD1~MD6 见该文 §3）**——本条的"剩余前置 6 条"与新增决策点均由 v5 承接。
其中「`tools/` 归属」本次**搁置**（roadmap_v5 **MD1**）→ 已登记为 `decisions.md` **P8**。

---

## 2026-09-11：T1-P4 契约扩展 —— 已评估，结论「不做额外纹理」（备忘）

**背景**：T1-P4（`planning/t1_contract_abi.md` §6）原列「额外纹理 / 自定义 uniform」为**可选**扩展。
按 §8 **R4** 的要求「用 T1-P4 的扩展需求试算」，做了一轮**对抗审查**（攻击 → 辩护 → 裁决，三方独立子代理）。

**试算结论（成本高度不对称）**：

| 扩展 | 现代端 | GL 端 |
|---|---|---|
| 自定义 uniform（per-draw 标量） | 槽 payload 176B / 槽 256B，**余 80B** → 新增 1 个 `vec4` 近乎免费 | 每值 **+16B/顶点**折入带宽（stride 64→80） |
| 额外纹理 | 需把 `TextureCache` array 化（**输出契约变更**） | 需再开一条 `Texture2DArray` 通道 |

**裁决要点（4 条 HIGH）**：

1. 额外纹理若走「单 array + 槽内 slice」，与现代端 `TextureCache` 的**输出契约类型**不相容
   （`texture_cache.h:41` 的 `ensure_srv` 返回**单个** `ITextureView*`）→ **不存在"并存"形态**；
2. 整体 array 化 = **回退 F.2b**（`CHANGELOG.md`「v4 F.2b」节「贴图由 TextureCache 直接按材质绑定，不再走 array + slice」、`roadmap_v4.md` MD2）
   → **MD1 架构红线**级改动，须显式授权；
3. T1 承诺「同一份用户源四端通用」是**不可违反级**不变量 2（`t1_contract_abi.md:31`）
   → 任何仅现代端的扩展都会降级它；
4. 原草案给的「per-draw 标量舒适上限」是**无实测结论**（结论强于证据）。

**结论（`decisions.md` D82）**：**额外纹理不做**；**ABI core 冻结**，扩展能力走 **T2 自声明轨**；
仅落地「自定义 uniform」，定位**验证实例**（非需求驱动）。

**状态**：✅ 已收敛，**勿重复讨论本条目**。若将来确需额外纹理，**唯一入口**是先实测 DG 的
descriptor indexing / 资源数组支持度（见 `roadmap_v4.md` MD2「bindless 后置（DG 支持度再评估）」）。

> ✅ **该唯一入口已于 2026-09-11 走完**：实测报告 `docs/verification/dg_resource_arrays.md`
> （工具 `tools/dg_array_probe/`，四后端 × 5 量级，均做像素级正确性断言）。
> **结果：bindless / 资源数组路线四端均不成立**（运行时尺寸数组四端全灭；D3D11/GL 无动态索引；
> VK 需 opt-in 且 glslang 不支持 `NonUniformResourceIndex`；D3D12 是唯一完整支持者）。
> → **本条目彻底关闭**：既有结论（扩展 B 不做、ABI core 冻结、扩展走 T2 自声明轨）**无需修改**。

---

## 2026-09-11：Phase 2 对抗审查的两条转待办（备忘）

**来源**：Phase 2「自定义 uniform 验证实例」的对抗审查（**HIGH = 0 通过**；三份报告见
`.ai_scratch/adversarial_review/20260911_phase2_uniform_*.md`）。以下两条**非本轮引入**，故转待办：

### A. `Material::compare` 进比较、`read/write` 不序列化的不对称

- 位置：`src/state/material.cpp`（`compare` 含 `shader` / `shader_params`；`read`/`write` 二者均不序列化）
- 后果：反序列化后对象的 compare **等价类**可能与序列化前不同（材质去重键语义漂移）
- 现状：与 `shader` **同一策略**（头注释已声明"由调用方代码设置"），非本轮引入
- 处置：**待定**——要么把两者纳入序列化，要么在文档里显式写明"运行时字段不参与序列化、故不保证往返等价"

### B. 三处 per-draw 布局**无编译期校验**

- 位置：CPU 结构体 `src/backend/draw_item.h` ↔ 打包偏移 `src/backend/modern_pipeline.cpp`
  （硬编码 `payload + 44` 等）↔ cbuffer 字段顺序 `resources/shaders/record.hlsl`
- 后果：任一处改动而另两处未同步 → **静默错位**（画面错但可能四端一致，对拍抓不到）
- 现状：当前三处一致（审查已逐字段核对），但靠人工同步
- 处置：**待定**——可加 `static_assert(k_draw_item_payload_size == 192)` 之类的锚，
  或让打包改由宏/单一表驱动（须权衡 §1.2 最简实现）

**状态**：⬜ 未排期，**勿重复讨论**（需要时直接引用本条）。

---

## 2026-09-12：能力审计与优先级（F 系列收官后盘点；**全部未排期**）

**来源**：收官后由用户提问驱动的全库审计（三路只读侦察 + 补充核查）。
**分组口径**：按"**是不是基座的责任**"排，不按问题序号。

### 一、9 类问题（含 2 个真 bug）

**P0 真 bug（用户可见）**

1. **窗口缩放**（两个独立缺陷叠加）：
   - **不跟随**：**未注册任何 resize 回调**——`src/app/window.cpp:311-317` 只有 key/mouse/cursor/scroll/focus/close；靠主循环每帧轮询 `glfwGetFramebufferSize`（`window.cpp:401-410`）→ 交互式拖拽（消息泵被占）时表现为"拖着不动、松手才跳"。
   - **比例变了**：**viewport 其实是对的**（`modern_path.cpp:119-128` 取自 render target 尺寸，交换链会 resize）；**错的是相机投影**——`aspect` 是**编译期常量**（`examples/*/main.cpp` 构造期 `set_perspective(k_fov_y, 16.0f/9.0f, …)`），**全库无 resize 后重算 projection 的代码** → 画面被拉伸。
   - 附带：`Camera::Viewport` / `set_viewport`（`camera.h:30-36,60`）**全库零调用**（死代码，语义可疑）。

2. **鼠标手感**（`src/app/trackball.cpp`）——5 个具体成因，非玄学：
   ① 灵敏度与 **framebuffer 像素尺寸**耦合（`:96` `x/width` 归一化；`:77` `world_per_pixel` 用 `height`）→ **DPI / 窗口尺寸改变手感**；
   ② **无平滑/阻尼/惯性**（`trackball.h:10-12` 明示不实现）；
   ③ **缩放无限位钳制**（`:83-90` `dist*exp(-δ*0.15)`）→ 可穿模；`dist→0` 时**平移突然失效**（"怪怪的"最典型来源）；
   ④ **无指针捕获** → 拖出窗口即中断；
   ⑤ 旋转靠 lookAt **重正交化**而非四元数累加 → roll/up 漂移。
   手感常量写死在 `trackball.h:111-119`（**应外露**——手感是消费者偏好）。
   ⚠️ **里程碑 B 已修的三条根因（改这块前先读，勿重犯）**：① **旋转漂移**——`rotate_view` 旋转后未
   重新正交化 `up`，float 精度下累积误差致失正交、相机逐渐翻转 → 旋转后按
   `forward=normalize(center-eye); side=normalize(cross(forward,up)); up=normalize(cross(side,forward))`
   重建；② **"转久了就乱"**——根因是**坐标系不匹配**（非万向节锁）：`tball` 返回的旋转轴是相机
   NDC/屏幕空间轴，直接在世界空间绕该轴转 eye-center 即错配 → 改为相机局部空间旋转
   （`inverse(lookAt)` 包裹，对齐 VSG 原版 `rotate()`）；③ **左键反向**——`cross(a,b)` 参数顺序反 →
   改 `cross(b,a)`。

**P1 基座缺口（不做就不是基座）**

3. **可见性剪枝**：`nodes/` 无 `visible`/`mask` 成员；`Group::traverse`（`src/nodes/group.cpp:32-46`）与 `collect_draw_children`（`src/backend/scene_collect.h:75-102`）**无条件递归**。**但 `pls::Mask` 已存在**（`core/mask.h`，注释已写明"作为场景图节点可见性等位标志的载体"）→ **类型备好、零使用**。
   → "组显隐扩散到组下"天然由**递归前剪枝**实现（整棵子树不访问，语义自动正确且省性能）；建议 `Node::mask` + **visitor 携带 mask**（同一棵树可同时喂主视图 / 阴影视图 / 拾取视图）。⚠️ 不要做成沿树下传的 bool 参数。
4. **半透明**：`BlendDesc`/`IndependentBlendEnable` **全仓 0 命中**；`base_color_factor` 是 `vec4` 但 shader **只取 `.rgb`**（`record.hlsl:60,93`）；**无透明物体排序**。齐备需四件：材质 `alpha_mode` + PSO `BlendDesc` + 透明队列排序（**排序键由消费方定**）+ 与 `CULL_MODE_NONE` 的相互影响（双面透明需两次绘制）。**是文本（第 9 项）的前置。**
5. **多线程资源上行**：`src/backend/` **零 mutex** → `GeometryCache`/`TextureCache` **未同步，后台线程调用即 UB**；上传为**首帧一次性**（无暂存队列/分帧）；缓存键**存裸指针**（对象销毁→悬垂）。
   → **PLS 该给机制**（线程安全上行通道 + **驻留预算/回收** + 生命周期契约）；**不该给策略**（LOD 规则 / 瓦片金字塔 / 四叉树 / 视锥剔除 = 消费方领域逻辑）。

**P2 渲染质量（基座留口 + 默认实现）**

6. **抗锯齿**：`SampleCount`/`MSAA`/`SampleDesc` **全仓 0 命中**（全部 =1）。基座给 `RenderSettings{sample_count}`；**FXAA/TAA 属消费方**。⚠️ MSAA × sRGB × 离屏 × staging 读回需 **resolve 后再读**（对拍工具依赖读回）。
7. **双面缺口的真正方向是反的**：`Material::double_sided` 字段**存在但未消费**（`material.h:44` 注释"本期仅留槽"）；`CullMode` **恒为 `CULL_MODE_NONE`** → 现在"双面"靠**不剔除**实现，**真缺的是单面剔除的性能选项**；且 `FrontCounterClockwise` **全仓 0 命中** → **绕序约定从未显式确认**（隐患）。
   → ✅ **2026-09-12 已补齐**（见 `CHANGELOG.md`「v4 收官补齐」节）：两份内置 PSO + `(shader, double_sided)` 变体键 + **`FrontCounterClockwise = True` 首次显式设定**（依据 glTF 规范：正面 = 逆时针）；反证证明剔除确实生效（**现代端**）；⚠️ **GL 端无实效**——DG 的 GL 后端不应用 PSO 的 `CullMode`（2026-09-12 实测，`gl_backend.md` §8.10）。**本条关闭**。
8. **实例化 / 阴影 / 天空盒**：均零实现（`NumInstances` / `shadow` / `RESOURCE_DIM_TEX_CUBE` 0 命中）。天空盒可直接用 **`Texture2DArray` + slice** 绕开 cubemap（承接 2026-09-11 实测结论）。

**P3 独立层**

9. **文本**：全仓零支持（`font|glyph|freetype|stb_truetype|Text` 0 命中；`vcpkg.json` 无字体库）；`ui/` 域**只有事件体系、无渲染**。对齐 **`vsgText`** → 放独立项目；**依赖混合（第 4 项）**，顺序上不可前置。

### 二、已确认**不必做**的（免得反复怀疑）

- **深度测试：已完成且跨端一致** —— `DepthEnable/DepthWriteEnable=True` + **`DepthFunc=GREATER`（反深度）** + `ClearDepthStencil(…, 0.0f, …)`（`src/backend/scene_pipeline.cpp:184-186`、`modern_path.cpp:115`）；`D32_FLOAT`；窗口/离屏一致；GL 端 `ZeroToOneNDZ=true`（`render_engine.cpp:303`）对齐 [0,1]。

### 三、由此产生的建议（未排期）

- **能力清单（拟建；建成后落 `docs/reference/capabilities.md`——该文件当前**不存在**，勿当失效链接）**：**来源 = 三源 + 一判据**——① **VSG**（形态，D3 已定）② **DG 四端实测**（可行性，如 `verification/dg_resource_arrays.md`）③ **自己的 D/MD 决策**（取舍）；判据 = **"去掉它，消费者会不会被迫 fork 库或复制库内部代码？"**（会 → 基座；不会 → 消费方/独立层）。
  **内容不需要外部来源**：它已散在 **6 处**——`reference/vsg_migration/`（冻结，只记差异）／`roadmap_v4.md` §1 承接清单／`decisions.md` D1~D84／`backlog.md`／`troubleshooting/gl_backend.md` §8.x／**CHANGELOG 各节"明确不做"**——缺的只是**聚合**。
- **清单必须区分 `无`（待办）与 `不做（有理由）`（边界）**：混在一起会退化为无限待办——**这正是"对比 UE/Unity"的病**（拿产品比库，永远缺）。
- 格式可借 Filament 一类"**库而非引擎**"项目的**按后端矩阵排版**，**内容不借**。

**状态**：⬜ 全部未排期，**勿重复审计**（需要时直接引用本条）。

**⚠️ 2026-09-11 追加：目标形态已明确为「四库 + FetchContent 总集」**（用户拍板，**取代**上文"examples
单独迁出"的早期设想）：

```
pls（总集，最外层）
 ├── FetchContent ──> pls_scenegraph（场景图 / 库本体）
 ├── FetchContent ──> pls_examples（示例）
 └── FetchContent ──> pls_data_bridge（数据桥）
```
四个库在 GitHub 上建库开源；总集通过 **FetchContent** 链接三者。实施时机 = **下一个或下两个里程碑**
（不在 v4 内）。

**对已做工作的影响（重要，勿误判）**：

- 已补的 `install(EXPORT)` / `pls-config.cmake` / `$<INSTALL_INTERFACE>` **仍然有价值**——它们让
  `pls_scenegraph` 成为**陌生人可消费的开源库**（开源分发的必要条件，且该库本就会被独立使用）；
- 但**总集走 FetchContent（≈ `add_subdirectory`），不走 `find_package`** → 上文的第 9 条坑（多配置
  下 `IMPORTED_LOCATION` 缺失）在总集路径上**不会触发**，`pls::pls` ALIAS 直接可用（即现状）。
  即：**包导出是"对外发布能力"，不是"总集内部连接方式"**；
- shader 契约资产（`resources/shaders`：ABI 头 + PLS 包装源 + 用户样板）**应随 `pls_scenegraph` 走**
  ——它是库的契约产物，不是示例或总集的资产（已由 `install(DIRECTORY ... share/pls/shaders)` 支持）；
- **待拍板**：`tools/`（`scene_diff` / `mt_stress` / `material_diff` / `gl_minimal`）在新四库结构中归谁？

---

## 2026-09-12：逐 draw 管线状态（剔除类）的四端能力边界（备忘，**未排期**）

**来源**：v4 收官补齐 `double_sided` 后由用户提问驱动（"以后想逐 draw 改剔除怎么办"）。

**已核事实（DG 层面）**：`RasterizerStateDesc` **只**作为 `GraphicsPipelineDesc::RasterizerDesc`
存在（`DiligentCore/.../interface/PipelineState.h:311`），DG **没有** `IRasterizerState`、**没有**
运行期 `SetRasterizerState`（唯一的 `Set` 是构造 PSO 时的链式 setter `SetRasterizerDesc`）⇒
**在 DG 里"改管线状态"只有一条路：另建一份 PSO**，四端皆然。

**各端原生能力（若将来绕开 DG 自写后端；按官方 API 语义核对，未经本机实测）**：

| 后端 | 逐 draw 改剔除 | 机制 |
|---|---|---|
| Vulkan | ✅ 但**需 1.3 / `VK_EXT_extended_dynamic_state`** | `vkCmdSetCullMode` / `vkCmdSetFrontFace` |
| D3D11 | ✅ **天然**（最便宜） | `RSSetState`（D3D11 光栅状态本就是状态对象） |
| D3D12 | ❌ **无动态剔除** | 光栅状态烘焙在 PSO 内，与 VK 1.0 同 |
| OpenGL | ✅ **天然**（最便宜） | `glCullFace` + `glEnable(GL_CULL_FACE)` |

→ 若"逐 draw 任意状态"成为硬需求，**四端里唯一从 API 层就做不到的是 D3D12**（**不是** GL）。

**当前状态（已经够用）**：`double_sided` 走"**多份 PSO + 逐 draw 切换**"，变体数 = `2 × 用户 shader
数`（内置再 +2）——**有界** ⇒ "逐 draw 按材质改剔除"**已经可用**，无需 dynamic state。**只有状态维度
组合爆炸、无法预建 PSO 时**（如 填充模式 × 剔除 × 深度偏移 的自由组合）才需要 dynamic state，而 DG
不提供 ⇒ 届时唯一出路是**自写后端**或**降级为多 PSO**。

**GL 端现状**：DG 的 GL 后端**不应用** PSO 的 `CullMode`（`troubleshooting/gl_backend.md` §8.10 实测）
⇒ GL 端双面开关无实效；若将来 GL 画面必须反映单/双面，只能在**几何 / 着色器层**解决（两套几何 /
翻转背面法线），**不能依赖管线状态**。

**旁证（测试盲点，同源于 §8.10）**：GL 端 `--scene t1` 的 `[replica] builtin vs t1: max=0`
**无判别力**——T1 是内置效果的**逐位复刻**，若"切 PSO"在 GL 上静默失效、退回内置着色，两者画面
**也**相同。要验证 GL 端"切 PSO 确实有效"，须补一个**用户 shader 明显改变画面**的 GL 用例。

**触发条件**：出现"每帧上百种状态组合"或"状态由数据驱动、无法穷举"的真实需求。

**状态**：⬜ 未排期，**勿重复讨论**（需要时直接引用本条）。
  用户列的三个子项目里没有它。候选：① 留在总集 `pls`（总集不只做连接器，也挂验证工具）；② 归
  `pls_examples`（对齐 VSG 把集成程序放 `vsgExamples/tests/`）。**实施前须定**。

