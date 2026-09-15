# PLS 项目决策总账 / Decision Register

> **来源**：`C:\Users\HASH-WEN\Desktop\pls_task_history` 下 9 个会话导出文件
> （856 条 user_query，2026-07-21 ~ 2026-09-10）。
> **归纳口径**：仅收录**用户本人明确做出 / 拍板**的决策，AI 建议不计入；括号内为原始发言时间。
>
> **编号体系**：`D1~D82` 为**项目级决策**（以本文件为唯一编号源）；`P1~P7` 为待定事项。
> ⚠️ 与各里程碑内部的**局部编号无关**（如 `planning/archive/roadmap_v3.md` §3 的 `D1~D8`），
> 两者独立编号，引用时须注明来源，勿混引。
>
> **与权威文档的关系**：本文件是决策的**索引与快照**（回答"为什么这样定"），不替代——
> `architecture.md`（架构 ADR 详述）、`planning/roadmap_v4.md`（**v4 已收官 2026-09-12**；下一里程碑 =
> 四库拆分 **D80**，未排期）、`decisions/backlog.md`
> （未决想法）、`CHANGELOG.md`（交付事实）、`troubleshooting/gl_backend.md`（后端能力边界）。
> **决策的当前状态以代码与 CHANGELOG 为准**；本表对已演进 / 被推翻的条目加「现状」标注。

## 维护规则

**更新时机（4 个触发点）**

| 触发 | 动作 |
|---|---|
| 新决策拍板 | 追加一条 `D(n+1)`，**落定即冻结** |
| 旧决策被推翻 / 演进 | **不改原文**，追加「现状：…」标注（保留演进痕迹） |
| 待定项（P）有结论 | 更新 P 表状态；若升级为正式拍板，转为 D 条并从 P 表移除 |
| 里程碑收尾 | 随 `AGENTS.md` §9 回写清单检查：本周期新决策是否已登记 |

**更新规矩（3 条）**

1. **只追加，不改历史**——本条目的价值在于"当时为什么这么定"，改原文即毁掉该价值；
2. **只存结论，不存论证**——一行 = 结论 + 时间 + 一句话理由 + 指针；详细论证在 ADR / roadmap `MD` / backlog；
3. **不替代 CHANGELOG**——本表回答"**为什么**这样定"，`CHANGELOG.md` 回答"**做了什么、结果如何**"。

**写入顺序**：先落详述（ADR / roadmap / backlog）→ 再在本表登记一行。本表永远是"索引 + 快照"，不是源头。

**反例（避免）**：每轮对话追加（退化成流水账）；写入交付数据（应进 CHANGELOG）；把 P 表当 TODO 用（应进 `backlog.md`）。

---

## 一、技术选型与依赖（最高层级，一旦定调影响全局）

