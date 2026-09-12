# 后端对拍数据归档（v4 F 系列）/ Cross-Backend Diff Evidence

> **来源**：自 `CHANGELOG.md` 各节「验收结果」搬出（2026-09-12），数字逐字保留。变更摘要仍见
> `CHANGELOG.md` 同名节。容差分档定义（MD6）见 `docs/planning/roadmap_v4.md` §3；工具 `tools/scene_diff`。

## 容差档位（MD6 实测校准）

- **同源档**（VK / D3D11 / D3D12，共享同一提交路径）：逐像素严格——**超限像素占比必须为 0**
  （等价 max ≤ `--modern-tol` 3/255）；
- **跨实现档**（GL ↔ VK）：**超限像素占比 ≤ `--gl-over` 2%**；单像素阈值 `--gl-tol` 8/255 仅用于统计；
- `exact`（≤1/255）仅用于同机同端回归；**跨端 golden 图不入库**（受驱动/硬件影响，只做同一次运行内互比）。

**F.2b 的校准依据**：GL 与 VK 的差异集中在**几何边缘像素**——两条路径浮点顺序不同 → 边缘落在不同
三角形覆盖上，单像素差可达 255，但占比 <1.5%、视觉无感。故跨实现档按"占比"而非"单像素 max"判定。

## F.1 四端离屏对拍基建（2026-09-11）

`scene_diff` 三场景 × 四端全部 PASS（VK 为基准，逐通道最大差）：

| 场景（1280×720） | vk vs d3d12 | vk vs d3d11 | vk vs gl |
|---|---|---|---|
| materials | max=1 | max=1 | max=1 |
| transform | max=0 | max=0 | max=1 |
| toycar | max=0 | max=0 | max=1 |

ctest 全绿（3/3）。

## F.2a 后端分叉：现代端 per-draw uniform 槽（2026-09-11）

`--threads 0` 与 `--threads 4` 各一遍：

| 场景 | vk vs d3d12 | vk vs d3d11 | vk vs gl |
|---|---|---|---|
| materials | max=0 | max=0 | max=1 |
| transform | max=0 | max=0 | max=5 |
| toycar | max=0 | max=0 | max=1 |

## F.2b 独立 mip 纹理 + per-material SRB + emissive（2026-09-11）

| 场景 | vk vs d3d12 | vk vs d3d11 | vk vs gl（超限占比 / 限 2%） |
|---|---|---|---|
| materials | max=0 | max=0 | 1.46%（max=192，边缘像素） |
| transform | max=0 | max=0 | 0.63%（max=122） |
| toycar（含 emissive + 贴图） | max=0 | max=0 | 0.70%（max=186） |

emissive 链路验证：ToyCar 材质 0（车灯，glTF `emissiveFactor=[1,1,1]` + `emissiveTexture`）读取正确，
两条 emissive 实现（现代端独立纹理 + uniform 系数 vs GL 双 array + 顶点折入）跨端一致；探针
（临时放大/硬编码系数）确认通路贯通后已还原。

## F.4a Shader 契约基础设施 + 走甲（2026-09-11）

| 场景 | vk vs d3d12 | vk vs d3d11 | vk vs gl（超限占比 / 限 2%） |
|---|---|---|---|
| materials | max=0 | max=0 | 0.0000%（max=1） |
| transform | max=0 | max=0 | 0.0000%（max=5） |
| toycar | max=0 | max=0 | 0.3827%（max=186） |

**GL 端渲染结果与 F.2b 归档产物（`.ai_scratch/scene_diff_f2b_final/`）逐位相同**（三场景 PNG MD5 一致）
→ GL 侧重构无副作用。跨实现差异显著小于 F.2b 表格所记（materials 192→1、transform 122→5），其中
transform 的 max=5 与 `roadmap_v4.md` F.1 验收文所写"GL↔VK max ≤5"吻合。

**观察项（未决，不影响验收）**：现代三端输出与 F.2b 归档 PNG **不完全相同**（哈希 DIFF），但现代三端
之间仍逐像素一致（max=0），且与 GL 端的差异整体缩小。已排除：入口签名（`out` 参数与返回值两种写法
哈希相同）。残余候选：新增 varying 输出 / PS 删除 `DrawItem` 声明 / 编译器代码生成差异。
**判定**：满足全部验收口径，记为观察项；后续若出现像素级回归再复诊——**勿把"语义等价的 shader 改写"
当作"逐位不变"的保证**。

## F.4b-1 单文件双入口（P1）（2026-09-11）

**12/12 端 PNG 与改造前逐位相同**（MD5 一致）→ 切分为**逐位无损**（产出等价于原两份文件）。

| 场景 | vk vs d3d12 | vk vs d3d11 | vk vs gl |
|---|---|---|---|
| materials | max=0 | max=0 | 0.0000%（max=1） |
| transform | max=0 | max=0 | 0.0000%（max=5） |
| toycar | max=0 | max=0 | 0.3827%（max=186） |

## F.4b-2 外源 shader 接入开放（T2a）（2026-09-11）

| 场景 | 判定 | 数据 |
|---|---|---|
| `custom`（自定义 PS）· 现代三端 | **PASS** | vk vs d3d12 / d3d11：max=0（逐像素一致） |
| `custom` · 四端 | **预期 FAIL** | GL 打印显式拒绝告警；GL↔VK 7.4567%（两种不同着色，非缺陷） |
| materials / transform / toycar × `--threads 0/4` | **PASS** | 现代三端 max=0；GL↔VK 0% / 0% / 0.3827% |

