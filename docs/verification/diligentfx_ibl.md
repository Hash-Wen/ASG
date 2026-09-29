# DiligentFX IBL 四端实跑实测 / DiligentFX IBL Probe

> **数据日期**：2026-09-14 ｜ **工具**：`asg_verification/ibl_probe`（`ibl_probe -m <backend>`）
> **决策背景**：`decisions.md` **D89**（接入 DiligentFX 用其 IBL，**修订 D5**）
> **用例**：`ctest -L gpu -R gpu_ibl`（4 条，各带 `--expect` → 漂移即报警）

---

## 1. 这份表要回答什么

D89 拍板"接入 FX"时，依据是**静态源码判定**（`backlog.md` 2026-09-14「IBL 探针结论」）：

- **已静态确认**：FX 的 IBL 预计算**全是 pixel shader**（`ComputeIrradianceMap.psh` / `PrefilterEnvMap.psh` /
  `PrecomputeBRDF.psh`），**无 compute、无几何着色器、无 `SV_RenderTargetArrayIndex`**（逐面渲染）。
- **当时未核（只有静态判定、没有实跑）**：
  ① **cube render target**（`RESOURCE_DIM_TEX_CUBE` + RT + SRV）四端能否创建；
  ② FX 的预计算在**四端（尤其 GL）**能否实跑、且**输出数值正确**。

本表把这两条变成测定事实。**它们是 D89 的地基**：地基塌了，主线接 IBL 就是白做。

## 2. 方法（每级都有**像素级数值断言**，不是"没崩就算过"）

`ibl_probe` 直链 DG + FX（不经 asg 封装），自建设备 → 建 `PBR_Renderer` → 建 cube → 预计算 → 回读断言。

| 级别 | 测什么 | 断言口径（为什么这么判） |
|---|---|---|
| `P0-renderer` | `PBR_Renderer` 构造 | 构造内部就跑 `PrecomputeBRDF.psh` ⇒ 这一步已覆盖"FX 的 shader 在四端**可编译 + 可跑**" |
| `P1-brdf-lut` | 回读 BRDF LUT（split-sum 的 DFG 项） | **非平凡 + 物理区间**（`x∈(0.15,1.05]`、`y∈[0,0.6)`）→ 全 0（没算）/ 全 1（清屏）/ 垃圾（未初始化）都会失败 |
| `P2-cube-rt` | `CreateIrradianceCube` / `CreatePrefilteredEnvMap` | cube RT+SRV 创建成功 = **未核①** |
| `P3-precompute` | `PrecomputeCubemaps` 实跑 | 跑通无异常 = **未核②** |
| `P4-irradiance` | **白色均匀环境** → 六面中心 | 白环境是唯一让结论**与 equirect 约定无关**的输入：物理正确 ⇒ 输出必须**各向同性**。断言 = min>0.05 ∧ 极差/均值<0.15 ∧ 均值∈[0.5,3.5] |
| `P5-prefilter` | 白环境 → mip0 + 最粗 mip 六面中心 | 同上（12 个样本：2 个 mip × 6 面），极差容忍 0.25 |

**判据的稳健性**：`P4/P5` 不依赖"哪一行是北极""方向如何映射"——白环境下任何方向都该得到同一常数，
所以"六面一致 + 量级合理"两条就足以排除「env 丢了 / 朝向搞反 / 全黑 / 未初始化」这些典型错误。

## 3. 结果（2026-09-14，四端）

| 级别 | Vulkan | D3D12 | D3D11 | **OpenGL** |
|---|---|---|---|---|
| `P0-renderer` | ok | ok | ok | **ok** |
| `P1-brdf-lut` | ok | ok | ok | **ok** |
| `P2-cube-rt` | ok | ok | ok | **ok** |
| `P3-precompute` | ok | ok | ok | **ok** |
| `P4-irradiance` | ok | ok | ok | **ok** |
| `P5-prefilter` | ok | ok | ok | **ok** |
| **合计** | **6/6** | **6/6** | **6/6** | **6/6** |

**四端的数值明细（完全一致）**：

- `P1-brdf-lut`：`fmt=34`，`512×512`，`center=(0.8330, 0.0217)`，`quarter=(0.7432, 0.2042)`
- `P4-irradiance`：`min=max=mean=1.0000`，`spread=0.000`（6 样本）
- `P5-prefilter`：`min=max=mean=1.0000`，`spread=0.000`（12 样本）

## 4. 判读（结论）

1. **未核① 解决**：cube render target 四端**均可创建**（`P2-cube-rt` ok ×4）。
2. **未核② 解决**：FX 的 IBL 预计算**四端均可实跑**，**含 GL**（`P3-precompute` ok ×4）。
   —— 这直接反驳了"GL 端会因缺能力而挂"的风险预期；静态判定（无 compute / 无 GS）在实跑中得到证实。
3. **数值一致**：BRDF LUT 与两个 cube 的输出**四端逐位相同**（`0.8330/0.0217`、`1.0000`）
   ⇒ FX 的 IBL 是**四端可信的依赖**，不会给"四端一致"这条不变量制造新差异源。
4. `IRenderStateCache*` **传 `nullptr` 即可**（DG 的缓存是可选的；探针四端均未崩）。

## 5. 复现

```powershell
.\.build\bin\Debug\ibl_probe.exe -m vk      # 或 d3d12 / d3d11 / gl
ctest --test-dir .build -C Debug -R gpu_ibl # 4 条用例，带 --expect
```

