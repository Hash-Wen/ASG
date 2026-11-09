#pragma once

// `gltf.cpp` 写侧的**内部**共享面（v7 结构治理，2026-10-24，阶段 1）。
//
// 为什么要有这个头：`Builder` 原来声明在**匿名命名空间**里（TU 私有）⇒ 成员定义无法拆到别的文件。
// 提升到 `asg::io_detail` 之后，写侧可以按职责分文件（阶段 2），往返补齐时新代码也能直接进新文件。
//
// ⚠️ 本头**不对外**（不在 `include/asg/io/`）：外部只见 `gltf.h` 的 `write_gltf`。
// ⚠️ 辅助函数标 `inline`：多个 TU 包含本头时符号不冲突（内部实现，不进 ABI）。

#include <asg/io/gltf.h>

#include <asg/app/camera.h> // 相机节点（glTF 核心 `cameras[]` + `node.camera`）
#include <asg/core/array.h>
#include <asg/core/asset.h> // `Asset`：extras 里稳定身份 `_asg_uuid` 的来源
#include <asg/io/extras.h>
#include <asg/io/logger.h>
#include <asg/maths/mat4.h>
#include <asg/animation/animation_group.h> // v7 `V7.5`: AnimationGroup
#include <asg/maths/quat.h> // 灯方向 ⇒ 节点旋转（`quat(本地 −Z, 方向)`，见 build_node）
#include <asg/maths/transform.h> // `inverse(mat4)`：相机视图矩阵 → 相机世界矩阵
#include <asg/nodes/compute_bounds.h> // 子树盒：组节点 boundingVolume 的并集来源
#include <asg/nodes/geometry.h>
#include <asg/nodes/group.h>
#include <asg/nodes/instancing_node.h> // 读侧双轨产出的 `InstancingNode` ⇒ 直接写出本扩展
#include <asg/nodes/matrix_transform.h>
#include <asg/nodes/mesh.h>
#include <asg/nodes/shape.h>
#include <asg/state/light.h> // `KHR_lights_punctual` 的落点（directional / point / spot）
#include <asg/state/material.h>

#include "base64.h" // Data URI（`{Compat, Embedded}`）内联载荷；与 extras 的 BLOB 共用同一实现
#include "image_codec.h" // 纹理：`Image` ⇄ PNG 字节（io 域内部实现，见该头注的分工与判据）

#include <rapidjson/document.h>
#include <rapidjson/prettywriter.h>
#include <rapidjson/stringbuffer.h>
#include <rapidjson/writer.h>

#include <algorithm> // std::find（折叠后的实例子节点不再单独写出）
#include <array>
#include <cmath> // std::atan（相机投影反解）
#include <cstdint>
#include <filesystem>
#include <fstream>
#include <string>
#include <utility>
#include <vector>


