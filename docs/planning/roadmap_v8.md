# ASG 路线图 v8（候选清单，草案）

> ## ✅ **V8 已收官（2026-12-01）**
>
> **tag**：`v8.1`（`267bd8b`）；先前的功能里程碑为 `v8.0`（`a194c03`，2026-11-24）。
>
> **收官时的实际交付**：
> - **后端**：D3D12 / Vulkan / OpenGL / **WebGPU** 四端（D3D11 于 2026-11-23 移除）
> - **per-draw 数据**：cbuffer 槽 → `StructuredBuffer`（解除 256 B 上限；现 payload **272** / 槽 **512**）
> - **材质着色线**：`KHR_materials_specular` / `ior` / `clearcoat` + **5 张材质贴图**全部接入；
>   ABI 新增 `asg_pbr_full`（`decisions.md` **D141**）
> - **工程**：中文路径（`argv` → UTF-8）、WebGPU 两处 per-draw 约束修复、死代码与过时注释清理
>
> **验收基线**：`scene_diff --scene t1` / `t1mr` 三端 **max=0**；`toycar × 3` PASSED；
> 单测 **216 用例 / 15636 断言**；四端 `-q` 画面一致。
>
> **未做（转入 V9）**：CI 实跑（已定推迟）、GPU-driven draw、`transmission` / `volume` / `iridescence`
> 等剩余材质扩展、`clearcoatNormalTexture.scale` 读入、槽利用率优化。
>
> 下文保留为**立项时的候选清单与决策记录**，不再更新。

> **立项**：2026-10-27（V7 收官后）。**性质**：候选清单，**未排期**。
> **方向（用户拍板，七条主线 + 交付面 + CI/开源基建）**：
> ① node 域对齐 × glTF 2.1 结构 —— VSG 特有 node（如 `PagedLOD`）与 2.1 新增结构（如内置 `shapes`）
>   两个面补齐，且**必须融合**（每新增一个 asset 都得同时回答"它在 glTF 里怎么落"）；
> ② glTF 2.1 **材质侧**（`clearcoat`/`ior`/`specular`）提为与结构侧同级（B 拍板）；
> ③ 顶层可用性审核（产品形态）；
> ④ **已知 bug 清零**（A 拍板：已经是 bug，必须处理）；
> ⑤ **性能 / 容量**（C 拍板：`DrawItem` 即将填满等）；
> ⑥ **CI + 开源/上手基建**（最后一档）：托管 CI（D 拍板）、开发者上手（bootstrap/devcontainer）、
>   社区协作（CONTRIBUTING/模板/CODE_OF_CONDUCT）、版本发布（semver/release）—— 四者同档，见 §B.9；
> ⑦ **工具类评估**（主线六）＋ ⑧ **Linux 支持扫描**（主线七）。
>
> **口径不变**：机制给机制、不给策略（无消费者不补）；**评估 → 拍板 → 动手**；
> 门禁 = 判据。上游依据：`nodes_todo_list.md`（草案）、`target_format_mapping.md` §11、
> `backlog.md` 2026-10-19/20（分层/场景数据库/DrawItem 容量）、`api_ergonomics.md`、`open_issues.md`。

## A. 七条主线（用户明确）

