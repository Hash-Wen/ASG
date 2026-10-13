# `ddx / ddy` 导数约定（四端实测）

> **性质**：一次性**实测**数据（非设计文档）。工具：`asg_verification/ddx_probe/`。
> **为什么测**：`planning/normal_ao.md` §3 把"`ddx/ddy` 经 DG 转译后在四端（含 GL 的 MSAA / 非 MSAA）
> 行为是否一致"列为 v6 **批次 3 步 2「法线贴图（B 路线）」动手前的唯一硬前置** —— 该路线的 TBN
> 基向量完全由屏幕导数推出，若某个后端的 `ddy` 符号与其余端不同，切线空间扰动会**镜像**。
> 在事实到手之前，"GL 是否需要补偿"只能是猜测。本文件即该事实。
>
> - 日期：2026-10-12
> - 环境：NVIDIA GeForce RTX 4070 Laptop / 驱动 **560.94**；Windows
> - Diligent：`F:\03_WORKSPACE\Clion\.github_codes\DiligentEngine`（master 基线，`DILIGENT_INSTALL_DIR`）
> - 复现：`ddx_probe -m d3d11|d3d12|gl|vk [--msaa 4]`
> - **本表已固化为回归断言**：`ctest -C Debug -L gpu -R gpu_ddx`（**6** 条，见 `asg_verification/CMakeLists.txt`）。
>   若将来 DG 升级、glslang / SPIRV-Cross 换版、或 GL 后端补上符号补偿，这些用例会**主动报警**
>   → 回来复核本文件与 `planning/normal_ao.md` §3（**可能需要撤回 GL 侧的取反**）。

## 0. 方法与可信度

全屏三角形（`SV_VertexID`）＋三项**屏幕仿射**顶点属性（`uv` / `world` / `nrm`）⇒ 导数在解析上有闭式解。
CPU 侧用**同一组公式**（只把导数输入换成解析值）算参考，于是"公式对不对"被消掉，**只剩导数符号/数值这一个变量**。
5 个 mode（`ddx(world)` / `ddy(world)` / `ddx、ddy(uv)` / 单位切向量 T / 单位副切 B＋`T·B`）
各渲一遍到 `RGBA32_FLOAT` 离屏靶（浮点靶 ⇒ 不引入 8 bit 量化误差），各回读 3 个内部像素。

**对照项 `P0-ddx-world` / `P1-duvdx` 四端误差 = `0.000e+00`（与解析值逐位相同）**
⇒ 探针自身管线（设备/PSO/绘制/回读/参考公式）可信，其余各量的差异可归因于后端约定而非探针。
另：5 项输出**与像素位置无关**（仿射 ⇒ 处处恒定）⇒ 与"GL 回读行序上下颠倒"天然解耦。

## 1. 结论（四端实测）

| 后端 | `P0-ddx-world` | `P1-duvdx` | `P2-tbn-orthonormal` | **`ddy` 约定** | `ddy(world).y` | `duvdy.y` | `T` | `B` | 手性 `dot(cross(T,B),N)` |
|---|---|---|---|---|---|---|---|---|---|
| D3D11 | ok | ok | ok | **y 向下** | `-0.03125` | `-0.015625` | `(+1,0,0)` | `(0,+1,0)` | `-1` |
| D3D12 | ok | ok | ok | **y 向下** | `-0.03125` | `-0.015625` | `(+1,0,0)` | `(0,+1,0)` | `-1` |
| Vulkan | ok | ok | ok | **y 向下** | `-0.03125` | `-0.015625` | `(+1,0,0)` | `(0,+1,0)` | `-1` |
| **OpenGL** | ok | ok | ok | ⚠️ **y 向上（整体取反）** | **`+0.03125`** | **`+0.015625`** | **`(-1,0,0)`** | **`(0,-1,0)`** | `-1` |

**判读**：