namespace asg
{
namespace io_detail
{


// --- glTF 数值枚举（规范固定值）----------------------------------------------
constexpr int kComponentFloat = 5126;            // FLOAT
constexpr int kComponentUnsignedShort = 5123;    // UNSIGNED_SHORT
constexpr int kComponentUnsignedInt = 5125;      // UNSIGNED_INT
constexpr int kTargetArrayBuffer = 34962;        // ARRAY_BUFFER
constexpr int kTargetElementArrayBuffer = 34963; // ELEMENT_ARRAY_BUFFER

constexpr const char* kVersionCompat = "2.0"; // Compat 档（2.0 降级）
constexpr const char* kVersionNative = "2.1"; // Native 档（2.1 完整；仍为 draft）

// --- `KHR_lights_punctual`（灯的唯一标准落点）-------------------------------------
// 形态（**已用官方校验器 2.0.0-dev.3.10 实测坐实**，见 CHANGELOG 的核验命令）：
//   - 灯资源在**根级扩展对象**里：`extensions.KHR_lights_punctual.lights[]`
//     （⚠️ **不是**根级 `lights` 键）—— 每项 `type` / `color` / `intensity` / spot 的 `spot`；
//   - 节点级 `node.extensions.KHR_lights_punctual.light` = 资源索引；
//   - 两处用到扩展 ⇒ `extensionsUsed` **必须**声明（实测缺声明报 2 个 error）。
// 位置 / 朝向**不属灯资源**、由**节点自身 TRS** 承载（规范：灯方向 = 节点本地 **−Z**、灯位置 =
// 节点原点）⇒ 写侧由 `position` / `direction` 反解 translation / rotation，读侧反之。
// 取值域（实测：越界各报 1 个 error ⇒ 写出前按域校验，不符则跳过而非产非法文件）：
//   `color` 各分量 ∈ [0,1] · `intensity` ≥ 0 · spot 满足 0 ≤ `innerConeAngle` <
//   `outerConeAngle` ≤ π/2。
// ⚠️ 该扩展**只有** directional / point / spot（**无环境光**）⇒ `AmbientLight` 无落点。
constexpr const char* kLightsExtension = "KHR_lights_punctual";
constexpr float kHalfPi = 1.5707964f; // π/2：spot 外锥半角上限

// --- `KHR_node_visibility`（节点可见性的唯一标准落点）------------------------------
// 形态：节点级 `node.extensions.KHR_node_visibility.visible`（bool，**默认 true**）⇒
//   映射 = asg 的 `Node::mask` **不含 `mask_visible` 位** ⇔ 写 `visible: false`；
//   `visible: true` 是规范默认值 ⇒ **不写**（确定性 + 产物简洁）。
// 语义对照（**这正是 asg 剪枝的语义**）：`false` 隐藏该节点**及其整棵子树**，子树自身
//   的 `true` 不会把它翻回来 —— 与 asg 的"递归前剪枝"同义（见 `core/inherit.h`）。
// ⚠️ `KHR_node_visibility` **已 Ratified**（2026-10-08 联网核实；2.1 进一步把它列为
//   合规必需）。与灯同款：进 `extensionsUsed`、**不进** `extensionsRequired`（不认识它的
//   viewer 照样能读几何 ⇒ 写 required 反而会让整文件被拒，更不可读）。
// ⚠️ 位通道（多视图 / 多趟并行）在 glTF 里**无标准落点** ⇒ 其余 63 位不落盘
//   （`planning/target_format_mapping.md` §2.3）。
constexpr const char* kNodeVisibilityExtension = "KHR_node_visibility";

// --- `KHR_materials_emissive_strength`（v6 批次 2 步骤 1；glTF **2.1 合规必需**）--------------
// 形态：材质级 `material.extensions.KHR_materials_emissive_strength.emissiveStrength`（number，
// **规范默认 1.0**，minimum 0）⇒ 最终自发光 = 贴图 × `emissiveFactor` × 本值。
// **默认值不写**（与 `doubleSided` / `alphaMode` 同款纪律）⇒ 产物里出现该扩展 = 强度真不是 1。
// 与灯 / 可见性同款：进 `extensionsUsed`、**不进** `extensionsRequired`。
constexpr const char* kEmissiveStrengthExtension = "KHR_materials_emissive_strength";
// `KHR_materials_unlit`（v7 往返 R4）：**空对象 `{}` 即生效**（规范形态），语义 = 只输出主色、不算光照。
constexpr const char* kUnlitExtension = "KHR_materials_unlit";
// `KHR_materials_sheen`（v7 往返 R4c）：光泽层。默认 `sheenColorFactor=(0,0,0)` ⇒ **无光泽层**，
// 故"默认不写"（与 `unlit` / `emissive_strength` 同款纪律）。⚠️ 本批只做**数据层**（读/写/往返保真），
// 着色层尚未接入（着色层要动 4 份 PS 与 `MaterialKey`，单独立批）。
constexpr const char* kSheenExtension = "KHR_materials_sheen";
// `KHR_materials_clearcoat` / `KHR_materials_ior` / `KHR_materials_specular`（v8 主线二，2026-11-05）：
// 与 `sheen` 同档 —— **只做数据层（读/写/往返保真）**，着色层未接。
// 三者都「默认不写」（规范默认 = 无效果）：clearcoatFactor=0、ior=1.5、specularFactor=1 +
// specularColorFactor=(1,1,1)。
constexpr const char* kClearcoatExtension = "KHR_materials_clearcoat";
constexpr const char* kIorExtension = "KHR_materials_ior";
constexpr const char* kSpecularExtension = "KHR_materials_specular";
// `KHR_texture_transform`（v7 往返 R4b）：挂在 **textureInfo** 上（不是材质级），逐通道一份。
constexpr const char* kTextureTransformExtension = "KHR_texture_transform";

// --- `EXT_texture_webp`（图片容器扩展；归属见 `decisions.md` **D102**，2026-10-16 修订）-----------
// 形态：`texture.extensions.EXT_texture_webp.source` = **第二源**（`images[]` 索引），核心
// `texture.source`（PNG / JPEG）作**回退**。注册表明写该扩展"should not be present in
// `extensionsRequired`" —— 正因为它被设计成"**带回退的**第二源"。
// 本写出器因此**永远保留 PNG 回退**（同图双出）⇒ 与灯 / 可见性 / 强度同款纪律：进
// `extensionsUsed`、**不进** `extensionsRequired`（不认该扩展的加载器照样读得到 PNG，
// 绝不产生"整文件被拒"那种不可接受的后果）。
constexpr const char* kTextureWebpExtension = "EXT_texture_webp";

// 同款第二源容器扩展（`KHR_texture_basisu`；归属同 `D102`：贴图容器 ⇒ 归库本体）。⚠️ 与 WebP 的规范差异：它另有
// **无回退**形态（核心 `source` 被省略、扩展进 `extensionsRequired`）—— 那纯属**读**侧关切；
// 本写出器**只产带回退的形态**（见 `build_texture`）⇒ 两者的写出路径完全同构，只差编码器与名字。
constexpr const char* kTextureBasisuExtension = "KHR_texture_basisu";

// --- `EXT_mesh_gpu_instancing`（实例化；v6 `V6.5` 步 1；归属见 `decisions.md` **D102** 修订后的
//     判据「**本体能否承载**」⇒ 归库本体）------------------------------------------------
// 形态：**节点级** `node.extensions.EXT_mesh_gpu_instancing.attributes` = 「属性名 → accessor 索引」，
//   只认 `TRANSLATION`(VEC3) / `ROTATION`(VEC4 四元数) / `SCALE`(VEC3)；语义 = 逐实例 TRS **内层**、
//   节点自身 TRS **外层**（规范 Transformation Order）。
// 写出侧口径（步 1）：**反向折叠** —— 把「同一几何的 N 个实例」折回本扩展（读侧展开的逆运算，
//   见 `io/gltf_read.cpp::add_mesh_or_instances`）。判据刻意收窄（见 `fold_instancing` 注释）。
//   与灯 / 可见性 / 强度同款：进 `extensionsUsed`、**不进** `extensionsRequired`
//   （不认该扩展的 viewer 仍能读出**一份**几何 —— 降级友好；⚠️ 规范另有反向 `should`：把该扩展
//     写进 `extensionsRequired`，因它**没有非实例化回退**。该口径待重拍，见 `planning/instancing.md`
//     §14.4 与 `verification/instancing.md` §5）。
constexpr const char* kInstancingExtension = "EXT_mesh_gpu_instancing";

// 档位 ⇒ 第二源扩展名（`Png` 档没有第二源；调用点先用 `use_second` / `second_source_used_` 判过）。
inline const char* second_source_extension(GltfImageCodec codec)
{
    return codec == GltfImageCodec::Ktx2 ? kTextureBasisuExtension : kTextureWebpExtension;
}

// --- Data URI（`{Compat, Embedded}`：载荷 base64 内联 ⇒ 单文件自足、不产旁路 `.bin`）----------
// 形态（**已用官方校验器 2.0.0-dev.3.10 实测**）：
//   - 媒体类型 `application/octet-stream` 与 `application/gltf-buffer` **实测都判 0 error**
//     ⇒ 取规范 Buffers 章推荐写法（octet-stream）；
//   - `buffers[0].byteLength` 必须等于**解码后**的字节数（实测：不一致 ⇒ 1 error）——
//     本实现内联的就是最终载荷（已 4 字节补齐）、`byteLength` 与它同源 ⇒ 天然一致；
//   - 非法 base64 ⇒ 1 error；缺 `;base64,` 的 data URI 形式（如百分号编码）本实现**不产**，
//     读侧遇到也 **fail-closed**（warn + 拒绝，不猜）。
constexpr const char* kEmbeddedUriPrefix = "data:application/octet-stream;base64,";

// --- Camera（glTF **核心** `cameras[]` + 节点级 `camera` 索引 —— 无需任何扩展）------------------
// glTF 相机 = 「投影参数（顶层 `cameras[]`，可被多节点共享）+ 节点变换（相机在世界里的位姿）」：
//   - 相机看**节点本地 −Z**、+Y 为上（与灯同一约定 ⇒ 朝向不必额外编码）；
//   - 投影只表达**对称透视**（`yfov` / `aspectRatio` / `znear` / `zfar`），**没有**偏心 / 抖动。
// 本引擎的 `maths::perspective()` 是**反深度**列主序（`maths/transform.h`），元素为
//（`p[i]` = `reinterpret_cast<const float*>(&mat4)[i]`，列主序 `m[col][row]` ⇒ `p[4*col+row]`）：
//   `p[0] = m00 = f/aspect` · `p[5] = m11 = f = 1/tan(fovy/2)` · `p[10] = m22 = znear·r` ·
//   `p[11] = m23 = −1` · `p[14] = m32 = znear·zfar·r`（`r = 1/(zfar−znear)`）· `p[15] = m33 = 0`
//   ⇒ **反解**：`yfov = 2·atan(1/p[5])` · `aspect = p[5]/p[0]` · `zfar = p[14]/p[10]` ·
//     `znear = p[10]·zfar/(1+p[10])`（由 `p[10] = znear/(zfar−znear)` 解出）。
// ⚠️ 上述六个位置之外**必须全为 0**（`p[11]` 必须恰为 −1）—— 否则说明矩阵是正交 / 偏心
//（`perspective(l,r,b,t,…)`）/ 抖动过 / 根本不是投影 ⇒ **warn + 跳过**（不产"看着对"的错相机）。
constexpr const char* kCameraPerspective = "perspective";

// --- GLB 容器（v2；规范：12 B 头 + 若干 chunk，chunk = 长度(4) + 类型(4) + 数据）-----------
// ⚠️ GLB 头的版本号是**容器版本**、与 glTF JSON 版本无关 ⇒「GLB v2 容器 + glTF 2.0 JSON」
//    合法，正是 Compat 档的形态（JSON 版本看 `asset.version`）。
constexpr std::uint32_t kGlbMagic = 0x46546C67u;     // 'glTF'（小端字节序：g,l,T,F）
constexpr std::uint32_t kGlbVersion2 = 2u;
constexpr std::uint32_t kGlbChunkJson = 0x4E4F534Au; // 'JSON'
constexpr std::uint32_t kGlbChunkBin = 0x004E4942u;  // 'BIN\0'
constexpr std::uint8_t kJsonPadding = 0x20;          // JSON chunk 用**空格**补齐（规范）
constexpr std::uint8_t kBinPadding = 0x00;           // BIN chunk 用 **0** 补齐（规范）

inline const char* container_name(GltfContainer container)
{
    switch (container)
    {
    case GltfContainer::External: return "External";
    case GltfContainer::Embedded: return "Embedded";
    case GltfContainer::Binary: return "Binary";
    case GltfContainer::Packaged: return "Packaged";
    }
    return "Unknown";
}

// `generator` 带模式后缀：写进文件，也是外部校验报告里能看到的那一行（便于确认是谁产的）。
inline std::string generator_for(const GltfWriteOptions& options)
{
    const char* profile = options.profile == GltfProfile::Compat ? "Compat" : "Native";
    return std::string("asg glTF writer (") + profile + "/" + container_name(options.container) + ")";
}

inline void append_u32(std::vector<std::uint8_t>& out, std::uint32_t value)
{
    out.push_back(static_cast<std::uint8_t>(value & 0xFFu));
    out.push_back(static_cast<std::uint8_t>((value >> 8) & 0xFFu));
    out.push_back(static_cast<std::uint8_t>((value >> 16) & 0xFFu));
    out.push_back(static_cast<std::uint8_t>((value >> 24) & 0xFFu));
}

// GLB 打包：12 B 头 + JSON chunk + BIN chunk（BIN **可缺** —— 无几何时载荷为空）。
// 补齐规则**不同**（规范分别规定）：JSON 用空格、BIN 用 0。
// 两处 `chunkLength` 均为补齐后长度 ⇒ 头部 `length` == 文件大小（可逐字节断言）。
inline std::vector<std::uint8_t> pack_glb(const std::string& json_text, const std::vector<std::uint8_t>& bin)
{
    std::vector<std::uint8_t> json_chunk(json_text.begin(), json_text.end());
    while (json_chunk.size() % 4 != 0)
    {
        json_chunk.push_back(kJsonPadding);
    }
    std::vector<std::uint8_t> bin_chunk = bin;
    while (bin_chunk.size() % 4 != 0)
    {
        bin_chunk.push_back(kBinPadding);
    }

    const std::size_t total = 12u + 8u + json_chunk.size() + (bin_chunk.empty() ? 0u : 8u + bin_chunk.size());
    std::vector<std::uint8_t> out;
    out.reserve(total);
    append_u32(out, kGlbMagic);
    append_u32(out, kGlbVersion2);
    append_u32(out, static_cast<std::uint32_t>(total));
    append_u32(out, static_cast<std::uint32_t>(json_chunk.size()));
    append_u32(out, kGlbChunkJson);
    out.insert(out.end(), json_chunk.begin(), json_chunk.end());
    if (!bin_chunk.empty())
    {
        append_u32(out, static_cast<std::uint32_t>(bin_chunk.size()));
        append_u32(out, kGlbChunkBin);
        out.insert(out.end(), bin_chunk.begin(), bin_chunk.end());
    }
    return out;
}

// 缓存键：同一 `Data` 既可能作顶点也可能作索引 ⇒ 含 target 维度。
struct AccessorKey
{
    const Data* data = nullptr;
    bool indices = false;