| 面 | 内容 | 对应落点 |
|---|---|---|
| **一 · VSG node 对齐** | `PagedLOD`、`Switch`/`CullGroup`/`CullNode`/`RegionOfInterest`、`LOD`、变换族（`Transform`/`AbsoluteTransform`/`CoordinateFrame`） | `target_format_mapping.md` §11.1/§11.9、LOD 无标准对应 |
| **二 · glTF 2.1 展开（结构 + 材质）** | 结构：内置 `shapes`（box/sphere/capsule/cylinder/plane）✅、External Assets、`files` 打包；材质：`clearcoat`/`ior`/`specular` —— **数据层 ✅（2026-11-05，v8 C8）+ 着色层 ✅（2026-12-01）**（含 5 张材质贴图） | §11.5 Shapes、§11.1~§11.3、§11.10 |
| **三 · 顶层可用性（产品形态）** | Viewer 使用方式、demo 示例、默认 Viewer 浏览工具 | §B.5 |
| **四 · 已知 bug 清零** | `open_issues.md` §1 的**真 bug**（GL 整体颜色、`gpu_rg_*` 偶发、msaa 1px；**不含** GL stub 日志噪音——那是"已知非缺陷"） | §B.7 |
| **五 · 性能 / 容量** | `DrawItem` 容量（即将填满）、场景级材质合并 | §B.8 |
| **六 · 工具类评估** | 评估项目该提供哪些**工具程序**（`asg-viewer` 浏览工具、资产转换器、profiler 集成等）；`U-3` 收编为其中一项 | §B.10 |
| **七 · Linux 支持扫描** | Windows-only 现状扫描：跨平台改造的**评估页**（不直接动手），也是 Linux CI / devcontainer 的前置 | §B.11 |

## B. 候选清单（按依赖分层，未排期）

### B.0 断点清单 —— 「已声明未兑现」（**优先级高于新增能力**）

> **立项依据**：2026-10-31 外部审计（`.workbuddy/project_review/05_roadmap.md`）指出的 P0 ——
> 「`apply_animation` / `AnimationManager` **零处被调用** ⇒ 蒙皮用静止关节矩阵」。
>
> ⚠️ **2026-11-04 复核结论（与审计不一致，以本节为准）**：
> 审计的判断**不准确**。`asg_examples/model_viewer/main.cpp:344` **每帧调 `AnimationManager::tick(dt)`**
>（v7 `V7.5` 起就有），所以 `model_viewer` 里动画**一直能播**。
> **真实缺口只有一个**：`Viewer::run`（即 `asg::show` 走的那条「一行启动」路径）不解 tick
> ⇒ 用 `asg::show` 的示例（`checker_texture` / `osgb_probe`）看不到动画。**已于 2026-11-04 补上。**
>
> **根因仍是 H-4 的反面**：能力「部分落地」被记成「已落地」，导致缺口在排期里不可见。
> **本段的作用就是让它们显式可见**——新增能力项之前，先清这里。

| # | 能力 | 已就绪 | 缺什么 | 下游阻塞 |
|---|---|---|---|---|
| **D-1** | **动画每帧驱动** | `Animation` / `SkeletonData` / `AnimationGroup` + `apply_animation`（header-only，三种插值 + slerp）+ 蒙皮 VS + `skin_matrices`；**`model_viewer` 自建主循环并每帧 tick（v7 V7.5 起可播）** | ~~`Viewer::run` 不 tick~~ | ✅ **已补（2026-11-04）**：`Viewer::run` 每帧 `AnimationManager::tick`（`render_frame` **之前**，写 `MatrixTransform::matrix`）；`QuickstartOptions::play_animations` 可关。判据：`tests/app/animation_drive_test.cpp` |
| **D-2** | 离屏渲染 | `initialize_offscreen` + `render_to_image` + `write_png` 已在公共 API | 无消费方（MCP / 批量截图 / 自动化对拍） | 工具生态（主线六） |

**D-1 的落点（复核结论）**：tick 必须在 `collect_draw_items` **之前**
（`Viewer::run` 里 `database_pager_.update` 之后、`render_frame` 之前）——这样
`collect_transform_worlds`（`modern_path.cpp:1266`）累乘出的 `joint_world` 自然就是动画后的值，
**蒙皮与 TRS 同源**。

⚠️ **最大的坑**：若把 `apply_animation` 写成「直接改 `SkeletonData` 关节矩阵」而不写 `MatrixTransform`，
两条链各算一套 ⇒ 蒙皮和 TRS 各动各的，画面撕裂。

**判据**：固定时间点 × 四端对拍（`animation.md` 既定原则：动画必须固定时间才可复现）。

