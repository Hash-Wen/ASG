#pragma once

// ===========================================================================
// glTF 写出器（D90 双档 / D94 JSON 层 = rapidjson）
//
// **模式 = 两条轴的自由组合**（不命名组合，见 `planning/gltf_export_modes.md`）：
//   `GltfProfile{Compat, Native}` × `GltfContainer{External, Embedded, Binary, Packaged}`
//   - `Compat` = 2.0 降级档（今天 Blender / Cesium 能读）；`Native` = 2.1 完整档（自身往返）
//   - `External` = `.gltf` + `.bin`；`Embedded` = `.gltf` 自包含（Data URI）；
//     `Binary` = `.glb`；`Packaged` = 2.1 Packaging（`files` 虚拟文件系统）
//   **版本号写进文件、不写进标识符**：`asset.version`（Compat → `"2.0"` / Native → `"2.1"`）
//   与 `GlbVersion{Auto,V2,V3}`（那才是容器版本）。
//
// ⚠️ **已实现**：`{Compat, External}`（`.gltf` + `.bin`）· `{Compat, Binary}`（GLB v2）·
//   `{Compat, Embedded}`（`.gltf` 自足：`buffers[0].uri` = **Data URI**，**不产旁路 `.bin`**）·
//   `{Native, External}` / `{Native, Embedded}`（2.1 写侧：`asset.version = "2.1"` + 稳定身份
//   `extras._asg_uuid`）。
//   其余组合 **显式 warn + 返回 false**（不静默产出半成品）：`{Native, Binary}`（需 **GLB v3** /
//   64 位容器）· `Packaged` 两档（需 `files` + External Assets 机制，**TF13** 未决）。
//   ⚠️ **2026-09-28（C19）更正**：上面那句里 `{Native, Binary}` 的部分**已被推翻** ✗ —— GLB 头的版本号
//   只表示**容器版本**，与 `asset.version`（JSON 版本）**无关** ⇒ 2.1 JSON 装进 **GLB v2** 容器合法 ✓
//   ⇒ 该组合**已落地**（复用 v2 码路，零新容器代码）。仍拒绝的只剩：`Packaged` 两档（TF13 未决）·
//   `glb_version = V3`（64 位容器未实现，且规范 GLB 章至今未核 ✗）。
//   容器形态：`{Compat, Binary}` = 12 B 头 + JSON chunk（**空格**补齐）+ BIN chunk（**0** 补齐），
//   且 `buffers[0]` **无 `uri`**（规范：无 uri ⇒ GLB MUST 含 BIN chunk）；`Embedded` 的 `uri` =
//   `data:application/octet-stream;base64,<载荷>`（载荷 4 字节补齐 ⇒ `byteLength` **等于**
//   **解码后**字节数 —— 实测不符即 1 error，故两者同源生成）。
//
// 首期覆盖范围与**明确的跳过项**（全部 warn，不静默）：
//   出：`asset` / `scene`+`scenes` / `nodes`（`MatrixTransform` 的 `matrix`）· `meshes`
//       （POSITION/NORMAL/TEXCOORD_0/COLOR_0 + 索引，带 `min`/`max`）· `materials`
//       （`pbrMetallicRoughness` 的 baseColor/metallic/roughness + `emissiveFactor` +
//       `doubleSided`）· **`extras`**（复用 `io/extras.h` 的 D94 通道 ⇒ 元数据往返保真）
//       · **灯**（`KHR_lights_punctual`）：`DirectionalLight` / `PointLight` / `SpotLight`
//         ⇒ 根级 **`extensions.KHR_lights_punctual.lights[]`**（资源：`type` / `color` /
//         `intensity` / spot 的 `spot` 半角）＋ 节点级 `light` 索引；位置 / 朝向**不属资源**、
//         由**节点 TRS** 承载（规范：灯方向 = 节点本地 **−Z**）⇒ 写 `translation` / `rotation`；
//         同参数的灯**共享**一条资源；`extensionsUsed` 声明该扩展、但**不**进 `extensionsRequired`
//         （灯是"可忽略扩展" —— 写进 required 会让不支持的 viewer **必须拒绝整个文件**）。
//         ⚠️ 环境光（`AmbientLight` / 环境图）在该扩展**无落点** ⇒ 跳过 + warn（未落 extras）；
//         ⚠️ `range` **不写**（本引擎的灯没有该字段：衰减是 shader 约定 ⇒ 省略 = 无截断）；
//         ⚠️ 取值域守卫（`color` 各分量 ∈[0,1] / `intensity` ≥ 0 / 0 ≤ 内锥 < 外锥 ≤ π/2，
//         域值已实测）：越界 ⇒ 跳过 + warn，**不**产非法产物。
//       · **相机**（glTF **核心** `cameras[]`，无需扩展）：顶层 `cameras[]` 只放**投影参数**
//         （`type: "perspective"` + `yfov`/`aspectRatio`/`znear`/`zfar`，按参数去重），位姿属**节点**：
//         节点 `matrix` = **相机→世界** = `inverse(视图矩阵)`，且**除去祖先变换**（引擎的视图矩阵是
//         **世界空间**的 ⇒ 不除会让祖先被施加两次）。投影参数由 `maths::perspective()` 的矩阵**反解**
//         （反深度列主序的六个固定元素位置 ⇒ 公式见 `src/io/gltf.cpp` 常量区）。
//         ⚠️ 只支持**对称透视**：正交 / 偏心（`perspective(l,r,b,t,…)`）/ 抖动过 / 未设投影
//         ⇒ **warn + 跳过**（glTF 相机表达不了 ⇒ 不产"看着对"的错相机）。
//       · **节点可见性**（`KHR_node_visibility.visible`）：`Node::mask` **不含 `mask_visible` 位**
//         ⇔ 写 `visible: false`；`true` 是规范默认值 ⇒ **不写**（确定性 + 产物简洁）。语义两侧
//         同义：`false` 隐藏该节点**及其整棵子树**（子树里各自的 `true` 不会翻回来 —— 与 asg
//         的"递归前剪枝"同义）。同样进 `extensionsUsed`、**不进** `extensionsRequired`。
//         ⚠️ 位通道（多视图 / 多趟并行：主视图 / 阴影视图 / 拾取视图各一位）在 glTF **无标准
//         落点** ⇒ 其余 63 位**不落盘**（`planning/target_format_mapping.md` §2.3）。
//         ⚠️ 共享子树（DAG）由写出器**复制**解决：`build_node` 无节点缓存 ⇒ 同一 asg 节点在
//         两个父下各产一个 glTF node，于是两条路径**各自**带"祖先是否隐藏" ⇒ 与 asg 的**按
//         路径**剪枝语义一致 ✓（选项 `GltfSharedSubtrees` 现行含义即 `Inline`；`SplitFiles` 未实现）。
//   `Native`（2.1）档另有：**`shapes[]`**（`type: "box"`，轴对齐 / 居中原点 / 各轴尺寸 > 0）
//       ＋ **每个节点的 `node.boundingVolume`**（= `shape` 索引 + `translation` 盒心；TRS 在
//       **节点本地空间**）：几何叶子取顶点 AABB，组节点取**各子节点子树盒的并集** ⇒
//       "父包住后代"由构造保证（⚠️ 2.1 的 `boundingVolume` **不含几何** ⇒ 与 `shapes` 耦合）。
//   暂不出（warn）：**动画 / 蒙皮 / morph** · 其它自研节点类型 · 其它 `KHR_*` 扩展 ·
//       另四种 shape（`sphere`/`capsule`/`cylinder`/`plane` —— box 已够表达 AABB）· 正交相机。
//   ✅ **已出**（本节上方已列，勿再写成"未实现"）：**纹理三件套** `images`/`samplers`/`textures`
//       （baseColor / metallicRoughness / emissive，PNG 编解码）；三容器形态照旧（External 旁路 PNG /
//       Embedded 图片 data URI / Binary `bufferView`)。
//   ✅ **已出（2026-10-08/09）**：**节点可见性** `KHR_node_visibility`（写 + 读，见上文与 `CHANGELOG` C43）。
//
// **确定性**：同一场景两次导出**逐字节一致** —— 键序按遍历序（无指针序容器参与输出）、
//   数值走 rapidjson 最短往返 dtoa、`.bin` 按遍历序紧凑打包并 4 字节对齐。
//   ⚠️ **不自动生成任何身份信息**（如 UUID）—— 否则每次产物不同、破坏逐字节对拍。
//
// **与既有入口的关系**：本函数**不是** `Object::read/write` 的通道（那是仓库自有
//   ascii/binary 持久化）；也不与 `asg::write(object, filename, options)` 抢位 ——
//   后者是 `ReaderWriter` 插件派发入口（阶段 7 落地，届时 glTF 写出器作为插件注册）。
// ===========================================================================