    bool operator==(const AccessorKey& rhs) const noexcept
    {
        return data == rhs.data && indices == rhs.indices;
    }
};

// 网格去重键：**共享几何 ⇒ 复用同一个 `mesh`**（glTF 允许多个 node 引用同一 mesh 索引
// ⇒ 提案 2「共享 mesh 映射」的零成本层）。
struct MeshKey
{
    const void* position = nullptr;
    const void* normal = nullptr;
    const void* tex_coord = nullptr;
    const void* color = nullptr;
    const void* indices = nullptr;
    const void* material = nullptr;
    // v7 往返 R2：morph 数据不同 ⇒ 不能共用同一个 mesh（否则 targets/weights 会串）。
    const void* morph = nullptr;

    bool operator==(const MeshKey& rhs) const noexcept
    {
        return position == rhs.position && normal == rhs.normal && tex_coord == rhs.tex_coord
               && color == rhs.color && indices == rhs.indices && material == rhs.material
               && morph == rhs.morph;
    }
};

// 顶点数组的**局部空间** AABB：`Geometry` 的顶点数据本就写在**节点本地空间**里
//（节点矩阵在它之上）⇒ 直接取 min/max 即局部空间盒，**不需要任何逆变换**。
// 返回 false = 数组不可用（空 / 非 vec3 / 无数据）。
// ⚠️ 与 `build_accessor` 的 `min`/`max` 同一份计算 —— 二者必须同口径（pos 属性与包围体不能打架）。
inline bool local_bounds(const Data& positions, float lo[3], float hi[3])
{
    if (positions.value_size() != 12 || positions.value_count() == 0
        || positions.data_pointer() == nullptr)
    {
        return false;
    }
    const auto* values = static_cast<const float*>(positions.data_pointer());
    const std::size_t count = positions.value_count();
    for (int c = 0; c < 3; ++c)
    {
        lo[c] = values[c];
        hi[c] = values[c];
    }
    for (std::size_t i = 1; i < count; ++i)
    {
        for (int c = 0; c < 3; ++c)
        {
            const float v = values[i * 3 + static_cast<std::size_t>(c)];
            if (v < lo[c])
            {
                lo[c] = v;
            }
            if (v > hi[c])
            {
                hi[c] = v;
            }
        }
    }
    return true;
}

// 节点的**局部空间**盒（glTF 2.1 `boundingVolume` 要的正是它）：
//   - 几何叶子：顶点 AABB（顶点数据本就写在节点本地空间）
//   - 组节点：**各子节点子树盒的并集** —— `child->accept(ComputeBounds)` 给出的正是
//     "C 的子树在 **C 的父系 = 本节点本地空间**"里的盒（`ComputeBounds` 进入 C 时压入 C 自己的矩阵）
// ⇒ **"父包住后代"由构造保证**：父盒 = 子盒并集 ⊇ 每一项 `M_C * V_C`，更深层逐级成立 ✓
// （规范硬要求见 `nodes/compute_bounds.h` 的坐标系语义段）。
// 返回 false = 子树内没有任何带位置数据的几何（`boundingVolume` 本就可选 ⇒ 静默省略）。
inline bool node_local_box(const Node& node, dbox& out)
{
    out.reset();
    if (const auto* geometry = dynamic_cast<const Geometry*>(&node); geometry != nullptr)
    {
        if (geometry->vertex_array == nullptr)
        {
            return false;
        }
        float lo[3] = {0.0f, 0.0f, 0.0f};
        float hi[3] = {0.0f, 0.0f, 0.0f};
        if (!local_bounds(*geometry->vertex_array, lo, hi))
        {
            return false;
        }
        out.add(static_cast<double>(lo[0]), static_cast<double>(lo[1]), static_cast<double>(lo[2]));
        out.add(static_cast<double>(hi[0]), static_cast<double>(hi[1]), static_cast<double>(hi[2]));
        return out.valid();
    }

    if (const auto* mesh = dynamic_cast<const Mesh*>(&node); mesh != nullptr)
    {
        // Mesh（v8 拆分）：遍历 primitives 算并集（与 Group 遍历 children 同口径）。
        for (const auto& primitive : mesh->primitives())
        {
            if (primitive == nullptr)
            {
                continue;
            }
            ComputeBounds visitor;
            primitive->accept(visitor);
            if (visitor.bounds.valid())
            {
                out.add(visitor.bounds);
            }
        }
        return out.valid();
    }

    const auto* group = dynamic_cast<const Group*>(&node);
    if (group == nullptr)
    {
        return false;
    }
    for (const auto& child : group->children())
    {
        if (child == nullptr)
        {
            continue;
        }
        ComputeBounds visitor;
        child->accept(visitor);
        if (visitor.bounds.valid())
        {
            out.add(visitor.bounds);
        }
    }
    return out.valid();
}

// `mat4` 在 asg 是**内存连续的 16 个 float**（列主序，与 glTF `matrix` 同序）
// ⇒ 直接按 float 展开即规范要求的列主序，**无需转置**。
inline bool is_identity(const mat4& m)
{
    const auto* v = reinterpret_cast<const float*>(&m);
    for (int i = 0; i < 16; ++i)
    {
        const float expected = (i % 5 == 0) ? 1.0f : 0.0f;
        if (v[i] != expected)
        {
            return false;
        }
    }
    return true;
}

// `shapes[]` 去重键：类型 + 至多 3 个参数（sphere 用 p[0]；plane 用 p[0],p[1]；
// box/capsule/cylinder 用全 3）。与 `build_shape` 的写出参数一一对应。
struct ShapeKey
{
    ShapeType type;
    float p[3];
    bool operator==(const ShapeKey& rhs) const noexcept
    {
        return type == rhs.type && p[0] == rhs.p[0] && p[1] == rhs.p[1] && p[2] == rhs.p[2];
    }
};


class Builder
{
public:
    // `bin_uri` 为空 = **Binary（GLB）**：`buffers[0]` **不写 `uri`**
    //（规范：无 `uri` ⇒ GLB MUST 含一个 BIN chunk，载荷即该 chunk）。
    // `embedded`：`{Compat, Embedded}` ⇒ buffer 的 `uri` 是 **Data URI**（在 build() 里生成，
    // 因为"内联"必须有**完整载荷**才谈得上 —— 载荷要到遍历结束才定稿）。
    Builder(const GltfWriteOptions& options,
            std::string bin_uri,
            std::string generator,
            bool embedded,
            Path texture_base,
            std::string texture_uri_prefix) :
        options_(options),
        bin_uri_(std::move(bin_uri)),
        generator_(std::move(generator)),
        embedded_(embedded),
        texture_base_(std::move(texture_base)),
        texture_uri_prefix_(std::move(texture_uri_prefix))
    {
    }