### B.1 Layer 1 —— 内置形状 `Shapes` 补全（**可先开工，融合最直观**）

| # | 项 | 现状 | 融合要点 |
|---|---|---|---|
| L1-1 | `create_sphere` → `shapes[] sphere` | ✅ **已实现（2026-10-31，v8 C5）**：`SphereShape` + `create_sphere` | 写器 `build_shape` 落 `boundingVolume.shape` |
| L1-2 | `create_capsule` → `shapes[] capsule` | ✅ **已实现** | 同上 |
| L1-3 | `create_cylinder` → `shapes[] cylinder` | ✅ **已实现** | 同上 |
| L1-4 | `create_plane` → `shapes[] plane` | ✅ **已实现** | 同上 |

> ✅ **B.1 全部收官（2026-10-31，v8 C5）**：`Shape : Inherit<Asset, Shape>`（**纯参数**，不继承 `Geometry`、不渲染）
> + 五派生 `BoxShape`/`SphereShape`/`CapsuleShape`/`CylinderShape`/`PlaneShape`（参数 = glTF 2.1 字段）
> + `geometry_builder::create_*` + `Geometry::shape`（`ref_ptr<Shape>`）+ 写器 `build_shape`（含去重键）
> + 读器回填 `shapes[]`/`boundingVolume` → `Geometry::shape`。
> 测试：`tests/nodes/shape_test.cpp`（6 用例）+ `mesh_test.cpp`。**详见 `planning/mesh_design.md`。**

> ✅ **机制已定（2026-10-28 拍板）**：新增 **`Shape` 继承 `Geometry`**（抽象基类）+ 五个具体派生
> `BoxShape`/`SphereShape`/`CapsuleShape`/`CylinderShape`/`PlaneShape`，参数成员与 glTF 2.1 字段一一对应。
> `Shape` 是 `Geometry` 派生 ⇒ **可渲染（backend 零改动）**；写器 `dynamic_cast<const Shape*>` 识别，
> 几何叶子命中 ⇒ 落对应 `boundingVolume` shape（参数取成员），否则沿用 AABB→box；`build_box_shape` 泛化为 `build_shape`。
>
> ⚠️ **口径修正（2026-10-28 核实）**：glTF 2.1 核心里 `shapes[]` **只服务 `boundingVolume`**（node 无 `shape`
> 字段，不能作渲染几何）⇒ 上版"①几何侧把 `create_*` 的 mesh 收敛成 `shapes[]` 类型"**作废**——`create_*` 的
> 渲染 mesh 仍走 `node.mesh`，`Shape` 身份用于落**精确**包围体（sphere 落 sphere，而非一律 AABB→box）。
> 详见 `planning/shapes.md`。

### B.2 Layer 2 —— 声明式可见性 / LOD 的 glTF 落点（**先出评估页，不是代码**）

> ✅ **评估页已出（2026-10-28）= `planning/node_alignment.md`**。结论：`Switch` **机制已有**（`Node::mask` +
> 遍历掩码门）⇒ 不做专门节点；`CullGroup`/`CullNode`/`RegionOfInterest` **不做**（无消费者）；`LOD` **暂缓**
> （策略属消费方 + 无大场景消费者）；变换族 **收敛**（不加 `Transform` 基类 / `AbsoluteTransform` /
> `CoordinateFrame`）。触发条件见该页 §7。

| # | 项 | 现状 | 评估要回答 |
|---|---|---|---|
| L2-1 | `Switch`/`CullGroup`/`CullNode`/`RegionOfInterest` | ⬜ 未做；`KHR_node_visibility` visible 位 ✅ 已落地（C43） | "多选一/按距离选/区域"在 2.1 里**无标准对应** ⇒ 落 `extras` 还是"不做"？ |
| L2-2 | `LOD` | ✅ **已实现（2026-10-29，作为 B.3 的一部分）**：`nodes/lod.h` 的多级 range + `select_child`（距离 / 屏幕像素双模式）；glTF 侧仍无标准对应（`MSFT_lod` 是扩展），落点待定 | glTF 无直接对应（`MSFT_lod` 是扩展）⇒ 同上评估 |
| L2-3 | 变换族（`Transform`/`AbsoluteTransform`/`CoordinateFrame`） | ⬜ 未做 | **先定"与 `MatrixTransform` 并存还是收敛"**（架构决策，产出评估结论） |

