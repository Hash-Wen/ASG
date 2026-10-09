# asg_scene_graph

`asg` 的**库本体**：场景图（scene graph）+ 渲染后端（多后端，Diligent）+ app。C++20，命名空间 `asg::`。

> 本目录既是**独立仓**（自带顶层 `CMakeLists.txt` / `CMakePresets.json` / `vcpkg.json` / 包配置 /
> 单元测试），也可被总集以 `add_subdirectory(asg_scene_graph)` 纳入 —— **两条路径共用同一份构建
> 定义**，库内路径一律锚 `PROJECT_SOURCE_DIR`（= 本目录）。

## 从零 → 配置 → 构建 → 跑（最短路径）

前置：Windows + MSVC（VS 2022）+ vcpkg；以及 **Diligent Engine 的 install 产物**（含 `include/<组件>`
与 `lib/<组件>/<配置>`）。

```powershell
# 1) 两处**机器相关**路径走环境变量（有意不入库；未设 DILIGENT_INSTALL_DIR 会以明确信息 FATAL）
$env:VCPKG_ROOT           = "<vcpkg 根>"                 # 需含 scripts/buildsystems/vcpkg.cmake
$env:DILIGENT_INSTALL_DIR = "<DiligentEngine>/INSTALL"

# 2) 配置（库仓自带 presets，无需手敲生成器/三元组/路径）
cmake --preset default

# 3) 构建 + 跑门禁（无 GPU 环境务必加 -LE gpu）
cmake --build --preset default
ctest --preset default -LE gpu
```

**判据（2026-10-09 本机实测）**：`configure` ⇒ `Configuring done` / `Generating done` ✓；
`ctest -C Debug -LE gpu` ⇒ **13/13 passed**（**5** 组 Catch2 单测 + **8** 条**官方 glTF 校验器**门禁）。
> ⚠️ 总集侧同一组是 **17 条**（额外含 4 条文档 / 审计断言，只注册在总集）。
> 说明：`doc_changelog_length`（CHANGELOG 篇幅断言）归**总集**，独立仓不注册它 ✓ 属预期。

## 内容

    include/asg/{core,maths,nodes,state,io,ui,app,backend}   # 公共头（#include <asg/...>）
    src/{core,maths,nodes,state,io,ui,app,backend}           # 实现（单库 asg，SHARED）
    resources/shaders/                                       # shader 契约资产（随库安装到 share/asg/shaders）
    cmake/asg-config.cmake.in                                # 包配置模板（含 PUBLIC 依赖 find_dependency）
    cmake/validate_gltf.cmake                                # 外部校验门禁脚本（交给 CTest 调用）
    tests/                                                   # Catch2 单测 + 外部校验用例
    CMakeLists.txt · CMakePresets.json · vcpkg.json

## 依赖

| 依赖 | 许可证 | 备注 |
|---|---|---|
| **DiligentEngine** | Apache-2.0 | 渲染后端；**独立构建**，经 `DILIGENT_INSTALL_DIR`（**必填**）引用其 install 产物 |
| **glfw3** | zlib/libpng | 窗口；⚠️ 按 `roadmap_v5` MD9 **暂留**，窗口抽象落地后下移到示例层并从本仓 manifest 移除 |
| **rapidjson** | MIT | glTF `extras` JSON 桥（io 域，D94）；**PUBLIC** ⇒ 包配置须 `find_dependency` |
| **Catch2** | BSL-1.0 | 仅测试期 |

## 消费方式（只用 install 产物）

```cmake
find_package(asg CONFIG REQUIRED)
target_link_libraries(app PRIVATE asg::scenegraph)   # 导出名 scenegraph，**产物名仍是 asg**（asg.dll / libasg.a）
# 包配置额外暴露两个变量（用于部署）：
#   asg_SHADER_DIR    shader 契约资产（拷到 exe 同目录 shaders/，运行期按 exe 同目录解析）
#   asg_RUNTIME_DIR   运行期 DLL（整目录拷到 exe 旁；$<TARGET_RUNTIME_DLLS:> 不递归，勿替代）
```

接入样板见 `cmake/consumer_template/`（内含"变量齐备性断言" ✓）。**判据（2026-09-24）**：独立
`install` 后干净探针 `find_package(asg)` **编译 / 链接 / 运行 `EXIT=0`** ✓（CHANGELOG C3 节）。

## 写给接手的人：三条只有"独立构建/消费方"才暴露的坑（均已修）

1. **C++20 必须随 target 导出** —— 目录级 `CMAKE_CXX_STANDARD` **不外传**；缺 `target_compile_features(asg PUBLIC cxx_std_20)` 时，消费方按 MSVC 默认标准编公开头会直接报 `C7525`。
2. **PUBLIC 依赖必须有 `find_dependency`** —— 导出接口里是依赖的**真名**（如 `RapidJSON`）；包配置不解它 ⇒ 消费方把它当裸库名去找 `.lib`（纯头文件本无）。
3. **运行期产物必须同目录** —— `CMAKE_RUNTIME_OUTPUT_DIRECTORY = ${CMAKE_BINARY_DIR}/bin/$<CONFIG>` 由**本仓**保证；否则 exe 与 `asg.dll` 分居两目录，测试/程序一跑就 `0xC0000135`（STATUS_DLL_NOT_FOUND）且**无任何可读报错**。

## 随库文档

`shader_contract`（外部 shader 契约）、`env_variables`、`gl_backend`（后端能力边界）等参考文档当前位于
**总集**的 `docs/`（拆仓后的归属见 `roadmap_v5` V5.4.2）；本仓自带的文档为 `tests/README.md` 与本节。

**协作约定见同目录 `AGENTS.md`**（`roadmap_v5` **V5.1.2** 落地）：编码规范与特殊约定、构建/测试/门禁
（含 `VCPKG_ROOT` / `DILIGENT_INSTALL_DIR` 与校验器开关）、提交与判据纪律 —— 独立成仓后即可自足使用。

## 许可证

**MIT**（拆仓时复制总集根的 `LICENSE`）。第三方依赖及其许可证见上表 —— 逐项**核对上游原文**（来源：
`DiligentEngine/INSTALL/Licenses/DiligentEngine-License.txt`、vcpkg `share/<port>/copyright`）。
