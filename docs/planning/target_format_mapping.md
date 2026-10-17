# ASG 计划项 × glTF 2.1 对应表

> **本文件定位**：把 **asg 计划要实现的能力项**（逐条）与 **glTF 2.1** 的内容做对应，回答"这件事将来用什么表达"。
>
> | 项 | 内容 |
> |---|---|
> | **计划项来源**（不改写，只引用） | `planning/capability_plan.md`（一期 §1.1~1.6 / 二期 §2 / 三期 §3 / 边界 §4 / 候选 §5）、`audit/nodes/nodes_mapping.md`（26 项 A/B/C 分类）、`audit/state/state_mapping.md`（PBR 链与缺口） |
> | **glTF 2.1 依据** | Khronos 公告《**Introducing glTF 2.1 with Complex Scenes**》（2026-06-11）+ 仓库分支 **`draft-2.1`** + `specification/2.1/`（`Specification.adoc` + `ObjectModel.adoc` + `schema/`） |
> | **⚠️ 2.1 状态** | **未正式发布**：`main` 分支仍只有 1.0/2.0；2.1 在 `draft-2.1` 开发中（2026-08-28 更新）。**语法细节可能变动** |
> | **基线** | VSG 1.1.16 ｜ 计划快照 2026-09-14 ｜ 本文件 2026-09-16 ｜ **状态列校正 2026-10-12** |
> | **⚠️ 状态列口径** | 本文件的"现状 / 状态"列是**规划时快照**，**权威源始终是 `audit/<域>/` + `CHANGELOG.md`**。2026-10-12 做了一轮**逐行校正**（把已落地项从 ⏸/❌ 改成 ✅ + 指向 `CHANGELOG` 编号）；**再发现滞后以 `CHANGELOG` 为准并回写本表** |
> | **关系** | 本文件取代 `TEMP_target_format_mapping.md`（后者保留为核对痕迹） |
> | **⚠️ 编号** | 本文件 `TF1~TF14` 为**文件内局部编号**（2026-09-16 由 `D1~D14` 改前缀：原名与总账 `decisions.md` 的 `D1~D89` **全面撞号**，其中总账 `D12` 也是 glTF 相关 ⇒ 纯歧义源）；**`TF12` 已登记为总账 `D90`**，其余仍在本文件内待决 |
> | **⚠️ 决策状态** | **2026-09-16 用户拍板：TF12 = 率先支持 glTF 2.1**（→ 总账 `decisions.md` **D90**）⇒ **§13 / §14 / §15 的相关条目以 §16 为准**（§16 = 深坑评估 + 三提案 + 双档输出形态 + 决策台账） |
>
> ## 对应等级图例
>
> | 符 | 含义 |
> |---|---|
> | **★核心** | glTF **2.1 核心**新特性/字段（标准落点） |
> | **★扩展** | glTF 已批准**扩展**（`KHR_`/`EXT_`），需开扩展 |
> | **▲晋升** | 该扩展在 **2.1 中晋升为合规必需**（不再"可选"） |
> | **○extras** | 无标准落点，只能进 `extras`（规范允许被忽略） |
> | **⏸不在2.1** | 官方明确**不在 2.1 核心**（未来能力 / 3D Tiles 领域） |
> | **—** | 与格式无关（运行时 / 宿主 / 渲染实现） |

---

## 1. 一期 · 基础设施（core / maths）

| # | 计划项（`capability_plan.md` §1.1） | glTF 2.1 对应 | 说明 |
|---|---|---|---|
| 1.1 | 对象模型 / 引用计数 / 访问者 / 内存池 | **—** | 运行时基础设施 |
| 1.2 | **数学与包围体（AABB · Sphere）加固** | **★核心 `boundingVolume`（BVH）** | 2.1 新增**节点级 `boundingVolume`**：包围 mesh / 灯 / 相机 / **整个被引用资产**；层级**空间一致**（父包住后代）；松紧由作者控制；可用于**剔除 / 相交 / 按体积触发延迟加载** ⇒ **asg 的 `dsphere`/AABB 有了标准落点**。✅ **写侧已落地（v5 G2，2026-09-16 / 09-23）**：`ComputeBounds` + 顶层 `shapes[]`（`box`）+ **几何叶子与组节点**的 `boundingVolume`（`Native` 档）；读侧**按设计不读**（派生字段，见 `gltf_read.cpp` 头注） |
| 1.3 | 对象指针安全（缓存/索引不持裸指针） | **—** | 运行时 |
| 1.4 | 能力计划与域审计规程 | **—** | 工程 |

## 2. 一期 · 场景图（nodes）

> 现状基线：`audit/nodes/nodes_mapping.md` 第一轮计数 = 已实现 **4** / A 可搬 **9** / B 重写 **8** / C 不进库 **3** / 可缓 **2**。

| # | 计划项（§1.2 + `nodes_mapping` 项） | 分类 | glTF 2.1 对应 | 说明 |
|---|---|---|---|---|
| 2.1 | **变换族补全：`Transform` / `AbsoluteTransform` / `CoordinateFrame`** | A | **★扩展 `node.matrix` / TRS**；`CoordinateFrame` **○extras** | `Transform`(TRS) 与 `MatrixTransform`(mat4) 都是标准字段；**AbsoluteTransform / CoordinateFrame 无标准对应**（2.1 未引入组合/绝对变换语义）⇒ 烘焙 或 extras |
| 2.2 | **条件可见性切换（`Switch`）** | A | **▲晋升 `KHR_node_visibility`** | 该扩展在 **2.1 中成为合规必需**，官方称"标准化节点可见性开关**直接支撑新的复杂场景特性**并改善 DCC 工作流"（确切语法待规范定稿） |
| 2.3 | **可见性剪枝（`Mask` + visitor 携带 mask）** | **✅ 机制 + 落盘均已落地（C42 / C43）** | **▲晋升 `KHR_node_visibility`**（落盘面）；**"mask 位通道 / 多视图并行"为 —** | **✅ 机制**：`Node::mask` + `Inherit::accept` 单点掩码门（两条不进 accept 的手工递归自带门）+ `Visitor::traversal_mask` / `override_mask`；**✅ 落盘**：`nodes[].extensions.KHR_node_visibility.visible`（`mask` 不含 `mask_visible` 位 ⇔ `false`；默认值不写；进 `extensionsUsed`、不进 `extensionsRequired`），判据 = **官方校验器 `numErrors=0`**（`gltf_external_validate_visibility`）+ 往返。**DAG 口径已收口**：写出器无节点缓存 ⇒ 共享节点**各产一个 node**（`Inline` 复制）⇒ 两条路径各自带"祖先是否隐藏"，与按路径剪枝一致；⚠️ 位通道无标准落点 ⇒ 其余 63 位不落盘 |
| 2.4 | **显式剔除组 / ROI（`CullGroup` / `CullNode` / `RegionOfInterest`）** | A | **★核心 `boundingVolume`**（剔除用途）；`CullNode` 的显式开关 **○extras** | 2.1 明说 `boundingVolume` 可用于**剔除**；"声明式开关"无标准字段 |
| 2.5 | **LOD（按屏幕占比/距离选子节点）** | A | **⏸不在 2.1**（LOD 明确不在核心）＋ **★核心 `boundingVolume` 作 `bound` 落点** | 官方口径：LOD / paging / streaming / availability maps 是"**建立在复杂场景之上的未来能力**"，"**已由 OGC 3D Tiles 的 glTF 扩展验证**" ⇒ **LOD 选择语义仍须自己表达**（`extras.asg.lod` / `MSFT_lod`◐），但 **`bound` 有标准落点** |
| 2.6 | **合并/批组几何（`QuadGroup` / `Bin`）** | B | **★扩展 `EXT_mesh_gpu_instancing`**；**★核心 External Assets 多实例** | 批组本身是渲染实现（—）；"同一几何多实例"在 2.1 里由 **External Assets 的实例化**承担。**现状 ❌**（未做）⇒ v6 **`V6.5`** |
| 2.7 | **几何表达收敛（`VertexDraw`/`VertexIndexDraw` ↔ `Geometry` 分离数组）** | B | **★核心 `Shapes`** ＋ `node.mesh`→`primitives` | **`Shapes`（2.1 新顶层数组）**：`box`/`sphere`/`capsule`/`cylinder`/`plane`，**取代待定的 `KHR_implicit_shapes`** ⇒ `geometry_builder::create_box` 将来可出 **shape** 而非 24 顶点 mesh（省带宽；也可构造 `boundingVolume`）。⚠️ **实核（2026-09-23）**：`boundingVolume` **只能引用 `shapes[]` 的索引**（`{shape: i, TRS}`）⇒ 两者**耦合**，做包围体必先有 `shapes`（见 §11.6）。**现状 🟡 部分**：`shapes[]` 已落地（只 `box`，`Native` 档，v5 G2）；`sphere`/`capsule`/`cylinder`/`plane` 未做；`Geometry` 仍走 mesh 分离数组（未收敛为 shape） |
| 2.8 | `PagedLOD` / `TileDatabase`（可缓，G4 触发） | 可缓 | **★核心 External Assets** ＋ **★核心 `boundingVolume`**；**⏸瓦片机制不在 2.1** | 见 §4.6 与 §3。**现状 ❌**：`boundingVolume` 写侧 ✅、External Assets ❌ ⇒ v6 **`V6.10`**；瓦片机制**仍属 3D Tiles / 消费方策略**（不做） |