### B.3 Layer 3 —— External Assets / `PagedLOD`（**消费者已到：OSGB 对接**）

> ✅ **机制层已实现（2026-10-29，v8 C2）**：`nodes/lod.h`（多级 range，对齐 `osg::LOD`）+
> `nodes/paged_lod.h`（每级文件名 + `databasePath` + 超时卸载，对齐 `osg::PagedLOD`）+
> `app/database_pager.{h,cpp}`（异步加载/卸载）。设计见 `planning/paged_lod.md`。
>
> ✅ **解析层已实现（2026-11-04）**：`asg_data_bridge` 的 `OsgbReaderWriter` 已能 `asg::read("x.osgb")`
> ——`.osgb` 经 generic-osgb 反序列化成中立 IR，再由 `osgb.cpp::AsgSceneBuilder` 映射成 asg 场景图。
> 两份实测数据（高李庄 `Tile_+001_+001` / 黄陵 `Tile_+005_+018`）全链路跑通：几何、法线、UV、索引、
> 贴图（内嵌 JPEG + 图集 padding edge-extend）、材质（每 Geometry 独立 `unlit`/`double_sided`）、
> `PagedLOD` 分页（按 `RangeMode = PixelSizeOnScreen` 逐级细化到最细层）。
>
> **关键结构**（用 `osgconv` 导出的 `.osgt` 定死，见 `backlog.md` 2026-11-04）：
> `ranges = [ [0,R], [R,1e30] ]`、`children = [本地几何, nullptr]`、`RangeDataList = ["", "L16.osgb"]`、
> `RangeMode = PIXEL_SIZE_ON_SCREEN`。**不需要拆级**——数据本来就是标准两级结构（此前误解已纠正）。
>
> ⚠️ **`generic-osgb` 的两个已知偏差**（代码里已兜底，以 `.osgt` 为准）：
> ① `RangeMode` 解析成 0（实际是 1）⇒ `osgb.cpp::finish()` 强制 `PixelSizeOnScreen`；
> ② `RangeDataList` 的空项需按索引严格存储（`setFileName` 的索引是 `IRArg::UINT`，只读 `.i` 会恒为 0）。

| # | 项 | 现状 | 为何推迟 |
|---|---|---|---|
| L3-1 | `PagedLOD` → 2.1 External Assets（声明式引用 + 实例化 + 延迟加载） | ⬜ 未做 | §11.3 警告：2.1 `files` 数组 + 引用 与 asg `External` 现有"双文件往返"**形态不一致**，落地可能**重写**，且 `External` 目前**零消费者** |
| L3-2 | `files` 打包（虚拟文件系统） | ⬜ 未做 | 同上，属分发形态 |

### B.4 其余 V8 候选（本次方向之外，仅登记）

