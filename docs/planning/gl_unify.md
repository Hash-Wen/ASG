# GL 路径「去分叉」修复计划（`V7.4` 重定向）

> **状态**：✅ **收官（2026-10-22，合并入 `main`）**｜原计划（2026-10-20）｜前置已完成 = `dg_gl_replay_probe`（`C22`/`C23`）
>
> **收官结果**：GL 恒走 `ModernPath`；`GlCompatPath` / `ScenePipeline` / `TextureBank` **已物理删除**；
> 属性额度 16→13→6→**4**；全量门禁 **124/124**。
> 过程中定位并修掉的关键 bug：**GL 忽略运行期采样器**（改 immutable）、
> **GL 的 `ddy` 需取反**（`ASG_IS_GL` 宏）、**IBL 的 immutable 采样器必须 `CLAMP`**（曾误设 `WRAP`，
> 这是掠射视角 14.5% 差异的真因）。详见 `docs/decisions/backlog.md` 2026-10-22 条与
> `docs/troubleshooting/gl_backend.md`「卡住时：独立审查」。
> **一句话**：旧结论「DG 的 GL 后端不重放 per-draw 状态」**已被实测推翻**，据此分出的
> `GlCompatPath` / `ModernPath` 双实现**失去技术前提**。本页把"拆掉这条弯路"拆成三档。

---

## 1. 事实前提（已实测，四端门禁 `gpu_dg_replay_*`）

| 判据 | 结果 |
|---|---|
| P1 同 PSO 改 per-draw cbuffer offset | 四端 ok |
| P2 切换 PSO | 四端 ok |
| P3 换绑纹理（两个 SRB） | 四端 ok |
| P4 compute 换 UAV（两个 SRB） | 四端 ok |
| P5 `DrawIndexedIndirect` | d3d11/gl ok；vk/d3d12 探针侧待收口 |

⚠️ 探针使用与 asg **完全一致**的 `EngineGLCreateInfo`；DG 版本 `API256019-37`。

---

## 2. 这条弯路留下的五项代价

| # | 代价 | 代码位置 |
|---|---|---|
| 1 | **GL 属性额度被烧 4 个**（实例矩阵整槽 3 + 逐实例色 1），16 上限只剩 8 | `record_vs_gl_instanced.hlsl` / `gl_compat_path.cpp` |
| 2 | 每加一种逐实例数据就再烧一个属性槽 | 同上 |
| 3 | **双实现平行维护**（PSO 变体 / VS / SRB / 绘制各一套） | `ModernPath` vs `GlCompatPath` |
| 4 | GPU 剔除被误判"GL 做不了" ⇒ 范围收缩到现代三端 | `planning/compute.md` §12 |
| 5 | 一条过期实测记录持续误导（含一次探针误判） | `gl_backend.md` §8.3 / §8.5（已标过时） |

---

## 2.5 四项旧结论的清算（2026-10-20 当日实测）

开工前把**同源**的其它旧结论一并复核，避免"用一个过期结论改架构"的事再发生：

| # | 旧结论 | 现状 | 证据 |
|---|---|---|---|
| 1 | GL 不重放 per-draw 状态（`gl_backend.md` §8.3） | ❌ **误判** | `dg_gl_replay_probe` P1~P4，四端全 ok |
| 2 | per-draw uniform 在 GL 不可用（§8.5） | ❌ **误判**（同源） | 同上 |
| 3 | GL 不响应 `CullMode`（§8.10） | ❌ **误判** | 开放面片 + 背面视角：双面 242KB → 单面 220KB（纯背景），**四端一致**；正面视角不受影响 |
| 4 | GL 无 mip 链 | ❌ **已不成立** | 纹理数组路径 `mip_level_count()` + `mipmap_util.h`，GL 日志实打实 `12 mips` |
| 5 | 纹理数组牵连 VK/D3D | ❌ **不成立** | `modern_path.cpp:118`：现代端走 `TextureCache` 按材质绑纹理，**slice 恒 0** |

**结论：GL 的"能力残缺清单"基本清空** —— 剩下的三条债（双实现 / 属性额度 / 缺 GPU 剔除）
**全部只是这次误判的遗留**，合并过程**没有隐藏地雷**。

> ⚠️ 第 3 条的教训值得记：当年用**封闭体**验收剔除改动 ⇒ 背面本就被正面遮挡，比较"没变化"
> 是**必然结果**，与剔除是否生效无关。验收剔除类改动必须用**开放面片**或"丢正面"这类反向条件。

## 2.6 遗留冗余扫描（**必须做**，合并前清干净）

误判被推翻后，代码里凡是"因为 GL 不…所以…"的地方都要逐个复核。扫描口径：搜注释与代码里的
`GL 不` / `不重放` / `不按 draw` / `绕开 DG GL` / `不认 CullMode`。

### 首轮扫描结果（2026-10-20）

**A. 已确认冗余、已删除 1 处**

| 位置 | 内容 | 状态 |
|---|---|---|
| `scene_pipeline.cpp`（`ps_cull` 分支） | 单面时切到 `record_ps_gl_cull.hlsl`（首行 `discard` 背面）—— 而 `CullMode` **本来就在设**（`scene_pipeline.cpp:431`） | ✅ **已删（`C28`）**，四端逐像素不变 |

**B. 代码级冗余（**决定：保留 + 注释写准**，不在本轮删）**

| 位置 | 现状 | 处置 |
|---|---|---|
| `compute_pass.cpp` `build_srb()` 的 `legacy_gl → create_pso()` | GL 每次改绑**重建整个 compute PSO**；理由写的是"GL 不重放同 PSO 的 UAV 换绑"（**已被 P4 推翻**） | ✅ **保留**，并在代码里写清五段：它做什么 / 为什么存在 / 现在的证据 / 为什么仍保留（与"mutable 绑定不可覆盖"这条**真**约束捆在一起，拆开要单独验） / **删它时的判据**（`gpu_dg_replay_gl` + `gpu_cull_diff` + `gpu_two_textures` 全绿即无用） |

