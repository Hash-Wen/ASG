# asg_examples

面向使用方的**演示**（对齐 `vsgExamples`）。项目自身的质量保障工具**不在这里**（它们在总集的 `asg_verification/`）。

> ✅ **状态（2026-10-08）**：本仓**已可独立构建**（`roadmap_v5` **V5.3.1** 落地）—— 自带
> `CMakeLists.txt`（**双形态**：总集 `add_subdirectory` / 独立 `find_package`）、`CMakePresets.json`、
> `vcpkg.json`；三条坑（`/utf-8` + shader 契约资产部署 + 运行期 DLL **整目录**拷）照
> `cmake/consumer_template/` 固化。✅ **V5.3.3 已收口（2026-10-09）**：四后端出窗**人眼抽验**完成（`viewer` / `checker_texture` /
> `model_viewer -q` / `data_bridge_demo` 均无异常；细节见 `CHANGELOG` **C45**）。⚠️ 运行须知：默认资产按 **CWD** 解析
> ⇒ **须在 exe 目录下运行**。

## 示例

| 示例 | 演示内容 | 备注 |
|---|---|---|
| `viewer` | 最小可用 Viewer（窗口 + 场景图 + 多后端 `-m d3d11/d3d12/gl/vk`） | 需 GPU |
| `checker_texture` | 程序化棋盘格 → 纹理 → 贴图盒体 | 需 GPU |
| `data_bridge_demo` | obj 经数据桥导入 → asg 场景图 | **控制台**示例（**不需 GPU**、无窗口；打印场景树后退出） |
| `model_viewer` | 真实 glTF/obj + 贴图 + Trackball 查看 | 需 GPU |

> ℹ️ **运行位置**：`model_viewer` 的默认模型 `model_viewer_demo/box.obj` 由 CMake 拷到 **exe 所在目录**，
> 且程序按「**先 exe 目录、再 CWD**」解析相对路径（与 `asg_verification/scene_diff` 同一手法）⇒ 从任意
> 工作目录（IDE / 双击 / CI）启动都能找到默认资产。命令行传入的自定义模型路径同样先试 exe 目录，
> 故**绝对路径最稳**（如 `model_viewer D:\models\x.obj`）。

## 接入方式

**与 `cmake/consumer_template/` 同一套**：`/utf-8`（MSVC）+ shader 契约资产部署（`asg_SHADER_DIR`）+
运行期 DLL **整目录**拷贝（`asg_RUNTIME_DIR`，勿用不递归的 `$<TARGET_RUNTIME_DLLS:>`）⇒ 本仓本身就是
"消费方模板"的样板。

## 独立构建

```bash
# 前置：先把库仓与桥仓构建 + 安装到一个前缀（或用 CMAKE_PREFIX_PATH 指到已有的）
cd <总集仓根> && cmake --build --preset default --config Debug && cmake --install .build --config Debug

set VCPKG_ROOT=<你的 vcpkg 根>                    # 机器相关，不入库
set ASG_PREFIX_PATH=<总集的 .install 前缀>

cmake --preset default                                   # 独立配置（→ asg_examples/.build）
cmake --build --preset default --config Debug            # → .build/bin/Debug/*.exe
```

`ASG_PREFIX_PATH` 必须能 `find_package(asg)` 与 `find_package(asg_data_bridge)`（上面那条 `cmake --install`
一次装好两个包）。**资产自带**：`box.obj` 随本仓（`data_bridge_demo/`），构建时拷到运行目录；
**零跨仓路径**（V5.2.4 定案）。

## 依赖

`asg`（asg_scene_graph，MIT）· `asg_data_bridge`（MIT）· `glfw3`（zlib/libpng，按 `roadmap_v5` **MD9** 归本层）。

## 许可证

**MIT**（拆仓时复制总集根的 `LICENSE`）。