    bool build(const ref_ptr<Object>& root);
    std::string json() const;
    const std::vector<std::uint8_t>& bin() const noexcept { return bin_; }

private:
    using Alloc = rapidjson::Document::AllocatorType;
    using SizeType = rapidjson::SizeType;

    Alloc& alloc() { return doc_.GetAllocator(); }

    // 取（必要时建）根级数组。⚠️ 必须**现取现用**：不得跨 AddMember/PushBack 持有引用
    //（rapidjson 数组内部是指针表，扩容后旧引用失效）。
    rapidjson::Value& array(const char* key);
    // 取 nodes[index]（同上：每次现取）。
    rapidjson::Value& node_at(std::size_t index) { return doc_["nodes"][static_cast<SizeType>(index)]; }
    // 取（必要时建）**节点级** `extensions` 对象 —— 同一节点的多个扩展必须**合并**进同一个
    // 对象：rapidjson 的 `AddMember` 不查重，直接加两个同名键会产出（含重复键的）非法 JSON。
    // ⚠️ 与 `array` / `node_at` 同规矩：现取现用，不跨 AddMember 持引用。
    rapidjson::Value& node_extensions(std::size_t index)
    {
        rapidjson::Value& node = node_at(index);
        if (!node.HasMember("extensions"))
        {
            node.AddMember("extensions", rapidjson::Value(rapidjson::kObjectType), alloc());
        }
        return node["extensions"];
    }

