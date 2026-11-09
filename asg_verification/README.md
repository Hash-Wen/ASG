# asg_verification

**质量保障资产**（**不是示例**）：四端对拍回归 / 材质区分验收 / 并行录制基准 / 后端最小验证与排障 /
DG 能力探针。6 个目标**全部服务于 CTest 的 `gpu` 组**（其中 **45** 条用例由本目录注册 —— `scene_diff` **30** + 探针 **15**）。

> **归属**：**第 5 个仓**（`docs/decisions/decisions.md` **D96**，2026-09-29 由 `roadmap_v5` **MD1** 定论；
> 同时把 D80 的"四库"修订为"**五仓 + 总集**"，P8 收口）。前身是 `tools/`（D79 时期"随库留在本仓"）。
>
> **状态（2026-09-29）**：**「独立可构建」已落地** —— 本仓自带顶层 `project()` + `CMakePresets.json` +
> `vcpkg.json`，与总集的 `add_subdirectory` **双形态共用同一份定义**（实测：独立 configure 10.6s →
> build **EXIT=0**，6 个目标全产出；`ctest -N` 注册 **31** 条 `gpu` 用例 —— 31 是**当时**值，现为 **45** 条）。
> **资产**：**本仓自带** `assets/{ToyCar,FlightHelmet}`（**V5.2.4 定案，2026-10-08**；两者均为 **glTF**）
> —— 零跨仓路径，`repo_coupling_audit` 豁免**已清零**；见下「独立构建」的资产段。
> ⚠️ **数据桥已回归（2026-10-20，负责 `.obj`）**：但本仓对拍/验证**只吃 glTF**（`ToyCar`/`FlightHelmet`），
> **仍不依赖** `asg_data_bridge`；HDR 读入 / PNG 落盘走库内 `asg::read_hdr` / `asg::write_png`；原 `female02`（`.obj`）
> 随 `gpu_uv_tiled` 注销而移出。

## 目标

| 目标 | 角色 | 需 GPU | 进 `gpu` 门禁 |
|---|---|---|---|
| `scene_diff` | **四端离屏对拍**：同一场景四端各出 PNG → 两阶段像素对拍（同源档严格 / GL↔VK 跨实现档 + **成片度判据**） | ✓ | ✅ **30 条** |
| `material_diff` | 同一几何 × 4 组 `base_color_factor`：材质参数区分的四端一致验收 | ✓ | ✗（人工跑） |
| `mt_stress` | 并行录制基准：`--count` 个独立 draw × `--threads 0/1/4` 的 `cpu_submit` 加速比（需 `ASG_BENCH=1`） | ✓ | ✗（人工跑） |
| `gl_minimal` | **多后端最小验证 / 排障**：对照 DG 官方 Tutorial01，不经 asg 封装直链 DG 四后端画三角形 | ✓ | ✗（人工跑） |
| `dg_array_probe` | **探针**：DG 资源数组 / descriptor indexing 支持度（5 级 × 四端，每级带 `--expect` 断言） | ✓ | ✅ **5 条** |
| `ibl_probe` | **探针**：DiligentFX IBL 全链路（BRDF LUT / 辐照度 / 预滤波 cube）四端实跑 + 逐级数值断言 | ✓ | ✅ **4 条** |

## 跑法

```bash
# GPU 集成与回归（在总集构建目录下；产物在 .build/bin/<配置>/）
ctest --preset default -C Debug -L gpu                # 57 条
ctest --preset default -C Debug -L gpu -R gpu_ibl     # 只跑 IBL 探针组

# 单个工具（各自的 --help / 长注释是权威用法）
scene_diff --scene toycar --views 3 --out <目录>
dg_array_probe -m d3d11|d3d12|gl|vk [--runtime-arrays] [--expect L0-single=ok,...]
ibl_probe      -m d3d11|d3d12|gl|vk [--expect P0-renderer=ok,...]
gl_minimal     [-m d3d11|d3d12|gl|vk]
mt_stress      --count N --threads 0|1|4
material_diff
```

> ⚠️ **门禁强度不随默认值降低**：`scene_diff` 的默认是"给人看"的简单模式（`--views 1`），门禁在
> `CMakeLists.txt` 里**写死** `--views 3`（**单一真源 = `_sd_gate_views`，只此一处**）—— 单张正面会让
> "只在特定角度可见"的缺陷假绿（实测代价：GL 侧头发发黑，正脸看不到、侧面一眼可见，而当时门禁全绿）。
> 2026-10-13 由 **6 降 3**（省一半渲染时间）：依据 —— 缺陷靠**任一非正面**方位即可暴露（两次实测翻车
> 都在 view 1..5 的任意侧后视角上现形），6 方位边际收益递减，真正的兜底是**人眼看落盘 PNG**。