| # | 决策 | 时间 | 理由 / 影响 |
|---|------|------|-------------|
| D1 | 引入 **DiligentEngine** 作为最底层渲染库 | 07-21 | 跨平台多后端（D3D11/12、VK、GL、Metal） |
| D2 | 引入方式：最初按 **Git Submodule** 添加 `third_party/DiligentEngine` | 07-21 | **现状：已被 D4 取代** |
| D3 | 架构参照 **VulkanSceneGraph（VSG）**，不自行发明设计 | 全程 | "有成熟的干嘛不直接用" |
| D4 | Diligent 从 PLS 工程**迁移出去独立构建**，PLS 只引用 install 产物 | 08-28 | 源码移至 `F:\03_WORKSPACE\Clion\.github_codes\DiligentEngine`；`thirds/` 保持干净。**现状：见 `AGENTS.md` §5 依赖管理** |
| D5 | 只集成 **DiligentCore**，暂不引 Tools/FX | 08-28 | 按需扩展；详见 `architecture.md` ADR-010 |
| D6 | 测试框架：放弃裸 main，改 **Catch2** | 08-28 | 先实测 `vcpkg install catch2` 验证可行 |
| D7 | 窗口库 **GLFW** 用 vcpkg 引入，且**仅供示例使用**，不进 render 库 | 08-28 | 为后续接 Qt/ImGui/Avalonia 留余地。**现状：已演进——GLFW 上移到 `pls` 库（PRIVATE），见 `AGENTS.md` §5 与 CHANGELOG 里程碑 A** |
| D8 | 模型导入库选 **assimp**，不用自造格式 | 08-30 | "推荐 assimp，免得后面要接各种头文件" |
| D9 | 图片解码引 **stb_image**（vcpkg 加 stb） | 09-01 | 为 obj+mtl 贴图演示补能力 |
| D10 | **放弃 spdlog**，日志自研（C++20 `std::format` 替代） | 08-28 | C++20 已够用；避免外部依赖 |
| D11 | DG 版本路线：master → 回退 **v2.5.6 稳定版** → 再切回 **master** | 08-31~09-07 | 为排查 GL 问题反复横跳。**现状：master（`Source_latest`，commit `bf9b8ae`，2026-09-07 构建）；`Source_v2.5.6_release` 已弃置** |
| D12 | 放弃自造 `.pls` 模型格式，**对齐 glTF**（json+bin） | 09-08 | 不再造轮子；未来所有带 option 的都支持 json 化。**现状：记 `backlog.md`（未排期）** |
| D85 | **开源许可证定为 MIT**，四仓统一（`pls` / `pls_scenegraph` / `pls_examples` / `pls_data_bridge`） | 09-12 | v5 启动决策（`planning/roadmap_v5.md` **MD5**）：v4 收官后进入四库开源发布阶段，**本仓此前无 LICENSE** → 无法对外分发/被合规消费；MIT 最简、兼容面最广，适合库形态。落地 = **V5.0**：各仓补 `LICENSE` + README 声明（含第三方依赖声明） |
| D86 | **为内置材质新增第三张贴图（MR / metallicRoughness）并相应扩展 T1 ABI**：新增 ABI 函数 `pls_sample_mr(PlsFragmentIn)` 与契约资源 `g_mr_tex` / `g_mr_sampler` | 09-14 | **与 D82 的关系（必须先说清）**：D82/`shader_contract.md` §13.2 拒的是「**用户自声明**的第 N 张贴图」（现代端需 `TextureCache` array 化 = 回退 F.2b 的 MD1 红线）。本次是 **PLS 内置材质**新增贴图，走的是 **emissive 先例**（F.2b 已加第二张材质贴图），二者不是同一件事。**成本**（实测）：现代端 = per-material SRB 多一项，**近零**；GL 端 = 第三个 array（**UNORM 线性**，因 roughness/metallic 是数据不能按 sRGB 采）+ 1 个 float 顶点属性（`k_mr_slice_offset`，stride **88 → 92**，即 **+4B/顶点**）。**为何必须扩 ABI**：采样需 UV，而 `pls_pbr()` 的签名只收标量（不含 UV），故采样只能发生在**用户源**里 → 不给 `pls_sample_mr` 则该贴图**无法被 T1 复刻**，会打掉「T1 复刻内置逐位一致」这条唯一锚点。**口径**沿用 v5 G2 已有的做法：**只新增、不改既有签名与语义**（与新增 `pls_pbr` / `PlsFragmentIn::mr` 同）。**兼容性**：`validate_contract` 新增 `abi_surface` 形参——T1 自检要求 ABI 头声明 MR，**T2 用户源的必含名单不变**（新增内置贴图不会拒绝既有 T2 源）。**落地**：v5 G2 材料侧收尾（四端 26/26 门禁通过；ToyCar MR 贴图生效）|
| D87 | **多光源落地（v5 G2 收尾）**：新增 `PointLight` / `SpotLight` 数据类（对齐 `vsg/lighting/*.h`），并**另开 `LightArray` cbuffer**（dir 4 / point 8 / spot 4）承载多灯；多灯循环写在 `pls_pbr` **内部** | 09-14 | **为什么不扩 `LightParams`**：它前 20 floats 是 ABI 冻结面（`pls_light()` 按名读；D82/D86）⇒ 不可追加、不可重排 ⇒ 新数组另开 cbuffer。**为什么循环写在 ABI 内部**：写在 `pls_pbr` 里则 **T1 用户源一行不改**、"复刻内置"的逐位锚点自然保持；若让用户自己循环，等于要求用户源改写法 = ABI 语义变更。**布局规则**：每灯恰为整数个 `float4`、数组元素只有 `float4` —— 继承 `LightParams` 已实证的四端同布局，故**不需要新探针**（混入 `float`/`float3` 数组才会踩 HLSL 与 std140 步长不同的坑）。**衰减约定**：VSG 无 `range` 字段 ⇒ 衰减属 shader 约定（`1/max(d², radius²)`），不往数据类自创字段。**超上限告警一次**（替代旧实现的静默丢弃，后者是 backlog 2026-09-14 第 2 条）。**踩坑**：GL 端 HLSL 转换器拒绝 `(int)x`（`C7503`）⇒ 必须 `int(x)`，且循环边界须编译期常量。**验收**：单灯场景逐位不变（`t1`/`t1mr` 四端 `max=0`）+ `--scene lights` 四端同值 / 现代三端 `max=0`；A/B 证明多灯进画面 → `CHANGELOG.md` |
| D88 | **灯改为 VSG 节点形态**（`Light : Inherit<Node, Light>`）：灯可挂在 `Group` / `MatrixTransform` 下，位置与朝向**随祖先链变换** | 09-14 | 对齐 `vsg::Light`（D86/D87 已补"多光源 + 点/聚光"，本步补最后一块「**可放置**」）。**破坏面极小**：`View::lights()` 的消费者只有 `pack_light_params` / `pack_light_array` 两处（已改为消费**收集结果** `LightInstance{light, world}`）；`View::add_light()` 保留为**便捷别名**（= `add_child`，单位变换）⇒ 示例/工具**零改动**。**变换语义**：`PointLight.position` / `SpotLight.position` 是**局部坐标**（世界位置 = `world × (position,1)`）；`direction` 的世界方向 = `normalize(mat3(world) × direction)`；**单位矩阵时与旧行为逐位一致**（所有既有灯都挂在 View 下）。**两条可机器验证的判据**：① `t1` / `t1mr` 四端 `[replica] max=0`（既有画面**逐位不变**）；② 新用例 **`gpu_lights_ab`** = 灯挂 `MatrixTransform` vs 灯挂 View **必须不同**（相同即世界矩阵被丢，**而这种回归只会让四端一致性测试照过**）→ `CHANGELOG.md` |
| D89 | **接入 DiligentFX（含 GraphicsTools），用其 IBL**：`PBR_Renderer::PrecomputeCubemaps` 产出 irradiance / prefiltered env / BRDF LUT 三件套。**修订 D5**（原「只集成 DiligentCore，暂不引 Tools/FX」） | 09-14 | 用户拍板（原话：「我的 FX 已经编译好了，你直接用就行，要的就是**全面接入 DG**呢，反正 MIT，不用白不用」）。**已核前置**（本机 `INSTALL`，均为硬事实）：① `lib/DiligentFX/{Debug,Release}/DiligentFX.lib` **存在**；② `PBR_Renderer.hpp` 只依赖 **Core**（含 GraphicsTools 的 `RenderStateCache`/`ShaderMacroHelper`）⇒ **不需要再引 `DiligentTools`**；③ `DiligentCore.lib` 单库已含 GraphicsTools；④ `include/DiligentFX/` 与 `Shaders/PBR/**` 已在 install 树内。**插入点已明**：`src/CMakeLists.txt` 现有注释即 `include/DiligentFX/ 暂不集成` / `DiligentTools/ 暂不集成`。**范围界定**：只接 IBL 所需部分（预计算 + 采样），**不**把 `GLTF_PBR_Renderer` 当作渲染主路径——PLS 自己的 backend / 场景图 / 材质体系不变。**探针结论支持此路**：FX 的 IBL 预计算**全是 pixel shader**（`ComputeIrradianceMap.psh` / `PrefilterEnvMap.psh` / `PrecomputeBRDF.psh`），**无 compute、无几何着色器、无 `SV_RenderTargetArrayIndex`**（逐面渲染）⇒ GL 端原理可行。**未核（接入后第一件事就是它）**：FX 在 **GL 后端**实跑 `PrecomputeCubemaps`、以及 cube render target 的四端创建/绑定支持度 → `decisions/backlog.md` 2026-09-14「IBL 探针结论」 |
| ↑ **D89 的两条"未核"已实测解决（2026-09-14 同日）** | — | 新增探针 `tools/ibl_probe`（6 级、每级像素级数值断言）：**四端 6/6 全绿** —— ① cube RT（`CreateIrradianceCube`/`CreatePrefilteredEnvMap`）四端**均可创建**；② FX 的 IBL 预计算（含 `PrecomputeBRDF.psh`）**四端均可实跑，含 GL**；③ BRDF LUT `0.8330/0.0217` 与两个 cube 输出 `1.0000` **四端数值逐位一致** ⇒ 接入 FX **不会给"四端一致"这条不变量制造新差异源**。④ `IRenderStateCache*` 传 `nullptr` 即可。数据 → `verification/diligentfx_ibl.md`；用例 → `ctest -L gpu -R gpu_ibl`（漂移即报警）|
| ↑ **D89 已落地为 v5 G3**（2026-09-14 同日） | — | `src/backend/ibl_cache` 用 FX **只做烘焙**（`InitSignature=false` → 不建材质签名、不碰我们的 SRB 布局）；`resources/shaders/pls_ibl.hlsli` 为**单点实现**（四份 PS 共用 ⇒ 公式漂移结构上被排除）；绑定：现代端进 per-material SRB（全局资源、不进缓存键）、GL 端进**帧级 SRB**（**不折顶点**，绕开 §8.3 不重放约束）。环境图**程序生成**（零 `.hdr` 资产）。**验收**：33/33 门禁通过（四端 `t1/t1mr` 复刻 `max=0`）+ 四端烘焙成功（GL 234ms）+ A/B 对拍 `max=115` 证明确实进画面。**顺带**：GL 端 `TextureCube`+mip+`SampleLevel` 实测可用 → `backlog.md`「GL 端贴图无 mip 链」的可行性不确定性消除（结论不变）。`Material::metallic_factor` 默认回归 **1.0**（规范）|

