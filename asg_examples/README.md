# asg_examples

面向使用方的**演示**（对齐 `vsgExamples`）。项目自身的质量保障工具**不在这里**（它们在总集的 `asg_verification/`）。

> ⚠️ **状态（2026-09-24）**：本仓**尚未**"独立可构建" —— 当前由总集构建（`roadmap_v5` V5.3.1~V5.3.3
> 待做，且四演示的抽验需 GPU 环境）。库仓 `asg_scene_graph` 已先行独立化，本仓届时按
> `cmake/consumer_template/` 的同一套接入。

## 示例

| 示例 | 演示内容 | 备注 |
|---|---|---|
| `viewer` | 最小可用 Viewer（窗口 + 场景图 + 多后端 `-m d3d11/d3d12/gl/vk`） | 需 GPU |
| `checker_texture` | 程序化棋盘格 → 纹理 → 贴图盒体 | 需 GPU |
| `data_bridge_demo` | obj 经数据桥导入 → asg 场景图 | 需 GPU |
| `model_viewer` | 真实 glTF/obj + 贴图 + Trackball 查看 | 需 GPU |

## 接入方式

**与 `cmake/consumer_template/` 同一套**：`/utf-8`（MSVC）+ shader 契约资产部署（`asg_SHADER_DIR`）+
运行期 DLL **整目录**拷贝（`asg_RUNTIME_DIR`，勿用不递归的 `$<TARGET_RUNTIME_DLLS:>`）⇒ 本仓本身就是
"消费方模板"的样板。

## 依赖

`asg`（asg_scene_graph，MIT）· `asg_data_bridge`（MIT）· `glfw3`（zlib/libpng，按 `roadmap_v5` **MD9** 归本层）。

## 许可证

**MIT**（拆仓时复制总集根的 `LICENSE`）。