## 3. 一期 · 状态与材质（state）

| # | 计划项（§1.3 + `state_mapping.md`） | 现状 | glTF 2.1 对应 | 说明 |
|---|---|---|---|---|
| 3.1 | **PBR 材质**：baseColor / metallic / roughness / normal / occlusion / emissive 贴图与 factor | ✅ **全部已落地** | **★扩展** `pbrMetallicRoughness` + `normalTexture` + `occlusionTexture` + `emissiveTexture`（`TANGENT` 属性**明确不做**） | glTF 2.0 即有；2.1 未变。**✅ 纹理容器已落地（2026-09-25，C8）**：`baseColorTexture` / `emissiveTexture` / `metallicRoughnessTexture` 的 `images`/`samplers`/`textures`（写 + 读）；三容器形态（External 旁路 PNG / Embedded 图片 data URI / Binary `bufferView`+`mimeType`）+ 按源对象与 `{source,sampler}` 去重 + PNG 编解码（库内 `io/image_codec`，stb）；判据 = 官方校验器 `numErrors=0` + 三容器**往返** ✓。**✅ 补齐（2026-10-12）**：`occlusionTexture`（+ `strength`，C60）+ `normalTexture`（+ `scale`，C62）已进材质字段 / PS / glTF 读 **写**，官方校验器两用例各一条（`gltf_external_validate_occlusion` / `_normal`）；⚠️ **`TANGENT` 属性仍不读**（TBN 取屏幕导数 `B` 路线，`planning/normal_ao.md` §3 `N1` ①） |
| 3.2 | 材质扩展：**clearcoat** / **ior** / **specular** | ❌ | **★扩展** `KHR_materials_clearcoat` / `KHR_materials_ior` / `KHR_materials_specular` | ⚠️ 现状：**F0 硬编码 0.04** ⇒ 无 ior/specular |
| 3.3 | **emissive 强度** | ✅ **已落地（2026-10-10，C52）** | **▲晋升 `KHR_materials_emissive_strength`** | `Material::emissive_strength`（默认 1.0 = 规范默认）；渲染层在取值口 `material_util.h::emissive_factor()` **CPU 侧折进系数**（shader / 顶点布局 / 槽位零改动）；写侧**默认不写** + 越界不写；官方校验器 `numErrors=0` |
| 3.4 | **纹理格式扩展（WebP）** | ✅ **读 + 写均已落地（2026-10-13，C66）** | **▲晋升 `EXT_texture_webp`** | 2.1 合规必需。⚠️ **形态 = texture 上的第二源**（`extensions.EXT_texture_webp.source` + 原 `source` 作 PNG 回退），不是"换图片格式" ⇒ 存在**体积悖论**（带回落 ⇒ 体积不降反增；不带 ⇒ 须进 `extensionsRequired`）⇒ 用「**默认 PNG + 显式开启**」化解。**依赖**：`libwebp` 入 manifest（`WebP::webp`，PRIVATE）；⚠️ 依赖计数按 `D102` 更正 = 既有 `stb`/`rapidjson`/`draco`/`meshoptimizer` 之后的**第 5 / 第 6 个**（`libwebp` / `ktx`），非"第二次破例"。落地口径见 `planning/texture_webp.md` §8：读侧**无条件**（第二源优先、坏字节**回退**核心源）、写侧 `GltfWriteOptions::image_codec` **默认 `Png`**、编码档**无损**、只进 `extensionsUsed`；判据 = `gltf_external_validate_texture_webp`（校验器**真解码** WebP 载荷）+ `[gltf]` 往返逐位 |
| 3.5 | **网格量化** | **🟡 读侧 ✅ / 写侧 ❌** | **▲晋升 `KHR_mesh_quantization`** | 2.1 合规必需 ⇒ 省带宽。**读侧已支持（2026-10-10，C57）**：`BYTE`/`UBYTE`/`SHORT`/`USHORT` + `normalized` **反量化**（`UNSIGNED_BYTE` 索引拓宽、`VEC4` 取前三）⇒ 量化资产**读得进来**（省内存的收益读侧拿不到）；**写侧未做**（无消费者）⇒ v6 **`V6.8` ③** |
| 3.6 | 纹理压缩（KTX2 / Basis） | ✅ **读 + 写均已落地（2026-10-13，C67）** | **★扩展 `KHR_texture_basisu`** | 未晋升（2.1 未列）。归属 = **`D102`**（判据 2026-10-16 修订为「本体能否承载」⇒ 归库）。形态与 `EXT_texture_webp` **同构**（texture 上的第二源 + 原 `source` 作 PNG 回退），⚠️ 但**允许"无回退"形态**（核心 `source` 省略 + 进 `extensionsRequired`）⇒ 读侧"支持它"= 必须认得那种形态，否则该文件被整份拒读。硬约束 = **宽高必须是 4 的倍数**（写侧 fail-closed）+ DFD 色彩空间按**材质槽**（色彩 `BT709+SRGB` / 非色彩 `UNSPECIFIED+LINEAR`）。编码档 = **UASTC + Zstd（有损）** ⇒ 判据只能是"尺寸 + 容差"（实测往返逐通道偏差 1/255）。**零新增依赖**（`ktx` 已在位，无需 `basisu` 端口）。评估页 = `planning/texture_basisu.md`；⚠️ **不进 `external` 门禁**（官方校验器不真解码 KTX2 ⇒ 合规自断言靠 libktx 的 `CHECK_GLTF_BASISU`） |
| 3.7 | **半透明：alpha 混合 + 排序键由消费方** | ✅ **MASK + BLEND 均已落地** | **★扩展 `alphaMode`（OPAQUE/MASK/BLEND）+ `alphaCutoff`**；**排序 —** | ✅ **MASK（2026-10-09，C50）**：`alphaMode`/`alphaCutoff` 进 `Material`、折入顶点/per-draw 槽、PS `clip`/GL `discard`、glTF 读写 + 官方校验器 + 桥读 assimp。✅ **BLEND（2026-10-10，C51）**：PS 输出真 alpha + **PSO `BlendDesc` 维度**（开混合 + 关深度写）+ 透明队列**远→近排序**；**排序键由库内自算**（非消费方提供，`alpha_blending.md` §5 `A2` ③）。⚠️ **残留边界**：双面透明需两次绘制（未做）。
| 3.8 | **灯光可放置（`Light : Node`）** | ✅ 已落地 | **★扩展 `KHR_lights_punctual`** | **结构同构**：该扩展就是"灯挂 node 上" ⇒ 与 asg `Light : Node` 天然对齐。**✅ 已落地（2026-09-23，写 + 读）**：灯资源落根级 `extensions.KHR_lights_punctual.lights[]`、节点只放索引 —— 正是"灯挂 node 上" |
| 3.9 | **光照扩展：点/聚光 + 多光源** | ✅ 上限 4/8/4 | **★扩展 `KHR_lights_punctual`**（`directional`/`point`+`range`/`spot`+内外锥角） | 字段级几乎一一对应。**✅ 已落地（2026-09-23）**：三型 + `color`/`intensity` + spot 内外锥角（**半角，无换算**）；⚠️ `range` **不写**（asg 的灯无该字段 ⇒ 省略 = 无截断，与引擎行为一致）；取整域外参数 ⇒ 跳过 + warn（不产非法产物） |
| 3.10 | **环境光 + 环境图（IBL）** | **🟡 渲染 ✅ / 落盘 ❌** | **○extras**（2.1 核心无 ambient；`KHR_lights_punctual` 也无） | 环境图随 `AmbientLight` 携带是 **asg 扩展** ⇒ 只能 extras（另有提案分支 `KHR_lights_environment`，**未批准**）。**导出侧现状（截至 2026-10-12 仍如此）**：**跳过 + warn**（`gltf.cpp:1019-1022` 明写"`AmbientLight` 及其环境图无标准落点"）。**纹理落点已就绪（2026-09-25，C8）**：`images` 的三种承载（外部文件 / 图片 data URI / `bufferView`）与 PNG 编解码已落地并有往返判据 ⇒ 环境图落 extras **不再被"没有图片落点"阻塞** ✓；剩余待定项是 **2.1 `files` / `Packaged`** 与"大资产是否随 extras 内联"的取舍 ✓ |
| 3.11 | 材质参数带宽（GL 折入成本 1 标量=+16B/顶点） | ⚠️ 约束 | **—** | 渲染实现 |
| 3.12 | 阴影（`ShadowSettings`/`SoftShadows`，VSG 有） | ❌ **未做** | **—**（glTF 核心无阴影） | 渲染期概念 ⇒ v6 **`V6.6`**（有向光阴影起步）。前置 ~~绕序确认 + 单面剔除~~ ✅ **已落地（v4 收官 + GL 单面变体 PS）** ⇒ 本项不再被阻塞；✅ **"剔除生效"的判别用例已补齐（2026-10-14，`C88`）**：`scene_diff` 的 `backface` 场景（**开放面片 A/B**）+ `gpu_backface_diff` / `gpu_backface_identity`（元断言）—— 此前封闭体上剔除前后**逐位相同**、四端同时静默失效也全绿 |

