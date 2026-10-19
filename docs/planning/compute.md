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

---

## 9. 应用与契约面（实现后能做什么 / 契约落在哪）

### 9.1 能力点（可判定）

| 能力 | 来源 | 可判定形式 |
|---|---|---|
| **compute shader** | `V7.1` | `last_compute_dispatches()` 计数 + "compute 写 → graphics 读"像素断言 |
| **indirect draw / dispatch** | `V7.1`（升级档） | `last_indirect_calls()` + draw 数对照 |
| **GPU-driven 渲染** | `V7.1` + `V7.2` | 可见实例数由 GPU 决定（CPU 不读回也能画对） |
| **GPU 程序化生成** | `V7.1` | 顶点由 compute 填、CPU 只给 group count |
| **后处理链** | `V7.1` | 固定输入 → 固定输出（像素对拍） |

### 9.2 例子（按性价比）

| # | 例子 | 做法 | 判据 |
|---|---|---|---|
| 1 | **`--gpu-cull`**（`V7.2`，最直接） | 扩展 `asg_examples/instancing`：compute cull → indirect draw，VS 用 `SV_InstanceID` 查可见列表 | `last_draw_calls == 1` + 可见数随视角变；GL 计数缓冲要 4.6（降级） |
| 2 | **`asg_examples/particles`**（观感最直观） | compute 每帧积分位置（ping-pong SSBO），VS 画 instanced quad | `last_compute_dispatches == 1` + `last_upload_ms == 0` |
| 3 | **`asg_examples/gpu_gen`** | compute 从高度图/噪声填顶点缓冲，VS 用 `SV_VertexID` + SSBO 直接画 | 同 seed 多次运行逐字节一致 |
| 4 | **后处理（bloom / 模糊）** | compute 下采样 + 模糊链 + 合成 | 中间缓冲整数/位精确 |
| 5 | **IBL 预滤波替换**（可选） | 把 `ibl_cache.cpp` 的 PS 逐面 bake 换 compute | 与现有 IBL 基线阈值对比 |

### 9.3 契约面

- **公共 API**（新 `include/asg/backend/compute_pass.h`）：
  `ComputePass::create(shader_file)` · `bind_uniform(data, size)` · `bind_uav(ref_ptr<Data>, name)` ·
  `bind_srv(ref_ptr<const Data>, name)` · `dispatch(x, y, z)` · `dispatch_indirect(args)`。
- **`RenderEngine` 增**：`set_compute_passes(std::vector<ref_ptr<ComputePass>>)`（帧内、graphics 录制前执行）+
  `last_compute_dispatches()` / `last_indirect_calls()`（与 `last_draw_calls` 同款"能力存在性可判定"）。
- **资源**：UAV/SSBO **复用 `Data` / `Array<T>`**（与 `Geometry` 顶点数组同一套引用计数/序列化）⇒ **不新增公共缓冲类型**。
- **shader 契约**（`shader_contract.h` + `shader_loader.h`）：新 `Stage::compute`；固定资源名 `g_out`
  （`RWStructuredBuffer`）/ `g_in`（`StructuredBuffer`）/ `g_params`（cbuffer）；`[numthreads(X,Y,Z)]` 写在
  shader 里（C++ 只给 group count）；**禁含**材质面（`AsgPSInput` / `g_base_tex` 等）。

### 9.4 落点顺序

**`V7.1` 能力层**（先有能力）→ **`V7.2` GPU 剔除 demo**（最快证明）→ particles / gpu_gen（展示面）。

---

## 10. `S0` 探针结果（2026-10-19，`asg_verification/compute_probe`）

| 端 | P1（compute PSO + `DispatchCompute` + UAV 读回） | P2（同 PSO 连续 dispatch、只换 UAV） |
|---|---|---|
| vk | ✅ | ✅ |
| d3d12 | ✅ | ✅ |
| d3d11 | ✅ | ✅ |
| **gl**（OpenGL 4.4） | ✅ | ❌ **第二次 dispatch 仍写第一个缓冲** |

**结论**：

1. **compute 四端可用** ⇒ `V7.1` 的技术前提成立（GL 4.4 实测）。
2. ⚠️ **GL 的"同 PSO 不重放"确实覆盖 UAV/SRB 换绑**（不限于纹理 / UBO offset）——同一 PSO 连续两次
   dispatch、只换 SRB/UAV ⇒ 第二次不生效。⇒ **GL 侧 compute 必须"每次 dispatch 前重设 PSO"**（成本可接受：
   compute pass 数量远少于 draw）；与 `gl_backend.md` §8.3 同源，属**已知限制**，不是本项引入。
