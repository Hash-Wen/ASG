# asg_verification

**质量保障资产**（**不是示例**）：四端对拍回归 / 材质区分验收 / 并行录制基准 / 后端最小验证与排障 /
DG 能力探针。6 个目标**全部服务于 CTest 的 `gpu` 组**（其中 31 条用例由本目录注册）。

> **归属**：**第 5 个仓**（`docs/decisions/decisions.md` **D96**，2026-09-29 由 `roadmap_v5` **MD1** 定论；
> 同时把 D80 的"四库"修订为"**五仓 + 总集**"，P8 收口）。前身是 `tools/`（D79 时期"随库留在本仓"）。
>
> **当前阶段 = 第一段**：目录改名 + 本文件 + `LICENSE` + 五仓文档同步 + 跨仓耦合审计纳入。
> **第二段（独立化）**：顶层 `project(asg_verification)` 双形态 + `CMakePresets.json` + `vcpkg.json` +
> 独立 configure/build 验收 → 见 `docs/planning/roadmap_v5.md` §4.3 **V5.6**。

## 目标

| 目标 | 角色 | 需 GPU | 进 `gpu` 门禁 |
|---|---|---|---|
| `scene_diff` | **四端离屏对拍**：同一场景四端各出 PNG → 两阶段像素对拍（同源档严格 / GL↔VK 跨实现档 + **成片度判据**） | ✓ | ✅ **22 条** |
| `material_diff` | 同一几何 × 4 组 `base_color_factor`：材质参数区分的四端一致验收 | ✓ | ✗（人工跑） |
| `mt_stress` | 并行录制基准：`--count` 个独立 draw × `--threads 0/1/4` 的 `cpu_submit` 加速比（需 `ASG_BENCH=1`） | ✓ | ✗（人工跑） |
| `gl_minimal` | **多后端最小验证 / 排障**：对照 DG 官方 Tutorial01，不经 asg 封装直链 DG 四后端画三角形 | ✓ | ✗（人工跑） |
| `dg_array_probe` | **探针**：DG 资源数组 / descriptor indexing 支持度（5 级 × 四端，每级带 `--expect` 断言） | ✓ | ✅ **5 条** |
| `ibl_probe` | **探针**：DiligentFX IBL 全链路（BRDF LUT / 辐照度 / 预滤波 cube）四端实跑 + 逐级数值断言 | ✓ | ✅ **4 条** |

## 跑法

```bash
# GPU 集成与回归（在总集构建目录下；产物在 .build/bin/<配置>/）
ctest --preset default -C Debug -L gpu                # 31 条
ctest --preset default -C Debug -L gpu -R gpu_ibl     # 只跑 IBL 探针组

# 单个工具（各自的 --help / 长注释是权威用法）
scene_diff --scene toycar --views 6 --out <目录>
dg_array_probe -m d3d11|d3d12|gl|vk [--runtime-arrays] [--expect L0-single=ok,...]
ibl_probe      -m d3d11|d3d12|gl|vk [--expect P0-renderer=ok,...]
gl_minimal     [-m d3d11|d3d12|gl|vk]
mt_stress      --count N --threads 0|1|4
material_diff
```

> ⚠️ **门禁强度不随默认值降低**：`scene_diff` 的默认是"给人看"的简单模式（`--views 1`），门禁在
> `CMakeLists.txt` 里**写死** `--views 6`（**只此一处**）—— 单张正面会让"只在特定角度可见"的缺陷假绿
> （实测代价：GL 侧头发发黑，正脸看不到、侧面一眼可见，而当时门禁全绿）。

## 依赖

`asg`（`asg_scene_graph`，MIT）· `asg_data_bridge`（MIT；对拍取 ToyCar / female02 资产）·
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