| 项 | 出处 |
|---|---|
| 场景数据库（OSGB 组织形式）——与 L3 的 `PagedLOD`/分页 VFS **强相关**，评估页待出 | `roadmap_v7.md` §B.4、`backlog.md` 2026-10-19 |
| V7 收尾 4 项（README quickstart / UBSAN·TSAN / glTF R5 / 托管 CI） | `roadmap_v7.md` §F |
| ~~glTF 2.1 材质 clearcoat/ior/specular~~ | ✅ **数据层已落地（2026-11-05，v8 C8）**：字段 + `.asg` 往返 + glTF 读写 + 白名单 + `extensionsUsed`；**着色层 ✅（2026-12-01）**：`ior`/`specular` 接入 F0（`asg_f0`）、`clearcoat` 接入清漆层 BRDF
（`asg_clearcoat_spec`）、5 张材质贴图（clearcoat 强度/粗糙度/法线 + specular 强度/颜色）全部接入；
ABI 侧新增 `asg_pbr_full`（`decisions.md` D141） |
| **VSG 模块迁移剩余面（node 域之外，待审查是否需要迁移）**：`lighting`（软阴影，已登记 `open_issues.md` §2-10）· `text`（依赖半透明，`backlog.md` 第 9 项）· `animation`（⚠️ **2026-11-04 复核**：`road_mappings.md` 标「未迁移」是旧快照；实际数据层 + 求值器 + 蒙皮 VS + `model_viewer` 的每帧驱动**都在**，缺口只是 `Viewer::run`（`asg::show`）不解 tick —— **已补**，见 **§B.0 D-1**）；已定「不迁移」的 `commands`/`threading`/`utils`/`vk`/`raytracing` 需**复审是否有新消费者** | `road_mappings.md`（2026-09-10 归档快照，仅作模块索引） |

### B.5 顶层可用性审核（产品形态，主线三）

> ✅ **审核页已出（2026-10-28）= `planning/top_level_ux.md`**（U-1/U-2/U-3 现状 + 差距 + 建议；
> 动手改造仍按 `api_ergonomics.md` §5 等对照数据）。

> **定位**：把"高质量工程资产"补成"别人能跑起来的东西"。这是 V8 与以往里程碑最大的不同——
> 不再只做能力，还要**审核"怎么用"**。触发依据：用户反馈"API 只属于能用、易用性差"，以及
> "5 天日均 23 提交、内核变强但外部可用性三座山原封未动"的外部评审。

| # | 审核项 | 现状（2026-10-27 实况） | 待评估 |
|---|---|---|---|
| U-1 | **顶层 Viewer 使用方式** | `viewer`（三角形/阴影 demo，M5）与 `model_viewer`（glTF 加载，D5）**两个二进制分裂**；`set_view` 两个重载（`view` / `camera+scene`）且**只有 View 能挂灯**；`asg::show` 已加（第一刀） | 收敛成**一条**"怎么看模型"的清晰路径；`set_view(camera, scene, lights)` 便捷重载 |
| U-2 | **自带 demo 示例** | 5 个示例：checker_texture(96)、data_bridge_demo、instancing(437)、model_viewer(555)、viewer(226)；各自是"验收示例"而非"教程" | 定每个示例的**角色**（教程 / 功能演示 / 工具），删/并/补；对照 `api_ergonomics.md` §2 的 8 条摩擦点 |
| U-3 | **默认 Viewer 浏览工具** | 无统一工具；`model_viewer` 最接近（`-m` / `<model.gltf>` / `-q` 四端对比），但定位是示例 | 是否升级/收敛出一个 **`asg-viewer`**（开任意 glTF + 内置场景 + 四端对比 + 阴影/动画/色调映射等开关），对标 DG `GLTFViewer` 的角色 |

> ⚠️ **依赖约束**：主线三的 U-1/U-3 依赖"API 对照基准"（`api_ergonomics.md` §5 三步口径，
> 用户拍板"要有对照再动"）。**审核可以先行**（产出"现状 + 差距 + 建议"的评估结论），
> **动手改造要等对照数据**。

### B.6 工程 / 交付面（文档 · 示例 · 桥）