## 4. 一期 · io / 序列化 / 资产（**核心章节**）

| # | 计划项（§1.4） | glTF 2.1 对应 | 说明 |
|---|---|---|---|
| 4.1 | **域真迁移（`io`/`nodes` 逐族"必搬/可缓"）** | **—**（但 2.1 改变"该搬什么"的判断） | ✅ **"文件级自足"已闭合**（原记为**第一缺口**）：`io::ReaderWriter` 插件机制 + **`GltfReaderWriter`** 落地（`read.cpp` / `write.cpp` / `reader_writer.cpp` / `gltf_reader_writer.cpp`），`asg::read()` / `asg::write()` 有插件可派发；`Ascii/BinaryInput/Output` 亦已就位。⚠️ 剩余：`io`/`nodes` 的**逐族真迁移**（G3/G4 范围，v6 `§B.4` 未排期） |
| 4.2 | **JSON 读写（配置与元数据的通用载体）** | **★核心**（glTF 本身即 JSON + **`files` 数组 `mimeType` 必填**，可为元数据 schema 文件提供标准位置） | ✅ **底层已就位（2026-09-22，D94）**：JSON 层用 **`rapidjson`**（`io/extras.h` 的 `extras` 通道即其消费者）⇒ 与 `backlog.md`「配置统一 JSON 化」（v6 **`V6.16`**）共用同一层 |
| 4.3 | 内存流 / 逐行读 / 文本读写 | **—** | 工具（`io/stream.h` 已有流抽象；逐行读**未做**） |
| 4.4 | **异步分页加载（不阻塞主循环）** | **★核心 External Assets（声明式 + **可延迟加载**）** ＋ **★核心 `boundingVolume`（按体积触发延迟加载）** | **这是 2.1 对你最直接的价值**：异步加载的"触发语义"与"外部引用"都进了核心 |
| 4.5 | **瓦片机制（切片/索引/合并）** | **⏸不在 2.1** | 官方定性为"复杂场景之上的未来能力"，**已由 3D Tiles 验证** ⇒ 仍归 3D Tiles / 消费方策略 |
| 4.6 | **glTF 资产读写两侧对齐（读已具备；写侧待定）** | **★★★ 本表主线** | 见 §11 / §12 |
| 4.7 | `External`（外链容器，core 已实现） | **★核心 External Assets + Unified File References** | `External` 的"外链 + ID 区间"机制在 2.1 里对应 **`files` 数组 + External Assets** |

## 5. 一期 · 后端 / 桥接层（backend）

| # | 计划项（§1.5） | glTF 2.1 对应 | 说明 |
|---|---|---|---|
| 5.1 | 资源上行线程安全 + 驻留预算/回收 | **—** | 运行时。**现状 ❌**：`src/backend/` **零 mutex**、上传首帧一次性、缓存键存裸指针 ⇒ v6 **`V6.3`** |
| 5.2 | **实例化绘制（同几何多实例一次提交）** | **★扩展 `EXT_mesh_gpu_instancing`**；**★核心 External Assets（多实例）** | 2.1 的 External Assets 明说"同一资产可实例化任意多次（1000 实例只加载一次）"。**现状 ❌** ⇒ v6 **`V6.5`**（先评估：会加 PSO/绘制维度） |
| 5.3 | 天空盒（`Texture2DArray` + slice） | **○extras** / 未批准提案 `KHR_lights_environment` | glTF 核心无环境/cubemap。✅ **引擎侧已落地**（IBL 三件套 + 等距柱状环境图 + 程序化天空，v5 G3 / D89）；**落盘 ❌**（同 §3.10） |
| 5.4 | 抗锯齿（`sample_count` 留口） | **—** | 渲染设置。**现状 ❌**（`SampleCount` 恒 1）⇒ v6 **`V6.4`**（先评估：动对拍读回口径） |
| 5.5 | 阴影（有向光阴影贴图起步） | **—** | 渲染期 ⇒ v6 **`V6.6`**（现状 ❌） |
| 5.6 | **多视口 / 多相机** | **★扩展 `cameras[]`**（多相机可）；**⚠️ Multiple Scenes 已弃用** | 2.1 **正式弃用多场景**（一个文件至多一个场景）⇒ **"多 View"不能靠 `scenes[]` 表达**；需 多文件（External Assets 组合）/ extras / 运行时。**现状 🟡**：`cameras[]` + `node.camera` 读写已落地（相机节点）；**多 View 仍属运行时** |

## 6. 一期 · 工程 / 发布

| # | 计划项（§1.6） | glTF 2.1 对应 |
|---|---|---|
| 6.1 | 消费方三坑固化（`/utf-8` / DLL 整目录 / `MAP_IMPORTED_CONFIG`） | **—** |
| 6.2 | 迁移许可合规（VSG MIT 声明 + 逐文件标注） | **—**（⚠️ glTF 2.1 是从 2.0 **向后兼容**修订，不涉许可） |
| 6.3 | `LICENSE` + 四仓 README + 清理 | **—** |

## 7. 二期 —— 宿主集成（G3）