---

## 二、目录与工程结构

| # | 决策 | 时间 | 理由 |
|---|------|------|------|
| D13 | 目录重构：`core` 更名为 `src`/`include` 双层结构，按域划分（core / maths / nodes / io / backend） | 08-28 | 对齐 VSG 的域划分 → `architecture.md` ADR-002 |
| D14 | 域划分定为：`core`、`maths`、`nodes`、`io`、`backend`、`state`、`ui` | 08-28~08-30 | 逐域迁移，避免逻辑堆在 render_engine |
| D15 | 新增 **`state` 域**，防止所有逻辑集中在 render_engine | 08-30 | C2 里程碑核心决策 |
| D16 | 新增 **`ui` 域**（事件体系），完全对齐 VSG 的 UIEvent 类层次 | 08-30 | 选"VSG 完整模式"而非简化 |
| D17 | 新建 **`pls_data_bridge`** 工程承接外部数据读取，PLS 只维护规则 | 08-30 | 与 examples 平级，暂不外放 |
| D18 | 导出宏统一为 **`PLS_API`**（放 `include/pls/export.h`） | 08-28 | 收敛为单一宏，放弃每库一个宏 |
| D19 | AI 临时产物统一放 **`.ai_scratch`** 目录并 gitignore | 09-01 | 避免污染工程 → `AGENTS.md` §7.8 |
| D20 | `tests/` 按模块+文件分离组织，用 tag 标注（模块/文件/序号/类别） | 09-03 | 支持跑整组、单模块、单文件 → `tests/README.md` |
| D79 | **验证工具独立为 `tools/`**：`scene_diff` / `mt_stress` / `material_diff` / `gl_minimal` 从 `examples/` 迁出；`examples/` 定位为**纯演示**且**将来独立成工程**；工具随库留在本仓 | 09-11 | 示例要外放、而门禁工具须随库（且依赖 `pls_data_bridge` + shader 契约资产，外放即失守）；目录划分对齐 VSG——库仓只含 `include`/`src`，示例与集成程序在独立仓 `vsgExamples` 的 `examples/` + `tests/` → `planning/roadmap_v4.md` MD4 现状、`tools/CMakeLists.txt` |
| D80 | **项目结构演进为「四库 + 总集」**：`pls`（总集，最外层）以 **FetchContent** 链接 `pls_scenegraph`（场景图/库本体）+ `pls_examples`（示例）+ `pls_data_bridge`（数据桥）；四个库在 GitHub 建库开源 | 09-11 | 从"单仓多目录"走向"多仓 + 总集"，对齐开源分发形态；实施 = **已定为「下一里程碑」**（2026-09-11 决定；v4 已随 F 系列收官而结束），**本期不做实现**。**取代**"examples 单独迁出"的早期设想；`tools/` 归属待定 → **现状（09-12）**：已立项为 `planning/roadmap_v5.md`（四库拆分，MD1~MD6）；其中 `tools/` 归属**搁置** → 登记为 **P8** |
| D81 | **GPU 集成回归纳入 CTest 门禁**（`label=gpu`）：`scene_diff` 的 15 条用例（T1/T2 正例 + 2 条契约负例 + GL 拒 T2 用 `WILL_FAIL` + 4 场景 × `--threads 0/4` 回归）注册在 `tools/CMakeLists.txt`；**今后新增的 GPU 验证应一并注册进该组** | 09-11 | 单元（`ctest -LE gpu`，毫秒级）与集成（`-L gpu`，≈34s）分家，全量 18/18；前置判据 = 用户 shader 落地三态 `UserShaderState`——**无判据时注册只会得到"永远绿的空测试"**（先做判据后注册）→ `CHANGELOG.md` v4 F.4 收尾节 |
| D82 | **T1-P4 收敛（经对抗审查后）**：① **扩展 B（额外纹理）不做**；② **ABI core 冻结**，扩展能力走 **T2「自声明」轨**（= `planning/t1_contract_abi.md` §8 R4 的既定退路）；③ 仅落地 §3「自定义 uniform」，且定位为**验证实例、非需求驱动** | 09-11 | 对抗审查（攻击→辩护→裁决）判 4 条 HIGH：额外纹理与 F.2b「独立纹理 + per-material SRB」是**输出契约类型差异**（`texture_cache.h:41` 返回单 `ITextureView*`），**不存在"array 并存"形态**；整体 array 化 = 回退 F.2b（**MD1 架构红线**）；T1 承诺「同一份用户源四端通用」属**不可违反级**不变量 2；§6「舒适上限」无实测。试算结论：扩展成本**高度不对称**（modern 近零 / GL 每 per-draw 值 +16B 顶点）→ `planning/t1_contract_abi.md` §6/§8、`CHANGELOG.md` |
| D83 | **`shader 热重载`正式关闭**（评估判定**当前无用**，保留触发条件） | 09-11 | 改 shader 后重跑一条 `scene_diff` 只需数秒；而热重载要付"监听文件 + 重走 `load_shader`（含 `#include` 展开与契约校验）+ 重建 PSO/SRB + 四端 PSO 缓存失效"的代价，收益与成本不成比例，且它一直是 dev-experience 功能、非库能力。**触发条件**：出现"改 shader 必须即时可见、且重启/重跑不可接受"的真实场景（如运行时调试器 / 编辑器集成）再启用。至此 **F 系列全部完成** → `planning/roadmap_v4.md` §4 2.2 ③ |
| D84 | **工作方式收敛三条**：① **审查门槛化**——三方对抗审查只在「契约层 / 分叉层 / 并发 / 内存」这类**不可逆**改动上动用，文案与目录调整不审；② **记录篇幅收敛**——`CHANGELOG.md` 每步 ≤ 30 行，细节挪 `docs/`；③ **断言优先于叙述**——能用"将来会主动报警的断言"表达的结论，不要只写成文字 | 09-11 | 来源：2026-09-11 F 系列收官复盘（当日 16 条目、`CHANGELOG.md` 单段 120+ 行、审查 10 条发现中 **4 条是文档措辞**）。判据：**慎用审查 ≠ 不用审查**——本项目审查系**外援**（作者自陈能力边界），故**开关必须可控**：门槛内用它是**买保险**，门槛外用它是**买安慰**。③ 的样板 = `gpu_dgarrays_*`（一段结论 → 5 条会主动报警的断言）→ `AGENTS.md` §9「工作方式收敛」 |

