# compute shader 支持（v7 `V7.1`）—— 评估页

> **归属**：`roadmap_v7.md` §B.1 `V7.1`（渲染能力线）。**日期**：2026-10-19 ｜ **状态**：**评估**（不动代码；待拍板 `C1`~`C5`）。
> **上游依据**：`backlog.md`「GPU 剔除与 compute shader 能力」（2026-10-17）· `roadmap_v7.md` §B.1。
>
> **一句话**：DG 侧 compute **四端原生、无需 bindless**；asg 侧是**从零起一个 compute 子域**（compute PSO +
> Dispatch + UAV/SSBO + 契约），**干净加法**（不碰 graphics 主路径、不碰 T1 冻结面）。难点在**判据**
> （必须证明 compute 真的跑了，而不是"没崩就行"），不在实现。

---

## 1. DG 侧能白拿什么（已核源码）

| 件 | 位置（已核实） | 内容 |
|---|---|---|
| compute PSO | `PipelineState.h:967-995` | `ComputePipelineStateCreateInfo` = `PipelineStateCreateInfo` + **`pCS`**；构造时 `PSODesc.PipelineType = PIPELINE_TYPE_COMPUTE` |
| 派发 | `DeviceContext.h:882-927` | `DispatchCompute(DispatchComputeAttribs{ThreadGroupCountX/Y/Z})`；另有 `DispatchComputeIndirect`（`:933-984`，buffer 驱动，GPU 剔除用） |
| UAV 缓冲 | `GraphicsTypes.h:157` | `BIND_UNORDERED_ACCESS = 1u << 7`；结构化缓冲 `BUFFER_MODE_STRUCTURED` |
| 资源状态 | `DeviceContext.h:2645-2655` | `TransitionShaderResources` / `CommitShaderResources(..., RESOURCE_STATE_TRANSITION_MODE_TRANSITION)` ⇒ **状态转换由 DG 托管**，asg 不用手写 barrier |
| 上下文 | `DeviceContext.h:2639-2641` | compute / ray-tracing 管线可绑到 **graphics 与 compute** 两种 context |

⇒ **DG 层没有阻塞**：现代三端原生；GL 4.3+（DG GL 后端有 compute 实现）。

---

## 2. asg 侧现状与缺口（每条带证据）

| # | 事实 / 缺口 | 证据 |
|---|---|---|
| 1 | **零 compute**：`backend` 域无 compute PSO / 无 `Dispatch` / 无 UAV/SSBO / 无 compute 契约 | `src/backend` 全仓 0 命中 `SHADER_TYPE_COMPUTE` / `DispatchCompute` / `BIND_UNORDERED_ACCESS` |
| 2 | 唯一"compute 味道"的 IBL 是 **PS 逐面渲染**，不是 compute | `ibl_cache.cpp` 注释明言"无 compute / 无 GS" |
| 3 | PSO 构建只有 graphics 一支（`GraphicsPipelineStateCreateInfo`） | `modern_pipeline.cpp` / `scene_pipeline.cpp` 的 `create_pso` |
| 4 | shader 加载**按 VS/PS 拆分**（`load_shader_program`）；单 stage 入口是 `load_shader(file, platform, stage)` | `shader_loader.h:47/95` |
| 5 | 契约 `Stage` 只有 `vertex / pixel / sky_vertex / sky_pixel` —— **无 compute** | `shader_contract.h:180-188` |
| 6 | 资源状态转换由 DG 托管（`RESOURCE_STATE_TRANSITION_MODE_TRANSITION`），asg 不手写 barrier | 既有 `CommitShaderResources` 调用 |
| 7 | ✅ 有利：`CollectResourceRequirements` 式"资源需求收集"不存在，asg 资源是**惰性建在缓存里** ⇒ compute 资源可同样惰性建 | `geometry_cache` / `texture_cache` 模式 |

**⇒ asg 侧最缺的三样（按工作量）**：

1. **compute 子域骨架**（最大）：compute PSO 创建 + SRB（uniform/UAV/SRV）+ `Dispatch` + UAV 缓冲 + 帧内插入点。
2. **shader 侧**（中）：`Stage::compute` + `load_compute_shader`（单入口，复用既有 include 展开）+ 契约名单。
3. **判据载体**（中）：一个能"compute 写 → graphics 读"的最小场景。

---

## 3. 形态与范围（建议的最小可用面）

| 维度 | 建议（最小可用） | 升级路径 |
|---|---|---|
| 用途 | **只做能力层**（给消费方一个 `dispatch()`），**不做** GPU 剔除/LOD/粒子等具体策略 | 消费方自写；GPU 剔除 demo 另做（V7.2） |
| 资源 | **结构化缓冲（SSBO/UAV）** + uniform 常量 + 可选纹理 UAV | 纹理 UAV / indirect dispatch |
| 插入点 | 帧内**一段显式的 compute pass**（在 `render_frame` 的 clear 之后、graphics 录制之前） | per-draw compute（暂不做） |
| 契约 | **单列 `Stage::compute`**（不碰 T1 冻结面：compute 不产 `AsgPSInput`） | — |
| 资源生命周期 | UAV 缓冲由**调用方持 `ref_ptr`**，asg 只借用（不引入池） | 引入缓冲池（V7.3 之后） |
| 判据 | **整数/位精确**的"写-读"往返（避开浮点顺序差异） | 浮点阈值档 |