| # | 计划项（§2） | glTF 2.1 对应 |
|---|---|---|
| 7.1 | 探针 P-a（外部上下文下四端建渲染目标） | **—** |
| 7.2 | 平台窗口后端接口（宿主传原生句柄） | **—** |
| 7.3 | 库不依赖 GLFW | **—** |
| 7.4 | 窗口缩放两项缺陷 | **—** |
| 7.5 | ImGui 集成示例 | **—** |
| 7.6 | Qt5 集成示例 | **—** |
| 7.7 | **应用抽象收口（配置来源/合成/注入 + 主循环样板）** | **—**（但**配置 JSON** 与 glTF 的 JSON 可共用底层；`roadmap_v5.md` **MD10** 的"机器可读契约"可参照 2.1 的 **`ObjectModel.adoc` + `schema/`** 样板） |

## 8. 三期 —— 远期与开源（G4 + G5）

| # | 计划项（§3） | glTF 2.1 对应 | 说明 |
|---|---|---|---|
| 8.1 | **GIS 引擎规划：分页瓦片体系（分页 LOD / 瓦片库 / 图层 / 调度）** | **⏸不在 2.1** | 官方明确：需要 3D 流式者"**以复杂场景为基础**构建（空间划分 / 可用性映射 / LOD 与质量指标 / 流式提示）"，且"**已由 OGC 3D Tiles 的 glTF 扩展验证**" ⇒ **归宿仍是 3D Tiles**；2.1 提供其**可依赖的核心基础** |
| 8.2 | 模型查看器规划（`examples/model_viewer` 正式化） | **—** | — |
| 8.3 | **LLM Agent 机器可读契约（可枚举可写字段 + 单一真源）** | **★核心样板：`ObjectModel.adoc` + `schema/`（规范第 5 章与附录 A 由 JSON Schema 自动生成）** | 2.1 草案仓库里**真有** `specification/2.1/ObjectModel.adoc` 与 `schema/` ⇒ **"schema 驱动的单一真源"正是你要的那个样板的现成范例** |
| 8.4 | 四库拆分 + 总集 + 发布 | **—** | 见 §13 时序 |
| 8.5 | CI（Win+Linux；GPU 组不上托管 CI） | **—** | — |
| 8.6 | 陌生人判据实测 | **—** | — |
| 8.7 | IBL 已落地；后处理链待触发 | **—** | — |
| 8.8 | **WebGPU 后端评估（待触发）** | **—**（但 Web 端 glTF/3D Tiles 生态现成） | — |

## 9. 边界项（不做 / 待触发）与 glTF 2.1

| 边界项（§4） | glTF 2.1 |
|---|---|
| VSG 式状态组 / 渲染图（**不做**） | **—** |
| **视锥剔除 / 四叉树 / LOD 选择规则 / 瓦片金字塔 = 消费方策略（不做）** | **口径不变** ✅ —— 2.1 **仍不提供**任何 LOD/瓦片**策略**（只提供 `boundingVolume` 这类**机制**） |
| bindless / descriptor indexing（**不做**） | **—** |
| 契约轨额外纹理扩展（**不做**） | **—** |
| shader 热重载（**关闭**） | **—** |
| 命令图（**不恢复**） | **—** |
| 文本渲染（**独立层**） | **—**（glTF 核心无文本） |
| 粒子系统（**独立层**） | **—** |
| 逐 draw 任意光栅状态（**待触发**） | **—** |
| 槽位通道容量无界化（**待触发**） | **—** |
| 中文路径（**随手项**） | **—** |
| **动态场景分级 A/B/C（待触发）** | 与 2.1 的 **External Assets 多实例** / 未来动画相关（部分间接） |
| Android（**范围外**） | **—** |
| GL 端已知边界（事实，非计划） | **—** |

## 10. 候选 / 待定（§5）

| 候选 | glTF 2.1 对应 |
|---|---|
| `CommandRecorder` 独立抽象 | **—** |
| `ShaderSet` / 变体抽象 | **—** |
| `PSOCache` 独立化 | **—** |
| 遮挡剔除（硬件 Query） | **★核心 `boundingVolume`**（相交/剔除用途，可作输入之一） |
| 调试工具集成（RenderDoc / Tracy） | **—** |
| **动画 / 蒙皮 / 动画混合** | **★扩展 `animations` / `skins` / morph `targets`**（glTF 2.0 即有，**2.1 未变**）⇒ 这是 asg 与 glTF 之间**最大的功能缺口**（asg 目前零动画）。**现状 ❌ 零支持**（`gltf_read.cpp` 对 `animations`/`skins`/`JOINTS_0`/`WEIGHTS_0`/`targets` **零命中** ⇒ 带动画的资产只能渲出**静止绑定姿态**）。**未排期**（v6 无此项，需**单独拍板** —— 是里程碑级工程量，且与"静态场景图"定位有张力） |

---

## 11. glTF 2.1 新增清单（对照你的计划：哪些是"2.1 有、你计划里没有"）

> 这些是 **2.1 提供、而你的计划文档尚未登记**的东西 —— 它们**正好覆盖你前几轮纠结的痛点**。