---

## 三、编码规范与命名（工程纪律，反复强调）

| # | 决策 | 时间 | 说明 |
|---|------|------|------|
| D21 | `RefPtr` → **`ref_ptr`**，并在 AGENTS.md 注明为对齐 VSG 的特殊个例 | 08-28 | "不为个人习惯开先河" |
| D22 | 类名保持 **PascalCase**，但文件名/函数/变量严格 **snake_case** | 全程 | 以 `standards/cpp_project_standard.md` 为准 |
| D23 | 成员变量强制 **`snake_case_` 后缀**（VSG 原版 public 无后缀 → 加 `_`，改 private + getter/friend） | 08-28 | IntrusiveAllocator 整改时拍板 |
| D24 | bool 函数加 **`is_`/`has_`/`can_` 前缀**；Getter 不加 `get_` | 08-28 | 评估后确认合理 |
| D25 | 枚举用 **`enum class`**（VSG 原版 `enum KeySymbol : uint16_t` 不采用） | 08-30 | 现代 C++ 优先 |
| D26 | 枚举值用 PascalCase，常量/constexpr 用 snake_case | 08-28 | — |
| D27 | **所有注释一律中文**，说明"为什么"而非"是什么" | 08-28 | 含 CMakeLists 注释 |
| D28 | 全部源文件保存为 **UTF-8**，主 CMakeLists 全局加 `/utf-8` | 08-28 | 解决中文乱码根因 |
| D29 | **禁用异常**：`assert` + `bool`/`std::optional` 错误处理 | 全程 | `architecture.md` ADR-007 |
| D30 | 裸 `new` 仅允许侵入式引用计数受控点 | 全程 | `architecture.md` ADR-006 |
| D31 | 禁用 **Unity Build**（回退），仅对 backend 域做例外保留 | 09-04 | namespace 冲突；"看着就丑" |
| D32 | 开启 **多核编译** | 09-04 | 实测+对比后确认 |
| D33 | git 提交信息用**中英双语**，禁止纯英文/中文乱码 | 08-28，09-07 重申 | 因 AI 违反过两次而专门立规 → `AGENTS.md` §7.6 |

