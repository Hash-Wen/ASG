#pragma once

// ---------------------------------------------------------------------------
// 几何压缩解码（**库内部**，不进公共 API）：glTF 里两类"数据不在文件里"的承载。
//
// 为什么放在库内：读 glTF 是 io 域的职责（`io/gltf*.cpp`），而这两类扩展各自要求一个第三方
//   解码器 ⇒ 由 io 域提供这一步，`gltf_read.cpp` 不直接碰 draco / meshopt 的头。
//
// 分工（挂载层级不同，接入点也不同）：
//   - `KHR_draco_mesh_compression`：挂在 `primitive.extensions`，把**整个 primitive** 的属性
//     与拓扑压进一条 Draco 流 ⇒ 其对应 accessor **没有 `bufferView`**（这正是它不能走
//     `build_accessor` 的原因）⇒ 走 `decode_draco_primitive`。
//   - `EXT_meshopt_compression`：挂在 `bufferViews[i].extensions`，压的是**单个视图**的字节
//     ⇒ 在 `Reader::view_payload` 里**透明解压**，对上层（`build_accessor` / `view_region`）
//     完全无感 ⇒ 走 `decode_meshopt_view`。
//
// 为什么这两个进库本体（2026-10-13 素材库兼容性审计后定）：不实现解码就**整份文件读不出**，
//   不是"少一张贴图"那种可降级项 ⇒ 属 io 域读 glTF 的必要环节。两者都**无传递依赖**，与 stb
//   同一处置（PRIVATE、只在 io 域内部）。图片**容器**类扩展的归属按 **D102**（判据 = **本体能否承载**，
//   2026-10-16 修订；原「是否 Khronos 注册（Ratified）」降级为排期依据）：`EXT_texture_webp` /
//   `KHR_texture_basisu`（**均已落地**，`C66` / `C67`）与 `EXT_texture_avif` **皆归 io 域** —— 贴图容器
//   正是本体 `Image` / 贴图机制承载得下的东西；AVIF 仅**归属**如此，实现仍按「无消费者不补」等触发。
//
// 反量化判据（与 three.js `GLTFLoader` 同口径）：Draco 侧给出的是"按 accessor 声明的
//   `componentType` 存放的原始值"（若编码器用了 Draco 自身的量化变换，解码时已还原成 FLOAT32）
//   ⇒ 本层只补 `normalized` 那一步反量化，公式与 `gltf_read.cpp` 的 `read_element_float`
//   **完全一致**；**不做** min / max 线性重映射（three.js 亦不做）。
// ---------------------------------------------------------------------------

#include <asg/nodes/geometry.h>

#include <cstddef>
#include <cstdint>
#include <string>
#include <vector>

namespace asg::detail
{

// Draco 的一个属性描述 —— 由 `gltf_read.cpp` 从扩展 `attributes` 映射 + 对应 accessor 取出。
struct DracoAttribute
{
    std::string semantic;         // glTF 属性名：POSITION / NORMAL / TEXCOORD_0 / COLOR_0
    std::uint32_t unique_id = 0u; // 扩展 `attributes` 里给出的 Draco unique id
    int component_type = 0;       // 对应 accessor 的 `componentType`（5126 = FLOAT …）
    std::string type;             // 对应 accessor 的 `type`：VEC2 / VEC3 / VEC4
    bool normalized = false;      // 对应 accessor 的 `normalized`
};

// Draco 流 → 填 `geometry` 的数组成员。
// 顶点序号 = Draco **点序号**，属性按点逐点铺开 ⇒ 索引与属性天然对齐（不必依赖 Draco 的属性
// 去重表，代价是可能丢一点去重收益 —— 本引擎的诉求是"能正确读进来"而非省内存）。
// `index_component_type` = `primitive.indices` 那个 accessor 的 `componentType`
// （5125 = UNSIGNED_INT ⇒ `UIntArray`，否则 `UShortArray`；Draco 流**必带拓扑** ⇒ 无论 accessor
// 是否声明都会建索引，缺声明时按 `UShortArray` 建）。
// 失败 ⇒ false 并 warn；`geometry` 可能被部分写入 ⇒ 调用方应丢弃该 primitive。
bool decode_draco_primitive(const void* data, std::size_t size, const std::vector<DracoAttribute>& attributes,
                            int index_component_type, Geometry& geometry);

// meshopt 压缩视图的解码参数 —— 形态与 three.js `GLTFMeshoptCompression` 对齐：**压缩载荷与
// 全部参数都来自扩展对象**，`bufferView` 自身的 `buffer` / `byteOffset` 不参与定位。
struct MeshoptView
{
    const void* data = nullptr; // 压缩载荷起点
    std::size_t size = 0u;      // 压缩载荷字节数
    std::size_t count = 0u;     // 元素个数（属性视图 = 顶点数；索引视图 = 索引数）
    std::size_t stride = 0u;    // 每元素字节数
    int mode = 0;               // 0 = ATTRIBUTES / 1 = TRIANGLES / 2 = INDICES
    int filter = 0;             // 0 = NONE / 1 = OCTAHEDRAL / 2 = QUATERNION / 3 = EXPONENTIAL
};

// 解压结果写入 `out`（长度 = `count × stride`）。失败 ⇒ false 并 warn（`view_index` 仅用于日志定位）。
bool decode_meshopt_view(const MeshoptView& view, std::vector<std::uint8_t>& out, std::uint32_t view_index);

} // namespace asg::detail