    // 返回 nodes 索引；-1 = 本节点跳过（已 warn）。**先序**：先占位，再递归子节点。
    // ⚠️ 递归实现 ⇒ 深树受栈深限制（首期接受；将来可改显式栈）。
    int build_node(const Node& node);

    // ---- v7 `V7.5`：动画写出 ----
    // 通道的 `target.node` 必须用**新**节点索引（写出时会重新编排），所以要先记映射。
    std::vector<std::pair<const MatrixTransform*, int>> node_indices_;

    // ---- v7 往返 R1：蒙皮写出（`skins[]` + `JOINTS_0`/`WEIGHTS_0`）----
    //
    // 归属与读侧一致：`Group::skeleton()`（`SkeletonData`）—— glTF 的 `skin` 是**节点级**。
    // 写出分两步：① `build_node` 期间只**登记**（此时关节节点可能还没写出、拿不到索引）；
    //             ② 全部节点写完后 `write_skins()` 统一产出 `skins[]` 并回填 `node.skin`。
    [[nodiscard]] int node_index_of(const MatrixTransform* transform) const;
    int build_skin(const SkeletonData& data);
    void write_skins();
    // `JOINTS_0`：规范只允许 UNSIGNED_BYTE / UNSIGNED_SHORT ⇒ 不能走通用 `build_accessor`（那会写 FLOAT）。
    int build_ubyte4_accessor(const float* values, std::size_t count);
    // `MAT4` 的 FLOAT accessor（逆绑定矩阵；16 分量 ⇒ 通用版本上限 4 不够用）。
    int build_mat4_accessor(const float* values, std::size_t count);