---

## 四、错误处理体系（用户主导的设计，非照搬 VSG）

| # | 决策 | 时间 | 说明 |
|---|------|------|------|
| D34 | 不用 `Exception` 命名，改 **`Status`** + 基于 Status 的 **`Result<T>`** | 09-02 | "叫 Exception 有些重" |
| D35 | 采用 **`pls::Status` + `StatusCategory`（原 ErrorCategory 改名） + `pls::Result<T>`** 三件套 | 09-02 | 已落地 `core/status.h` / `core/result.h` |
| D36 | 明确该体系**会供其他项目（含未来地球引擎）复用/继承** | 09-02 | 因此按"对外基础类型"标准设计 |
| D37 | 取消 Status/Result 的无值构造，改为**静态工厂方法**（`Status::OK()` 等） | 09-02 | 使用便利性 |
| D38 | 提供**全大写宏**形式的便捷调用 | 09-02 | "全大写比较帅气" |
| D39 | `Result<T>` 用 **`std::optional<T>`** 承载值 | 09-02 | 兼容性与零偏差已验证 |
| D40 | **不强制**编译期拦截 `Status::OK` 误传，靠 assert + `is_ok` 时判 optional | 09-02 | "没必要再花精力处理这种状况" |
| D41 | 状态码**序列化为英文**，中文含义靠附带 message 输出 | 09-02 | — |
| D42 | 增加 **Unknown 兜底错误码**；网络状态码纳入考虑 | 09-02 | — |
| D43 | `read` 等函数直接返回 **`Result`**，不必强行对齐 VSG | 09-02 | 兼容性优先 |