| # | 项 | 现状（2026-10-27 实况） | 目标 / 判据 |
|---|---|---|---|
| H-1 | **头文件方法注释补全 → 可生成 CHM 文档** | 注释**覆盖不均**（`animation_player.h` 有 ~48 行 Doxygen 注释；`camera.h` 仅普通 `//` 注释 ~30 行、**Doxygen 文档注释 0 条**）；**无 `Doxyfile`** | 逐头文件补 `///`/`/** */` 到"能生成文档"；加 `Doxyfile`（`GENERATE_HTMLHELP=YES` 出 `.chm`）；判据 = Doxygen 生成 **0 warning** |
| H-2 | **example 示例规划补全（往全功能做）** | 5 个示例（checker_texture / data_bridge_demo / instancing / model_viewer / viewer），定位都是"验收示例" | 每个示例覆盖**一个能力主题**（阴影 / 动画·蒙皮 / morph / 色调映射 / 实例化 / 环境·IBL / 多后端对比），往"全功能"补；**与 U-2 合并设计**（U-2 定角色，H-2 补全） |
| H-3 | **简单补全桥（`asg_data_bridge`）** | 只有 `read_model`（assimp 导入 OBJ 等）；无写侧（⚠️ "半边黑" UV bug **已于 v7 C25 修复**并四端验收，见 CHANGELOG；`model.cpp:108` 的"已知未解"注释是陈旧注释，待清） | 补格式覆盖 + 材质映射（贴图/sampler 默认）；判据 = 常见格式（OBJ/FBX/PLY/STL）读入 + 渲染对拍 |
| H-4 | **文档单一维护源治理（防漂移）** | 对抗审查（2026-10-28）已连续 3 次抓到"把已收官写成待做"（morph / DG GL bug / UV bug）＋数值三处两值（payload 240/256）——根因都是"事实多写、无权威源、收官不回写" | ①**权威源约定**：代码 = "现状"唯一权威，`backlog` = 已拍板决策、`open_issues` = 遗留问题、`roadmap` = 排期；其余文档**引用不复制**数值/状态；②**回写纪律**：每个能力项收官，必须回写所有引用它的文档（CHANGELOG → backlog → open_issues → roadmap，一条链）；③（可选）给 `backlog.md`/`open_issues.md` 加"状态字段"并让 `doc_code_refs` 类检查延伸覆盖"状态标记 vs 代码"的一致性 |

> **三条主线之外**，H-1~H-3 是"工程/交付面"：不做内核能力，但决定"交付像不像产品"。
> H-2 与 U-2、H-3 与主线二（glTF 2.1 外部资产）有重叠，排期时合并设计，不做两套。

### B.7 已知 bug 清零（主线四，A 拍板）

> 用户拍板："已经是 bug，肯定要处理"。来源 `open_issues.md` §1。

| # | 项 | 现状 | 处置建议 |
|---|---|---|---|
| K-1 | GL 与三端**整体颜色/明暗**差异 | ✅ **2026-11-04 实测无差异**：`gpu_two_textures` + `gpu_rg_materials_t0` 四端 × 3 视角均 `max=1 / mean=0.000`，`mean rgb` 逐位相同 | 已闭环。⚠️ 未覆盖「掠射视角 IBL」专门场景，复现需另建 |
| K-2 | `gpu_rg_*` **并行跑偶发失败**（GPU 争用） | ✅ **已处置（2026-11-04）**：`gpu` 组加 CTest `RESOURCE_LOCK asg_gpu_device`（组内串行）；`-DASG_GPU_TESTS_PARALLEL=ON` 可恢复并行 | 属测试环境，非产品代码；已改测试编排 |
| K-3 | `gpu_msaa_diff_toycar` VK vs D3D12 **1 像素 max=5** | 实测（与阴影无关） | 定位 MSAA 跨端 LSB 差，或固化阈值 |

> ⚠️ **不在此列**：GL 端 `SampleCmpLevelZero` stub 日志噪音属**已知非缺陷（暂缓）**（`open_issues.md` §4），
> 不纳入"bug 清零"—— 它不影响渲染，"两套比较拆两个 shader 文件"是清理项，不是 bug。

### B.8 性能 / 容量（主线五，C 拍板）

> 用户拍板"可以"。来源 `backlog.md` 2026-10-20（DrawItem 容量）+ 2026-10-22（材质合并）。

