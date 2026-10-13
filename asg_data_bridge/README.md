# asg_data_bridge（占位仓）

> ⚠️ **本仓当前是占位** —— 实现已于 **2026-10-12** 整体摘除（v6「桥出局」）。
> 目录里只有 `README.md` 与占位 `CMakeLists.txt`：**不产出任何 target、不编译任何源码**。

## 原职责与摘除去向

原数据桥 = **外部数据 → asg 纯数据**（对齐 `vsgXchange`），静态库、命名空间 `asg::db`：

| 能力 | 原实现 | 现落点 / 摘除原因 |
|---|---|---|
| 模型导入（obj / gltf / glb / fbx / dae / 3ds / ply / stl） | `assimp` + `AssimpReaderWriter` | glTF 改走**库内原生** `GltfReaderWriter`（"asg × glTF 强绑定"）；其余格式**暂无入口** |
| HDR 环境图读入（Radiance `.hdr`） | `stb_image`（`stbi_loadf`） | 已迁入**库内** `asg::read_hdr`（`asg_scene_graph/include/asg/io/image_file.h`，C64） |
| RGBA8 PNG 落盘 | `stb_image_write` | 已迁入**库内** `asg::write_png`（同上） |
| 贴图解码（模型内嵌 / 外部文件） | `stb_image` | 本就在库内：`asg_scene_graph/src/io/image_codec.cpp` |

迁入库内的理由（原 `image_file.h` 头注释）：`read_hdr` / `write_png` **与 assimp 无关**，
却是**四端对拍基建**与 **IBL** 的公共前置；留在数据桥里会造成"桥一关，四端像素对拍门禁全没"。

## 摘除时同步收口的东西

- **删**：示例 `data_bridge_demo`（整个示例只为演示桥）；
- **改**：示例 `model_viewer` 与验证仓 `scene_diff` → **只吃 glTF**（`GltfReaderWriter`），
  HDR 读入 / PNG 落盘改走库内 `asg::read_hdr` / `asg::write_png`；
- **注销**：gpu 用例 `gpu_uv_tiled`（原资产 `female02` 是 `.obj`，只能靠 assimp 读）——
  判据与代价保留在 `asg_verification/CMakeLists.txt` 的用例区注释，恢复条件见 `docs/decisions/backlog.md`；
- **资产**：`female02` 随该用例移出验证仓；`ToyCar` / `FlightHelmet`（均为 glTF）保留；
- **依赖**：根 / `asg_examples` / `asg_verification` 三个 `vcpkg.json` 里的 `assimp` 已移除
  （`stb` **保留** —— 库本体 `src/io/image_codec.cpp` 需要它）。

## 重启条件

见 `docs/decisions/backlog.md`「数据桥」条。重启前需要重新拍板：① assimp 是否仍需要
（glTF 已内建）；② 多格式导入的产品口径；③ 是否仍以独立仓形态存在。
