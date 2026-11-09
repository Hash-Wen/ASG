# asg_data_bridge（数据桥）

> **独立动态库**（对齐 VSG 的 `vsgXchange`）：只负责 **ASG 主线不支持的格式**。
> ASG 主线**不依赖**本仓；需要额外格式的消费方（示例 / 工具）自行链接 `asg_data_bridge`。

## 职责边界（2026-10-20 用户口径）

| 归谁 | 内容 |
|---|---|
| **ASG 主线** | `.gltf` / `.glb`（`asg::read_gltf`）· **图像解码**（`asg::read_image_file`，PNG/JPEG/WebP/KTX2） |
| **本仓（桥）** | **格式解析**：`.obj` 起步，用 **assimp**（不手写解析器） |

调用方按扩展名分派：`.gltf/.glb` → ASG；其余 → `asg::db::read_model()`。
**图像解码不在桥里**：材质的 `map_Kd` 走 `asg::read_image_file`，避免第二套 stb。

## API

```cpp
#include <asg/db/model.h>

// flip_uv：OBJ 的 vt 原点在左下、glTF 在左上 ⇒ 默认 true 把 v 翻成 1-v。
// only_mesh：调试用，> =0 时只导入第 N 个网格（排查资产）。
ref_ptr<asg::Node> model = asg::db::read_model(path, /*flip_uv=*/true, /*only_mesh=*/-1);
```

产物与 glTF 读器同构（2026-11-01 起递归 `aiNode`）：单 mesh 节点 ⇒ `Geometry`；多 mesh 节点 ⇒ `Mesh`（聚合多材质部分）；有子节点 ⇒ `Group`。每个 `Geometry` 挂 `Material` ⇒ 渲染路径零改动。

## 导入选项

`aiProcess_Triangulate | aiProcess_JoinIdenticalVertices | aiProcess_GenSmoothNormals | aiProcess_PreTransformVertices`
（`flip_uv` 时再加 `aiProcess_FlipUVs`）。

`PreTransformVertices` = **烘焙节点变换**换"不重建层级"：本仓只承诺"读进来能画对"，不保留原始节点树。

## 三个已验证的坑（改这里之前先读）

1. **必须给 `Material::sampler`**（默认 `AddressMode::Repeat`）。
   没有 sampler 时后端按 **ClampToEdge** 采样，而 OBJ 资产常用**平铺 UV**（female02 的头发 `u∈[-3,1.6]`）
   ⇒ 超出部分全被夹到边缘像素 ⇒ **整片纯色**（表现为"头发没有贴图"）。
2. **`double_sided = true`**。OBJ 没有单/双面概念，而薄壳几何（头发片）在 D3D/VK 默认背面剔除下会**打洞**。
3. **缺 `vt` 的网格要继承 UV**。资源里常有一批"复制出来做双面/不剔除"的副本网格，它们共享几何但**没有 `vt`**，
   assimp 会返回**未初始化的垃圾 UV**（±100）。做法：按顶点位置从兄弟网格继承（见 `model.cpp` 的
   `kv_match_epsilon_ratio` / `k_inherit_min_ratio`），命中率不足则**保留几何但不绑贴图**。

> **不要用"UV 数值范围"判断合法性**：平铺 UV 合法可到 ±20，垃圾值也可能是有限数，两者数值上不可分。
> 判据只能是「跨网格一致性（继承命中率）」。

## 依赖

`assimp`（根 `vcpkg.json` 已登记；图像解码走 ASG，桥内无 stb）。

## 历史

- 2026-10-12「桥出局」：原桥（assimp，支持 obj/gltf/glb/fbx/dae/3ds/ply/stl）整体摘除，本仓变占位。
- 2026-10-20 重新起用：**只做 OBJ 验证**（`v7 C25`），仍用 assimp。