---

## 4. 四端风险

| # | 风险 | 依据 / 处置 |
|---|---|---|
| 1 | **GL 的 per-draw 状态不重放**（§8.3/§8.5） | compute 走**帧级绑定**（一次 dispatch 一组 SRB）⇒ 不吃这个亏；但"每 dispatch 换 UAV"要确认 |
| 2 | GL compute 需要 **GL 4.3+** | DG GL 后端已实现；本机 GL 版本足够（既有 GL 4.x 路径在跑） |
| 3 | D3D11 compute 的 **UAV 槽数有限**（CS5.0 = 8） | 最小面只用 1~2 个 UAV，远离上限 |
| 4 | 四端**浮点运算顺序**不同 | 判据用**整数/位精确**场景（写 `0x12345678` 再读回） |
| 5 | 资源状态首次转换 | DG 托管；只需在 commit 时传 `TRANSITION` |

---

## 5. 判据设计（**先定判据，再动手** —— 最易做成"空判据"）

| # | 判据 | 形态 | 牙齿 |
|---|---|---|---|
| 1 | **compute 确实执行** | compute 把 UAV 前 N 个 `uint` 写成已知序列（如 `i*2654435761u`）；graphics pass 用 SRV 读出来画成像素（或 CPU 读回）⇒ **逐像素 / 逐字节断言** | dispatch 没跑 / 没绑 UAV / 没转换状态 ⇒ 全 0 ⇒ 判失败 |
| 2 | **元断言（反证）** | 同一场景**去掉 dispatch** ⇒ 输出必须**不同**（登记 `WILL_FAIL`） | 防"判据恒真" |
| 3 | **四端一致** | `--scene compute` 四端：UAV 内容逐字节相同（整数） | 整数场景 ⇒ 应**逐位相同**（不许用阈值糊过去） |
| 4 | **零扰动（构造性）** | 不启用 compute 的既有场景**逐位不变**（`gpu` 组不因本项变动） | 默认关闭 = 哨兵 |
| 5 | **间接派发**（升级项） | `DispatchComputeIndirect` 的 `ThreadGroupCount` 由 UAV 决定 | V7.2 GPU 剔除的前置 |

---

## 6. 拆解与工作量

| 步 | 内容 | 估时 |
|---|---|---|
| **S0** | **探针**（四端）：compute PSO + `DispatchCompute` + UAV 缓冲 + 读回，证明能力面 | 0.5 天 |
| **S1** | 契约：`Stage::compute` + `load_compute_shader`（单入口，复用 include 展开 + 契约名单） | 1 天 |
| **S2** | 库内 compute 子域：compute PSO 缓存 + SRB（uniform/UAV/SRV）+ `dispatch()` + 帧内插入点 | 1.5~2 天 |
| **S3** | 判据：写-读场景（`--scene compute`）+ 元断言 + 四端 | 1 天 |
| **S4** | 文档 / 示例 / 回写 | 0.5 天 |
| **合计** | | **≈ 4~6 天** |

---

## 7. 待拍板（`C1`~`C5`）

| # | 问题 | 候选 | 建议 |
|---|---|---|---|
| **C1** | 范围 | ① **只做能力层**（`dispatch()` 给消费方）② 同时做 GPU 剔除 demo | **①**（demo 单独做 = V7.2） |
| **C2** | 帧内插入点 | ① **`render_frame` 内一段显式 compute pass**（clear 后、graphics 录制前）② 消费方手动在帧外调 | **①**（有明确生命周期） |
| **C3** | 契约 | ① **`Stage::compute`** 单列 ② 独立 `compute_contract` | **①**（复用既有 include 展开与校验骨架） |
| **C4** | 判据口径 | ① **整数/位精确**（四端逐位相同）② 浮点阈值 | **①**（compute 是确定性计算，没有理由降级） |
| **C5** | 资源生命周期 | ① UAV 缓冲由**调用方持 `ref_ptr`**、asg 只借用 ② asg 托管缓冲池 | **①**（最小面；池等 V7.3） |

---

## 8. 触发条件与后续

- **触发**：`v7` 批次 2 开跑（本项 = 批次 2 第一项）。
- **后续**：`V7.2` GPU 剔除 demo（依赖本项的 compute + `DispatchComputeIndirect`）· 粒子 / 后处理等消费方。
- **不做**：GPU 剔除/LOD **策略**（消费方）、bindless（`D82` 四端不成立）。