1. **D3D11 / D3D12 / Vulkan 一致**且与 HLSL 语义相符（`ddy` 沿**屏幕 y 向下**）；
2. **GL 的 `ddy` 整体取反** —— DG 的 GL 后端把 `ddy` 译成 GLSL `dFdy`，而 GL 的窗口 y 方向向上；
3. ⇒ **由 `ddx/ddy` 推出的 `T` 与 `B` 在 GL 上同时反向**（二者都含 `ddy` 因子）；
   手性 `dot(cross(T,B),N)` **四端相同（`-1`）** —— 因为 T 与 B 同时变号、叉积不变。
   ⚠️ **手性相同 ≠ 基向量相同**：扰动 `T·x + B·y` 在 GL 上等于 `-(T·x + B·y)`，
   即切线平面内的扰动**镜像**（法线贴图的 x / y 两个分量整体反向），跨端对拍必红。
4. **旁证（DG 自述，独立于上面的实测）**：`device->GetDeviceInfo().NDC.YtoVScale`
   —— D3D11 / D3D12 / VK = **`-0.5`**（NDC y 往下映射到纹理 V），**GL = `+0.5`**（往上）。
   两者指向同一件事：**GL 后端的栅格 / 纹理 y 约定与 D3D/VK 相反**，且 DG **没有**对导数做符号补偿。

## 2. MSAA 4× 与非 MSAA（`--msaa 4`）

| 后端 | `P5-msaa4-identical` | 备注 |
|---|---|---|
| D3D11 | ok | 4× MSAA `RGBA32_FLOAT` 靶创建成功 |
| D3D12 | ok | 同上 |
| Vulkan | ok | 同上 |
| OpenGL | ok | 同上（GL 端 2D MSAA 靶可用） |

**判读**：5 个 mode 的输出在 MSAA 4× 与 1× 下**逐值一致**（容差 `1e-6`）
⇒ 导数在 MSAA 下按"每片元（2×2 四元组）"计算、不随采样数变化；
⇒ **将来上 MSAA（`roadmap_v6` 批次 4 `V6.4`）不会改变本节结论**（GL 仍需对 `ddy` 取反）。
附带给 `V6.4` 备了一个事实：**四端 2D MSAA 渲染靶 + resolve 均可用**（GL 亦可用）。

## 3. 对步 2 的处置（必须做的那一件事）

GL 变体在推导 TBN 前**对 `ddy` 取反**，使其与其余三端同约定。形式上保持"单一 HLSL 语义"：

- 把 TBN 推导放**共享 hlsli**（`asg_tbn.hlsli` 之类），内部**只**通过一个宏取 `ddy`，
  例如 `ASG_DDY(v)`；
- 非 GL 变体（现代端）：`#define ASG_DDY(v) ddy(v)`；
- GL 变体（`asg_ps_gl.hlsl` 一侧）：`#define ASG_DDY(v) (-ddy(v))`，并在此处写明"GL 窗口 y 向上，
  DG 未做符号补偿，故取反以对齐 D3D/VK 约定（见 `docs/verification/ddx_convention.md`）"。

⚠️ **不要**反过来给现代端取反：D3D11 / D3D12 / VK 三端与 HLSL 语义一致，是把 GL 拉齐的对象。

⚠️ **复核触发条件**：若哪天 `gpu_ddx_gl` 从 `P4-yup=ok` 翻成 `P3-ydown=ok`（= GL 行为变回 D3D 约定），
则**必须**同步撤掉 GL 侧的取反，否则 GL 反而会镜像。这两处是一对，改一处必须改另一处。

## 4. 复现命令

```bash
# 每条 = 一次后端实测（`-m` 缺省为 Vulkan）
ctest -C Debug -L gpu -R gpu_ddx            # 6 条：四端 + GL/VK 的 MSAA 4×
.build/bin/Debug/ddx_probe.exe -m gl        # 只看 GL：期望 P3-ydown=FAIL / P4-yup=ok
.build/bin/Debug/ddx_probe.exe -m vk        # 只看 VK：期望 P3-ydown=ok   / P4-yup=FAIL
.build/bin/Debug/ddx_probe.exe -m gl --msaa 4   # 附加 P5-msaa4-identical
```
