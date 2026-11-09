# ASG 项目决策总账 / Decision Register

> **来源**：`C:\Users\HASH-WEN\Desktop\pls_task_history` 下 9 个会话导出文件
> （856 条 user_query，2026-07-21 ~ 2026-09-10）。
> **归纳口径**：仅收录**用户本人明确做出 / 拍板**的决策，AI 建议不计入；括号内为原始发言时间。
>
> **编号体系**：`D1~D106` 为**项目级决策**（以本文件为唯一编号源）；`P1~P8` 为待定事项。
> ⚠️ 与各里程碑内部的**局部编号无关**（如 `planning/archive/roadmap_v3.md` §3 的 `D1~D8`），
> 两者独立编号，引用时须注明来源，勿混引。
>
> **与权威文档的关系**：本文件是决策的**索引与快照**（回答"为什么这样定"），不替代——
> `architecture.md`（架构 ADR 详述）、`planning/roadmap_v6.md`（**现行**：质量 / 能力线，**D100**）、
> `planning/roadmap_v5.md`（**已条件收官 2026-10-09**；**G5 拆仓已暂缓 = 单仓管理**，**D98**）、
> `planning/roadmap_v4.md`（**v4 已收官 2026-09-12**）、`decisions/backlog.md`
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
| D4 | Diligent 从 asg 工程**迁移出去独立构建**，asg 只引用 install 产物 | 08-28 | 源码移至 `F:\03_WORKSPACE\Clion\.github_codes\DiligentEngine`；`thirds/` 保持干净。**现状：见 `AGENTS.md` §5 依赖管理** |
| D5 | 只集成 **DiligentCore**，暂不引 Tools/FX | 08-28 | 按需扩展；详见 `architecture.md` ADR-010 |
| D6 | 测试框架：放弃裸 main，改 **Catch2** | 08-28 | 先实测 `vcpkg install catch2` 验证可行 |
| D7 | 窗口库 **GLFW** 用 vcpkg 引入，且**仅供示例使用**，不进 render 库 | 08-28 | 为后续接 Qt/ImGui/Avalonia 留余地。**现状：已演进——GLFW 上移到 `asg` 库（PRIVATE），见 `AGENTS.md` §5 与 CHANGELOG 里程碑 A** |
| D8 | 模型导入库选 **assimp**，不用自造格式 | 08-30 | "推荐 assimp，免得后面要接各种头文件" |
| D9 | 图片解码引 **stb_image**（vcpkg 加 stb） | 09-01 | 为 obj+mtl 贴图演示补能力 |
| D10 | **放弃 spdlog**，日志自研（C++20 `std::format` 替代） | 08-28 | C++20 已够用；避免外部依赖 |
| D11 | DG 版本路线：master → 回退 **v2.5.6 稳定版** → 再切回 **master** | 08-31~09-07 | 为排查 GL 问题反复横跳。**现状：master（`Source_latest`，commit `bf9b8ae`，2026-09-07 构建）；`Source_v2.5.6_release` 已弃置** |
| D12 | 放弃自造 `.asg` 模型格式，**对齐 glTF**（json+bin） | 09-08 | 不再造轮子；未来所有带 option 的都支持 json 化。**现状：记 `backlog.md`（未排期）** |
| D85 | **开源许可证定为 MIT**，四仓统一（`asg` / `pls_scenegraph` / `pls_examples` / `pls_data_bridge`） | 09-12 | v5 启动决策（`planning/roadmap_v5.md` **MD5**）：v4 收官后进入四库开源发布阶段，**本仓此前无 LICENSE** → 无法对外分发/被合规消费；MIT 最简、兼容面最广，适合库形态。落地 = **V5.0**：各仓补 `LICENSE` + README 声明（含第三方依赖声明） |
| D86 | **为内置材质新增第三张贴图（MR / metallicRoughness）并相应扩展 T1 ABI**：新增 ABI 函数 `pls_sample_mr(PlsFragmentIn)` 与契约资源 `g_mr_tex` / `g_mr_sampler` | 09-14 | **与 D82 的关系（必须先说清）**：D82/`shader_contract.md` §13.2 拒的是「**用户自声明**的第 N 张贴图」（现代端需 `TextureCache` array 化 = 回退 F.2b 的 MD1 红线）。本次是 **asg 内置材质**新增贴图，走的是 **emissive 先例**（F.2b 已加第二张材质贴图），二者不是同一件事。**成本**（实测）：现代端 = per-material SRB 多一项，**近零**；GL 端 = 第三个 array（**UNORM 线性**，因 roughness/metallic 是数据不能按 sRGB 采）+ 1 个 float 顶点属性（`k_mr_slice_offset`，stride **88 → 92**，即 **+4B/顶点**）。**为何必须扩 ABI**：采样需 UV，而 `pls_pbr()` 的签名只收标量（不含 UV），故采样只能发生在**用户源**里 → 不给 `pls_sample_mr` 则该贴图**无法被 T1 复刻**，会打掉「T1 复刻内置逐位一致」这条唯一锚点。**口径**沿用 v5 G2 已有的做法：**只新增、不改既有签名与语义**（与新增 `pls_pbr` / `PlsFragmentIn::mr` 同）。**兼容性**：`validate_contract` 新增 `abi_surface` 形参——T1 自检要求 ABI 头声明 MR，**T2 用户源的必含名单不变**（新增内置贴图不会拒绝既有 T2 源）。**落地**：v5 G2 材料侧收尾（四端 26/26 门禁通过；ToyCar MR 贴图生效）|
| D87 | **多光源落地（v5 G2 收尾）**：新增 `PointLight` / `SpotLight` 数据类（对齐 `vsg/lighting/*.h`），并**另开 `LightArray` cbuffer**（dir 4 / point 8 / spot 4）承载多灯；多灯循环写在 `pls_pbr` **内部** | 09-14 | **为什么不扩 `LightParams`**：它前 20 floats 是 ABI 冻结面（`pls_light()` 按名读；D82/D86）⇒ 不可追加、不可重排 ⇒ 新数组另开 cbuffer。**为什么循环写在 ABI 内部**：写在 `pls_pbr` 里则 **T1 用户源一行不改**、"复刻内置"的逐位锚点自然保持；若让用户自己循环，等于要求用户源改写法 = ABI 语义变更。**布局规则**：每灯恰为整数个 `float4`、数组元素只有 `float4` —— 继承 `LightParams` 已实证的四端同布局，故**不需要新探针**（混入 `float`/`float3` 数组才会踩 HLSL 与 std140 步长不同的坑）。**衰减约定**：VSG 无 `range` 字段 ⇒ 衰减属 shader 约定（`1/max(d², radius²)`），不往数据类自创字段。**超上限告警一次**（替代旧实现的静默丢弃，后者是 backlog 2026-09-14 第 2 条）。**踩坑**：GL 端 HLSL 转换器拒绝 `(int)x`（`C7503`）⇒ 必须 `int(x)`，且循环边界须编译期常量。**验收**：单灯场景逐位不变（`t1`/`t1mr` 四端 `max=0`）+ `--scene lights` 四端同值 / 现代三端 `max=0`；A/B 证明多灯进画面 → `CHANGELOG.md` |
| D88 | **灯改为 VSG 节点形态**（`Light : Inherit<Node, Light>`）：灯可挂在 `Group` / `MatrixTransform` 下，位置与朝向**随祖先链变换** | 09-14 | 对齐 `vsg::Light`（D86/D87 已补"多光源 + 点/聚光"，本步补最后一块「**可放置**」）。**破坏面极小**：`View::lights()` 的消费者只有 `pack_light_params` / `pack_light_array` 两处（已改为消费**收集结果** `LightInstance{light, world}`）；`View::add_light()` 保留为**便捷别名**（= `add_child`，单位变换）⇒ 示例/工具**零改动**。**变换语义**：`PointLight.position` / `SpotLight.position` 是**局部坐标**（世界位置 = `world × (position,1)`）；`direction` 的世界方向 = `normalize(mat3(world) × direction)`；**单位矩阵时与旧行为逐位一致**（所有既有灯都挂在 View 下）。**两条可机器验证的判据**：① `t1` / `t1mr` 四端 `[replica] max=0`（既有画面**逐位不变**）；② 新用例 **`gpu_lights_ab`** = 灯挂 `MatrixTransform` vs 灯挂 View **必须不同**（相同即世界矩阵被丢，**而这种回归只会让四端一致性测试照过**）→ `CHANGELOG.md` |
| D89 | **接入 DiligentFX（含 GraphicsTools），用其 IBL**：`PBR_Renderer::PrecomputeCubemaps` 产出 irradiance / prefiltered env / BRDF LUT 三件套。**修订 D5**（原「只集成 DiligentCore，暂不引 Tools/FX」） | 09-14 | 用户拍板（原话：「我的 FX 已经编译好了，你直接用就行，要的就是**全面接入 DG**呢，反正 MIT，不用白不用」）。**已核前置**（本机 `INSTALL`，均为硬事实）：① `lib/DiligentFX/{Debug,Release}/DiligentFX.lib` **存在**；② `PBR_Renderer.hpp` 只依赖 **Core**（含 GraphicsTools 的 `RenderStateCache`/`ShaderMacroHelper`）⇒ **不需要再引 `DiligentTools`**；③ `DiligentCore.lib` 单库已含 GraphicsTools；④ `include/DiligentFX/` 与 `Shaders/PBR/**` 已在 install 树内。**插入点已明**：`src/CMakeLists.txt` 现有注释即 `include/DiligentFX/ 暂不集成` / `DiligentTools/ 暂不集成`。**范围界定**：只接 IBL 所需部分（预计算 + 采样），**不**把 `GLTF_PBR_Renderer` 当作渲染主路径——asg 自己的 backend / 场景图 / 材质体系不变。**探针结论支持此路**：FX 的 IBL 预计算**全是 pixel shader**（`ComputeIrradianceMap.psh` / `PrefilterEnvMap.psh` / `PrecomputeBRDF.psh`），**无 compute、无几何着色器、无 `SV_RenderTargetArrayIndex`**（逐面渲染）⇒ GL 端原理可行。**未核（接入后第一件事就是它）**：FX 在 **GL 后端**实跑 `PrecomputeCubemaps`、以及 cube render target 的四端创建/绑定支持度 → `decisions/backlog.md` 2026-09-14「IBL 探针结论」 |
| ↑ **D89 的两条"未核"已实测解决（2026-09-14 同日）** | — | 新增探针 `tools/ibl_probe`（6 级、每级像素级数值断言）：**四端 6/6 全绿** —— ① cube RT（`CreateIrradianceCube`/`CreatePrefilteredEnvMap`）四端**均可创建**；② FX 的 IBL 预计算（含 `PrecomputeBRDF.psh`）**四端均可实跑，含 GL**；③ BRDF LUT `0.8330/0.0217` 与两个 cube 输出 `1.0000` **四端数值逐位一致** ⇒ 接入 FX **不会给"四端一致"这条不变量制造新差异源**。④ `IRenderStateCache*` 传 `nullptr` 即可。数据 → `verification/diligentfx_ibl.md`；用例 → `ctest -L gpu -R gpu_ibl`（漂移即报警）|
| ↑ **D89 已落地为 v5 G3**（2026-09-14 同日） | — | `src/backend/ibl_cache` 用 FX **只做烘焙**（`InitSignature=false` → 不建材质签名、不碰我们的 SRB 布局）；`resources/shaders/pls_ibl.hlsli` 为**单点实现**（四份 PS 共用 ⇒ 公式漂移结构上被排除）；绑定：现代端进 per-material SRB（全局资源、不进缓存键）、GL 端进**帧级 SRB**（**不折顶点**，绕开 §8.3 不重放约束）。环境图**程序生成**（零 `.hdr` 资产）。**验收**：33/33 门禁通过（四端 `t1/t1mr` 复刻 `max=0`）+ 四端烘焙成功（GL 234ms）+ A/B 对拍 `max=115` 证明确实进画面。**顺带**：GL 端 `TextureCube`+mip+`SampleLevel` 实测可用 → `backlog.md`「GL 端贴图无 mip 链」的可行性不确定性消除（结论不变）。`Material::metallic_factor` 默认回归 **1.0**（规范）|
| ↑ **更正（2026-09-15）**：上一行末句「`Material::metallic_factor` 默认回归 **1.0**（规范）」**是错的，已作废**（原文不改，只追加本行） | — | **正确口径**：该构造默认值服务的是"资产**完全无 PBR 信息**"（OBJ / PLY / 早期 FBX，只有 Kd/Ks/Ns）⇒ 只能取 **0.0**（电介质，**已回退**）；而「glTF 文件内缺 `metallicFactor` → 取 1.0」由**数据桥**保证（"取到才覆盖"），**不靠类的构造默认值**。**归因错在哪**：把「glTF 规范默认」与「`asg` 数据类的构造默认」当成同一件事。**判据（两个证据同时成立才定位）**：改 1.0 时 **ToyCar（glTF）画面逐字节不变**（glTF 不吃该默认值）＋ **OBJ 模型画面变化**（OBJ 吃该默认值；用户实测「皮肤像抛光金属」）→ `CHANGELOG.md` v5 G3 节「已修正的错误」|
| D90 | **目标模型格式 = glTF 2.1**：**率先以 glTF 2.1（Complex Scenes）为目标**，落地形态 = **2.1 优先的内部模型 + 双档输出**（档 A：External Assets / Packaging / UID / `boundingVolume` / Shapes / GLB v3；档 B：2.0 + GLB v2 兼容降级）。**修订 D12**（原「放弃自造 `.asg`、对齐 glTF」未定版本与时点） | 09-16 | 用户拍板（原话：「本项目是**长期工作**，率先支持 2.1 **全是优势**」）。**前因**：逐条对应（`planning/target_format_mapping.md`）发现 2.1 把**六类"私有 extras"升级为标准字段**（外部引用 / 实例化 / `boundingVolume` / `KHR_node_visibility` / Shapes / 外部文件）⇒ 私有契约面积骤减；三条"绝对无法绕过"的坑（① 引用粒度 = 文件 ② node 是严格树、不能多父 ③ LOD 选择语义**永不在格式内**）经三提案（`Auxiliary` 只放 `Value` / 共享子树切文件 + Packaging / LOD 字段对齐 3D Tiles）降级为"有明确工程路径"。**规范义务（不可省）**：2.1 要求导入器**同时支持 GLB v2 与 v3** ⇒ 写出器仍须能出 v2。**⚠️ 编号**：该文件内 `D1~D14` 是**文件内局部编号**、与总账撞号 ⇒ 已改前缀 **`TF1~TF14`**。**未决**（→ 该文件 §16.6）：`Auxiliary` 职责拆分、`kind` 标签体系、`External` 新家、入度统计口径、UID 生成规则、`extras.asg.lod` 字段表。**未落实现**（glTF 读写器未开始） |
| D91 | **智能指针全量保持 `asg::ref_ptr`（侵入式引用计数）**：**不做 `std::shared_ptr` / `weak_ptr` 全量替换**；`observer_ptr` + `Auxiliary` 断链协商**维持现状** | 09-18 | 用户拍板（原话：「**就用 asg::ref_ptr**」）。**四条硬障碍（已核，非偏好）**：① **`Object`/`Node` 析构为 `protected`**（`_CrtIsValidHeapPointer` 事故的对策，`01_core_mapping.md:50`）⇒ `shared_ptr` 默认删除器与 `make_shared` **均编译不过**（须逐类型配自定义删除器，或把析构改 public = 丢掉该保护）；② **无法从裸指针恢复所有权** ⇒ io 对象身份（`object_id_map` / `read_object`）要从"边读边接"改**两阶段**，`clone` / `Auxiliary(this)` 等「从 `this` 造强引用」处**全要改**（且 `shared_from_this()` 构造期不可用）；③ **丢失"删除协商"**（归零后可阻止删除，`auxiliary.cpp-105`，与 VSG 一致）—— `weak_ptr` 无此窗口 ⇒ `observer_ptr_test` 的竞态用例**能力降级**；④ **亲和分配与体积**：`make_shared` 绕过 `Node::operator new` 的 Nodes 亲和池；`enable_shared_from_this` 使每个 `Object` **+16B**（`weak_ptr` 成员）＋ 每对象控制块分配。**唯一实质收益**：`weak_ptr` 可取代断链钩子（`observer_ptr<` 全仓仅 **5 个文件**命中），但它会让 `auxiliary_split.md` 的 A1/A2 **消失** —— 属**换目标**而非等价替换。⚠️ **"半吊子 std 化"不可行**：`weak_ptr::lock()` 只能返回由 `shared_ptr` 产生的强引用，与侵入式 `ref_ptr` 混用 = 两套所有权体系并存（公认最差）⇒ **要么全量、要么不动，现状自洽**。**影响面**：`ref_ptr<` ≥ **120 个文件**命中（结果截断），波及 core/io/nodes/state/backend + 5 个测试文件面。**触发重估条件**：若目标改为"与 std 生态大量互操作"或"放弃 D3（VSG 对齐）" |
| ↑ **更正（2026-09-18）**：上一行论据 ③ 引用的「`observer_ptr_test` 的竞态用例」**并不存在** | — | 全仓测试 `thread|竞态|race|atomic` **零命中**；`observer_ptr_test.cpp` 只有 2 个**顺序**用例（弱引用比较 / 宿主销毁后断链失效），`audit/core/core_test.md` 亦自记"族 2 Auxiliary 锁并发竞态 ⬜ 待多线程环境"。**O 结论不变** —— ③ 的**实质论据成立**（删除协商能力确实存在：`signal_connected_object_to_be_deleted` 归零后可阻止删除，与 VSG 一致；`weak_ptr` 确实无此窗口），**错的只是"有测试在守"这层表述**：该**竞态分支至今无测试**，目前仅靠"逐行不动"的纪律保证（`planning/auxiliary_split.md` §6 M3 行已同步更正）。**另：两处位置失效** —— `auxiliary.cpp-105` 已于 M3 改名 → **`observer_hook.cpp`**；② 中 `Auxiliary(this)` 亦改名 → `ObserverHook(this)`。**触发重估条件不变** |
| D92 | **`Auxiliary` 职责拆分（形态 B）＋ 元数据值域收窄为只 `Value` ＋ 删除 `MipmapLayout`** | 09-18 | 用户拍板（原话：「**元数据值域收窄为 Value，方便序列化对应 extras；`MipmapLayout` 目前没有消费者的话就干掉，等以后碰见了再补上**」）。**① 拆分**：新增 `Metadata : Inherit<Object, Metadata>`（`core/metadata.h`）承元数据；`Auxiliary` 只剩断链钩子（**M3 改名 `ObserverHook`**）；`Object` 加 `Metadata* metadata_`（**+8B/对象**）—— **裸指针 + 复用 `Object` 自带计数**（不用 `ref_ptr` 成员：每宿主独占、从不共享）；`Metadata` **自带锁**，语义边界 = 只保证"**已持强引用**下容器完整"，**不是生命周期锁**。**② 值域收窄为只 `Value`**：目的 = **对应 glTF `extras` 的可序列化值域** ⇒ **环源结构上消失** ＋ 可无损 JSON 映射 ＋ `Auxiliary::compare` 可升级为**内容比较**（修 **TF8**）；自定义类型留 `kind="json"` 位。**③ 删除 `MipmapLayout` 全链路**：依据 = 全仓 `MipmapLayout::create` **仅 tests** ⇒ **零消费者**（`planning/auxiliary_split.md` §4.2 三条证据）；须登记为**与 VSG 的有意偏离**，重引入触发条件见 §4.3。**决策依据（关键事实）**：元数据的 `ref_ptr<Object>` 边在 **asg 是休眠件**（`Object::read/write` 空 ⇒ 不落盘；不被 `traverse` ⇒ 不被遍历），在 **VSG 才是真图边**（`Object.cpp-170` 序列化全表）⇒ 收窄 = 删掉"能力在、用户零"的那半，保留 `Value` 侧表（`extras` 的载体）。**方案与迁移**：`planning/auxiliary_split.md`（A1~A9 + M1~M5，每步独立验收）；**前提已决** = **D91**（智能指针保持侵入式，无 std 捷径） |
| ↑ **落实状态（2026-09-18）**：✅ **M1~M3 已完成** | — | **M1** = 新增 `Metadata` + `Object::metadata_`（+8B）+ `get_or_create_metadata()`（惰性）+ 可遍历类型注册；**M2** = 元数据转发全切到 `Metadata`（含 **`Data::_clear()` 连带改动**、`IoOptions` 改预建、新增整表接口 `snapshot()`/`assign()`）；**M3** = `Auxiliary` 删元数据职责（6 个方法 + `user_objects_`）并**改名 `ObserverHook`**（旧 `auxiliary.h`/`.cpp` 删除，`Object::observer_hook()`/`get_or_create_observer_hook()`/`set_observer_hook()`）。**验收**：`ctest -LE gpu` **5/5**（每步各一次）；`[metadata]` 77 断言 / 10 用例。**未动工**：**M4**（值域收窄为只 `Value` + `kind` 标签 + `External` 正式字段）、**M5**（公开面收口 A8 + 元数据落盘遍历）。**本行更正上文**：① `Auxiliary::compare` 已随拆分**迁为 `Metadata::compare`**（M2 实现，现为 key 序 + 指针值比较，内容比较留 M4/M5）；② "元数据边在 asg 是休眠件"仍准确，但**落盘路径已就位**（`Metadata::snapshot` 是 M5 的底座）。⚠️ 另记：`planning/auxiliary_split.md` §6 原把 M3 验收写成"`observer_ptr_test` 绿（含竞态用例）"**失实**（该用例不存在，见 D91 更正行）。**M3.5（同日）**：复核"全程锁"这条优化时查出两处**锁纪律漏洞**并已修（`ref_object` 的 `+1` 原先在锁外 ⇒ 真 UAF 窗口；四条删值路径原先在锁内析构值对象 ⇒ 实测会破坏 `std::map` 结构），并补 2 个回归用例 —— 详见 `CHANGELOG.md` M3.5 节与 `core_different.md` 族 2 该条。**M4（同日）**：**A2 已落地** —— 值域收窄为只 `Value`（判据 = `Data` 派生 ∧ `Data::value_kind() != nullptr`，域外拒绝且**不建容器**）+ `kind` 标签（`ValueKindTraits`，EXT 风格 + `"JSON"` 扩展槽）+ `compare` 升级为**内容比较**（修 TF8）+ `Metadata::read/write` 落盘通道（`kind` 显式写入并读回校验）。验收 `ctest -LE gpu` **5/5**、`[metadata]` **153 断言 / 17 用例**。⚠️ 实测发现**遮蔽陷阱**（`Metadata` 自身是 `Object` ⇒ `get_value<T>` 走宿主语义、对表静默 false）⇒ 登记 + 用例钉桩，去留归 **M5 / A8**。**A4（`External` 正式字段）已拍板推迟到档 A**。**M5（部分，同日）**：删除 `Object::object<T>` / `ref_object<T>`（MSVC 不可用 + 零调用点）；**A8 的实质决定（`Metadata` 遮蔽 `Object` 同名 API ⇒ `md->get_value` 静默 false）待拍板**：(a) 容器语义（基类虚函数 + `Metadata` 覆写）/ (b) 宿主语义（逐条访问器收 private + `friend Object`）—— 倾向 (b)，见 `CHANGELOG.md` M5(部分) 节 |
| ↑ **更正（2026-09-18）**：上一行的 A8 三选项 **(a) 容器语义 / (b) 宿主语义 / (c) 改名** —— **(c) 曾由我提出、并在"显式 API"轮被采纳为倾向；(a)(b) 与 (c) 全部作废** | — | 用户在下一轮提出 **「对 metadata 的操作必须显式，如 `node->metadata()->xxx`」**（并给出 `keys()` / `has_key()` / `remove(key)` / `remove(keys)` / `add_entry()` **只许新增** / `set_entry()` 的清单）⇒ **从根上消解了"宿主 API 与容器 API 同名遮蔽"这个前提** ⇒ 三条路都不再需要。**现行口径见 D93**；`Object` 上已无任何元数据转发入口。 |
| ↑ **v8 C3 更正（2026-10-29）** | 观察者钩子已从 `Object` 下移到 `ObservableObject`（`Object` **24→16B**）——D93 的"挂载点下移"方法论第二例 | — | 见 `CHANGELOG` v8 C3 |
| **D93** | **元数据挂载点下移（`Asset` 层）+ `Metadata` 去 `Object` 化 + 公开面显式化**（**推翻 D92 的 A3**） | 09-18 | 用户拍板（原话：「**元数据自己也要背一份元数据, 这个就没必要了吧?**」「**只有真正需要输出的类才要加 metadata 吧? 肯定不是 Object 加**」「**对于 metadata 的操作必须显式**，如 `node->metadata()->xxx`」，并逐条给出 API 清单）。**① `Metadata` 不再是 `Object`**：宿主独占的基础部件（`std::unique_ptr<Metadata>`，8B）。三条依据：**(a)** `Metadata : Object` 会白背一个 `metadata_` 成员（**可无限嵌套**）＋ 一套**恒为 1** 的原子计数（`get_or_create` ref 一次、宿主析构 unref 一次、中间无人 ref ⇒ 空转）；**(b)** 作为 `Object` 时它与宿主同名 API **互相遮蔽** ⇒ `md->get_value()` 走"宿主语义"、静默返回 false（M4 实测踩到）—— 而 A8 的三条候选路线都只是**给这个陷阱搬家**；去 `Object` 化后陷阱连同两难一起消失；**(c)** 语义诚实：表是**侧表**，不该以 `Object` 身份出现在对象图里（能被 `write_object` 引用、被工厂造、被遍历）。**② 新增 `Asset` 基类**（`core/asset.h`）：判据 = **「会不会作为 glTF 实体被写出」** ⇒ `Node` 系（Group/Geometry/MatrixTransform/Camera/**Light 及 4 派生**）+ `Material`/`Image`/`Sampler` 派生自 `Asset`；`Value<T>`（extras 的**内容**）/ `Array*` / `Data` / `Objects` / `External` / `IoOptions` / `Window` / `Viewer` **不派生**（数据载体与运行时宿主，**明文不进 glTF**）。**③ 挂载点下移**：`Object` 只留 **1 个虚只读** `metadata()`（默认 nullptr；**不增加 sizeof** —— vptr 已在）；`Asset` 用 `unique_ptr<Metadata>` 持有 + **非虚**写路径 `get_or_create_metadata()` ⇒ 经 `Object*` 只能**读**，写必须知道具体类型。**④ 公开面显式化（A8 收口）**：`set_object`/`object`/`ref_object`/`remove_object`/`set_value`/`get_value` **全部撤出 `Object`**；容器 API = `keys()` / `has_key()` / `size()` / `empty()` / `entry()`（裸指针，出锁即失效）/ `ref_entry()`（**锁内强引用**，承 M3.5 纪律①）/ `kind()` / `get_entry<T>()` / **`add_entry()`（仅新增：已存在 ⇒ false 且不动原值）** / **`set_entry()`（upsert）** / `remove(key)` / `remove(keys)`（返回删除数）/ `clear()` / `snapshot()` / `assign()` / `write()`+`read()`（**非虚普通方法**）。**⑤ 与 VSG 的有意偏离四处**（登记 `core_different.md` 族 2）：`Metadata` 非 `Object` · 新增 `Asset` 层 · extras 走**内联**而非"真图边"（VSG 由 `Object::read/write` 序列化全表）· `Object` 无元数据面。**⑥ 体积账实测**（x64 Debug；`tests/core/footprint_test.cpp` 常驻台账，兑现 §3.1 欠账）：`Object=24B` → **`Asset=32B`（+8B = 一个指针）** · `Node=32B` · `Group=64B` · `Material=168B` · **`Value<int>=56B`（不变）** · `Vec3Array=72B` · **`Metadata=104B`（map 24B + `std::mutex` **80B**）** ⇒ **"内嵌容器"的真实代价 = +104B × 每个对象**（含每个元数据值 ⇒ `Value<int>` 会 56→160B，**+186%**），比设计稿早先估算（+24B）**高 4 倍** ⇒ 挂载点下移由实测强力支持（差 **13 倍**）。**⑦ 方法论教训（已写进文档）**："内部接管"式优化（如 M2 的"全程锁"）必须**同时接管边界**（M3.5 两处漏洞即反例）；"给根类加成员"式设计必须先问 **"谁真的需要"** —— 用户这两轮的直觉都比我的论证准。**违背的风险**：若将来给非资产类型加 extras，正确做法是让它**继承 `Asset`**（清单由 `footprint_test.cpp` 的 `static_assert` 钉住），而不是把成员往 `Object` 挪回去。 |
| **D94** | **glTF 的 JSON 层改用第三方 `rapidjson`**（**推翻** `planning/target_format_mapping.md` **TF1** 的"库内 + 自研零依赖"口径） | 09-22 | 用户拍板（原话：「**直接引 rapidjson**」—— 在"自研零依赖（A）/ 引 rapidjson（B）"二选一中选 B）。**背景**：TF1 原为"**建议**：库内 + 自研零依赖（未正式落 `decisions.md`）"，理由是"自研才能及时跟上 2.1 新字段"；本次把首期目标定为 **元数据 → glTF `extras` 的 JSON 桥**（`io/extras.h`），据此重新评估。**选 B 的依据**：① rapidjson **已在 vcpkg 缓存**（assimp 传递依赖，`backlog.md` 2026-09-1x 已记"采用时需在 `vcpkg.json` 显式声明"）⇒ 引入成本 = 一行声明；② 成熟 / header-only / **MIT** / 自带**最短且往返无损**的 dtoa（省掉自研最易错的一块）；③ 我原提的"自研更省"论证只覆盖**写侧**，而**读侧**（2.1 草案语法 + `\uXXXX` 代理对 + 错误定位 + 扩展面）自研边际成本会翻过来 —— 与其分两步（先自研后换库），不如一次到位。**代价与收口**：`rapidjson` 在 `src/CMakeLists.txt` 里是 **PUBLIC** 链接（`asg/io/extras.h` 的签名暴露 `rapidjson::Value`）⇒ 使用方若 include 该头即需要它；**core / maths / nodes / state / ui 仍零三方依赖**（io 域只多这一条）⇒ README 的"io 域零外部依赖"表述已同步更正。**⚠️ 被否掉的方案**：`tinygltf`（自带 glTF 模型结构 ⇒ 与 asg 场景图**双套模型**、只到 2.0、拖 nlohmann+stb）、`assimp` 导出（同上且 UID/`boundingVolume`/extras 无落点）、`nlohmann/json`（编译期与分配开销）、`simdjson`/`cgltf`/`fastgltf`（**只解析、不写出** ⇒ 不满足写侧硬需求）。**首期交付**：`io/extras.h` 写侧发射器（`kind` 驱动 19 类、`BLOB`→base64、`mat4` 列主序、键序字典序 ⇒ 确定性），验收 `[extras]` 71 断言 / 4 用例 + `ctest -LE gpu` 5/5。**读侧类型保真：已按用户拍板"**(a) 写 + (b) 作回退**"落地（2026-09-22 同日）** —— (a) 写侧在 extras 内**追加保留键 `_pls_kinds`**（`<元数据键 → kind>` 表；**不是**元数据条目；用户同名键写侧跳过 + warn）⇒ 自身往返**类型完全保真**（19 类值域 `compare() == 0` 可断言）；(b) 读到**无**该保留键的 extras（别的工具写的）⇒ **形状推断**（canonical：number→INT32/UINT32/INT64/UINT64/FLOAT64、string→STRING、array 2/3/4/16→VEC2/3/4/MAT4，其余形状跳过 + warn）⇒ 能读外部文件但**不保真**。`read_extras` 为**整表替换**语义，`Metadata` 侧零改动。**并发核查（用户提问，实测于 2026-09-22）**：rapidjson **无进程级可变状态** —— 38 个包头里唯一的非 const 静态量是 `document.h` 的 `thread_local`／`__declspec(thread)` 解析缓冲（源码注释原文 "Use thread-local storage to prevent races between threads"；无 thread_local 的旧工具链会退化成共享 static ⇒ 详 `io/extras.h` 头注释）；库契约 = **一个 `Value`/`Document`/`Allocator` 同一时刻只能一个线程访问**。本桥每次调用只建**局部** Document/Writer，元数据取 `snapshot()` **持锁快照** ⇒ 零共享，已加**并发用例**（发射 vs 并发写入，`[extras]` 139 断言 / 8 用例）。**重估触发**：若将来只需写侧且对二进制体积/依赖数有硬约束，可退回自研（写侧 ~300 行，接口已隔离在 `extras.h` 后）。 |
| **D95** | **glTF 导出模式 = 两条轴的自由组合**（**不命名组合**）＋ 首期实现 `{Compat, External}`＋ **UUIDv7 作资产身份** | 09-22 | 用户拍板（原话：「**不命名组合，只命名两条轴**……**自由组合嘛**」）。**① 两条轴**：`GltfProfile{Compat,Native}`（= D90 的档 B / 档 A）× `GltfContainer{External,Embedded,Binary,Packaged}`（**规范用词**：external resources / Data URI / GLB binary / Packaging（2.1））⇒ **版本号不写进标识符**（`Compat → asset.version "2.0"` / `Native → "2.1"`；容器版本归 `GlbVersion{Auto,V2,V3}` —— 那里出现数字才正当）。**② 正交开关**：`pretty_json` / `images` / `shared` / `extensions_required` / `glb_version`；**六个组合不命名**（原设计稿里的 6 个预设名作废）。**③ API**：`GltfWriteOptions` + `write_gltf(root, filename, options)`；**不是** `Object::read/write` 通道（那是 ascii/binary 持久化），也不与 `asg::write(object, filename, options)` 抢位 —— 后者是 `ReaderWriter` **插件派发**（阶段 7）⇒ 届时插件如何接收模式**需另定**（**不能**靠 `options->set_object`：**D93 已把元数据面从 `IoOptions` 撤出**）。**④ 首期已落地（2026-09-22）**：`{Compat, External}` = `.gltf` + `.bin`，覆盖 `asset`/`scene`+`scenes`/`nodes`（`MatrixTransform` 列主序 `matrix`）/`meshes`（POSITION `min`-`max` + `indices` + TEXCOORD/COLOR/NORMAL）/`materials`（PBR 因子 + `emissiveFactor` + `doubleSided`）/**`extras`**（复用 D94 通道，含保留键 `_pls_kinds`）；跳过项全部 warn（纹理 / `Light`·`Camera`·自研节点 / 自定义 shader / 空数组键 / 不受支持的元素宽）；**其余组合显式 warn + false**（不产半成品）。验收 `ctest -LE gpu` **5/5** + `[gltf]` **60 断言 / 2 用例**（含**确定性**：同场景两次导出逐字节一致）。**⑤ UUID 口径（用户拍板）**：**UUIDv7**（时间序）+ 载体 **`Asset` 成员**（16 B，复用现成 `block128`；用户："反正是需要导出的资产，**硬一点不要紧**"）+ 落盘走 **`extras`** + 文本 **base64url 22 字符**（36 字符仅对外互操作）；**导出绝不自动生成**（否则每次产物不同 ⇒ 破坏逐字节对拍）+ **拷贝保留 UUID**（⇒ 导出可据此去重 = 提案 2「共享 mesh 映射」零成本层）；**实现时机 = 与 `{Native, *}` 一起落**（`Compat` 用不到，先不造无消费者的 API）。**⚠️ 实核更正（同日）**：**draft-2.1 无 `uid`** —— 七处零命中（`node`/`glTFChildOfRootProperty`/`glTFProperty`/根 `glTF`/`externalAsset`/`file` 六个 schema + **`ObjectModel.adoc` 全文**），且其对象模型明说指针是"**数组下标式索引**……**不具备 UID 的唯一性/稳定性含义**" ⇒ 「`uid` 派生」(a)/(b)/(c) **整节作废**；2.1 的外部引用（`files` / `externalAssets` / node.`externalAsset`）**全是索引、无稳定身份机制** ⇒ **稳定身份由我们自带**（`target_format_mapping.md` §11.4 已按仓规留痕更正）。**重估触发**：`{Native, Packaged}` 取决于 **TF13**（`External` 机制去留 —— 其唯一记载用法 `scene->set_object(...)` 已随 D93 失效 ⇒ 零消费者）。 |

---

## 二、目录与工程结构

| # | 决策 | 时间 | 理由 |
|---|------|------|------|
| D13 | 目录重构：`core` 更名为 `src`/`include` 双层结构，按域划分（core / maths / nodes / io / backend） | 08-28 | 对齐 VSG 的域划分 → `architecture.md` ADR-002 |
| D14 | 域划分定为：`core`、`maths`、`nodes`、`io`、`backend`、`state`、`ui` | 08-28~08-30 | 逐域迁移，避免逻辑堆在 render_engine |
| D15 | 新增 **`state` 域**，防止所有逻辑集中在 render_engine | 08-30 | C2 里程碑核心决策 |
| D16 | 新增 **`ui` 域**（事件体系），完全对齐 VSG 的 UIEvent 类层次 | 08-30 | 选"VSG 完整模式"而非简化 |
| D17 | 新建 **`pls_data_bridge`** 工程承接外部数据读取，asg 只维护规则 | 08-30 | 与 examples 平级，暂不外放 |
| D18 | 导出宏统一为 **`PLS_API`**（放 `include/asg/export.h`） | 08-28 | 收敛为单一宏，放弃每库一个宏 |
| D19 | AI 临时产物统一放 **`.ai_scratch`** 目录并 gitignore | 09-01 | 避免污染工程 → `AGENTS.md` §7.8 |
| D20 | `tests/` 按模块+文件分离组织，用 tag 标注（模块/文件/序号/类别） | 09-03 | 支持跑整组、单模块、单文件 → `tests/README.md` |
| D79 | **验证工具独立为 `tools/`**：`scene_diff` / `mt_stress` / `material_diff` / `gl_minimal` 从 `examples/` 迁出；`examples/` 定位为**纯演示**且**将来独立成工程**；工具随库留在本仓 | 09-11 | 示例要外放、而门禁工具须随库（且依赖 `pls_data_bridge` + shader 契约资产，外放即失守）；目录划分对齐 VSG——库仓只含 `include`/`src`，示例与集成程序在独立仓 `vsgExamples` 的 `examples/` + `tests/` → `planning/roadmap_v4.md` MD4 现状、`tools/CMakeLists.txt` |
| D80 | **项目结构演进为「四库 + 总集」**：`asg`（总集，最外层）以 **FetchContent** 链接 `pls_scenegraph`（场景图/库本体）+ `pls_examples`（示例）+ `pls_data_bridge`（数据桥）；四个库在 GitHub 建库开源 | 09-11 | 从"单仓多目录"走向"多仓 + 总集"，对齐开源分发形态；实施 = **已定为「下一里程碑」**（2026-09-11 决定；v4 已随 F 系列收官而结束），**本期不做实现**。**取代**"examples 单独迁出"的早期设想；`tools/` 归属待定 → **现状（09-12）**：已立项为 `planning/roadmap_v5.md`（四库拆分，MD1~MD6）；其中 `tools/` 归属**搁置** → 登记为 **P8** |
| D81 | **GPU 集成回归纳入 CTest 门禁**（`label=gpu`）：`scene_diff` 的 15 条用例（T1/T2 正例 + 2 条契约负例 + GL 拒 T2 用 `WILL_FAIL` + 4 场景 × `--threads 0/4` 回归）注册在 `tools/CMakeLists.txt`；**今后新增的 GPU 验证应一并注册进该组** | 09-11 | 单元（`ctest -LE gpu`，毫秒级）与集成（`-L gpu`，≈34s）分家，全量 18/18；前置判据 = 用户 shader 落地三态 `UserShaderState`——**无判据时注册只会得到"永远绿的空测试"**（先做判据后注册）→ `CHANGELOG.md` v4 F.4 收尾节 |
| D82 | **T1-P4 收敛（经对抗审查后）**：① **扩展 B（额外纹理）不做**；② **ABI core 冻结**，扩展能力走 **T2「自声明」轨**（= `planning/t1_contract_abi.md` §8 R4 的既定退路）；③ 仅落地 §3「自定义 uniform」，且定位为**验证实例、非需求驱动** | 09-11 | 对抗审查（攻击→辩护→裁决）判 4 条 HIGH：额外纹理与 F.2b「独立纹理 + per-material SRB」是**输出契约类型差异**（`texture_cache.h` 返回单 `ITextureView*`），**不存在"array 并存"形态**；整体 array 化 = 回退 F.2b（**MD1 架构红线**）；T1 承诺「同一份用户源四端通用」属**不可违反级**不变量 2；§6「舒适上限」无实测。试算结论：扩展成本**高度不对称**（modern 近零 / GL 每 per-draw 值 +16B 顶点）→ `planning/t1_contract_abi.md` §6/§8、`CHANGELOG.md` |
| D83 | **`shader 热重载`正式关闭**（评估判定**当前无用**，保留触发条件） | 09-11 | 改 shader 后重跑一条 `scene_diff` 只需数秒；而热重载要付"监听文件 + 重走 `load_shader`（含 `#include` 展开与契约校验）+ 重建 PSO/SRB + 四端 PSO 缓存失效"的代价，收益与成本不成比例，且它一直是 dev-experience 功能、非库能力。**触发条件**：出现"改 shader 必须即时可见、且重启/重跑不可接受"的真实场景（如运行时调试器 / 编辑器集成）再启用。至此 **F 系列全部完成** → `planning/roadmap_v4.md` §4 2.2 ③ |
| D84 | **工作方式收敛三条**：① **审查门槛化**——三方对抗审查只在「契约层 / 分叉层 / 并发 / 内存」这类**不可逆**改动上动用，文案与目录调整不审；② **记录篇幅收敛**——`CHANGELOG.md` 每步 ≤ 30 行，细节挪 `docs/`；③ **断言优先于叙述**——能用"将来会主动报警的断言"表达的结论，不要只写成文字 | 09-11 | 来源：2026-09-11 F 系列收官复盘（当日 16 条目、`CHANGELOG.md` 单段 120+ 行、审查 10 条发现中 **4 条是文档措辞**）。判据：**慎用审查 ≠ 不用审查**——本项目审查系**外援**（作者自陈能力边界），故**开关必须可控**：门槛内用它是**买保险**，门槛外用它是**买安慰**。③ 的样板 = `gpu_dgarrays_*`（一段结论 → 5 条会主动报警的断言）→ `AGENTS.md` §9「工作方式收敛」 |
| **D96** | **验证 / 工具目录升格为第 5 个仓 `asg_verification`**（`tools/` → `asg_verification/`）：与 `asg_scene_graph` / `asg_data_bridge` / `asg_examples` 并列，最终形态 = **五仓 + 总集**。**修订 D80**（原「四库」）、**取代 D79 的"工具随库留在本仓"**、**收口 P8 / `roadmap_v5` MD1** | 09-29 | 用户拍板（原话：「**MD1, 独立第 5 仓, 把这个事儿彻底定下来**」）。**依据**：① 该目录本就是"可独立发布单元"的形态 —— 6 个 target（`scene_diff` / `material_diff` / `mt_stress` / `gl_minimal` / `dg_array_probe` / `ibl_probe`），并**注册全部 31 条 `gpu` 门禁**；② **`tools/` 名不达意**（6 个里只有 2 个是 probe，其余是对拍回归 / 材质区分 / 并行基准 / 后端排障）⇒ 改 **`verification`**，与仓内既有分工（**代码侧跑出数据 ↔ `docs/verification/` 登记结论**）正好对称；③ `asg_` 前缀在本仓**专指仓**（已有三种形态均带独立顶层 CMake / presets / `vcpkg.json` / README / LICENSE）⇒ 升格为仓后该前缀才名副其实。**命名判据（本次新增，供后续仓沿用）**：**名字必须与身份一致** —— 归属未定时用**内部目录名**（小写、无前缀，与 `docs/` / `cmake/` 同类）；定为仓后才用 **`asg_*` 仓名**；**不可用仓名去承诺尚不存在的身份**（`asg_probes` 因此被否：语义只覆盖 2/6）。**落地分两段**：**① 本轮** = 决策 + 改名 + `README`/`LICENSE` + 五仓文档同步 + 耦合审计扫描面纳入；**② 独立化** = 顶层 `project(asg_verification)` 双形态 + `CMakePresets.json` + `vcpkg.json` + 独立 configure/build 验收，**依赖 V5.0.3**（shader 部署对外形态）与 **V5.2.4**（资产归属 —— ToyCar / female02 现按 `../asg_data_bridge/resource/...` 相对拷）⇒ 排入 `planning/roadmap_v5.md` §4.3。**⚠️ 一处易错**：改目录名时**不得误改 `.tools/gltf_validator`**（那是独立的隐藏工具位，不是本目录）→ `planning/roadmap_v5.md` MD1、`decisions/backlog.md` 2026-09-11 条 |
| **D97** | **验证 / 示例的资产口径：默认资产 = `ToyCar`（CC0）**；高细节资产（Khronos `DamagedHelmet`，2048²）**不进仓**，走**可选外部档** `ASG_VERIFICATION_HIFI_MODEL`；**资产缺失一律"跳过 + 打印原因"**（不静默、不假红） | 09-29 | 用户拍板（原话：「**那就用 ToyCar 作为默认资产**」）。**前因**：讨论"要不要把 DamagedHelmet 嵌入进仓"（用户原话「反正也不大」）⇒ 实测推翻两个前提 —— **① 它不小**：内嵌态 **4.8 MB**（5 张 base64 JPG + 1 个 base64 bin）、分离态 **3.6 MB**，与 ToyCar **5.56 MB** 同级；**② 它许可更脏**：随附 `LICENSE.md` 把"模型文件"组列成 **CC-BY-4.0 与 CC-BY-NC-4.0 并列**（**含非商业条款**；且同生成器 `modelmetadata` 产出的 ToyCar/FlightHelmet 都是**单条 CC0** ⇒ 该位置是"逐条列许可记录"，**不能假定"任选 CC-BY 即干净"**；上游 `metadata.json` 被 DG 拷贝剥离、网络当时不可达 ⇒ 留待核查）。**三份资产实测对照**（本机取 DG `GLTFViewer` 的 Khronos 样本 + 仓内 ToyCar）：**ToyCar** = CC0 · 5.56 MB · **3 材质**（车漆/织物/玻璃）· baseColor+MR+emissive **三通道全齐** · **4 个扩展**（clearcoat/sheen/transmission/texture_transform）· 1024²；**DamagedHelmet** = CC-BY/(BY-NC) · 3.6/4.8 MB · 1 材质 · 三通道全齐 · **2048²**（判别力最强 —— 当年压出 `vk∶gl 9.2% FAIL`、逼出 GL 采样器寻址模式与 mip 链两条修复）；**FlightHelmet** = **CC0** · **14.58 MB** · 5 材质 · **缺 emissive** · 无扩展。**关键约束（决定了"换资产 ≠ 更能凸显 PBR"）**：本引擎当前**只消费 3 个贴图通道**（baseColor / MR / emissive）＋ **顶点法线**（`normal_array`）；**normal map / AO / 一切 glTF 扩展均不消费** ⇒ FlightHelmet 的两大亮点（normal/AO）与 DamagedHelmet 的 AO 都渲染不出，而 FlightHelmet 反而**丢掉 emissive 覆盖**；ToyCar 还把 4 个扩展的**数据**带进仓 ⇒ 将来接这些能力时**测试资产现成**。**配套**：① 高细节压力需求走外部档 `-DASG_VERIFICATION_HIFI_MODEL=<path>`（实测注册 `gpu_hifi`：26 → **27** 条）；② 资产缺失 ⇒ **跳过 + 打印原因**（实测 31 → **26** 条，三条原因各打印 ✓）；③ **剩余已收口（2026-10-08，V5.2.4 落地）**：资产**物理位置** = **消费仓自带**（`asg_verification/assets/{ToyCar,female02}`；示例侧弃用 female02、改用同仓 `box.obj`）；**female02 许可声明已补**（`assets/female02/LICENSE.md`，three.js / MIT）⇒ 跨仓路径清零、`repo_coupling_audit` **豁免清零（命中 0）** |
| **D98** | **G5 拆仓暂缓：继续单仓管理**（五仓以**目录**形态共存于同一仓；`add_subdirectory` 组装，**不上 `FetchContent`**、不建五仓远端 —— 子仓化成果「各自 CMake / presets / `vcpkg.json` / 包配置 / README / LICENSE + 独立可构建 + `find_package` 可用」**保留为增益**） | 10-08 | 用户拍板（原话：「**先不拆开，按照一整个工程来管**」「**现在拆有点太早了，先不上 fetch**」）。**依据**：① 多仓的收益（外部消费者 / 多协作者 / 独立发行）**当前一个都不存在**；② 多仓的核心技术好处「物理上阻止越界耦合」**已由 `repo_coupling_audit`（命中 0）机械替代**；③ 多仓成本立即发生（跨仓改动摩擦、5 份 CI、版本 pin、资产归属 —— 资产那次分歧即其预演）；④ 拆仓**无截止日期**（历史在 git 内，`subtree split` 随时可做）⇒ 推迟**零成本**、早拆**永久**背成本。**重启条件（任一出现即拆，且只拆相关 1~2 仓）**：第一个外部消费者 / 第二个长期协作者 / 需库仓独立发行。**配套**：远端 = **GitHub 私库 `Hash-Wen/ASG`**（先私库；公开与否为独立决定）；`roadmap_v5` 的 G5 状态 → ⏸ **暂缓**（§0~§8 详案**保留**，重启时按原案执行）；MD2 的发布态 `FetchContent` **暂不启用**（桥仓已实现的三种连接方式留作重启时可用）；**仅拆仓才需要**的项（子仓根配置 `.gitignore`/`.gitattributes`/`.clang-format`/`.editorconfig`、`.gitignore` 规则按仓重写、门禁随仓、随库文档指针）**登记为重启待办**；**暂缓期间须做** = 各仓独立 `configure` **低频复验**（release 前一次，防独立构建能力腐烂）→ `planning/roadmap_v5.md` §8、`CHANGELOG.md` **C36** |
| **D99** | **CI（`roadmap_v5` V5.4.4 / MD3）暂缓** —— **触发条件：Diligent 进入 vcpkg**（或出现等价的省力前置） | 10-08 | 用户拍板（原话：「**CI 先不做，什么时候 DG 上 VCPKG 了我再考虑搞，这不是我现在该操心的事儿**」）。**依据（已核实）**：CI 成本 **90% 在"三件外部东西从哪来"** —— ① **Diligent install 产物**（库仓 `DILIGENT_INSTALL_DIR` **必填**，托管 runner 上**没有**）⇒ 现方案要么在 CI 里构建 DG + Actions cache（首跑 40~60 min、常态 10~15 min，还要守 MSVC 版本漂移），要么多养一个"无 DG 构建档"；② **vcpkg** 自举（一次性，配 binary cache 后基本免费）；③ **glTF-Validator**（**已解决**：runner 有外网 + 库仓早备 `ASG_REQUIRE_VALIDATOR` 式开关 `ASG_REQUIRE_GLTF_VALIDATOR`）。⇒ **三条里唯一贵的是 DG**，它进 vcpkg 后 CI 即退化为「一行依赖 + 一个 workflow 文件」。**暂缓期的有效替代**：文档 / 审计 / 单测的 **16 条本机门禁照常**（`ctest -LE gpu`），CI 只是把"谁记得跑"变成"自动跑"（**当时口径 = 16 条**；现为 **17** 条）。**重启前置已备**：远端私库（**D98**）、presets 已 env 化（**C36**）⇒ 完整方案与两条路线见 `backlog.md` 2026-10-08「CI 方案」条 |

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
| D35 | 采用 **`asg::Status` + `StatusCategory`（原 ErrorCategory 改名） + `asg::Result<T>`** 三件套 | 09-02 | 已落地 `core/status.h` / `core/result.h` |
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
| **D104** | **`V6.3` `M3b` 分帧额度口径拍板**：① **额度语义 = "每帧最多新建 N 个未命中资源"**（独立纹理 + 顶点缓冲**合计**，索引缓冲不计数）⇒ 进 `RenderSettings::upload_budget_per_frame`（`state` 域，`U4`）；② **默认 = `0`（不限）**（= `mt_upload.md` §12 候选 ⓵），**不做"首帧豁免"**（= ⓶ 不做）；③ **机制 = 无状态**：额度只决定"本帧收不收这个 job"，被挡住的未命中资源下一帧**自然重新收集**（两个 `begin_*` 未命中时不插缓存表）⇒ **不设待办队列、不引入跨帧可变状态**（`β` 阶段持有者因此**仍不做**，触发条件继续后移）；④ **兜底呈现**（§12 未覆盖、本次**补定**）：被挡住的资源在**引入帧** —— 贴图 → **白纹理**（逐帧"长出来"）、几何 → **跳过该 draw**（几何无兜底：没顶点缓冲就没顶点可画），实现 = 新增"只查不建"入口（`TextureCache::find_srv(_linear)` / `GeometryCacheModern::find_interleaved`）并把**阶段 1b + 录制期**都改走它（⇒"**预热段是唯一创建点**"成为可执行事实，与 `Pass::Record` 同语义，顺带消掉"录制期在 worker 上建资源"的潜在竞争）；⑤ **GL 端显式忽略**额度（贴图走整张 `Texture2DArray` 重建 + 创建/搬运都在渲染线程 ⇒ 剪细分批只会让"重建整张"更多次，净负收益；GL 侧剩余成本归 `M5`），构造期记一条日志、门禁**反向**钉住 | 10-14 | `U4` 的**语义**由用户定向（`planning/mt_upload.md` §12）；本轮**代其取 ⓵**并**补定 ④**，理由：① ⓵ 让"零扰动"成为**构造性**结论（`0` 用哨兵 = 不限 ⇒ 收集循环永远走不满 ⇒ 不靠测），而 ⓶ 必须额外加"首帧豁免"特例才不牺牲冷启动观感 —— 为一个**默认关**的能力先立特例违反 `AGENTS.md` §1.2「最简实现」；② 分帧的真价值场景是**运行期流式注入**（`--stream`）与 `V6.10` 分页 ⇒ **按需打开**即可，库不替消费方猜；③ 阈值本身要**实测标定**，标定完成前设非零 = 拿未标定的数字当默认；④ 兜底呈现**不新增呈现分支**（复用 `Pass::Record` 既有语义，避免多一套四端要一致的口径）。⚠️ 若将来改 ⓶：改动点 ≈ 一处默认值 + 一处首帧分支（**≈10 行**），与机制无关。⇒ 落地与实测见 `CHANGELOG` **C86** / `planning/mt_upload.md` **§16**
| **D103** | **`V6.4` MSAA 落地口径拍板**（`M1`~`M4`；`M0` = 默认关闭、`M5` 已随探针自动关闭）：① **范围 = 两步走**（**先离屏**，窗口路径作第二步）；② **档位 = 硬编码 `1/4`**，能力查询（颜色 ∩ 深度 `SampleCounts`）**仅用于校验/回落**（优先 4 → 再 2 → 否则回落 1 并 `warn`）⇒ PSO 变体数 **×2** 封顶（⚠️ **2026-10-13 `C72` 修订**：采样数**不进** PSO 变体键 —— `ScenePipeline`/`ModernPipeline` 是**每引擎一个实例**，采样数在实例内是常量 ⇒ 无 ×2；改由 `RenderTargetDesc::sample_count` 单一真源驱动 `SmplDesc.Count`，见 `planning/msaa.md` §12）；③ **配置 = `RenderSettings{sample_count}` 值类型**，挂 `WindowTraits::render_settings`（窗口入口）+ `initialize_offscreen(..., settings)` 形参（离屏入口），实际生效值**单一真源 = `RenderEngine::Impl::sample_count_`**，**不挂 `View`**（MSAA 是渲染靶属性，靶属 `RenderEngine`）；④ **`render_to_image` / `render_frame` 仅 `sample_count > 1` 进 resolve 分支**（零扰动是**构造性**的，不靠测） | 10-13 | 用户拍板（四项**均取评估页建议**）。依据：`P0` 探针四问已全部定论（CHANGELOG `C69`/`C71` —— 四端 sRGB resolve **全线性**、多采样深度靶四端可用、**窗口路径同理**、**非边缘区域与 1× 逐位相同** ⇒ 既有对拍基线**不必重建**）；⚠️ `P3` 另逼出**两条强制实现约束**（D3D 端多采样颜色靶建 `TYPELESS` + 显式 sRGB RTV 视图 + resolve 显式填 `Format`；读回 staging 须随后备缓冲纹理格式）⇒ 详述 = `planning/msaa.md` §5 / §8、`verification/msaa.md` §4.1/§5。✅ **落地状态：两步均已收口**（`C72` 离屏 / `C73` 窗口读回口径 / `C75` 窗口路径 + `--msaa`）⇒ **`V6.4` 完成**；⚠️ 唯一遗留 = 窗口路径**无读回通道 ⇒ 无逐像素判据**（窗口口径见 `planning/msaa.md` **§13**） |
| **D105** | **`V6.6` 阴影（有向光起步）暂缓**：评估完成（= `planning/shadows.md`，2026-10-14，`C89`），**不动代码**；排期降到 **「动画 / 蒙皮」之后** —— 与 `D83`（shader 热重载）同款处置：**评估做透 + 排期降序 + 写明回来条件**，不是否决。**范围 / 形态 / 数据落点 / 判据口径 / 排期** 五项（`S1`~`S5`）**本次不拍**，留待触发时 | 10-14 | 用户口径（原话：「**阴影不属于 glTF 规范，甚至可以放在动画之后再去完成**」）。**理由**：① **glTF 核心规范无阴影字段**（`target_format_mapping.md` §3.12 已记"—"）⇒ 不属"合规必需"，无外部规范性压力；② 阴影**不产生任何落盘格式**（无读写 / 无往返 / 无官方校验器可判）⇒ 拿不到那类判据，只能自造；③ 它与 `V6.3` 的 `M4`（驻留预算·回收）/ `M5`（worker 创建·deferred 搬运）动的是**同一条渲染主路径**（`FrameInput` / 靶 / record 序列）⇒ **错峰更省**，同时做等于同一处改两遍；④ **动画 / 蒙皮**目前只是"外部建议、需求未定"（`capability_plan.md` §5）⇒ "放到动画之后" = 排到"动画若立项"之后。**关键结论（供回来后直接复用，勿重新调研）**：风险**不在"阴影怎么做"** —— `DiligentFX` 现成有 `ShadowMapManager`（级联 + PCF/VSM/EVSM2/EVSM4 + `ConvertToFilterable`）与 `Shadows.fxh`，且 **FX 已集成**（`D89`，IBL 在用）⇒ **零新增依赖**；风险在 **asg 缺"第二趟遍历"的基础设施**（全工程**无可采样深度靶** / `FrameInput` **单靶单 `view_proj`** / **零 comparison sampler**）⇒ 实质 = "给渲染主路径加一趟 pass"，四端（尤其 GL 的帧级绑定）各过一遍。⚠️ **两条有利事实**：① 阴影图 = **全帧唯一一张** ⇒ 天然走**帧级绑定** ⇒ **不吃 GL"per-draw 不重放"的亏**；② GL 折入的是**世界矩阵** ⇒ 第二趟**不必重折顶点**。⚠️ **判据陷阱**：封闭体 + 光源正对时"有/无阴影"**可能逐位相同**（同 `C88` 之前剔除判据的教训）⇒ **必须**构造性判别器 + 元断言。**触发条件（任一出现即重启）**：① 动画 / 蒙皮立项并落地；② 出现真实阴影需求（展示 / 截图 / 资产评审 / 下游提出）；③ `M4`·`M5` 收口且 v6 其余项不再占档期；④ 想验证"多趟渲染"这条主路径改造本身（阴影可作其驱动用例）⇒ 详述 = `planning/shadows.md`（§1 依据 / §2 FX 可用性 / §3 缺口带行号 / §4 形态 / §5 四端风险 / §6 判据 / §7 拆解 / §8 待拍板 / §9 触发 / §10 探针） |
| **D106** | **`V6.16` 配置 / Settings 机制拍板**（八条口径；评估页 = `planning/config_options.md`，2026-10-15，`C90`）：① **机制名 = `Settings`**，**io 域那块改名 `IoOptions`**（用户口径：「**咱们的实现已经跟 VSG 不一样了哈**」⇒ 名字以**准确**为准，不再为对齐 `vsg::Options` 保留旧名；影响面**实测** = **61 个文件**含 `\bOptions\b`、**仓内零已落盘产物被破坏** ⇒ 机械改名 **半天~1 天**）；② **键方案 = 字符串短名 `k_options_name` + 集中名字表 + 编译期双向把关**（`consteval` 查重 ⇒ `static_assert`；concept 卡"漏登记" ⇒ 编译错误；**段名与类名解耦**，改类名不破配置；⚠️ 前提事实：C++20 **没有跨 TU 的编译期全局注册表**）；③ **存储 = 块为纯值类型 struct（无基类）+ 稳定名 + 成员 `read(Input&)` / `write(Output&)`，容器只存"每段的 JSON 文本"**（`B3` = **JSON 版 `Input`/`Output`**（io 域，与 ascii/binary 并列）⇒ 块由 `HasReadWrite` duck-typing 自动分发，**零新类型、零继承**；原写 `to_json`/`from_json` 系 `B3` 裁定前的旧表述，2026-10-15 `C90` 随 `C0`/`P1` 一并订正）（零类型擦除 / 零 RTTI / 块保值类型 ⇒ `RenderEngine::initialize*`·`WindowTraits`·`Viewer` **形态不变**；**接口不变 ⇒ 仍可后切**）；④ **JSON 落点 = 复用 io 域既有通道**（工作落 io、公共头敞口不扩；⚠️ `io/extras.h` 是 `Metadata` 专用桥、**不可直接复用** ⇒ 块序列化**新写**）；⑤ **首个消费者 = Trackball（17 项）+ `V6.15`（4 个孤儿字段）+ `V6.12`③（缩放下限）同批**；⑥ **`WindowTraits::render_settings` 内嵌副本 → 改持 `ref_ptr<Settings>`**（理由 = **"第二处真源"随 `apply_options` 出现**，与存储形态无关）；⑦ **「链在何时被读」= 构造快照**（**改配置 = 重建对象，或显式再调一次 `apply_options`**；与 `RenderEngine::Impl::sample_count_` / `ASG_BENCH` 构造期读一次的现状同向）；⑧ **值约定**：基本映射**沿用 `D94` 的 `kind ↔ JSON` 表**（整型走整型节点 / 浮点 `dtoa` / 矩阵列主序 / `BLOB`→base64），另补五条 —— 枚举**一律字符串**（`to_string` 由**枚举主类域**出自由函数）、`Path` 走 **UTF-8**、**缺失 = 保持默认值 / `null` = warn + 视为缺失**、**块内不允许容器字段**、保留键前缀 **`_asg_`**（**不写 `__type`** —— 编译期名字表已保证"段名 ↔ 类型"在本构建内唯一） | 10-15 | 用户逐条拍板（`A1`/`A2`/`A3` 三项 + 值约定一次认下）。**依据**：① `io::IoOptions` 语义早已不同（`D93` / `backlog:1060-1062`），且 `AGENTS.md` §1.1 无向后兼容包袱；② 编译期查重的前提是"名字集中一处"，故用名字表 + `consteval`（改用 `type_name<T>()` 当键则段名绑类名、改类名破配置**编译期拦不住**）；③ 块保值类型 ⇒ 免付"块继承 `Setting : Object`"的连带代价（`backlog:1063-1065` 已预记）；④ 用户指示「**`AGENTS.md` 要跟随实际情况来**」⇒ 不让文档绑住设计；⑥ `backlog:1053`（`Application` 提供的**默认块**）；⑦ 默认档 = 哨兵 ⇒ 零扰动**构造性**。⚠️ **两处审查结论被回源推翻**（如实记账）：`extras.h` **非**通用 JSON 桥；io 改名**不破坏**已落盘产物。⚠️ **拍板 ≠ 排期**：本项仍按 `planning/config_options.md` §9.2 的三条**回来条件**决定何时动手（三条目前均未满足）。⚠️ **能力边界（已显式化）**：块内不允许容器字段 ⇒ `io::IoOptions::format_coordinate_conventions`（`map`）**天然进不了配置块**，与 `V6.15` 处置联动。⇒ 落地待办 = `planning/config_options.md` §8 拆步 `C0`~`C6`（≈ **5~7 天**，`C2` 因 `B3` 新写而订正）/ §9.3 待定 B·C 档 / §11 探针（`P1`/`P3` 已做、`P2` 因取候选 a 已不需要）。✅ **落地进展**：`C1`（**`C91`**，新 `config` 域 + 链 + 文本层 + 名字表 + 编译期把关）+ `C2`（**`C92`**，io 域 JSON 后端 + `set<T>`/`find<T>` + **`config::Configuration` 三层组链**（env / 文件 / CLI；输入语法 = 设计页 §3.7））+ `C3`（**`C93`** + **`C94`**，**首个真消费者 = Trackball**：`TrackballSettings` 块（段名 `"trackball"`）+ `apply_options` / `capture_options`；**`X6`**：`WindowTraits::render_settings` 改持 `ref_ptr<Settings>`、`RenderSettings` 补 `read`/`write` 成真配置块、`initialize*` 构造期读链 ⇒ 空链 = 块内默认值 ⇒ 零扰动构造性）**已落地**（只余示例样板收口）。⚠️ **`C2` 的一处语义细化（本机细化，非新拍板）**：`find<T>` 取 **逐键合并**——链上各层的段**浅合并**（近层覆盖远层**同名键**），而非"整段取最近层"（后者会使"文件层设 A、CLI 层设 B"**互相丢掉对方未提及的键**，与"继续继承之前的配置"及"优先级 = 链的深度"不自洽）⇒ 详见 `planning/config_options.md` **§4.3**；余步 = `C3` **后半**（`WindowTraits` 改持 `ref_ptr<Settings>` + 示例主循环样板）/ `C4`（`V6.15` 孤儿字段 + `V6.12`③）/ `C5`（判据固化）+ `C6`（io 改名 `IoOptions`）—— ✅ **`C3` 余项 `C96` / `C4` = `C97` / `C5` = `C98` / `C6` = `C99` 均已落地（2026-10-16）** |
| **D107** | **`f.uv` 语义变更**（`KHR_texture_transform` 读侧折入，`C110`）：`AsgPSInput.uv` / `AsgFragmentIn.uv` 由「**原始 UV**」改为「**材质级 UV**」—— 读侧在 `build_primitive` 把**材质级有效** 2×3 变换（`TT1` = A 路线：仅当**实际存在的贴图**变换一致且 `texCoord == 0` 时）折进唯一一条 UV；不一致 / 多 UV 集 ⇒ **不折**（= 原始 UV，构造性零扰动）。**形状不变**（不改 cbuffer / 不加成员 / 零字节）⇒ 只改语义与注释；T1 复刻轨（`t1_replica.hlsl`）无需改（同用 `f.uv`）。 | 10-19 | 落实 `TT2`（`planning/texture_transform.md` §6）；实现 = `CHANGELOG` **`C110`** |
| **D109** | **`DrawItem` 容量策略**：cbuffer 槽 **256 B 已近满**（240 已用；`M6-b` 后 252）。四条对策按序执行：① **删 `normal_matrix`**（shader 现算伴随矩阵，**省 64 B**，`M6-b` 后立刻做）② `V7.3` 时**拆「每 draw / 每材质」两段槽** ③ 触发式**改 SSBO**（槽位再逼近 256，或需要动态长度每 draw 数据；GL 的 SSBO 通路已由 `M3` 打通）④ ~~压缩字段~~（不推荐）。**判据**：不加"为省而省"的位压缩；扩容优先改"怎么送"而不是"怎么挤" | 10-20 | 用户提问触发（"DrawItem 后续还需要扩展吗？现在马上要填满了"）。详表见 `backlog.md` 2026-10-20 条 |
| **D108** | **生命周期层级：现在只到「实例级」，进程级等 `PagedLOD` 之后补**。① **asg 已有的生命周期 = `RenderEngine::initialize*` / 析构**（与 `bgfx::init()/shutdown()` 同层级，但做成了对象 ⇒ 可多实例、可测试）；② **不引入** 进程级 `asg::Application` / `initialize()` —— 四条判据只命中半个（"日志要在 `main()` 最早期配"），可用窄函数（`asg::log_to_file()`）解决，不需要生命周期对象；③ **配置一律 per-engine**（`RenderSettings` → `Impl` → `DgContext` → 各路径），进程级只剩「引擎自动完成的 DG 回调接管」这一件，用户零参与；④ ⚠️ **明确的下一步**：**`PagedLOD` 落地后，立刻补完进程级实例**（`asg::Application`：模块/格式注册、全局资源根、进程级缓存、日志与崩溃处理） | 10-19 | 用户口径（原话：「**在 PagedLOD 实现后，立刻补完进程级别实例**」）。**为什么等 `PagedLOD`**：分页/`DatabasePager`（后台加载线程 + 驻留预算 + 跨引擎缓存）**天然是进程级**，届时会强制需要那一层；提前拍形态必被推翻。**行业参照**：UE（`GEngineLoop` / 模块系统）、Unity（runtime loop）、OSG（`osgDB::Registry` 等散装单例）、**bgfx（`bgfx::init/shutdown`）** 都有进程级；**VSG / Diligent** 刻意没有（纯渲染 API，设备由宿主给）；分界 = **谁拥有 `main` / 设备**。**关联**：`D99`（CI 暂缓）· `backlog.md` 2026-10-19「场景数据库（OSGB 组织形式）」· `V8` 候选 |
| **D110** | **Shape 拆 `Asset` 纯参数 + 引入 `Mesh` 层**（树结构对齐 glTF 2.1 + 现代引擎，2026-11-01）：① **`Shape` 从 `Inherit<Geometry, Shape>` 拆成 `Inherit<Asset, Shape>`**（纯参数，无 mesh、无材质；五个派生 `BoxShape`/`SphereShape`/`CapsuleShape`/`CylinderShape`/`PlaneShape` 只留参数 + 覆写 `read`/`write`/`compare` 参与 io round-trip）—— glTF 2.1 的 `shapes[]` 是**包围体参数**（唯一消费者 = `boundingVolume`，node 无 `shape` 字段），旧「Shape 即 Geometry」把"参数"和"渲染几何"混在一个类里，属语义偏离；② **`Geometry` 保持 `Node`**（**不拆成非 Node**）—— OSG（`Drawable : Node`）/ VSG（`Command : Compilable : Node`）的 Geometry 归根结底也都是 Node 子类，asg 直接挂是既有习惯，零改动；③ **新增 `Mesh` 层**（`Inherit<Node, Mesh>`，含多个 primitive/`Geometry`）—— 对齐 glTF `mesh` 多 primitive + Unity/UE/Godot/assimp 的"物体 = 多材质部分"共识，解决"OBJ/glTF 多材质物体读入被按材质拆散"痛点；④ **绑定**：`Geometry::shape`（`ref_ptr<Shape>`）⇄ glTF `boundingVolume.shape`，写器从 `geometry->shape` 读、读器读回重建（多 primitive 读成 `Mesh`）；⑤ **材质**：每 `Geometry` 一个 `material`（选项 A），`ref_ptr` 对象共享 + 读侧 `materials_` 缓存 + 写侧按指针去重（"值去重"记 backlog 工具范畴）；⑥ **`compute_bounds` 按 shape 参数算盒**（优先于顶点 AABB）。**依据**：`planning/mesh_design.md`（定稿评估）；市场惯例 = Unity/UE/Godot/glTF/assimp 五方"物体层"共识，OSG/VSG 无 Mesh 是历史包袱 | 11-01 | 用户拍板（多轮：Shape 语义对齐 glTF、Mesh 层引入、材质选项 A）。落地 = 步 1~7（`shape.h`/`mesh.h`/读写器/`compute_bounds`/数据桥）；验收 = 全量 **213 用例 / 15596 断言** |

---

## 六、关键技术约定

| # | 决策 | 时间 | 说明 |
|---|------|------|------|
| D54 | 矩阵**列主序**，`view_proj = projection * view` | 全程 | 与 DG/VK/GL 一致 |
| D55 | 矩阵运算用 **`mul(g_mvp, pos)`** 矩阵×列向量，禁止行向量乘 | 09-01 | 里程碑 B 核心 bug 根因 |
| D56 | 投影矩阵用 **`+f`**（不手动 Y 翻转），DG 各后端统一 DirectX 约定 | 09-01 | — |
| D57 | maths 域**不依赖任何图形 API**，删除 VkClearColorValue / VkBorderColor / VkSamplerAddressMode 等 Vulkan 重载 | 08-29 | 分层约定 → `architecture.md` ADR-001 |
| D58 | Trackball 键位**严格对齐 VSG 原版**（a/d/w/s/q/e 旋转，方向键+o/i 平移，空格回视点） | 08-30 | 修正 roadmap 笔误。**现状（2026-10-08）**：⚠️ 长期**未落地** —— B3 当初实现成 WASD+JKILUO 方案（见 `planning/archive/roadmap_v2.md` §4.4 与 `reference/vsg_migration/06_app_mapping.md`）；**已随 Trackball 全量重写落地**（CHANGELOG **C37**） |
| D59 | 键盘漫游采用**完整对齐 VSG**：新增 `Keyboard` 类 + `FrameEvent` 每帧驱动 | 08-30 | 支持按住越久越快。**现状（2026-10-08）**：⚠️ 同上，长期**未落地**（旧版按键即时步进、依赖 GLFW auto-repeat）；**已落地** = `ui/keyboard.h` + `ui/frame_event.h` + Viewer 每帧派发（CHANGELOG **C37**） |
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
| **D100** | **里程碑 v6 立项：质量 / 能力线**（`planning/roadmap_v6.md`）—— 把 v5 里「**可做、但不阻塞任何交付**」的质量 / 能力项**集中收编**：渲染基座缺口（半透明 / 法线·切线·AO / 多线程资源上行 / MSAA / 实例化 / 单面剔除·绕序 / 阴影 / 可见性位通道接线）＋ **glTF 2.1 余量**（三件"合规必需" / `normalTexture`·`occlusionTexture` / External Assets·`Packaged`·GLB v3 / 读侧补强）＋ 技术债（Trackball 微调 / `Camera::Viewport` 死代码 / 导入侧默认材质 `double_side` / `io::IoOptions`）。**边界（⚠️ 2026-10-09 同日修订，用户拍板）**：**接管** G3（View 挂载 / ImGui / Qt5，探针 `P-a` 仍未做）· G4（远期拆解）· `io`·`nodes` 真迁移 —— **由 v5 移交本里程碑**，但**本轮不排期**（性质是"集成 / 规划 / 结构"，非"质量线"）⇒ 原「不接管 / 仍挂 v5」的表述作废；**无消费者的不补**；LOD 规则 / 视锥剔除 / 渲染设置取值仍属消费方。**顺序原则**：先做解锁下游的（**半透明** = 文本/UI 前置）、先做能机器判定的；涉及**冻结契约（T1）或已实测成本**（GL 折入 +16 B/顶点/标量）的**先出评估再动手**。 | 10-09 | 用户拍板（原话：「**新建 V6, 把这些没事闲的放到 V6 处理, 看看 V5 还剩下什么**」）。**依据**：① v5 的活跃剩余只剩 `V5.3.3`（画面人眼抽验）⇒ 质量线留在 v5 会让"里程碑何时收口"永远模糊；② 这些项**各自都有登记**（`backlog.md` P1/P2、`capability_plan.md` §1.x、`target_format_mapping.md`）⇒ 收编 = 聚合而非新方向；③ 与 v5 的挂起项（`D98` 拆仓 / `D99` CI）**互不依赖**，可独立推进。⇒ `planning/roadmap_v6.md`（含 §D v5 结转账） |
| **D101** | **数据桥整体摘除（「桥出局」）**：`asg_data_bridge` 的**实现全部删除、只留占位仓**（`README.md` + 一个**不产出 target** 的 `CMakeLists.txt`）；模型加载统一走**库内原生 `GltfReaderWriter`**（**只吃 glTF**），HDR 读入 / PNG 落盘迁入库内公共 API（`asg::read_hdr` / `asg::write_png`，`asg/io/image_file.h`）；顶层 `ASG_BUILD_DATA_BRIDGE` 开关**删除** | 10-12 | 用户拍板（原话：「**现在先把桥整体干掉, 留一个占位就好**」）。**动机**：glTF 强绑定后（Phase 0 已让 glTF 走原生读器）桥只剩"非 glTF 多格式"一项价值，却背着三项结构性成本 —— ① assimp 是**重依赖**（动态库 + 5 个传递 DLL）；② stb 在桥与库**各实例化一份**、配置宏须两侧同步；③ **"桥一关，四端对拍门禁全没"**（C63 实测代价）。**代价（已核并接受）**：舍非 glTF（obj/fbx/dae/3ds/ply/stl）导入入口 + `gpu_uv_tiled` **1 条**门禁（原资产 `female02` 是 `.obj`）；**保住** `scene_diff` **30 条**四端对拍（ToyCar / FlightHelmet 均为 glTF）。**不保留兼容层**（`AGENTS.md` §1.1）：源码**删除**而非 `#if 0`；重启条件与"随源码删除、未保住"的清单见 `backlog.md`「2026-10-12：数据桥已摘除」 | `CHANGELOG` **C64**；`asg_data_bridge/README.md` |
| **D102** | **glTF 扩展的归属判据 = 「本体的 `nodes` / 贴图 / 几何等数据结构与渲染机制能否承载该扩展」**（⚠️ **2026-10-16 修订，取代原「是否 Khronos 注册（Ratified）」判据**）：**能承载 ⇒ 库本体**（**默认值** —— 因目标是**全面支持 glTF**，`D90`）；**实在承载不了**（需引入本体没有的领域概念 / 运行时求值·交互 / 解析**非 glTF** 格式）⇒ 才考虑**桥 / assimp / 三方扩展**。「是否注册（Ratified）」与「传递依赖脏」降级为**优先级 / 排期**依据（不再担任归属依据）。逐条归属：`KHR_draco_mesh_compression` · `EXT_meshopt_compression` ⇒ 库（**已落地**）；`EXT_texture_webp`（`libwebp`）· `KHR_texture_basisu`（`ktx`，**不需要 `basisu` 端口**）⇒ **库**（归属已定；**✅ 读 + 写均已落地** —— webp `C66`、basisu `C67`，2026-10-13）；`EXT_texture_avif`（`libavif` + `aom`/`dav1d`/`libyuv`）⇒ **库本体**（⚠️ **2026-10-16 由「桥」改判** —— 贴图容器，本体的 `Image` / 贴图机制承载得下；重依赖只影响排期）；`EXT_mesh_gpu_instancing`（2.0 `Vendor/`）⇒ **库本体**（`V6.5`，`I5` 就此收口） | 10-13 → **10-16 修订** | 用户拍板（原话：「**libwebp::EXT_texture_webp 和 ktx::KHR_texture_basisu 放到 asg 中无可厚非没啥问题，但是 libavif/aom/dav1d/libyuv 这几个是标准扩展吗？如果不是的话，可以考虑往桥里面放了**」）。**判据取代**「传递依赖脏 / 失败可降级」担任**归属**依据（那两条降级为**成本 / 排期**依据，仍可用于排期）。**核实（2026-10-13）**：官方注册表 `extensions/README.md`（`main` **五类清单全查** + `draft-2.1` 同表）—— `EXT_texture_webp` / `KHR_texture_basisu` 在 **Ratified** 节，`EXT_texture_avif` **零命中**；`aom` / `dav1d` / `libyuv` **并非扩展**（AV1 编解码 + 色彩转换），是 `libavif` 的传递依赖 ⇒ 随它走。**校验器探针**（`2.0.0-dev.3.10`）：`EXT_texture_webp` 零消息；`KHR_texture_basisu` / `EXT_texture_avif` 各 **1 条 Info**、**Errors 仍 0** ⇒ 后两者只能**自断言**，不进 `external` 门禁。**代价**：`libwebp` / `ktx` = `io` 域外部依赖的**第 5 / 第 6 个**（既有 `stb` / `rapidjson` / `draco` / `meshoptimizer`）；AVIF 侧 `dav1d` 要 **meson + 整套 msys2** ⇒ 更坐实归桥 | 详述 = `decisions/backlog.md`「2026-10-13：图片容器类扩展的归属（库 vs 桥）」；`planning/texture_webp.md` §6/§8；**v6 `C65`**。⚠️ **2026-10-16 修订（用户拍板）**：原话「**GLTF扩展归属主体在 asg 中, 因为要全面支持 GLTF；碰到实在无法用 asg 本体的 node/贴图等支持的技术, 才考虑用桥/assimp/三方扩展来处理**」⇒ 判据取代为上述「**本体可否承载**」；三处后果 = ① `EXT_mesh_gpu_instancing` **归库本体**（消解 `planning/instancing.md` 点名的口径冲突 = `V6.5` 的 `I5`）；② `EXT_texture_avif` 由「桥」改判**库本体**（**归属即此，但不因此启动实现** —— 仍按「无消费者不补」等触发，`backlog.md`）；③ **非 glTF** 格式进口（obj / fbx / dae / 3ds / ply / stl）**不进库**（本体只认 glTF ⇒ 那才是 assimp / 桥的地盘），桥重启条件不变。详述 = `backlog.md`「2026-10-16：glTF 扩展归属判据修订」 |

---

## 八、待定 / 未完决策

| # | 事项 | 时间 | 现状（2026-09-12） |
|---|------|------|------|
| P1 | **GL 与现代化分道扬镳** | 09-09 | 已转为 **v4 主线**（`planning/roadmap_v4.md` F.0~F.3） |
| P2 | 对拍基建 **DiffTolerance 分级**（exact/perceptual/structural） | 09-09 | 已纳入 **v4 F.1**（容差三级 + 固定场景集） |
| P3 | 材质 + 光照：**前向 vs 延迟** | 09-09 | 前向**已落地**（v3 E.4）；延迟未排（架构已预留，见 v3 §3 D7） |
| P4 | 法线**逆转置矩阵**（非均匀缩放烘焙法线） | 09-09 | ✅ **已完成**（2026-09-09，commit `8306139`，见 CHANGELOG「ST 收尾」） |
| P5 | `asg::application` 抽象 + json 配置体系 | 09-08 | 远期，见 `decisions/backlog.md` B 项 |
| P6 | WebGPU 支持 | 09-09 | 远期，附**触发条件**（见 `backlog.md`，不做僵尸项） |
| P7 | `reset` 语义与 std 相背（更像 move） | 09-04 | 留痕待重构 |
| P8 | **`tools/` 归属**（四库拆分后：随总集 / 随 `asg_examples` / 独立第 5 仓） | 09-12 → **09-29 已定** | ✅ **已收口**：选 **「独立第 5 仓」** ⇒ `tools/` → **`asg_verification/`**，见 **D96**（同时把 **D80 的「四库」修订为「五仓 + 总集」**）。落地两段（改名 / 独立化）见 D96；`roadmap_v5` **MD1 同步由"搁置"改为"已定"** |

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
| D103 MSAA 落地口径 | `planning/msaa.md` §5/§8/§10/§11、`verification/msaa.md` §4.1/§5 |
| D104 `M3b` 分帧额度口径 | `planning/mt_upload.md` §12/§16、`CHANGELOG` C86 |
| D105 阴影暂缓（`V6.6`） | `planning/shadows.md` §1（依据）/ §9（结论与触发条件）；上游 = `target_format_mapping.md` §3.12 / `capability_plan.md` §5 / `backlog.md` P2-8 |
| D53 deferred 并行 | CHANGELOG 里程碑 E、`planning/archive/roadmap_v3.md` §2.2 |
| D60 相机 AABB | CHANGELOG「ST 收尾」、`examples/model_viewer/main.cpp` |
| D62 shader 外置 | `planning/archive/roadmap_v3.md` §3 D4（局部编号） |
| D63 中文路径 | `decisions/backlog.md`（a/b/c）|
| D64 环境变量 | `reference/env_variables.md` |
| D69~D72 流程/审计/里程碑 | `AGENTS.md` §7/§9、`audit/core/`、`docs/README.md` |
| D73 本地基线 | `AGENTS.md` §5 |