---

## 五、渲染架构与后端策略

| # | 决策 | 时间 | 说明 |
|---|------|------|------|
| D44 | 默认后端 **Vulkan**（非 D3D11），但**四后端全保留**可切换 | 08-29 | WindowTraits 带 backend 字段 |
| D45 | backend 采用 **pimpl**，公共头完全不出现 DG 类型 | 08-31 | backend 是唯一 include DG 的域 → `architecture.md` ADR-001 |
| D46 | 四后端能力**完整实现**（含 D3D12，不留在失败回退路径） | 08-29 | "不能实现一下吗" |
| D47 | 后端选择**写死在代码中**，不用 ARG 命令行指定 | 08-29 | 后续演化为 `-m gl/vk/d3d11/d3d12` |
| D48 | **GL 问题官方定性为架构限制、非代码 bug**，接受现状并记录 | 09-02 | 结束里程碑 B 时明确"接受现状收尾" |
| D49 | 曾明确考虑**放弃 OpenGL 支持** | 09-02 | 询问影响后暂缓。**现状：演进为 D50** |
| D50 | **GL 降级为 dev-only**，最终与 VK 等"分道扬镳"走独立后端点 | 09-09 | **现状：v4 主线**（`planning/roadmap_v4.md` F.0~F.3） |
| D51 | OpenGL 走**独立渲染路径**（现代端 per-draw uniform + 槽位通道；GL 折入顶点 attribute） | 09-09 | "两条路径共享槽位填充逻辑，分叉只在数据如何抵达 shader" → v4 |
| D52 | **否决** AI 提出的"运行时纹理图集 / CPU 合成"降级方案 | 09-06 | 改为继续查根因（"拒绝治标"）→ `troubleshooting/gl_backend.md` §8.4 |
| D53 | 多线程：**deferred context 分块录制**，GL 明确不支持并警告忽略 | 09-07 | 实测 GL 反而最快（因其单线程直录）→ 已落地（CHANGELOG 里程碑 E） |
| D78 | 外源 shader 接入**分轨**：T1 契约轨（四端）/ T2 轨（仅 VK/D3D11/D3D12）；T2a 首期以**材质级** `Material::shader`（文件名，相对 `shaders/`）落地，GL 端**显式拒绝**并回退内置 | 09-11 | 用户 PS 在 GL 端无法直接复用（`g_base_tex` vs `g_tex` + 顶点 slice）；分轨边界见 `reference/shader_contract.md` §1/§8 → 已落地（CHANGELOG v4 F.4b-2） |

---

## 六、关键技术约定