3. DG 侧两个必踩的坑（探针里已闭环）：
   - **UAV 必须绑 `IBufferView`**（绑裸 `IBuffer` 报 "buffer view is expected"）；
   - **mutable 变量不能覆盖绑定**（同一 SRB 上换资源被断言拒绝）⇒ **每 draw 一份 SRB**。
4. GL 的 CS 必须 `UseCombinedTextureSamplers = True`（否则 HLSL→GLSL 直接失败——即便 compute 不采纹理）。

---

## 11. `V7.2` GPU 剔除的前置分析（2026-10-19，动手前结论）

**结论：当前库 API 还不足以直接做 GPU 剔除 demo，需先补两件**。

| 缺口 | 说明 |
|---|---|
| **SSBO 驱动的实例绘制** | GPU 剔除的产物是"可见实例列表"（UAV）；而内置实例化 VS 读的是**逐实例顶点属性**（槽 1 交错），**不读 SSBO** ⇒ 剔除结果喂不进 `InstancingNode`。 |
| **indirect draw** | 可见数由 GPU 决定 ⇒ 需要 `DrawIndexedIndirect`；asg 的绘制路径只有直接 `Draw` / `DrawIndexed`，且 T1/T2 用户 shader 也**不暴露 SSBO**。 |

**可选的最小折中**（不需要上面两件）：

- compute cull 只写**可见计数**（UAV）→ CPU 读回 → 以该计数调 `Draw(..., NumInstances=count)`；
- 代价 = **每帧一次读回停顿**（demo 量级可接受），但它**不是**真正的 GPU-driven（可见性还是 CPU 决定）。

**建议**：`V7.2` 若要做"真"GPU 剔除，先补上面两件的设计（属 `V7.1` 的扩展：SSBO 绑定 + indirect draw，
不是一天的量）；否则先做"折中版"演示 compute + 条件 draw 数。

---

## 12. `V7.2` 范围收缩决策（2026-10-19 用户拍板）：**只做现代三端**

**决策**：真 GPU 剔除（SSBO 驱动 VS + `DrawIndexedIndirect`）**只实现 VK / D3D11 / D3D12**；
**GL 不做**，`--gpu-cull` 在 GL 上 **warn 一次 + 回退既有实例化路径**（画面正确、无 GPU 剔除）。

**为什么**：GL 的"同 PSO 不重放"（`§10` 实测）会同时命中 **indirect args 与 SRV 绑定** ⇒ GL 上做真
GPU-driven 必须 patch DG（每 draw 重放）。用户决定**先不碰 GL**，等以后改 DG 源码修好重放再补。

**影响面（收缩后）**：

| 模块 | 是否动 |
|---|---|
| `gl_compat_path.cpp` / GL PSO / GL SRB | ❌ **完全不动** |
| GL 的 per-draw 不重放风险 | ❌ **不存在**（GL 走既有属性路径） |
| `ComputePass::bind_srv` | ✅ 小 |
| 实例 SSBO + cull CS + 新 VS 变体 | ✅ 新文件 |
| `modern_pipeline.cpp` 新分支 | ✅ 中 |
| `modern_path.cpp` 的 `DrawIndexedIndirect` | ✅ 中 |
| `InstancingNode` 收集层开关 + 示例 + 判据 | ✅ 中 |

**估时 ≈ 5~8 天**（原 1.5~2.5 周）。**补 GL 的触发条件** = DG GL 的 per-draw 重放修好（路线 A patch）。

### 12.1 步 2 的数据布局（决策，2026-10-19）

**实例 SSBO = 每实例 3 个 `vec4`（48 B，`Array<vec4>` 长度 3N，`ElementByteStride = 16`）**：

| 槽 | 内容 | 用途 |
|---|---|---|
| `[i*3+0]` | `(T.xyz, radius)` | **cull**：包围球中心 + 半径 |
| `[i*3+1]` | `(quat.xyzw)` | 渲染：旋转 |
| `[i*3+2]` | `(S.xyz, 0)` | 渲染：缩放 |

- 为什么不用自定义 POD：`Array<vec4>` 已是既有类型（`bind_srv` 直接给 `stride()`），shader 端按 `i*3+k` 取，零新类型。
- **cull 输出**：`Array<uint32_t>` 可见索引列表（长度 N）+ `Array<uint32_t>` 计数（长度 1，每帧清零）。
- **缺件（步 2 的一部分）**：`ComputePass` 还没有 **`bind_uniform`** —— cull 需要传视锥平面 + 实例总数 + 相机参数
  （cbuffer `g_params`）。需先补（≈30 行，同 `bind_srv` 的手法，`USAGE_DEFAULT` + `BIND_CONSTANT_BUFFER`）。