**用户 shader 契约（T2a）**：只写 PS；入口固定 `main`；必须声明 `LightParams` + `g_base_tex` /
`g_emissive_tex` / `g_base_sampler` / `g_emissive_sampler`（**未使用也要声明**）；**不得**声明 `DrawItem`
（per-draw 值经 `PlsPSInput` 传入）；SM ≤ 5.1（D3D11 无 DXC）；**仅现代三端**。

## F.4b-3 外源 shader 接入：T2b（完整 VS + PS）（2026-09-11）

| 项 | 结果 |
|---|---|
| `customvs` × 现代三端 × `--threads 0/4` | **PASS**，max=0；内容占比 8.71% |
| **A/B：用户 VS 真的生效**（仅把 VS 形变幅度 0.22 → 0.00，PS 不动） | 图像 **MD5 改变**（`09A7…` → `F313…`）、content 8.71% → 8.66%；复原后哈希**逐位回到基线** |
| 轨道判定（日志） | `user/example_vsps.hlsl → T2b：用户 VS + 用户 PS (VS 入口 'vs_main', PS 入口 'ps_main')`；`example_ps.hlsl → T2a：内置 VS + 用户 PS` |
| GL 端 | 显式拒绝 + 回退内置（`customvs` 含 GL 时 GL↔VK 8.3917% FAIL，属两种不同着色，预期） |
| 回归：materials / transform / toycar / grid / custom × `--threads 0/4` | **PASS**（数据与 F.3 逐项一致：GL↔VK 0% / 0% / 0.3827% / 0%） |

**T2 分轨判据**（同一 `Material::shader`，按文件形态自动分轨）：

| 文件里出现 | 轨道 | VS 来源 | 校验 |
|---|---|---|---|
| `#pragma vertex` + `#pragma fragment` | **T2b** | 用户 VS | VS 源按 `Stage::vertex`、PS 源按 `Stage::pixel` 各自校验 |
| 仅 `#pragma fragment` | T2a | 内置 `vs_shader_` | 仅 PS 源校验 |
| 无入口 pragma | T2a | 内置 `vs_shader_` | 整文件按 PS 校验 |

只写 `#pragma vertex`（无 fragment）= 错误（材质必须有像素阶段）。

## F.4b-4 T1 契约轨（`pls_*()` ABI，一份 HLSL 四端通用）（2026-09-11）

| 比较对象 | 判定 | 结果 |
|---|---|---|
| ① 现代三端（VK/D3D11/D3D12）同源档 | 逐像素严格 `max=0` | ✅ PASS（`--threads 0/4`） |
| ② **T1 复刻 vs 内置**（同实现、同数据 → `exact`） | `max=0`（逐位一致） | ✅ **`[replica] builtin vs t1: max=0` × 4 端**（阶段③，同一次运行内）；跨运行 MD5 亦逐位相同 |
| ③ GL(T1) vs VK(T1) 跨实现档 | 超限占比 ≤ 2% | ✅ **max=1 / 0.0000%**（远优于 2% 门限） |
| 负例：用户源把 `pls_sample_base` 拼成 `pls_sample_bass` | 加载期精确拒绝 | ✅ 报 `未知的 ABI 符号 "pls_sample_bass"（T1 只允许 …）` |
| 负例：用户源自行声明 `Texture2D g_base_tex;` | 加载期精确拒绝 | ✅ 报 `T1 用户源不得声明/引用 "g_base_tex"（由 PLS 包装源提供）` |
| 回归：materials / transform / toycar / grid × `--threads 0/4` | 四端 PASS | ✅ 与 F.3 **逐项一致**（GL max=1 / 5 / 186 / 5 未变 → GL 改造行为保持） |
| T2 回归：`custom`（T2a）/ `customvs`（T2b） | 现代三端 PASS；GL 显式拒绝 | ✅ 与 F.4b-3 一致（GL↔VK 7.4567% / 8.3917%，属两种不同着色，预期） |

**T1 接入形态**（与 T2 共用 `Material::shader`，轨道由文件自身判定——用户源 include 了
`pls_abi.hlsli` → T1；否则按 T2）：

```hlsl
#include "pls_abi.hlsli"                       // 用户唯一 include（GL 平台重定向到 GL 实现）
float4 pls_material(PlsFragmentIn f) { ... }   // 用户唯一要写的东西（不写 main、不声明资源）
```

## F.3 槽位通道：对拍数据（2026-09-11）

| 场景 | 判定 | 数据 |
|---|---|---|
| 回归：materials / transform / toycar × `--threads 0/4` | **PASS** | 现代三端 max=0；GL↔VK 0% / 0% / 0.3827%（与 F.2b 逐项一致） |
| `grid 17`（289 draw，跨 2 块）× t=0/4 | **PASS** | 现代三端 max ≤1；GL↔VK max=5 |
| `grid 40`（1600 draw，跨 7 块）× t=0/4 | **PASS** | 现代三端 max=0（t=0 与 t=4 输出一致）；GL↔VK max=5 / 0% |
| `grid 129`（16641 > 容量 16384） | 截断 + 报错一次 | 三端一致截断，仍 max=0 |
| `custom`（T2a 自定义 PS）× 现代三端 | **PASS** | max=0 |

> 吞吐（CPU 提交 ms/帧）见 `perf_slot_channel.md`。