| # | 2.1 特性 | 对应的 asg 计划缺口 | 建议 |
|---|---|---|---|
| 11.1 | **External Assets**（场景层级**声明式引用 + 实例化其它 glTF**；N 实例只加载一次；**可延迟加载**；禁循环引用；**前身 glTFX**） | `PagedLOD` / `External` 外链 / "跨文件引用做不到" | **★ 优先评估**：这是**标准的外部引用 + 延迟加载**，可替代自研 extras 约定 |
| 11.2 | **Packaging External Assets**（外部 glTF 以 **bufferView 内嵌**，`files` 作**虚拟文件系统**；自包含单文件；**未采用 ZIP / 多 chunk GLB**） | "自包含包 / 资产分发" | ★ 分发形态考虑 |
| 11.3 | **Unified File References（顶层 `files` 数组）**（任意文件类型 + `mimeType` 必填；工具只需查 **3 个位置**） | `External` 的"外链表" | ★ 简化导出/导入实现。⚠️ **形态未必一致（2026-09-18 查证）**：asg `External` 现形态 = 「主文件写 **ID 区间** + 外文件写本体」的**双文件往返**；2.1 = 「**顶层 `files` 数组 + 引用**」⇒ 落地时这段机制**很可能重写**，不是"加个字段即可"。且 `External` 目前**零消费者**（作用与现状见 `audit/core/core_different.md` 族 7）⇒ **A4 建议推迟到本档 A 阶段**（`planning/auxiliary_split.md` §5） |
| 11.4 | **UID（唯一标识符）**（文件内唯一，不得与任何 `uid` **或 `name`** 冲突；`name` 可作回退） | `Metadata` key 空间 / 对象身份（原写 `Auxiliary`） | ★ 给对象稳定句柄 ⇒ **外部引用的基石**。⚠️ **更正（2026-09-22 实核）**：**draft-2.1 查不到 `uid`** —— 已核七处（`node` / `glTFChildOfRootProperty` / `glTFProperty` / 根 `glTF` / `externalAsset` / `file` 六个 schema + **`ObjectModel.adoc` 全文**）**零命中**；其对象模型明说指针是"**数组下标式索引**……**不具备 UID 的唯一性/稳定性含义**" ⇒ 2.1 的外部引用（`files` / `externalAssets` / node.`externalAsset`）**全是索引**，**没有稳定身份机制**。⇒ **PLAN 改自带身份**：`Asset` 持 **UUIDv7**（16 B，用户拍板），落盘走 `extras` —— 口径见 `planning/gltf_export_modes.md` **§7.1**。**未核**：`asset.schema.json` / `shape.schema.json` / `Specification.adoc` 正文。✅ **已落地**：`core/asset.h` 的 UUIDv7（`extras._asg_uuid`，读侧取出后移除，往返判据覆盖） |
| 11.5 | **Shapes（隐式形状）**：box / sphere / capsule / cylinder / plane（**取代 `KHR_implicit_shapes`**） | `geometry_builder::create_box` | ★ 省带宽的几何表达。🟡 **已落地一半**（v5 G2）：顶层 `shapes[]` + `type:"box"` 已产出（`Native` 档，按尺寸三元组去重）；**`sphere`/`capsule`/`cylinder`/`plane` 未做**（box 已够表达 AABB） |
| 11.6 | **BVH `boundingVolume`（节点属性）**（包围任意内容；层级空间一致；**剔除 / 相交 / 按体积触发延迟加载**） | ~~**缺 `ComputeBounds`**~~；LOD 的 `bound` | ✅ **已落地（v5 G2：2026-09-16 `ComputeBounds` + 09-23 `shapes[]`/`boundingVolume`）**：几何叶子取局部 AABB、**组节点取子树盒并集**（"父包住后代"由构造保证）；某轴尺寸 0 的平面子树 ⇒ 跳过 + warn。⚠️ 形态实核（2026-09-23）仍有效：`node.boundingVolume` **不含几何**，只 `{shape 索引, TRS}` ⇒ **与 §2.7 的 `Shapes` 耦合**。**读侧不读回**（派生字段）。⚠️ 剩余：**延迟加载 / 剔除的消费者**（机制就位、**无消费者**） |
| 11.7 | **Thumbnails**（内嵌/外链缩略图，无需 3D 引擎即可显示） | 资产库/浏览器 | 低优先（未做） |
| 11.8 | **64-bit GLB（binary format **v3**）**（4 GiB → **8 EiB**；**v2 保留**，导入器**必须同时支持 v2+v3**；v3 预留 chunk-encoding 字段） | 大场景/点云"必须分页"的紧迫性 | ★ 弱化分页刚需；⚠️ **写出器须能出 v2** 保最大兼容。**现状**：**GLB v2 读写 ✅**（`Compat`/`Native` 双档）；**v3 未做且显式拒绝** ⇒ v6 **`V6.10`** |
| 11.9 | **`KHR_node_visibility` 晋升合规必需**（扩展本体 = **Ratified**，2026-10-08 联网核实） | `Switch` / `Mask` 可见性剪枝（机制 ✅ C42） | ✅ **已全部落地（2026-09-22，C43）**：写出 / 读入 `nodes[].extensions.KHR_node_visibility.visible`（默认 `true` 不写；进 `extensionsUsed`、**不进** `extensionsRequired`），判据 = 官方校验器（`gltf_external_validate_visibility`）+ 往返。⚠️ 位通道（其余 63 位）无标准落点 ⇒ 不落盘 |
| 11.10 | **`KHR_materials_emissive_strength` 晋升合规必需** | ~~`audit/state`：emissive **仅 RGB**~~ ⇒ ✅ **已落地（2026-10-10，C52）** | ★ 优先 |
| 11.11 | **`KHR_mesh_quantization` 晋升合规必需** | **读侧已支持**（2026-10-10，C57）：`BYTE`/`SHORT` 系分量 + `normalized` **反量化**（`V6.11` **G8**）⇒ 量化资产能读进来（省内存的收益读侧拿不到）；**写侧未做**（无消费者） | ★ 省带宽 |
| 11.12 | **`EXT_texture_webp` 晋升合规必需** | ⏸ **评估页已出**（2026-10-10，C53 = `planning/texture_webp.md`；规范形态已联网核实 = Ratified） | ★ 纹理格式（待拍板 `W1`/`W2`） |
| 11.13 | **Non-Sequential Attributes**（TEXCOORD/COLOR 可非连续、可任意起始索引） | 多套 UV 表达 | 一般。**现状 ❌**（未支持 ⇒ 归 `V6.11` 余项；第二套 UV `TEXCOORD_1` 亦未读） |
| 11.14 | **Accessor 新组件类型**（`SIGNED_INT`/`DOUBLE`/`HALF_FLOAT`/`INT64`/`UINT64`） | 高精度/GIS/科学可视化 | 一般。**现状 ❌** 这些分量 ⇒ **warn + 跳过**（fail-closed）；已支持 `BYTE`/`UBYTE`/`SHORT`/`USHORT`/`FLOAT`（含 `normalized` 反量化，C57） |
| 11.15 | **`KHR_texture_transform`**（2.0 期 **Ratified** 扩展，非 2.1 新增；**真实资产已用**：ToyCar `Fabric` 的 base color `scale:[3,3]`） | 读侧缺口 **G3**（`V6.11`）；`f.uv` 契约语义（"原始 UV"） | ⏸ **评估页已出**（2026-10-10，C56 = `planning/texture_transform.md`；规范形态已联网核实）—— 三条路线**全部碰 T1 冻结面或两端语义** ⇒ 待拍板 `TT1`~`TT4`，**推荐 A（两端折进顶点 UV）+ 只读不做写** |

**⚠️ 2.1 的弃用项（会影响既有设计）**

| 项 | 内容 | 影响 |
|---|---|---|
| **Multiple Scenes 正式弃用** | 一个 glTF 文件**至多一个场景**（2.0 从未定义如何同时使用多个场景）。**非破坏**：旧文件仍合法，导入器应继续按 2.0 处理多场景；只是**不建议新内容依赖** | 若曾打算用 `scenes[]` 表达"多 View" ⇒ **要改设计**（改用多文件组合 / extras / 运行时） |

---

## 12. 【结论】私有 `extras` 面积测算：哪些终于有标准落点

| 原先只能进 `extras` 的东西 | glTF 2.1 之后 | 等级 |
|---|---|---|
| **对象引用（`$ref`）** | **External Assets + `files`**（⚠️ 身份用 PLAN 自持 UUIDv7：2.1 **无** `uid`） | ★核心 |
| **外链资产（分页/共享）** | **External Assets（声明式 + 延迟加载）** | ★核心 |
| **包围体（`bound`）** | **`boundingVolume`（BVH）** | ★核心 |
| **可见性开关** | **`KHR_node_visibility`（合规必需）** | ▲晋升 |
| **隐式几何（box/sphere…）** | **`Shapes`** | ★核心 |
| **外部依赖统一出口** | **`files` 数组** | ★核心 |
| ~~**对象稳定身份**~~ | ❌ **2.1 无 `uid`（2026-09-22 实核，见 §11.4）** ⇒ PLAN **自持 UUIDv7** 走 `extras`（D95，已落地） | ○extras |
| LOD 的**层序与阈值语义** | **仍无标准落点** | ○extras |
| `AmbientLight` + 环境图 | **仍无**（提案 `KHR_lights_environment` 未批准） | ○extras |
| `View` 结构（相机绑定/多视图） | **仍无**（且多场景已弃用） | ○extras |
| asg 自定义 `Object` 子类 / 观察者关系 | **仍无** | ○extras |
| 渲染设置 / 宿主配置（`Options`/`WindowTraits`） | **仍无**（应走自有 config JSON） | — |

⇒ **净效果**：上表**前六行**（外部引用 / 外链资产 / 包围体 / 可见性开关 / 隐式几何 / 外部依赖统一出口）从"私有 extras"升级为**标准字段** ⇒ **私有契约面积显著缩小 ⇒ 离"自造格式"更远**。
⚠️ **第七行"对象稳定身份"例外**：2.1 **没有 `uid`**（§11.4 实核）⇒ 该项**仍留 `extras`**（PLAN 自持 UUIDv7，D95）；LOD 阈值 / ambient+环境图 / View 结构 / 自定义类型同样仍留 extras（表末四行）。

---

## 13. 决策影响（对 `TEMP_target_format_mapping.md` §5 的修订）