## 独立构建（第 5 仓形态）

```bash
# 前置：先构建 + 安装 asg（本仓按 find_package 消费其安装产物；只吃 glTF，无需数据桥）。
# 机器相关路径走环境变量（不入库）：
$env:VCPKG_ROOT           = "<vcpkg 根>"                  # 需含 scripts/buildsystems/vcpkg.cmake
$env:ASG_PREFIX_PATH      = "<asg 的 install 前缀>"
$env:DILIGENT_INSTALL_DIR = "<DiligentEngine/INSTALL>"    # 直链 DG 的那几个目标需要

cd asg_verification
cmake --preset default
cmake --build --preset default --config Debug
ctest  --preset default -C Debug -L gpu          # 45 条（需 GPU）
```

- **双形态**：总集内 `add_subdirectory(asg_verification)` ⇒ `asg::scenegraph` 已由库仓定义，**直接复用**；
  独立构建时才走 `find_package(asg)`（本仓只吃 glTF，不依赖数据桥）。
- **shader 部署**：用 `ASG_SHADER_SOURCE_DIR`（总集 / 源码树）或 `asg_SHADER_DIR`（asg 包暴露）的**等价物**
  —— 本仓自带 `asg_verification_deploy_shaders()`（见 `CMakeLists.txt`），**不依赖**伞仓的 `asg_deploy_shaders()`。
- **资产（D97 + V5.2.4 口径）**：**默认资产 = `ToyCar`**（Khronos 样本，**CC0**；baseColor+MR+emissive
  **三通道全齐** + 3 种材质 + 4 个 glTF 扩展储备）；另带 **`FlightHelmet`**（Khronos 样本，**CC0**）供
  `gpu_ao_asset`。**两者随本仓** `assets/`（默认路径 = `${CMAKE_CURRENT_SOURCE_DIR}/assets`，
  可用 `ASG_VERIFICATION_ASSET_DIR` 覆盖）；**缺失即跳过依赖它的用例并打印原因**（ToyCar ⇒ 部署 /
  `gpu_t1mr` / `gpu_rg_toycar_t0,t4` / `gpu_blob_criterion`；FlightHelmet ⇒ `gpu_ao_asset`）—— 不静默变绿。
  ⚠️ 原 `female02`（three.js / MIT）已随 `gpu_uv_tiled` 注销而移出（`C64`）。
- **高细节压力档（可选）**：`-DASG_VERIFICATION_HIFI_MODEL=<path to .gltf/.glb>` ⇒ 多注册一条 **`gpu_hifi`**
  （toycar 场景 + 该模型，四端 6 视角对拍）。**不进仓**的高细节模型（如 Khronos `DamagedHelmet`，2048²、许可含
  NC 条款）走这条路：本地指过去即可，仓体积零增长。
- **`gpu` 组不进托管 CI**（`roadmap_v5` **MD3**）⇒ 该组在**本机 / 自托管**跑。

## 依赖

`asg`（`asg_scene_graph`，MIT）·
`glfw3`（zlib/libpng；`scene_diff` 的 GL 离屏需隐藏窗口提供 context）·
**DG 四后端 + DiligentFX**（`gl_minimal` / `dg_array_probe` / `ibl_probe` **不经 asg 封装、直链 DG**，
路径由 `DILIGENT_INSTALL_DIR` 提供）。

## 与文档的关系

本目录**跑出数据**，`docs/verification/` **登记结论**（两者一一对应，这是仓内的既定分工）：

| 工具 | 结论登记 |
|---|---|
| `scene_diff` | `docs/verification/backends_diff.md`（对拍判据与门限校准）、`uniform_cost.md`、`perf_slot_channel.md` |
| `dg_array_probe` | `docs/verification/dg_resource_arrays.md` |
| `ibl_probe` | `docs/verification/diligentfx_ibl.md` |

后端能力边界（GL 侧限制等）见 `docs/troubleshooting/gl_backend.md`；对拍怎么跑见
`docs/verification/README.md` §4。

## 许可证

**MIT**（与总集及其余各仓同一版权行 —— `docs/decisions/decisions.md` **D85**）。