    std::vector<std::pair<const SkeletonData*, int>> skin_indices_;   // 去重：同一骨架只写一次
    std::vector<std::pair<std::size_t, const SkeletonData*>> pending_skins_; // (node 索引, 骨架)

    // 写一个 FLOAT accessor（动画专用：时间轴 SCALAR / 值 VEC3|VEC4）。
    // `min`/`max` 对**时间轴是规范要求**（`animation.sampler.input` 必须带），故一并计算。
    int build_float_accessor(const float* values, std::size_t count, std::size_t components,
                             const char* type_name);

    // 递归找 `AnimationGroup` 并写出 `animations[]`（对齐 glTF / vsgXchange 的结构）。
    void write_animations(const Node& root);
    // 返回 meshes 索引；-1 = 无法导出（已 warn）。
    int build_mesh(const Geometry& geometry);
    // v8 拆分：Mesh 的多 primitive 版本（一个 mesh 含多个 primitive）。
    int build_mesh(const Mesh& mesh);
    // 建单个 primitive 的 JSON（不含 push meshes）；成功返回 true 并填 out。
    bool build_primitive(const Geometry& geometry, rapidjson::Value& out);
    // 返回 materials 索引（按 `Material*` 去重）。
    int build_material(const Material& material);
    // 返回 images 索引（按 `Image*` 去重）。承载形态随容器：
    //   External ⇒ 落 `textures/tex_<n>.png` 文件 + `uri`（相对名）；Embedded ⇒ **图片 data URI**
    //   （`data:image/png;base64,…` —— 实测校验器允许，与 buffer 的 data URI 规则不同）；
    //   Binary（GLB）⇒ 追加进 BIN chunk + `bufferViews[]` + `bufferView` + `mimeType`。
    // -1 = 无法导出（编码失败等，已 warn）。**绝不**写半截字节（实测：校验器真的解码图片）。
    // 公共实现（`codec` 选编码器 + 去重容器 + `mimeType` / 扩展名；`color_data` 只对 KTX2 有意义）。
    int build_image_impl(const Image& image, GltfImageCodec codec, bool color_data);
    int build_image(const Image& image);
    // 同上，但产**第二源**条目（`EXT_texture_webp` / `KHR_texture_basisu`，`images_second_` 独立去重）。
    // 仅 `image_codec != Png` 时调用；返回 -1 ⇒ 该纹理只留 PNG 回退（**不算错误**，见 D102）。
    int build_second_image(const Image& image, bool color_data);
    // 返回 samplers 索引（按 `Sampler*` 去重）。-1 = 不写该采样器（材质里亦不带 `sampler`）。
    int build_sampler(const Sampler& sampler);
    // 返回 textures 索引（按 `{source, second_source, sampler}` 去重）。
    // `second_index >= 0` ⇒ 额外写 `extensions.<第二源扩展>.source`（核心 `source` 保持 = 回退）。
    int build_texture(int image_index, int second_index, int sampler_index);
    // 返回 accessors 索引（按 `Data*` + target 去重）；-1 = 数据不受支持（已 warn）。
    int build_accessor(const Data& data, bool indices);
    int add_buffer_view(std::size_t offset, std::size_t length, int target);
    // 顶层 `shapes[]` 索引（按 `ShapeKey` 去重）。
    // 2.1 的 `boundingVolume` **不含几何**（`shape` 索引 + TRS）⇒ 几何必须落在 `shapes[]`。
    // `build_shape`：按 `Shape` 的具体类型写 box/sphere/capsule/cylinder/plane（roadmap_v8 B.1 L1）。
    int build_shape(const Shape& shape);
    // box 尺寸三元组（AABB→box 路径复用；Shape 的 box 分支经 `build_shape` 分派）。
    int build_box_shape(const float size[3]);
    // `extensions.KHR_lights_punctual.lights[]` 索引（按灯的**自身参数**去重 —— 位置/朝向属
    // 节点本地 TRS、不属灯资源 ⇒ 同参数、不同位置的灯**共享**一条资源）。-1 = 无法表达（已 warn）。
    int build_light(const Light& light);
    // 顶层 `cameras[]` 索引（按**投影参数**去重 —— 位姿属节点）；-1 = 投影无法表达（已 warn）。
    int build_camera(const Camera& camera);
    // `extras` 写入：D94 元数据通道（空表不写键）+ Native 档的稳定身份保留键 `_asg_uuid`。
    // 参数取 `const Asset&`（编译期保证调用方传的确实是"会被写出的资产对象"）。
    void add_extras(rapidjson::Value& object, const Asset& source);
    // 追加字节（4 字节对齐），返回起始偏移。
    std::size_t append_bytes(const void* data, std::size_t size);
    // `EXT_mesh_gpu_instancing` 的**反向折叠**（读侧"展开成 N 个 `MatrixTransform`"的逆运算）：
    // 命中 ⇒ 已在本节点写好 `mesh` + `extensions`，并把被折叠的实例子节点填进 `folded`
    //（调用方**不得**再单独写出它们）；未命中 / 无法无损表达 ⇒ false（一字节不改，按普通子节点走）。
    bool fold_instancing(const Group& group, std::size_t index, std::vector<const Node*>& folded);