| # | 项 | 现状 | 处置 |
|---|---|---|---|
| P-1 | **`DrawItem` 容量即将填满**（~~已 = 256 / 槽 256~~ **✅ 已解除**：`dda5d49` 迁 `StructuredBuffer`，现 payload **272** / 槽 **512**，权威源 `draw_item.h`） | 蒙皮/阴影/morph 走 SSBO/缓存**旁路**没进 DrawItem，但每新增 per-draw 字段（LOD bias/阴影索引/用户 shader 参数）就顶满 | 按序 **①删 `normal_matrix`（省 64B：但需 shader 侧从 world 现算法线变换，非"零改动纯赚"，须配四端对拍回归判据）→ ②拆每 draw/每材质两段 → ③改 SSBO（根治）**。**2026-11-11 拍板**：v8 收尾顺序 = ① → 接着色材质线（`clearcoat`/`ior`/`specular` 需 +7 float，超出 6 个 spare）；③ **绑定 WebGPU 后端一起做**（`FirstInstanceLocation` 已可用、不做"小索引 cbuffer"中间形态）。实测数字（payload 58/64 floats、draw 容量 16384 非瓶颈）与 WebGPU 的 uniform/storage limits 见 `backlog.md` 同日条 —— **此处只引用不复制** |
| P-2 | 场景级材质合并（`material_switches` 有数据支撑） | `backlog.md` 2026-10-22 | 待排期 |

### B.9 托管 CI + 开源/上手基建（**最后一档**：D 拍板 CI 提上来放最后；开源/上手基建与 CI 同档）

> 用户拍板：CI 提上来放最后；GitHub Copilot 外部评审的"开发者上手 / 社区协作 / 版本发布"三块
> **与 CI 同档**（都是"交付/协作基建"，不做内核，但决定"别人能不能跑起来、能不能参与"）。
> 触发依据：外部评审"开源社区友好性 6.5 = 最短板"。

| # | 项 | 现状（2026-10-28 实况） | 目标 / 判据 |
|---|---|---|---|
| C-1 | **托管 CI** | ✅ **workflow 已落地（2026-11-05）**：`.github/workflows/ci.yml` —— 自托管 `[self-hosted, windows, x64, gpu]`，两层（CPU 单元测试五组 → `ctest -L gpu` 四端对拍），失败上传 `.dmp`。⚠️ **未实跑**（需本机 `workflow_dispatch` 验一次）；**分层（PR 轻量 / 夜间 / ASAN·UBSAN）未做** | 自托管 GPU runner（本机）→ `.github/workflows`；分层：PR 轻量 / 主分支 / 夜间 / ASAN·UBSAN。见 `roadmap_v7.md` §F 第 8 条 |
| O-1 | **开发者上手基建** | 🟡 **bootstrap ✅（2026-11-05）**：`scripts/bootstrap.ps1` —— 前置检查（VS2022 + C++ 工作负载 / `VCPKG_ROOT` / `DILIGENT_INSTALL_DIR`）→ `cmake --preset default` → 构建 → `[core]` 冒烟；缺什么报什么。**devcontainer / Dockerfile 未做**（Linux 未支持，见 §B.11） | 一键 bootstrap 脚本（Windows/Linux）+ `devcontainer.json` + Diligent 安装步骤；判据 = 新机器能"三条命令跑起来" |
| O-2 | **社区协作基建** | ✅ **已落地（2026-11-05）**：`CONTRIBUTING.md`（环境 / 构建 / 提交约定 / 文档纪律 / `.ps1` BOM 坑）、`CODE_OF_CONDUCT.md`（Contributor Covenant 2.1 精简版）、`pull_request_template.md`、`ISSUE_TEMPLATE/bug_report.md`（含 cdb 取栈指引）。**缺**：版本 / 兼容声明（并入 O-3） | `CONTRIBUTING.md` + PR/issue 模板 + `CODE_OF_CONDUCT` + 版本/兼容声明；纯模板文件，**半天可落地** |
| O-3 | **版本 / 发布策略** | 无 semver / API 稳定性承诺 / release 自动化 | `public API` 边界定义 + semver 政策 + release artifact/changelog 自动化（依赖 CI 的 release 流水线，故**排在 C-1 之后**） |