| 原决策 | 2.1 之后 |
|---|---|
| ~~**TF1** glTF 实现放哪 + 自研/三方~~ | ❌ **已作废（2026-09-22）**：原写"库内 + 自研（零依赖）"⇒ **用户拍板改用 `rapidjson`**，见总账 **D94**（JSON 层用三方库；glTF 的结构/缓冲/双档发射仍自研）。**保留理由原文**供追溯："自研才能及时跟上 2.1 的新字段"——**现行口径**：2.1 新字段的适配发生在**我们自己的发射器**（结构层），JSON 语法层交给库 ✓ |
| **TF5** PagedLOD 何时做 | **修订**：2.1 已给"**声明式外部引用 + 延迟加载 + 体积触发**"⇒ **PagedLOD 的基础可先对齐 2.1**，不必等 3D Tiles |
| **TF6** 3D Tiles 何时做 | **修订**：官方明确 2.1 与 3D Tiles **互补**；3D Tiles 仍负责**空间划分 / availability maps / LOD 质量指标**（2.1 明说"在其上构建"）⇒ 触发条件不变，但**优先级可下调**（先吃 2.1 的基础） |
| **TF7** `extras` 契约 | **大幅简化**：`$ref`→`files`+UID；`bound`→`boundingVolume`；可见性→`KHR_node_visibility`；**extras 只留真正无标准落点的**（LOD 阈值、ambient+环境图、View 结构、自定义类型、观察者） |
| **TF11** `Mask` 剪枝 | ✅ **已落地**（机制 C42 + 落盘 C43，2026-09-22）：`KHR_node_visibility` 是 2.1 **合规必需** ⇒ 已按此实现（见 §11.9） |
| **新增 TF12** | **何时对齐 2.1** —— 选项：① 只出 2.0（今天即可被 Blender/Cesium 读）② **2.0 为主 + 2.1 落点预留**（**建议**）③ 直接 2.1（激进）—— ❌ **本条已作废**：用户拍板**直接 2.1**（见 §16.4 / 总账 `D90`） |
| **新增 TF13** | **是否采用 External Assets 取代自研外链约定**（建议：采用；`External` 机制与之对齐） |
| **新增 TF14** | **`ComputeBounds` 正式化优先级**（建议上调至最前：同时服务 LOD / 延迟加载 / 剔除）—— ✅ **已落地（2026-09-16）**，`boundingVolume` 写侧随之完成（见 §11.6） |

---

## 14. 时序与风险（必须计入决策）

| # | 风险 | 内容 |
|---|---|---|
| 1 | **2.1 未发布** | `main` 只有 1.0/2.0；2.1 在 `draft-2.1`（2026-08-28 更新），规范/schema 在 GitHub issue 上公开开发 ⇒ **语法可能变** |
| 2 | **工具链未跟进** | Blender 的 glTF I/O 是否支持 2.1（External Assets / BVH / UID）**未知**；Cesium / 3D Tiles 与之对齐**未宣布** ⇒ **今天写 2.1 资产 ≈ 无人能读** |
| 3 | **双支持义务** | GLB **v2 必须保留**（导入器要同时收 v2+v3）⇒ 写出器需能出 v2 以求最大兼容 |
| 4 | **LOD 仍缺席** | **LOD 选择策略仍须自己做**（库给机制、策略属消费方 —— 口径不变）；2.1 只给了它依赖的 `boundingVolume` 与外部引用 |
| 5 | **多场景弃用** | 若已有"多 View = 多场景"的设想 ⇒ 需重新设计 |
| 6 | **法条/许可** | 2.1 是 2.0 的**向后兼容**修订；`main` 分支规范目录仍是 2.0 ⇒ **不涉许可变更** |

---

## 15. 建议的落地顺序（修订版）

| # | 事项 | 变化 |
|---|---|---|
| 1 | **文件级 `ReaderWriter`** | ✅ **已完成**（`io::ReaderWriter` 插件机制 + `GltfReaderWriter`；原"第一缺口"已闭合，见 §4.1） |
| 2 | **`GltfWriter` / `GltfReader`** | ✅ **已完成**（2026-09；**双档** `Compat` 2.0 / `Native` 2.1，非"先出 2.0 再预留"—— 随 §16.4 / `D90` 修订） |
| 3 | ✅ **`ComputeBounds` 已落地**（2026-09-16） | 已完成：2.1 `boundingVolume` 的标准落点已就位（LOD / 延迟加载 / 剔除的公共前置）⇒ **写侧已于 09-23 补齐**（§11.6） |
| 4 | **`LOD` 节点 + 遍历选择机制**（照 VSG 语义；`bound` 对齐 `boundingVolume`） | **未做**（口径不变：LOD **选择策略属消费方**；`range` 三件由 `boundingVolume` 承载） |
| 5 | **`KHR_node_visibility`（`Mask`/`Switch`）** | ✅ **已完成**（C42 机制 + C43 落盘） |
| 6 | **评估 External Assets 替代自研外链**（与 `External` 对齐） | **未做** ⇒ v6 **`V6.10`**（含 `Packaged` / GLB v3） |
| 7 | `PagedLOD` + 异步加载器 | **可提前**（基础已在 2.1）；**未做**，且瓦片机制仍属消费方/3D Tiles |
| 8 | `TilesetWriter`（3D Tiles 直译） | **可后置**（触发式） |
| 9 | Animation / Skin | **独立排期**（glTF 侧完整；**未排期**，需单独拍板 —— 见 §10 末行） |

---

## 16. 深坑评估 × 三提案 × TF12 拍板（2026-09-16 补录）

> **本节为最新结论，与 §13/§14/§15 冲突时以本节为准。**

### 16.1 三条"绝对无法绕过"的深坑（评估结论）

| # | 深坑 | 为什么绕不过 | 三提案落地后 |
|---|---|---|---|
| **1** | **引用粒度 = 文件**（2.1 External Assets 只引用"**其它 glTF 文件**"；官方**明确没有**"节点到节点引用"） | 是"引用模型"的根本设计（文件级 + 类型图内索引），不是缺字段 | **元数据侧消失**（提案 1）；真需共享的子树切文件（提案 2） |
| **2** | **node 层次是"严格树"不能多父**（规范不变量：*no node may be a direct or indirect descendant of more than one node*） | 规范不变量；asg `Group` 允许共享 ⇒ 文件内共享节点**无法表达** | **文件级共享 + 实例化**（提案 2）；且"共享几何"用 **mesh 多引用**即可，多数情形无需切文件 |
| **3** | **LOD 选择语义永远不在格式内**（官方：LOD/paging/streaming/availability maps 是"复杂场景之上的未来能力"，已由 3D Tiles 验证） | 官方明确不在 2.1；且**符合本仓库口径**（库给机制、不给策略） | **extras 字段对齐 3D Tiles**（提案 3）⇒ 将来直译；`bound` 已可用 `boundingVolume` |

**另有两条"绕不过但不该绕"**（不算坑）：**任意自定义 `Object` 子类无原生位置**（只能 extras / 切文件）；**运行时与宿主语义不进 glTF**（`View`/`Viewer`/窗口/光栅状态；且 **Multiple Scenes 已弃用**）。

### 16.2 三提案评估

#### 16.2.1 提案 1：`Auxiliary` 只挂 `Value`（规范类型 + 可 JSON 化）—— ✅ **正解，收益最大**

> **2026-09-18 更新**：此处的"元数据容器"即现 **`Metadata`**（`core/metadata.h`）；原 `Auxiliary` 已删元数据职责并**改名 `ObserverHook`**（D92 / M1~M3）。**本条以下凡写"`Auxiliary`"者，均指该容器（现 `Metadata`）**。

**依据**：JSON 原生类型只有 number/string/bool/array/object/null；`Value<int|float|double|bool|string|vec2/3/4|mat4|quat|blob>` **全部可无损映射**。一旦元数据无 Object 引用：**不需要 ID 表 / External Assets / UID 来解析元数据**；**环引用来源消失**（这恰是提案 2 的前置）；顺带缓解 `Auxiliary::compare` 的指针问题。

**必须补的三条约束**