#include <asg/core/object.h>
#include <asg/core/ref_ptr.h>
#include <asg/animation/animation.h>
#include <asg/export.h>
#include <asg/io/path.h>

namespace asg
{

// `Native` 档写进 `extras` 的**稳定身份**保留键（值 = `Asset::uuid_text()`，base64url 22 字符）。
// ⚠️ 与 `io/extras.h` 的 `kExtrasKindsKey` 同性质：**它不是元数据条目** ⇒ 读侧取出身份后必须
//    把它从 extras 里移除，否则它会变成一条元数据、破坏往返（`Metadata::compare` 多一个键）。
inline constexpr char kExtrasUuidKey[] = "_asg_uuid";

// 语义档（= `planning/gltf_export_modes.md` 的档 A / 档 B）
enum class GltfProfile
{
    Compat, // 2.0 降级档：今天工具链能读（`asset.version = "2.0"`）
    Native  // 2.1 完整档（`asset.version = "2.1"`）+ `extras._asg_uuid` + `shapes[]`
            // + 几何叶子的 `node.boundingVolume`
            // ⚠️ **Packaging / 读侧 round-trip / 组节点 boundingVolume 待续**
};

// 容器姿态（规范用词：external resources / Data URI / GLB binary / Packaging）
enum class GltfContainer
{
    External, // .gltf + .bin（+ 外部图片）
    Embedded, // .gltf 自包含（Data URI）
    Binary,   // .glb 单文件
    Packaged  // 2.1：顶层 `files` 作虚拟文件系统
};

// GLB 容器版本（**真版本号**，故此处出现数字是应当的）。
// 首期：`Auto` → **V2**；`V3`（64 位容器）**尚未实现** ⇒ **任何档都显式拒绝**（fail-closed）。
// ⚠️ 2026-09-28（C19）更正：原先"v3 属 2.1 形态、只有 Compat 档拒"的说法**是错的** ✗ —— 容器版本与
// `asset.version` **无关**（GLB 头只表容器版本）⇒ `{Native, Binary}` 用 **v2** 即已落地 ✓。
enum class GlbVersion
{
    Auto,
    V2,
    V3
};

// 图片存放方式（规范三种）—— **均已落地**：External 旁路 PNG / Embedded 图片 data URI /
// Binary `bufferView` + `mimeType`（见 `CHANGELOG` C8 起的纹理各节）
enum class GltfImageStorage
{
    External,
    DataUri,
    BufferView
};

// 共享子树处置（提案 2 分层；`SplitFiles` 仅 `Native + Packaged` 有意义）
enum class GltfSharedSubtrees
{
    Inline,
    SplitFiles
};

// 缺 `NORMAL` 时的补法线策略（`GltfReadOptions::missing_normal`）
enum class GltfNormalSource
{
    None,   // 不生成（默认：保持"不猜"）
    Smooth, // **顶点法线**：面法线按面积加权累加到共享顶点 ⇒ 同一顶点一个法线（光滑着色）
    Flat    // **面法线**：每个三角面一个法线 ⇒ 必须**拆点**成非索引几何（平面着色）
};

// glTF **读**侧选项（`read_gltf` 的第二个参数；与 `GltfWriteOptions` 对称）。
// 默认值 = "最小读入"口径：不做任何数据补全，遇到读不动的构造就当读不动。
struct GltfReadOptions
{
    // 缺 `NORMAL` 时的补法线策略（默认不生成）。
    GltfNormalSource missing_normal = GltfNormalSource::None;
};

// 贴图编码（`GltfWriteOptions::image_codec`）。归属依据见 `decisions.md` **D102**（判据 = **本体能否承载**，
// 2026-10-16 修订）：`EXT_texture_webp` / `KHR_texture_basisu` 都只是"贴图容器" ⇒ 属库本体能力
//（读侧无条件支持，写侧显式开启）。
enum class GltfImageCodec
{
    Png,  // 默认：现状口径（核心 `source` 单源）
    WebP, // 额外产**无损** WebP 第二源（核心 `source` 的 PNG 回退**保留**）
    Ktx2  // 额外产 **KTX2**（Basis Universal / UASTC + Zstd）第二源（同上；⚠️ **有损** ⇒ 往返判据
          // 只能是"尺寸 + 容差"；宽高非 4 倍数者该档**自动退回只留 PNG** —— 规范硬约束）
};

struct GltfWriteOptions
{
    GltfProfile profile = GltfProfile::Compat;        // 默认：今天有人能读
    GltfContainer container = GltfContainer::External; // 默认：.gltf + .bin（另有 Binary = .glb）
    GlbVersion glb_version = GlbVersion::Auto;
    bool pretty_json = false; // true = 缩进美化（调试/对拍用）
    GltfImageStorage images = GltfImageStorage::BufferView;
    GltfSharedSubtrees shared = GltfSharedSubtrees::Inline;
    bool extensions_required = true; // 是否声明 `extensionsRequired`（首期无扩展）
    // 贴图编码。**默认 PNG = 现状零扰动**（既有产物逐字节不变）。`WebP` / `Ktx2` ⇒ 每张贴图
    // **同图双出**：核心 `source` 仍是 PNG（**回退**），另加第二源
    //（`texture.extensions.EXT_texture_webp.source` / `KHR_texture_basisu.source`）。
    // **带回退**是两个扩展共同的规范用法 ⇒ 它们**只进 `extensionsUsed`**、**不进
    // `extensionsRequired`**（与灯 / 强度 / 可见性同口径，不认识的加载器照样读得到 PNG）。
    // ⚠️ `Ktx2` 是**有损**档（UASTC）：像素不保真 ⇒ 该档判据是"尺寸 + 容差"，不是逐字节；且
    // 宽高非 4 倍数者**自动退回只留 PNG**（规范硬约束，`image_codec.h` 的 `encode_ktx2` 有实测记录）。
    GltfImageCodec image_codec = GltfImageCodec::Png;
};

// 把场景（`Node` / `Group` / `MatrixTransform` / `Geometry` 组成的树）写出为 glTF。
// - `filename`：`.gltf`（`External`）或 `.glb`（`Binary`）。`External` 下 `.bin` 写为
//   **同目录同名**（仅换扩展名）；`Binary` **只产一个 `.glb`**（载荷在 BIN chunk 内，
//   `buffers[0]` 无 `uri`）。
// - 返回 false + warn 表示失败（未实现的组合 / 根不是场景节点 / 文件不可写）；
//   ⚠️ 部分节点不可导出时**不**整体失败：该节点跳过 + warn（其余照常写出）。
ASG_API bool write_gltf(const ref_ptr<Object>& root,
                        const Path& filename,
                        const GltfWriteOptions& options = {});

// 读回（**"自身往返"判据的另一半**，`planning/gltf_export_modes.md` §8）：把产物重建为场景图。
// 覆盖 = 写出器的覆盖面 **＋ 外来资产的最小必要面**：`scenes` / `nodes`（`matrix` **或 TRS**
// / `children` / `mesh`）· `meshes`（**全部 primitive**：单 primitive ⇒ `Geometry`，多个 ⇒ 一层
// `Group` 包住；`mode` = 5/6（STRIP/FAN）⇒ 按规范**精确三角面片化**为三角形列表，
// 0~3（点 / 线）不是三角拓扑 ⇒ 该 primitive 跳过）· **多 `buffer`**（`bufferViews[].buffer`
// 指向哪个载荷就用哪个）· `accessors` + `bufferViews`（**分量通用**：FLOAT / BYTE / UNSIGNED_BYTE /
// SHORT / UNSIGNED_SHORT / UNSIGNED_INT × SCALAR·VEC2·VEC3·VEC4，含 `KHR_mesh_quantization` 的量化形态
// 与 `normalized` **反量化**；`UNSIGNED_BYTE` 索引拓宽到 `uint16`、`VEC4` 属性取前三分量；`SCALAR`
// 只用于索引 ⇒ FLOAT/归一化 SCALAR 拒绝；`byteStride` 缺省 = 紧凑、非 0 = 按间距递进 ⇒ **支持交错属性**；
// **`sparse`** = 稠密基底（`bufferView` 可缺省 ⇒ 全零）+ 紧凑补丁，补丁索引越界 ⇒ 拒绝）·
// `materials`（PBR 因子 + `doubleSided`）· `extras`（D94 通道 + 保留键 `_asg_kinds`）· **稳定身份**
// （`extras._asg_uuid` ⇒ `Asset::set_uuid_text`，读出后**从 extras 移除**）。
// 容器：`.gltf`（按 `buffers[0].uri` 解析：外部 `.bin` 相对**产物目录**；**Data URI**
// （`data:...;base64,`）就地解码 ⇒ `{Compat, Embedded}` 的自足形态）与 `.glb`（**GLB v2** 的 BIN chunk）。
// ⚠️ **派生字段不读回**：`shapes` / `boundingVolume` 由场景图**算出**、不是输入（往返判据里由重算覆盖）。
// 已读：几何 / 材质 / `extras` / **灯**（`KHR_lights_punctual`：根级资源 + 节点 `light` 索引；
//    节点 `translation` / `rotation` ⇒ 灯的 `position` / `direction`；资源是共享的 ⇒ 每个引用
//    节点各 clone 一份）/ **相机**（核心 `cameras[]`：`perspective` 经 `set_perspective` 重建；
//    `aspectRatio` **可选**（规范：应由视口决定）⇒ 缺则用 1.0 占位 + 提示一次，绑定窗口后由
//    `Camera::set_aspect_ratio` 按帧缓冲尺寸纠正；`zfar` 虽也可选，但其缺省语义是**无限远平面**
//    （本引擎的 `perspective()` 表达不了）⇒ 缺则忽略该相机 —— 不硬造远平面；
//    节点 `matrix`（相机→世界）**乘回祖先变换**后反解成 `LookAt` 的 eye/center/up，
//    于是引擎侧的视图矩阵仍是**世界空间**的 —— 与写出器对称）/ **节点可见性**
//    （`KHR_node_visibility.visible = false` ⇒ 清掉 `mask_visible` 位；`true` / 缺省 ⇒ 不动
//    （规范默认值）；非布尔 / 缺 `visible` ⇒ warn + 按可见处理）。
// 变换：`matrix` 与 TRS（`translation` / `rotation` / `scale`）**二选一**（同时出现 ⇒ 按 `matrix` +
//    warn）；TRS 按规范合成 **M = T · R · S**（非单位四元数先归一）—— 与写出器同口径（写出器只出
//    `matrix`，自身往返不受影响）。
// ⚠️ 未读：**动画 / 蒙皮 / morph** · `TANGENT` / `TEXCOORD_1`（无对应字段）· 其它扩展；
//    `extensionsRequired` 含**不支持**的扩展 ⇒ **拒绝读取**（规范语义）。
// 返回根节点；失败（文件/JSON/容器/版本不符）返回 nullptr + warn。
// `options` 见 `GltfReadOptions`（默认 = 不补任何数据）。
// ⚠️ 插件通道（`asg::read` ⇒ `GltfReaderWriter`）：`ReaderWriter::read` 只带 `asg::IoOptions`
//    （io 运行配置），故读侧配置由**插件成员**携带（`GltfReaderWriter::set_read_options`）——
//    与写侧的 `set_write_options` 同一口径（对抗审查 HIGH-002 的闭合方案）。
// `out_animations`（v7 `V7.5` 步②，**可选侧通道**）：非空时把 `animations[]` 一并解析出来。
// 默认 nullptr ⇒ 既有调用方行为与二进制逐位不变（不会多解析任何东西）。
ASG_API ref_ptr<Object> read_gltf(const Path& filename, const GltfReadOptions& options = {},
                                  std::vector<Animation>* out_animations = nullptr);

} // namespace asg