    GltfWriteOptions options_;
    std::string bin_uri_;
    std::string generator_;
    bool embedded_ = false; // `{Compat, Embedded}`：buffer 的 `uri` 走 Data URI（不产旁路 `.bin`）
    rapidjson::Document doc_;
    std::vector<std::uint8_t> bin_;
    std::vector<AccessorKey> accessors_;
    std::vector<MeshKey> meshes_;
    std::vector<ShapeKey> shapes_; // 去重键：类型 + 至多 3 参数
    // 去重键：{类型码, r, g, b, intensity, 内锥, 外锥}（类型码 0=平行 1=点 2=聚光）
    std::vector<std::array<float, 7>> lights_;
    std::vector<std::array<float, 4>> cameras_; // 去重键：{yfov, aspectRatio, znear, zfar}
    // 遍历期的**祖先世界变换**：相机的视图矩阵是**世界空间**的 ⇒ 要除去祖先变换才是 glTF 需要的
    // **局部**矩阵（否则祖先会被施加两次）。灯不受它影响（灯的 position/direction 本就是局部量）。
    mat4 ancestor_world_;
    std::vector<const Material*> materials_;
    // 纹理三件套的去重容器（与 materials_ / lights_ / shapes_ 同一手法：按**源对象**或参数键去重）
    // 贴图去重容器（按**源对象**去重）。⚠️ 必须存 **`images[]` 的全局下标**，不能存"本容器下标" ——
    // 两种编码**交错**写进同一个 `images[]` ⇒ 容器下标与全局下标**不等**。实测踩到：emissive 与
    // baseColor 引用同一 `Image` 时，WebP 侧去重命中返回容器下标 0 ⇒ 写出"第二源指向 PNG 条目"
    // 的**坏引用**（位图仍在，但语义错了，且第三方校验器不会报 —— 它只看引用是否越界）。
    struct ImageKey
    {
        const Image* image = nullptr;
        int index = -1; // `images[]` 的**全局**下标
        // 只对第二源有意义：KTX2 的 DFD 色彩空间随**材质槽**变（色彩 / 非色彩）⇒ 同一个 `Image*`
        // 在两种用途下必须各占一条（否则复用到的 DFD 与用途不符）。PNG 档恒 true（无此维度）。
        bool color_data = true;
    };
    std::vector<ImageKey> images_;        // PNG 条目（本容器下标 = 旁路文件名序号）
    std::vector<ImageKey> images_second_; // 第二源条目（同上，独立序号 ⇒ 同图共享 stem `tex<n>`）
    std::vector<const Sampler*> samplers_; // 去重键：`Sampler*`
    std::vector<std::array<int, 3>> textures_; // 去重键：{source, second_source, sampler}
    bool warned_wrap_w_ = false;               // W 轴寻址不可表达（glTF 无 wrapR）只提示一次
    bool warned_anisotropy_ = false;           // 各向异性不可表达只提示一次
    // External 容器下贴图的落盘前缀与 `uri` 相对名（`remove_extension(.gltf)` + `_tex<n>.png|.webp|.ktx2`）。
    // ⚠️ 不建子目录：io 的 path.h 没有"取目录"设施（实测 0 命中）⇒ 与 `.bin` 同目录最省事也一致。
    Path texture_base_;
    std::string texture_uri_prefix_;
    bool warned_texture_ = false;
    bool warned_shader_ = false;
    bool visibility_used_ = false; // 有节点写了 `KHR_node_visibility` ⇒ 根级须声明 extensionsUsed
    bool emissive_strength_used_ = false; // 有材质写了 `KHR_materials_emissive_strength` ⇒ 同上
    bool unlit_used_ = false;             // 有材质写了 `KHR_materials_unlit` ⇒ 同上
    bool texture_transform_used_ = false; // 有 textureInfo 写了 `KHR_texture_transform` ⇒ 同上
    bool sheen_used_ = false;             // 有材质写了 `KHR_materials_sheen` ⇒ 同上
    // v8 主线二（2026-11-05）：clearcoat / ior / specular 的 `extensionsUsed` 声明标志。
    bool clearcoat_used_ = false;
    bool ior_used_ = false;
    bool specular_used_ = false;