| # | 约束 | 理由 |
|---|---|---|
| ✅ **1（M4 已落）** | **类型显式带标签 `kind`**（如 `{"k":"vec3","v":[1,2,3]}`） | JSON 无法区分 `int`/`float`、`vec3`/`array`；**靠形状推断必脆**。**已实施**：`ValueKindTraits<T>`（`SCALAR/INT32`、`VEC3/FLOAT32`、`STRING`…，EXT_structural_metadata 风格）+ `Metadata::kind(key)`；`kind` **显式写入流**且读回做一致性校验 |
| ⏸ **2（已拍板推迟）** | **给 `External` 正式字段** | ⚠️ **更正（2026-09-17）**：`External` **在 asg 侧零调用点**（仅 `external.h:11` 的 VSG 原注释）；唯一真实的 Object 值消费者曾是 `Data::set_mipmap_layout`（挂 `MipmapLayout`）⇒ **该类型已于 2026-09-18 整件删除**（`decisions.md` D92，零消费者）⇒ **收窄已无前置阻塞**；`External` 升正式字段为**顺手项**（`planning/auxiliary_split.md` **A4**）。**⏸ 2026-09-18 追加**：A4 已拍板**推迟到 D90 档 A** —— 现值域收窄**确实断了它的挂载路**（VSG 用法 = `scene->set_object("external", external)`），但 asg 现形态（主文件写**区间** + 外文件写本体）与 2.1 的「顶层 `files` 数组」**未必一致** ⇒ 很可能**重写**；作用/现状见 `audit/core/core_different.md` 族 7 新增两条 |
| ✅ **3（M4 已落）** | **留扩展位 `kind="json"`** | 自定义 T（bridge source info 等）由 T 自己 `to_json/from_json`；既保可映射又不憋死上层。**已实施**：特化 `asg::ValueKindTraits<T>` 返回 `"JSON"` 即入值域（`metadata_test.cpp` 有实测用例） |

**⚠️ 不得伤到的既有职责**：`Auxiliary` 现为**两职责合一**（`auxiliary.h:19-28` 明写）：① 元数据容器（← 本提案改造对象）② **观察者断链钩子**（`observer_ptr` 弱引用**全靠它**）⇒ **改造时职责必须拆开**，元数据可落盘、断链钩子留运行时。

**🎁 更标准的参照**：**`EXT_structural_metadata`** —— **已批准的 Khronos 多厂商扩展**（Cesium 系推动，3d-tiles-tools 已实现）：*"a glTF 2.0 extension that allows storing **structured metadata**"*，提供 **schema（classes/properties/类型）+ property tables + property textures**。⇒ 提案 1 的类型系统**可直接参照它**（比自定 `kind` 枚举更有依据、生态更认）；⚠️ 但它是面向 **feature metadata**（逐要素/逐顶点、二进制按 ID 索引）⇒ 装 per-object 小量元数据**可能过重** ⇒ **建议照其类型系统，不必全盘采用其存储形态**。

#### 16.2.2 提案 2：引用 > 1 的节点单独切 GLB —— ✅ **正解，正是 2.1 External Assets 的官方用法**

**依据**：2.1 原文 *"…**同一资产可实例化任意多次（1000 个实例只加载一次）**"*。

**必须补的四点**

| # | 要点 | 说明 |
|---|---|---|
| 1 | **"引用 > 1"用入度（in-degree）统计** | 写出时遍历统计**从根可达的父边数**；⚠️ **不是 `refcount`**（含父指针/临时引用会误判） |
| 2 | **⚠️ 必须配 Packaging，否则文件数爆炸** | 一个场景几百个共享子树 ⇒ 几百个 `.glb`；2.1 的 **Packaging External Assets**（`files` 数组 + **bufferView 内嵌** = **虚拟文件系统**）正是为此 ⇒ 单文件自包含 |
| 3 | **⚠️ 环必须打破** | 2.1 **明令禁止循环引用**（External Assets 与 `files` 均禁）⇒ 切文件救不了环（提案 1 已消除主要环源） |
| 4 | **读回恢复同一性** | ⚠️ **不能用 `uid`**（2.1 **无**该字段，§11.4 实核）⇒ 用 **PLAN 自持 UUIDv7**（`extras._asg_uuid`，D95）或 extras 记账；被切处留"引用"而非复制 |

**⚠️ 省一半工作的澄清**：**共享"几何"根本不需要切文件** —— glTF 允许多个 node 引用**同一个 `mesh` 索引**。只有共享**"带变换的中间子树/Group"**才需要切。

⇒ **分层策略**：① **先做"共享 mesh 映射"**（零成本，覆盖绝大多数）→ ② **仅对"真正共享的整棵子树"才切文件 + Packaging**。

#### 16.2.3 提案 3：用 3D Tiles 的扩展声明 glTF 的 LOD —— ⚠️ **前提有误**

**必须纠正的事实**：**3D Tiles 的 LOD 机制不是 glTF 扩展** —— `geometricError` / `refine` / `boundingVolume` / implicit tiling **全在 `tileset.json` 里**，glb 只是它的 **content**。3D Tiles 是**上层格式**。
与 3D Tiles 相关的 glTF 扩展（`EXT_structural_metadata` / `EXT_mesh_features` / `EXT_instance_features`）**都是要素元数据/FID，不是 LOD**；`3DTILES_metadata` 是 3D Tiles 规范的一部分，**不是 glTF 扩展**。**唯一的"glTF 内 LOD"扩展仍是 `MSFT_lod`（Vendor 前缀，非 KHR 批准，支持面窄）**。

⇒ **"直接用 3D Tiles 的扩展声明 glTF 的 LOD" 做不到 —— 不存在该扩展。** 可行路径：

| 路径 | 做法 | 评价 |
|---|---|---|
| **(a) `extras` + 字段名对齐 3D Tiles** | `extras.asg.lod = { boundingVolume, geometricError, refine, children }` —— 字段名与语义**照抄 3D Tiles** | ✅ **推荐**：零注册成本、保真往返、**将来上 3D Tiles 是直译而非重写** |
| (b) 自注册 `EXT_pls_lod` | 走 Khronos 扩展注册 | ⚠️ 成本高、别的工具仍未实现 ⇒ 相比 (a) 只多了"名字更正式" |
| (c) 顺手写 `MSFT_lod` | `ids` + `extras.MSFT_screencoverage` | ✅ 廉价加分项（Babylon 等会真的切） |
| (d) LOD 载体直接用 3D Tiles | `tileset.json` 承载 LOD，glb 当 content | ✅ 分页/流式为主诉求时 |

⇒ **建议 (a) + (c)，需流式时上 (d)**；**关键：LOD 字段名定义成与 3D Tiles 同构** ⇒ **一份数据两种载体**。

### 16.3 三提案的组合形态（正交互补）

```
提案 1（元数据只放 Value）   ⇒ 消灭"对象引用"与"环" ⇒ 使提案 2 可行 ⇒ extras 面积骤减
提案 2（共享子树切文件+Packaging）⇒ 攻下"严格树不能多父"；依赖提案 1 消环；需**稳定身份**记同一性（⚠️ 用 PLAN 自持 UUIDv7，2.1 无 `uid`）
提案 3（LOD 字段对齐 3D Tiles）⇒ 攻下"LOD 无标准落点"；与 1/2 独立
```

⇒ **三条深坑全部从"绝对无法绕过"降级为"有明确工程路径"**。

### 16.4 【已定】TF12（→ 总账 `decisions.md` **D90**）：**率先支持 glTF 2.1**（2026-09-16 用户拍板）

**决策**：不做"2.0 为主 + 2.1 预留"，而是**直接以 glTF 2.1 为目标**。
**理由（用户）**：本项目是**长期工作**；**率先支持 2.1 全是优势**（更早适配、更早拿到语义定义权）。

**⚠️ 但有一条规范义务不能省**：2.1 规定 **GLB v2 必须保留** —— *导入器必须同时支持 v2 与 v3* ⇒ **写出器仍要能出 v2** 以求最大兼容。

⇒ **"率先支持"的正确落地 = 2.1 优先的内部模型 + 双档输出**（不是"只出 2.1"）：