## 6. 何时回来复核

以下任一发生 → 本表结论**必须重测**（用例会主动报警）：

- DG / DiligentFX 升级（尤其 FX 的 IBL 实现改回 compute shader 或改用 `SV_RenderTargetArrayIndex`）；
- GL 后端行为变化（`ComputeShaders` 之外的能力边界，见 `troubleshooting/gl_backend.md`）；
- 驱动更新导致 cube RT / 预计算行为漂移。

**关联**：`decisions.md` **D89**（决策 + 已落地）/ `backlog.md` 2026-09-14「IBL 探针结论」/
`reference/shader_contract.md` §2.1（IBL 6 个契约资源名）/ `planning/capability_plan.md` §3
（IBL 行：已从「G4 待触发」改为**已落地**）/ `CHANGELOG.md` v5 G3。

---

## 7. 接入主线后的实测（2026-09-15）

> §1–§6 验的是**探针能不能跑、数值对不对**；本节记的是**接进渲染主线后**实际踩到的坑与跨端数据。
> 机理与排除项全文 → `troubleshooting/gl_backend.md` §8.12（`GetDimensions`）/ §8.13（接缝）。

### 7.1 `GetDimensions` 在 GL 后端不可靠 → mip 选择错 → 环境反射过亮（已修）

`pls_ibl.hlsli` 原用 `g_ibl_prefiltered.GetDimensions(...)` 取 mip 级数算"粗糙度 → mip"映射。
**DG 的 GL 后端对该调用支持不可靠** ⇒ 级数退化成 `1` ⇒ `max_mip = 0` ⇒
`SampleLevel(..., roughness × 0)` **永远采 mip 0**（最清晰、最亮的原始环境）⇒ GL 端环境反射
又亮又锐（用户实测：**人物皮肤像湿塑料**）。现代三端 `GetDimensions` 正常 ⇒ **只有 GL 错**。

**修法**：改**编译期常量** `PLS_IBL_PREFILTERED_MIP_LEVELS`（`resources/shaders/pls_ibl.hlsli`）
+ CPU 侧 `backend/ibl_cache.h` 的 `k_ibl_prefiltered_mip_levels`，并在烘焙后**断言两者相等**（漂移即 warn）。

**跨端数据**（`scene_diff --scene toycar --env tokyo.hdr --env-intensity 1.0`）：

| | `vk vs gl` |
|---|---|
| 修前 | `max=222 mean=0.07 over(8)=4.2062% -> FAIL`（限 2%） |
| 修后 | `max=149 mean=0.06 over(8)=0.2548% -> PASS` |

**旁证（关键）**：修复前后**现代三端 mean 一个数字都没变** ⇒ 受影响的**只有 GL**（这正是
"VK 和 DX11/12 没这个毛病"这一用户观察的确证）。

⚠️ **方法论教训（比 bug 本身值钱）**：该缺陷**被程序生成的平滑天空掩盖**了 —— 程序天空是平滑渐变，
mip 0 与最粗 mip 差别小，四端对拍只有 **0.2%**（**假绿**）；换上**真实高频 HDR**（实拍天空盒）立刻
暴露（**4.21%**）。⇒ **"程序生成的测试输入"会掩盖真实资产的缺陷**：签收级验收至少要跑一个
**真实实拍 / 真实资产**输入。

### 7.2 天空盒 u 接缝竖线（已修）

等距柱状图在经度 ±180° 处 `u` 从 ≈1 跳到 ≈0 ⇒ 相邻像素 `ddx(u)` **爆炸** ⇒ 硬件按导数选 mip 会选到
**最粗级**（整张图平均色，一片灰）⇒ 那一列显现为**竖线**。
⚠️ **与源图左右边缘是否连续无关** —— 边缘完美衔接也照样有线（病根在 **mip 选择**，不在采样值）。
**修**：`sky_ps.hlsl` 改 `SampleLevel(g_sky_sampler, uv, 0.0)`（天空是 1:1 全屏背景，本不需要 mip）。

### 7.3 多视角对拍（`--views`）下的四端数据（2026-09-15）

`--scene toycar --views 6`（四端 × 6 视角）**PASSED**。`vk vs gl over(8)` 六视角依次为
`0.2609 / 0.2245 / 0.2501 / 0.2139 / 0.2088 / 0.2509%`（限 2%）；现代三端每视角 `0.0000%`。
（加"视角"这一维的动机与两条引擎生命周期硬约束 → `CHANGELOG.md` v5 G3 续、`troubleshooting/gl_backend.md` §8.14。）

⚠️ 同一维度**暴露的一条非 GL 问题**：`--scene t1mr --views 6` 的 **GL 侧 T1 图像偏移**
（view 1..5 各 `over≈8%`，而 VK 的 `replica max=0`）—— 已收窄未修，见 §8.15 与 `backlog.md` 2026-09-15 **B**。

⚠️ 另有一条**既有**（非本轮引入）的跨端事实：`female02`（OBJ + 3 张 JPG）在现代三端之间
**不是逐位一致**（`over(3)=0.06~0.13%`、`max=52~86`，每个视角皆然），而 `toycar`（glTF）为
`0.0000%` ⇒ "同源档零容忍"在这类资产上不成立。**须先查清根因再决定**（勿先放宽阈值）→
`backlog.md` 2026-09-15 **D**。