    // 写一个 textureInfo：`index` + 非恒等时附 `KHR_texture_transform`（v7 往返 R4b）。
    // 抽出来是因为**五处**（baseColor / metallicRoughness / emissive / occlusion / normal）写法相同。
    void apply_texture_transform(rapidjson::Value& info, int index, const TextureTransform& transform);

    // 材质级扩展的**合并入口**（v7 往返 R4）：材质上可能同时有多个扩展
    // （emissive_strength + unlit）⇒ 必须复用同一个 `extensions` 对象，
    // 否则第二次 `AddMember("extensions", ...)` 会触发 rapidjson 的重复成员断言。
    rapidjson::Value& material_extensions(rapidjson::Value& material);
    // 有纹理写了第二源（`EXT_texture_webp` / `KHR_texture_basisu`，两者互斥）⇒ 同上（`D102`）
    bool second_source_used_ = false;
    bool instancing_used_ = false; // 有节点写了 `EXT_mesh_gpu_instancing` ⇒ 根级须声明 extensionsUsed
    bool warned_emissive_strength_ = false; // 强度越界（规范 minimum 0）只提示一次
    bool warned_occlusion_strength_ = false; // v6 批次 3 步 1：遮蔽强度越界（minimum 0）只提示一次
    bool warned_normal_scale_ = false;       // v6 批次 3 步 2：法线强度 NaN（规范无下限）只提示一次
};

// v7 阶段 2：`write_file` 原先是被匿名命名空间包着的**自由函数**（不属于 `Builder`），
// 拆分后入口与 `core` 都可能用到 ⇒ 提到头里并标 `inline`。
inline bool write_file(const Path& path, const void* data, std::size_t size)
{
    std::ofstream out(std::filesystem::path(path.native()), std::ios::binary | std::ios::trunc);
    if (!out)
    {
        warn("write_gltf: 无法写入文件 '{}'", path.string());
        return false;
    }
    out.write(static_cast<const char*>(data), static_cast<std::streamsize>(size));
    if (!out)
    {
        warn("write_gltf: 写入文件 '{}' 时出错", path.string());
        return false;
    }
    return true;
}

} // namespace io_detail
} // namespace asg