> **用户口径（2026-10-20）**：不在这轮删代码；**后期统一做一次注释清理**，把这些"历史理由/现状证据/删除判据"
> 全部**汇总成一份文档**（届时正文只留结论，细节移入文档）。⇒ 本轮所有 C 类注释按同一格式写：
> **它做什么 · 为什么这么写 · 现在的事实 · 什么时候可以删**。

**C. 只需改注释的（20+ 处）**

| 文件 | 表述 |
|---|---|
| `record.hlsl` / `record_instanced.hlsl` | "GL 后端不使用本文件（DG GL 不按 draw 重放 per-draw 状态）" |
| `record_vs_gl.hlsl` / `record_vs_gl_instanced.hlsl` | "GL 端**没有** per-draw uniform 通道" |
| `record_vs_ssbo_instanced.hlsl` | "GL 不使用本文件" |
| `gl_compat_path.h/.cpp` | "DG GL 不按 draw 重放任何 per-draw 变化" |
| `geometry_cache.h` | "per-draw uniform 在 DG GL 不可用"、"GL 属性只剩 3 个余量（现 13/16）" |
| `matrix_transform.h` | "per-draw uniform 在 DG GL 不可用" |
| `render_settings.h` / `dg_context.h` / `gpu_cull.h` | "GL 路径不生效（不重放 SRV/UAV 绑定）" |

> ⚠️ **这些注释不是"文档瑕疵"，是决策依据**——上一次弯路就是被一句过期注释带偏的。
> 每条都要改成"**当前事实 + 如果不是这样会怎样**"，而不是简单删掉。

**执行时机**：C 类随各档改动**顺手改**（改到哪个文件改哪条），B 类单独验一次（半天）。

## 3. 三档修复（按性价比排序）

### 第一档：**GL 也上 GPU 剔除**（3~5 天）⇒ 修代价 4 —— ✅ **已完成（`M2`/`M3`）**

**落地结果**：`GlCompatPath::prepare_gpu_cull`（视锥 → cull dispatch → args dispatch → `CopyBuffer`）
+ `DrawIndexedIndirect`；实例数据走 SSBO（`g_instances` / `g_visible`）；**属性 16 → 13**。
开关 = `RenderSettings::gpu_cull`（四端都生效）。判据 `gpu_cull_diff` 现在是**四端剔除后对拍**。
一份**有死期**的分叉：`asg_cull_cs_gl.hlsl`（GL 无 `DrawItem` ⇒ 父级烘进矩阵 ⇒ 实例数据无独立 `T`），
`M6` 完成后删除。

- 前提已齐：P1~P4 证明绑定重放正常；**P5 证明 GL 的 indirect 可用**。
- 做法：给 `GlCompatPath` 加 SSBO 绑定（`g_instances` / `g_visible`）+ `DrawIndexedIndirect` 分支，
  复用已有的 `asg_cull_cs.hlsl` / `asg_indirect_args_cs.hlsl` / `record_vs_ssbo_instanced.hlsl`。
- 判据：`gpu_cull_diff` 的 `--backends` 补回 `gl`（现在 GL 走回退档）；`last_draw_calls == 1`。

### 第二档：**GL 实例化改走 SSBO + per-draw UBO**（3~5 天）⇒ 修代价 1、2

- 把 `record_vs_gl_instanced.hlsl` 的"矩阵整槽（3×float4）"换成 SSBO 索引（GL 4.3+ 支持）。
- **收益：释放 4 个属性槽**（16 → 只剩 4 个在用），给蒙皮（+2）/ morph（+1~4）留出空间。
- ⚠️ **必须在动画/蒙皮立项之前做**，否则会被 16 上限卡住。
- 判据：`gpu_instancing_diff_gl` 逐像素不变（同端 replica 档）。

### 第三档：**合并 `GlCompatPath` / `ModernPath`**（周级）⇒ 修代价 3

- 假设消失后，GL 只是"能力较低的后端"，不该有第二套完整实现。
- **纯重构、零能力收益、风险最高** ⇒ **放在 1、2 之后**，且要有"逐场景逐位不变"的全量门禁兜底。
- 中止条件：若合并需要改动 T1/T2 用户 shader 契约或 `AsgPSInput` ⇒ **放弃**，保留双实现。

---

## 4. 顺序与分支策略

```
① 文档纠正（已完成）      ← 防止再被误导
② 第一档：GL GPU 剔除     ← 兑现能力
③ 第二档：GL 属性额度     ← 蒙皮前必做
④ 第三档：合并双路径      ← 纯重构，最后
```

**分支**：`v7/gl-unify`（大改动独立分支，逐档合并回 `main`；每档全量门禁 122/122 + 单测 154/154 才合）。

---

## 5. 判据（每档都要）

1. **零扰动**：不改动场景的画面**逐位不变**（同端 replica `max=0`）；
2. **四端一致**：`gpu_*_diff` 跨端档不退化；
3. **能力可判定**：`last_draw_calls` / `last_compute_dispatches` 数字符合预期；
4. **元断言**：关掉开关必变（防"看起来在工作"）。

---

## 6. 关联

`troubleshooting/gl_backend.md` §8.3 / §8.5（已标过时）· `planning/compute.md` §12（GL 范围收缩，待本计划第一档回填）·
`decisions/backlog.md`「DG GL patch」（已关闭）· `CHANGELOG` `[v7 C22]`~`[C24]`