| # | 决策 | 时间 | 说明 |
|---|------|------|------|
| D54 | 矩阵**列主序**，`view_proj = projection * view` | 全程 | 与 DG/VK/GL 一致 |
| D55 | 矩阵运算用 **`mul(g_mvp, pos)`** 矩阵×列向量，禁止行向量乘 | 09-01 | 里程碑 B 核心 bug 根因 |
| D56 | 投影矩阵用 **`+f`**（不手动 Y 翻转），DG 各后端统一 DirectX 约定 | 09-01 | — |
| D57 | maths 域**不依赖任何图形 API**，删除 VkClearColorValue / VkBorderColor / VkSamplerAddressMode 等 Vulkan 重载 | 08-29 | 分层约定 → `architecture.md` ADR-001 |
| D58 | Trackball 键位**严格对齐 VSG 原版**（a/d/w/s/q/e 旋转，方向键+o/i 平移，空格回视点） | 08-30 | 修正 roadmap 笔误 |
| D59 | 键盘漫游采用**完整对齐 VSG**：新增 `Keyboard` 类 + `FrameEvent` 每帧驱动 | 08-30 | 支持按住越久越快 |
| D60 | 摄像机近远平面**按世界 AABB 自适应**，不用固定小/大值 | 09-09 | GIS 场景需 double 精度的讨论 → 已落地（CHANGELOG「ST 收尾」） |
| D61 | `state` 域 Image 用 **RGBA8（uint8）** 格式，引入 `Array2D<u8>` | 09-01 | C5 棋盘格决策 |
| D62 | HLSL 资源**外置**，不写死在代码中 | 09-07 | → 已落地（`resources/shaders/`，里程碑 E.2） |
| D63 | 中文路径/中文文件名支持纳入待办（发现问题优先于解决） | 09-08 | 中文环境实际需求 → `decisions/backlog.md`（a/b/c 移交） |
| D64 | 环境变量集中管理（后期整合进 Options / json 配置） | 09-08 | 优先读本地配置，其次环境变量 → `reference/env_variables.md` + backlog B 项 |

---

## 七、流程与协作规范（为 AI 立的规矩）

