#pragma once

// ---------------------------------------------------------------------------
// 外部模型导入（数据桥，v7 `C25`）
//
// **分工（2026-10-20 用户口径）**：
//   - **格式解析**归桥：ASG 主线不支持的格式（`.obj` 起步）由**assimp** 读；
//     ASG 已支持的（`.gltf/.glb`）**不走桥**，直接用 `asg::read_gltf`。
//   - **图像解码**归 ASG：材质贴图路径交给 `asg::read_image_file`
//     （ASG 已支持 PNG/JPEG/WebP/KTX）⇒ **桥里不出现第二套 stb**。
//
// 形态：**独立动态库**（对齐 VSG 的 `vsgXchange`）—— ASG 主线**不依赖**本仓，
//   只有需要额外格式的消费方（示例 / 工具）才链接。
//
// 产物与 glTF 读器同构（`Group` + 每材质一个 `Geometry`）⇒ 渲染路径零改动。
// ---------------------------------------------------------------------------

#include <asg/db/export.h>

#include <asg/io/path.h>
#include <asg/nodes/node.h>

#include <string>

namespace asg::db
{

// 用 assimp 导入 `filename`（OBJ 已验证；其余 assimp 支持的格式未专门验证）。
// 处理：三角化 + 顶点合并 + **烘焙节点变换**（`PreTransformVertices`）+ UV 翻转（OBJ 与 glTF 的 UV 原点不同）。
// 失败（文件打不开 / 没有网格）⇒ 返回空 `ref_ptr` 并 `warn`。
// `flip_uv`（默认 true）：OBJ 的 `vt` 原点在左下，glTF 在左上 ⇒ 需要 `v' = 1 - v` 才能与 ASG 的
// glTF 约定一致。留成参数是为了**可 A/B**：某些资产/管线若已自行翻转，传 false 即可。
// `only_mesh`（调试用，默认 -1 = 全部）：只导入第 N 个网格 —— 用于逐网格排查
//   "哪个网格是带贴图的真几何 / 哪个是平色壳"。
// `double_sided`（默认 true）：桥默认把 OBJ 材质设为双面（OBJ 无此概念，基线工具同款）。
//   传 false 用于**验证后端是否真的按 PSO 剔除背面**（开放面片 + 背面视角下应当看不见）。
[[nodiscard]] ASG_DB_API ref_ptr<Node> read_model(const Path& filename, bool flip_uv = true,
                                                  int only_mesh = -1, bool double_sided = true);

// OSGB 探针（v8 B.3 解析层）：用 generic-osgb（零 OSG 依赖）读 `.osgb/.osgt`，
// 返回**对象类名统计**（IR 视图），用于验证"文件能读、类子集有哪些"。
// 这是调试入口，不是 `read_osgb`（后者要写 `AsgSceneBuilder` 映射，后续）。
[[nodiscard]] ASG_DB_API std::string debug_osgb(const Path& filename);

// OSGB 读取（v8 B.3 解析层）：用 generic-osgb 读 `.osgb/.osgt`，经 `AsgSceneBuilder`
// 把 `SceneIR` 映射成 asg 场景图（`Geometry` / `Group` / `MatrixTransform` / `LOD` /
// `PagedLOD` / `Material`）。
// 首期覆盖：几何（顶点/法线/颜色/UV + 索引）、树（Geode/Group/MatrixTransform）、
// LOD/PagedLOD（range/分页文件名）、基础材质（diffuse→base_color、emission→emissive）。
// 暂不做：贴图（Image/Texture2D/StateSet）与高级材质（specular/shininess）。
// 失败（打不开 / 无对象）⇒ 空 ref_ptr 并 warn。
[[nodiscard]] ASG_DB_API ref_ptr<Node> read_osgb(const Path& filename);

} // namespace asg::db