| 档 | 内容 | 用途 |
|---|---|---|
| **档 A：2.1 完整**（= 代码里的 `GltfProfile::Native`，✅ 已落地部分见括号） | `files` / External Assets / Packaging / **身份 = 自持 UUIDv7 走 extras**（2.1 无 `uid`）/ `boundingVolume`（✅）/ Shapes（🟡 只 box）/ `KHR_node_visibility`（✅）/ GLB v3（❌） | **asg 自身往返、未来工具、领先适配** |
| **档 B：2.0 + v2 兼容降级**（= `GltfProfile::Compat`，✅ 已落地） | 多场景→单场景；External Assets→内联或复制；`boundingVolume`→省略；身份→`extras` 也不写（2.0 档不写 UUID）；Shapes→展开为 mesh；GLB v2（✅） | **Blender / Cesium / 现有工具链**（它们今天读不了 2.1 独有部分） |

**理由**：**双档 ≠ 妥协** —— 它让"率先支持"与"文件有人能读"同时成立；且**降级映射本身就是 2.1 与 2.0 的差值清单**，实现上只是同一份内部模型的两种发射器。

### 16.5 对 §13 / §14 / §15 的修订

| 原条目 | 修订后 |
|---|---|
| §13 **TF12**：待决（建议 2.0 为主） | ❌ **作废** → **已定：率先支持 2.1**（见 §16.4）；**已登记为总账 `D90`** |
| §14 风险 2「工具链未跟进」 | **保留但降级**：用户已接受（长期工作）；缓解 = **档 B 兼容输出** |
| §14 风险 3「GLB v2 双支持义务」 | **升级为强制项**（2.1 规范要求导入器支持 v2+v3） |
| §15 落地顺序 2「先出 2.0、预留 2.1 落点」 | ❌ **作废** → **按 2.1 设计内部模型 + 双档输出（档 A/B）** |
| §15 其余 8 项 | **不变** |

### 16.6 三提案的"形态待定项"（下一步要拍的具体形态）

| 提案 | 待定形态 | 阻塞什么 |
|---|---|---|
| **1** | `Auxiliary` **职责拆分方案**（元数据容器 vs `observer_ptr` 断链钩子） | ✅ **已解阻**：设计稿 = `planning/auxiliary_split.md`，A1/A2/A3 已拍板，**M1~M3 已落地（2026-09-18）**（容器 = `Metadata`；钩子 = `ObserverHook`） |
| **1** | **`kind` 标签体系**（最终枚举；是否参照 `EXT_structural_metadata` 的 schema 类型） | `extras` 契约定稿 |
| **1** | **`External` 的新家**（`Object` 成员 / `Node` 槽 / 保留窄通道） | ⏸ **已拍板推迟到"档 A"**（`planning/auxiliary_split.md` **A4**；`External` 零消费者，且现形态与 2.1 `files` 未必同构 ⇒ 很可能重写） |
| **2** | **入度统计口径**（含 `View` 起点、`External` 条目如何计入） | 切文件策略实现（**未做**，随 `V6.10` 评估） |
| **2** | **是否采用 Packaging**（`files` + bufferView 内嵌） | 文件布局与写出器（**未做**，随 `V6.10`） |
| **2** | **UID 生成规则**（谁生成、何时生成、与 `Metadata` key 的关系） | ✅ **已定并落地**：`Asset` 自持 **UUIDv7**（`D95`），落 `extras._asg_uuid` —— 2.1 **本无 `uid`**（§11.4 实核） |
| **3** | **`extras.asg.lod` 字段表**（对齐 3D Tiles 哪几个字段：`boundingVolume`/`geometricError`/`refine`） | LOD 导出实现（**未做**；LOD 选择策略属消费方） |
| — | **TF2 原生格式扩展名 + 版本头**（`.plst`/`.plsb` + magic/version） | ❌ **已作废**（随 `D12`：**不自造私有文件格式**，glTF 即载体 ⇒ 本条不再适用） |
| — | **TF13** 是否用 External Assets 取代自研外链（与 `External` 对齐） | `External` 改造（**未做**，随 `V6.10`） |
| — | ✅ **TF14** `ComputeBounds` 已提到最前并落地（2026-09-16） | 已解阻 —— LOD / 延迟加载 / 剔除三者的公共前置就位（**写侧已补齐**，见 §11.6） |

### 16.7 决策台账（**状态快照已校正至 2026-10-12**）

| # | 决策 | 状态 |
|---|---|---|
| **TF1** | glTF 实现放哪 + 自研/三方 | ✅ **已定（2026-09-22）**：**JSON 层 = `rapidjson`（总账 `D94`）**，glTF 结构/缓冲/双档发射仍**库内自研**。原"自研零依赖"口径作废（见 §13 该行修订） |
| **TF2** | 原生格式扩展名 + 版本头 | ❌ **已作废**（随 `D12`：不自造私有文件格式；glTF 即载体 ⇒ `ReaderWriter` 已由 `GltfReaderWriter` 占据） |
| **TF3** | 注册方式（显式 vs 动态发现） | ✅ **已落**：`ObjectFactory`（显式注册）+ `ReaderWriter` 插件注册表（`io/reader_writer.cpp`、`io/object_factory.cpp`）；便捷入口 = `asg::read()` / `asg::write()` |
| **TF4** | LOD 语义 | 建议照 VSG（`Node` 基类 / 屏幕高度占比 / 首个命中 / `bound` 兼剔除）（**未落** —— 且 LOD 选择策略属消费方，`bound` 现已由 `boundingVolume` 承载） |
| **TF5** | PagedLOD 何时做 | 2.1 后**可提前**（基础已有：`boundingVolume` ✅）—— **仍未做** |
| **TF6** | 3D Tiles 何时做 | 触发式；**优先级可下调**（2.1 互补） |
| **TF7** | `extras` 契约 | **大幅简化**（由提案 1/3 进一步收窄）；✅ **追加口径（2026-09-22，D94）**：extras 内**保留键 `_asg_kinds`**（`<键 → kind>` 表）作**类型保真载体** —— 自身往返保真；读到无该键的外部 extras 则退化为形状推断（canonical） |
| **TF8** | **`Metadata::compare`** 语义（原写 `Auxiliary::compare`） | ✅ **已完成**：M2 落"key 序 + 指针值比较"，M4 升级为**内容比较**（`Value` 值域收窄后可比） |
| **TF9** | **`Metadata`** 枚举/快照接口 | ✅ **已完成**：`snapshot()` / `assign()`（持锁整表）；公开面已由 **M5 / `D93`** 收口（用户清单 API） |
| **TF10** | Animation 排期 | **独立排期 / 未排期** —— 见 §10 末行（asg 零动画，需**单独拍板**） |
| **TF11** | `Mask` 剪枝 | ✅ **已落地**（机制 C42 + 落盘 C43；`KHR_node_visibility` 是 2.1 合规必需） |
| **TF12** | **对齐 2.1 时点** | ✅ **已定：率先支持 2.1**（2026-09-16）→ **已登记为总账 `D90`** |
| **TF13** | 用 External Assets 取代自研外链 | 待决（建议采用） |
| **TF14** | `ComputeBounds` 提到最前 | ✅ **已执行**（2026-09-16：`nodes/compute_bounds.h` 落地 + `asg_nodes` 测试组；口径与渲染路径逐位同源，含"有索引时只计被索引顶点"） |

**建议的下一步（互不阻塞，可任选其一先动）**：
1. ~~**落 `decisions.md`**：把 **TF12（已定）** 与 **TF1/TF11（建议）** 写成正式编号条目~~ —— ✅ **TF12 已落（总账 `D90`，2026-09-16）**；**TF1 / TF11 仍待落**；
2. **手写零风险件**：`ComputeBounds` 正式化（LOD / 延迟加载 / 剔除三者的公共前置）—— **不依赖任何未决项**；
3. **纯设计件**：`Auxiliary` 职责拆分设计（元数据容器 vs `observer_ptr` 断链钩子）—— 零代码风险。