### B.10 工具类评估（主线六）

> **定位**：评估"项目该提供哪些**工具程序**"，把零散的 `asg-viewer`（U-3）、示例（H-2）、桥（H-3）
> 收口成一张"工具生态"清单。**产出是评估结论，不是代码**（对齐"评估→拍板→动手"）。
> ⚠️ 依赖约束同 U-3：动手改造要等 API 对照基准（`api_ergonomics.md` §5）。

| # | 候选工具 | 现状 | 待评估 |
|---|---|---|---|
| T-1 | **`asg-viewer` 浏览工具**（= U-3） | `model_viewer` 最接近（`-m`/`<model.gltf>`/`-q`），但定位是示例 | 升级/收敛成默认浏览工具，对标 DG `GLTFViewer` |
| T-2 | **资产转换器**（`asg-convert`：glTF↔其它格式） | 桥 `read_model` 只有读、无写 | 是否需要"转出"工具？还是只做"读入 + 库内往返" |
| T-3 | **profiler 集成** | 已接 `gpu_markers`（`InsertDebugLabel`），但本机无 RenderDoc | 是否加 RenderDoc 启动脚本 / 说明，让 markers 真正可用 |
| T-4 | 其它（shader 打包器、场景打包器等） | 无 | 按需评估，不预设 |

### B.11 Linux 支持扫描（主线七）

> **定位**：**扫描评估页**（不直接动手跨平台）。当前 Windows-only；目标是产出"离 Linux 可编还差哪几步"的
> 精确清单 + 工作量估计。它是 **Linux CI**（§B.9 C-1）与 **devcontainer**（§B.9 O-1）的前置。

| # | 扫描项 | 现状 | 待确认 |
|---|---|---|---|
| L-1 | **构建工具链** | CMake 工程 + vcpkg manifest；MSVC 专有开关（`/utf-8`、`/permissive-`、`/W4`）在 `CMakeLists.txt` 里 | 哪些开关要按编译器分支（gcc/clang 对应项） |
| L-2 | **第三方依赖** | Diligent（预编译 MSVC 产物）、vcpkg（Catch2/rapidjson/stb/assimp/glfw） | Diligent 是否有 Linux 产物；vcpkg triplet 切换 |
| L-3 | **平台相关代码** | `Window`/`WindowTraits`（GLFW?）、文件路径、DLL 加载 | 有无 `#ifdef _WIN32` 硬编码、`dllexport` 语义（`ASG_API`） |
| L-4 | **GPU 后端** | 四端可用；Linux 上 D3D11/12 不可用 | 只剩 VK/GL；门禁口径怎么在 Linux 收窄 |

## C. 融合原则（**验收口径，写死**）

每新增一个 node / asset / 形状，必须**同时回答三问**，缺一即"没做完"：

1. **asg 侧怎么表达**（哪个类 / 哪个 `create_*` / 数据放哪）；
2. **glTF 侧怎么落**（`Native` 档标准字段 / `extras` / 明确"不做"并写理由）；
3. **往返判据**（读→写→读逐字段相等，或官方校验器，或明确"派生字段不落盘"）。

## D. 依赖与前置

- L1 依赖：`build_box_shape` 的识别机制（先查清）；`create_*` 的顶点生成（`geometry_builder`）。
- L2 依赖：L2-3 的架构决策先行（变换族并存/收敛）；L2-1/L2-2 与 `Layer`/`DepthSorted` **合并设计**（透明排序已收官，真正待合并的是这两个节点类型，见 `nodes_todo_list.md` P2-2）。
- L3 依赖：真正出现"跨文件 / 延迟加载"消费者；`External` 形态重写评估（§11.3）。