| # | 决策 | 时间 | 说明 |
|---|------|------|------|
| D65 | **先确认，后动手**——架构/命名/依赖等关键决策必须先确认，禁止抢跑 | 全程 | → `AGENTS.md` §7.2 |
| D66 | 大任务必须先**评估整体 → 对齐里程碑 → 确认技术路线 → 拆解步骤**再执行 | 08-30 | → `AGENTS.md` §7.1 |
| D67 | 遇到 AI 陷入"反复读文件死循环"时，**立即中断并让 AI 列清单**，改为用户发指令 | 08-30~08-31 | → `AGENTS.md` §7.7 |
| D68 | 测试任务**由用户本人执行**，AI 只负责说明实现了什么 | 08-30 | "测试的工作我来做" |
| D69 | 文档同步规范：改动后必须同步更新 `AGENTS.md` / `roadmap` / `*_mapping.md` | 全程 | → `AGENTS.md` §9 文档维护规则 |
| D70 | 建立 **Core 模块逐文件审计流程**：对比 VSG → 分类输出（缺项/优化/待办/测试） | 09-03 | → `audit/core/`（四个文件） |
| D71 | 里程碑制：先划里程碑再拆任务；每个里程碑结束**提交+打标** | 08-30 | 已有 A/B/C/D/E 里程碑 |
| D72 | roadmap 版本化：V1 → **V2** → 规划 **V3** | 08-30，09-07 | **现状：已至 V4**（`planning/roadmap_v4.md`，v1~v3 归档） |
| D73 | 本地基线源码（VSG + DG）**写入记忆**，禁止每次去 GitHub 找 | 08-31，09-04 | `F:\03_WORKSPACE\Clion\.github_codes\` → `AGENTS.md` §5 |
| D74 | 文档**物理分类**：`docs/` 按性质分七类目录（standards / decisions / planning / reference / troubleshooting / verification / audit） | 09-10 | "看上去比较正规"；分类维度 = 性质 × 生命期 → `docs/README.md` |
| D75 | 建立**项目级决策总账**（`docs/decisions/decisions.md`）；编号分工：`D` = 项目级、`MD` = 里程碑内局部 | 09-10 | 决策散落多处、缺单一索引 |
| D76 | **文档维护机制**：权威源分工 + 里程碑回写清单 + 「证据不引用 `.ai_scratch/`」 | 09-10 | 主题型文档缺回写机制导致状态失真（`vsg_migration` 索引过期即例证）→ `AGENTS.md` §9 |
| D77 | `core` 审计工作区独立为 `docs/audit/core/`，与**冻结**的 VSG 差异档案分离 | 09-10 | 活的工作区（含 todo 回填机制）不应埋在冻结目录内 |

---

## 八、待定 / 未完决策

| # | 事项 | 时间 | 现状（2026-09-12） |
|---|------|------|------|
| P1 | **GL 与现代化分道扬镳** | 09-09 | 已转为 **v4 主线**（`planning/roadmap_v4.md` F.0~F.3） |
| P2 | 对拍基建 **DiffTolerance 分级**（exact/perceptual/structural） | 09-09 | 已纳入 **v4 F.1**（容差三级 + 固定场景集） |
| P3 | 材质 + 光照：**前向 vs 延迟** | 09-09 | 前向**已落地**（v3 E.4）；延迟未排（架构已预留，见 v3 §3 D7） |
| P4 | 法线**逆转置矩阵**（非均匀缩放烘焙法线） | 09-09 | ✅ **已完成**（2026-09-09，commit `8306139`，见 CHANGELOG「ST 收尾」） |
| P5 | `pls::application` 抽象 + json 配置体系 | 09-08 | 远期，见 `decisions/backlog.md` B 项 |
| P6 | WebGPU 支持 | 09-09 | 远期，附**触发条件**（见 `backlog.md`，不做僵尸项） |
| P7 | `reset` 语义与 std 相背（更像 move） | 09-04 | 留痕待重构 |
| P8 | **`tools/` 归属**（四库拆分后：随总集 / 随 `pls_examples` / 独立第 5 仓） | 09-12 | **搁置**（v5 启动决策："暂不考虑"）。**不阻塞** V5.0~V5.2；影响面仅 V5.3/V5.4 的放置与 `gl_minimal` 的 DG 路径配置 → `planning/roadmap_v5.md` **MD1**、`decisions/backlog.md` 2026-09-11 条 |

---

## 九、贯穿全程的决策倾向（可作为原则沉淀）

1. **对齐成熟生态优先于个人偏好** —— VSG 怎么做的就怎么做，除非有明确理由。
2. **反对治标** —— 宁可继续查根因，也不接受图集/CPU 合成这类降级方案。
3. **为未来复用设计** —— Status/Result、导出宏、域划分都按"要被其他工程继承"的标准做。
4. **可追溯** —— 所有与 VSG 的差异、所有踩过的坑必须落到 `reference/vsg_migration/`。
5. **工程纪律高于速度** —— 宁可停下来确认，也不允许抢跑或引入不一致的写法。

---

## 十、交叉索引（总账 → 权威详述）

| 总账条目 | 权威详述位置 |
|---|---|
| D1/D4/D5 选型与依赖 | `decisions/architecture.md` ADR-003/ADR-004/ADR-010、`AGENTS.md` §5 |
| D3/D13/D14 域划分与分层 | `decisions/architecture.md` ADR-002、`AGENTS.md` §4 |
| D15/D16 state/ui 域 | `decisions/architecture.md` §3、`reference/vsg_migration/04_state_mapping.md`、`13_ui_mapping.md` |
| D17 数据桥 | `AGENTS.md` §3（`pls_data_bridge/`） |
| D21~D30 规范与命名 | `standards/cpp_project_standard.md`、`AGENTS.md` §6 |
| D29/D30 异常与裸 new | `decisions/architecture.md` ADR-006/ADR-007 |
| D33 提交双语 | `AGENTS.md` §7.6 |
| D34~D43 Status/Result | `reference/vsg_migration/01_core_mapping.md`「Status/Result」、`audit/core/` |
| D44~D47 多后端 | `decisions/architecture.md` ADR-001、`AGENTS.md` §2 |
| D48~D52 GL 定性与分道 | `troubleshooting/gl_backend.md` §8.3~§8.5、`planning/roadmap_v4.md` |
| D53 deferred 并行 | CHANGELOG 里程碑 E、`planning/archive/roadmap_v3.md` §2.2 |
| D60 相机 AABB | CHANGELOG「ST 收尾」、`examples/model_viewer/main.cpp` |
| D62 shader 外置 | `planning/archive/roadmap_v3.md` §3 D4（局部编号） |
| D63 中文路径 | `decisions/backlog.md`（a/b/c）|
| D64 环境变量 | `reference/env_variables.md` |
| D69~D72 流程/审计/里程碑 | `AGENTS.md` §7/§9、`audit/core/`、`docs/README.md` |
| D73 本地基线 | `AGENTS.md` §5 |
