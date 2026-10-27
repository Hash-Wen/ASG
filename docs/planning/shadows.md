# 阴影落地评估（v6 `V6.6`）—— **评估完成；建议暂缓（排期在"动画/蒙皮"之后）**

> **归属**：`roadmap_v6.md` §C.1 批次 4 的 **`V6.6`**（本项最后一项：单面剔除·绕序**已收口** = `C88`，只剩阴影）｜
> **日期**：2026-10-14｜**状态**：**评估完成，不动代码** —— 结论 = **暂缓**（`decisions.md` **D105**）：
> 阴影**不在 glTF 规范内**（核心规范无任何阴影字段 ⇒ 不具备"合规必需"的强制性），按用户口径
> **排到"动画 / 蒙皮"之后**；本页留存评估结论与拆解，**触发条件见 §9**。
>
> **上游依据**：`roadmap_v6.md` §C.1 批次 4 顺序（V6.4 → V6.3 → V6.6 → V6.5 → V6.7）与 §C.3 评估门槛
>（碰 PSO 维度 / 有已实测成本的项先出评估页）；`planning/target_format_mapping.md` **§3.12**
>（"glTF 核心无阴影"，侧表已写明）；`planning/capability_plan.md` §5（**动画 / 蒙皮 / 动画混合 = 外部建议，
> "是否有真实需求"未定**）；`decisions/backlog.md` **P2-8**（实例化 / 阴影 / 天空盒）。
>
> **一句话**：风险**不在"阴影怎么做"** —— `DiligentFX` 里现成有 `ShadowMapManager`（级联分布 +
> PCF/VSM/EVSM2/EVSM4 + 转换/模糊）与 `Shadows.fxh`；风险在 **asg 侧缺一条"第二趟遍历"的基础设施**：
> 全工程**没有可采样的深度靶**、`FrameInput` **只有单靶单 `view_proj`**、**零 comparison sampler**。
> ⇒ 它的真实工作量是"**给渲染主路径加一趟 pass**"，而这一趟要对**四端**（尤其 GL 的帧级绑定
> 与"不按 draw 重放"）各过一遍。

---

## 1. 先定"要不要现在做"：规范与优先级依据

| # | 依据 | 结论 |
|---|---|---|
| 1 | **glTF 核心规范没有阴影**（无 `castShadow` / 无阴影贴图语义；`target_format_mapping.md` §3.12 侧表已记"**—**（glTF 核心无阴影）"） | ⇒ 阴影**不是"合规必需"项**（与 V6.8 那三件"合规必需"性质不同），没有外部规范性压力 |
| 2 | 阴影**不产生任何落盘格式**（无读写、无往返、无官方校验器可判） | ⇒ 它拿不到"合规必需项"那类判据；判据只能自造（§6） |
| 3 | 阴影要动的是**渲染主路径**（加一趟 pass + 帧输入结构 + 靶管理）—— 而 `V6.3` 的 `M4`（驻留预算 / 回收）/ `M5`（worker 创建 / deferred 搬运）**仍在按需待做**，它们动的是**同一条路径的资源层** | ⇒ **错峰**更省：两条都动 `FrameInput` / 靶 / record 序列，同时做等于把同一处改两遍 |
| 4 | 用户口径（2026-10-14）：**"阴影不属于 glTF 规范，甚至可以放在动画之后再去完成"** | ⇒ 本条 = 排期决策（`D105`）；**不是**"否决阴影"，而是**降序 + 留触发条件** |
| 5 | `capability_plan.md` §5：**动画 / 蒙皮 / 动画混合**目前只是"外部建议，是否有真实需求未定" | ⇒ "放到动画之后"的实际含义 = **排到"动画若立项"之后**；若动画一直不立项，则见 §9 的其余触发条件 |

**⇒ 本项的正确处置 = 与 `D83`（shader 热重载"正式关闭、留触发条件"）同款：** 评估做透、代码不动、
排期降序、写明回来条件。这样将来动手时**不必重新调研**（§2~§8 直接可用）。

---

## 2. DiligentFX 侧能白拿什么（已核本地源码与 INSTALL 树）

| 件 | 位置（**已核实存在**） | 内容 |
|---|---|---|
| **组件** | `DiligentFX/Components/interface/ShadowMapManager.hpp`（+ `src/…/ShadowMapManager.cpp` 30 KB） | `Initialize(device, stateCache, {Format, Resolution, NumCascades, ShadowMode, Is32BitFilterableFmt, sampler})`；`DistributeCascades(info, attribs)` 逐帧算级联；`ConvertToFilterable(ctx, attribs)`；`GetSRV()` / `GetCascadeTransform(i)` |
| **shader 库** | `Shaders/Common/public/Shadows.fxh`(19 KB)、`PCF.fxh`、`Shaders/Shadows/private/ShadowConversions.fx` | 采样 / PCF 函数；VSM/EVSM 转"可过滤" |
| **模式与结构** | `Shaders/Common/public/BasicStructures.fxh` | `SHADOW_MODE_PCF/VSM/EVSM2/EVSM4`、`MAX_CASCADES 8`、`ShadowMapAttribs` / `CascadeAttribs` |
| **PBR 接线（本项用不上）** | `PBR/interface/PBR_Renderer.hpp` | `CreateInfo.EnableShadows`、`PCFKernelSize`(2/3/5/7)、`MaxShadowCastingLightCount=8`、`PSO_FLAG_ENABLE_SHADOWS`、`RenderPassType::Shadow`、SRB 的 `pShadowMap` |
| **参考实现** | `DiligentSamples/Samples/Shadows/src/ShadowsSample.cpp`（`Atmosphere` 亦用） | 完整流程：级联矩阵打包 → depth pass → `ConvertToFilterable` → 主 pass 绑 `g_tex2DShadowMap` |

**可用性核实**（决定"能不能直接复用"）：

- `Components` 是 `DiligentFX/CMakeLists.txt` 的 `add_subdirectory` ⇒ 编进 `DiligentFX` 库；本机
  `INSTALL/lib/DiligentFX/{Debug,Release}/DiligentFX.lib` 在（44 / 118 MB）✓。而 FX **已集成**（`D89`，IBL 用）
  ⇒ **零新增依赖**。
- 头已装：`INSTALL/include/DiligentFX/Components/interface/ShadowMapManager.hpp` ✓；它
  `#include "Shaders/Common/public/BasicStructures.fxh"`，而 `INSTALL/Shaders/**` 有 **77 个 `.fxh`** ✓
  ⇒ **只需把 `${DILIGENT_INSTALL_DIR}` 也加进 include 路径**（现在只加了 `include/`）——⚠️ 待实测。
- 运行时**不需要外带 shader 文件**：组件内部走 `DiligentFXShaderSourceStreamFactory::GetInstance()`
  （FX 内置 shader 源），`ShadowConversions.fx` / `FullScreenTriangleVS.fx` 都从内置源取 ✓。
- 依赖 `IRenderStateCache`（`Initialize` 形参）：`INSTALL/include/DiligentCore/Graphics/GraphicsTools/interface/RenderStateCache.hpp` ✓，属 DiligentCore（已链接）；⚠️ **asg backend 目前零使用**（`ibl_cache.cpp` 给 FX 传的是 `nullptr`）。
- ⚠️ **但它只给机制、不给策略**（与 asg 的分工观一致）：分辨率 / 模式 / 级联数由调用方给
  （示例里的 `m_ShadowSettings`），depth pass 与级联矩阵打包也在调用方。

---

## 3. asg 侧现状与缺口（每条带证据）

> ⚠️ 本节是**动手前**的快照（阴影未实现、GL 尚有独立 `GlCompatPath`）。阴影现已落地，
> 实现后现状见 §11；GL 也已统一走 `ModernPath`（`planning/gl_unify.md`）——
> 故下表中指向 `gl_compat_path.cpp` 的引用已失效，仅作历史口径。

| # | 事实 / 缺口 | 证据 |
|---|---|---|
| 1 | 灯是**场景图节点**（`Light : Node`），有向光是**方向向量**而非欧拉角；`DirectionalLight::angle_subtended` 是**登记字段**（注释明写"当前无阴影"） | `include/asg/state/light.h:40/98/102/106` |
| 2 | 灯进 shader 走**两条固定 cbuffer**：`LightParams`（帧级 20 floats，**ABI 冻结面**）与 `LightArray`（多光源数组，dir 4 / point 8 / spot 4） | `src/backend/light_params.h:33`、`light_array.h:70`、`shader_contract.h:33/36`；HLSL 侧 `resources/shaders/record.hlsl:110/122` |
| 3 | 帧输入**只有单靶 + 单 `view_proj`**；靶结构 `RenderTarget{rtv,dsv,w,h}` | `src/backend/render_path.h:43`、`dg_context.h:44` |
| 4 | ⚠️ **全工程深度纹理一律只 `BIND_DEPTH_STENCIL`、无 SRV** ⇒ **没有"可采样的深度靶"**，也没有建它的函数 | `render_engine.cpp:481-482`（离屏）、`:594`（窗口 MSAA） |
| 5 | ⚠️ **零 comparison sampler**（`SamplerComparisonState` 全仓 0 命中）；现有全为普通 `SamplerState` | `record.hlsl:88`、`sky_ps.hlsl:40`；唯一 `COMPARISON_FUNC` 是**深度函数**（`modern_pipeline.cpp:319`） |
| 6 | 主路径**没有任何多趟先例可抄**：只有"天空盒单独一遍 PSO"（同靶内）与 IBL 的**离屏**多遍 | `modern_path.cpp`、`ibl_cache.cpp`（GL 现同走 ModernPath，无独立路径） |
| 7 | 帧序列落点：`SetRenderTargets` + Clear 在 `modern_path.cpp`（GL 现同走，无独立路径）；第二趟要插在它**之前** | 同上 |
| 8 | **T1 契约**：ABI core **已冻结**、额外纹理**不做**、扩展走 **T2 自声明轨**；要加新数据就**另开 cbuffer**（先例 `LightArray` / `SkyParams`） | `shader_contract.h:33/36/107`；`planning/t1_contract_abi.md` §6 / `R4`；`decisions.md` **D82** |
| 9 | ✅ **有利**：asg 的 shader 包含是**自研递归展开**（认双引号 `#include`、无白名单、优先相对目录）⇒ 可 include 外部 `.fxh`/`.hlsli` | `src/backend/shader_loader.cpp` |
| 10 | ✅ **有利**：**GL 端折入的是"世界矩阵"**（顶点属性）⇒ 第二趟**不必重新折入顶点**，只要换 PSO 与帧级 VP | `modern_path.cpp`（GL 现同走）；`shader_contract.h` |
| 11 | ⚠️ GL 端"**不按 draw 重放 per-draw 状态**"（换 SRB/纹理/uniform 全失效）；采样器 immutable（烘焙进 PSO） | `troubleshooting/gl_backend.md` §8.3/§8.5；`modern_pipeline.h` |
| 12 | 现有 `SetRenderTargets` **全是单靶**（无 MRT 先例）；多 command list 已有（并行录制） | `modern_path.cpp`（GL 现同走，无独立路径） |

**⇒ asg 侧最缺的三样（按工作量降序）**：

1. **"光视图 depth-only pass"的基础设施**（最大）：可采样深度靶 + 第二靶/光视图 VP 的帧输入 + 两条
   `RenderPath` 里的一趟渲染序列。
2. **shader 侧的阴影采样与绑定面**（中）：comparison sampler、深度图采样、**新 cbuffer**（光空间矩阵）+ 新纹理输入。
3. **灯数据模型补"是否投影"**（最小）：`Light` 现无 `cast_shadow` 之类字段。

---

## 4. 形态与范围（若将来做，建议的最小可用面）

**⚠️ 一个关键事实先说：阴影图恰好**不受** GL 的"per-draw 不重放"限制** —— 它是**全帧唯一一张**
纹理，天然走**帧级绑定**（现有 IBL 三张图就是帧级 SRB，见 `modern_pipeline.cpp`）
⇒ 这条最凶的 GL 约束**不挡阴影**（挡的是"每材质一张阴影图"那种设计，本项不做）。

| 维度 | 建议（最小可用） | 升级路径 |
|---|---|---|
| 光源类型 | **只做有向光**（roadmap 原话"有向光起步"）；点/聚光**不做** | 点光立方体阴影 / 聚光单图 |
| 级联 | **单级**（一张正交投影深度图覆盖相机可见范围） | 级联（2~4 级，用 FX `DistributeCascades`） |
| 过滤 | **PCF**（3×3 硬核；comparison sampler 走硬件比较） | VSM / EVSM2 / EVSM4（FX `ConvertToFilterable` + 模糊） |
| 分辨率 | 由 `RenderSettings` 给档位（如 1024 / 2048），**默认关闭 = 零扰动** | 与级联联动 |
| 是否引 FX 组件 | **先不引**：单级 PCF 自写（一张深度图 + 一次 compare sample + 约 30 行 PCF） | 引 `ShadowMapManager`（拿级联 + VSM/EVSM 转换/模糊 + 贴图管理）——代价 = include 路径 + FX shader 源耦合（§2） |
| 数据落点 | 档位进 `RenderSettings`（同 `sample_count` / `upload_budget_per_frame` 的先例，默认关闭 ⇒ 零扰动是**构造性**的）；"哪盏灯投影"放灯上 | — |

**为什么"先不引 FX"**：`M4`/`M5` 尚未收口、主路径仍在演进，此时把 FX 组件的 shader 源与 include
路径耦合进来，代价大于"单级 PCF 自写"的收益（§1.2「最简实现」/ §1.3「先跑通最小端到端」）。
**但要明确记下**：一旦要级联或 VSM/EVSM，**应当回来引它**（那部分自写不划算）。

---

## 5. 四端风险与已核坑点

| # | 风险 | 依据 / 处置 |
|---|---|---|
| 1 | **GL 端阴影贴图只能帧级绑定**（不按 draw 重放） | 天然吻合（全帧一张）✓；但**若**将来要"每材质不同阴影图"就撞墙 ⇒ 明确不做 |
| 2 | **GL 采样器 immutable**（烘焙进 PSO）⇒ comparison sampler 的过滤/寻址在 GL 端不受材质控制 | `modern_pipeline.h`；shadow sampler 走**帧级/PSO 级**固定配置（不接受消费方自定义） |
| 3 | **四端 PCF 结果不可能逐位相同**（核位置/精度/bias） | 参照 MSAA 的教训（`verification/msaa.md`：GL 采样点布局不同 ⇒ `max=0` 原理上不可能）⇒ 判据口径**不得**要求阴影档 `max=0`（§6） |
| 4 | **深度 bias / peter-panning** 是参数问题不是 bug，但会让"阴影位置"这一可判据量漂移 | 判据**只判"有/无阴影"与区域级差异**，不判阴影边缘像素位置 |
| 5 | 灯方向是**方向向量**（非欧拉角）⇒ 光视图矩阵要自己造正交基；`angle_subtended` 现为登记字段（可作"半影"线索） | `light.h:102/106` |
| 6 | D3D12 的 **GPU 可见 sampler 描述符堆**限制（既知缺陷） | 若新增 sampler，注意它与 `backlog.md`「D3D12 sampler 描述符堆」条的关系（阴影 sampler 若走帧级固定则只 +1 个） |

---

## 6. 判据设计（**先定判据，再动手** —— 本条最容易做成"看起来在工作的空判据"）

**⚠️ 本项最大的判据陷阱**：阴影"有"和"没有"在**封闭体 + 光源正对**的场景里**可能逐位相同**
（= `C88` 之前剔除判据的同款教训，`gl_backend.md` §8.10）。⇒ 必须有**构造性判别器**。

| # | 判据 | 形态（`scene_diff` 场景 + 键） | 牙齿 |
|---|---|---|---|
| 1 | **阴影确实生效** | 场景 = **一块地板 + 一个悬空面片**（面片沿光方向投影到地板）；A/B = `阴影开` vs `阴影关` ⇒ `--expect-replica differ` | 若阴影链路静默失效（PS 没采样/常量没上传/cbuffer 没绑），A/B **逐位相同** ⇒ 判失败 |
| 2 | **元断言（反证）** | 同一场景，**两侧都关阴影** ⇒ `--expect-replica differ` **必须判失败**（登记进 `_asg_will_fail`） | 防判据键退化成恒真（同 `gpu_backface_identity` / `gpu_t1_params_identity`） |
| 3 | **构造性"无阴影"档（零扰动）** | 光方向**平行于地板**（阴影在物理上不可能出现）⇒ 与"关阴影"基线**逐位相同** | 保证"有阴影"不是靠 bias/噪声凑出来的 |
| 4 | 四端一致性 | `--scene shadow` 四端（**同源档**：四端同公式、同参数） | ⚠️ 见下：**只能判"结构一致 + 超限占比阈值"**，不许要求 `max=0`（§5-3）；GL 端按 `--gl-over` 口径 |
| 5 | 零扰动（**构造性**） | 默认关闭 ⇒ 既有**全部**场景逐位不变（整组 `gpu` 不因本项改动而变动） | 与 MSAA（`sample_count`）/ 分帧额度（`upload_budget_per_frame`）同款：默认档 = 哨兵 ⇒ 不靠测 |

**判据口径建议**（待拍板 `S4`）：阴影档**只对 D3D11 / D3D12 / VK 做严格对拍**，GL 端只做
"结构判据 + 阈值"；或四端都走阈值档。**这必须在动手前定**，否则会重演 MSAA 那次"判据口径临场修订"。

---

## 7. 拆解（若将来做；工时按当前机器实测口径估）

| 步 | 内容 | 前置 / 判据 | 估时 |
|---|---|---|---|
| **S0** | **探针**（动手前必做，见 §10） | 深度靶可采样 + depth-only PSO + comparison sampler 四端；走"引 FX"路线则加 include 路径 | 0.5 天 |
| **S1** | 数据模型：`RenderSettings` 阴影档位（默认关闭）+ `Light` 的"是否投影" | 默认关闭 ⇒ 既有门禁零变动 | 0.5 天 |
| **S2** | 光视图 + **第二趟 depth-only pass**（现代端）：`FrameInput` 扩第二靶/VP、可采样深度靶、depth PSO | 四端同跑不崩 + 靶内容非空 | 1.5~2 天 |
| **S3** | 主 pass 采样：新 cbuffer（光空间矩阵 + bias）+ 比较采样 + PCF（内置材质 PS） | 判据 1/2/3 全绿 | 1~1.5 天 |
| **S4** | GL 端等价：帧级绑定 + 复用折入的世界矩阵（**不重新折入顶点**） | 判据 4（阈值档） | 1 天 |
| **S5** | 判据固化 + 文档回写 | 整组 `gpu` 全绿 + 新场景进 `scene_diff` | 0.5 天 |
| **升级（按需）** | 级联 / VSM·EVSM ⇒ **回来引 FX `ShadowMapManager`**（§4 升级路径） | — | 1~2 天 |

⇒ **最小可用面 ≈ 5~7 天**（含四端）；这还没算"消费方真实需求"带来的额外档位。

---

## 8. 待拍板（`S1`~`S5`；**本次不拍**，留待触发时）

| 编号 | 问题 | 候选 |
|---|---|---|
| **S1** | 范围 | ① **只有向光**（建议）② 加聚光 ③ 加点光（立方体阴影，最贵） |
| **S2** | 形态 | ① **单级 + PCF，自写**（建议起步）② 引 FX `ShadowMapManager` 拿级联/VSM/EVSM |
| **S3** | 数据落点 | ① `RenderSettings` 档位 + 灯上布尔（建议）② 全放灯上 ③ 消费方传入 |
| **S4** | **判据口径** | ① 三端严格 + GL 阈值（建议）② 四端都阈值档 |
| **S5** | **排期** | ① **暂缓到动画/蒙皮之后**（用户 2026-10-14 倾向，`D105`）② 现在就做 |

---

## 9. 结论与触发条件

**结论：评估完成，**暂缓**（`decisions.md` D105）。** 理由 = §1 五条（不在 glTF 规范内 / 无落盘判据 /
与 `V6.3` 的 `M4`·`M5` 抢同一条路径 ⇒ 错峰更省 / 用户口径 / 动画尚属"需求未定"）。

**回来做的触发条件（出现任一条即重启本项）**：

1. **动画 / 蒙皮立项并落地**（用户口径"放在动画之后"）——届时本页 §2~§8 直接可用，不重复调研；
2. 出现**真实阴影需求**（展示 / 截图 / 资产评审 / 下游消费方提出）；
3. `V6.3` 的 `M4`（驻留预算 / 回收）与 `M5`（worker 创建 / deferred 搬运）**收口之后**，且 v6 其余
   计划项（V6.5 实例化 / V6.7 位通道 / 批次 5）都不再需要档期；
4. 想验证"多趟渲染"这条主路径改造本身（阴影是第一个真实的多趟需求，可作为该改造的驱动用例）。

⚠️ **若在触发前有人想动手**：先读 §2（FX 能给什么，别重复造）、§3（asg 缺什么，别低估第 1 条）、
§6（判据陷阱：**必须**有构造性判别器 + 元断言），并**先做 §10 的探针**。

---

## 10. 附录：动手前必须实测的探针（`S0`，尚未做）

| # | 待测 | 为什么必须 | 预期脚本载体 |
|---|---|---|---|
| 1 | **可采样深度靶 + 无颜色靶的 depth-only PSO**：`TextureDesc{BIND_DEPTH_STENCIL\|BIND_SHADER_RESOURCE}` + `SetRenderTargets(0, nullptr, dsv)` 四端是否都可用 | 全工程**零先例**（§3-4），是 S2 的全部技术前提 | 新探针 `asg_verification/shadow_probe/`（同 `msaa_probe` / `dg_array_probe` 体例） |
| 2 | **`SamplerComparisonState` + `SampleCmpLevelZero`** 四端行为一致（含 GL 的 immutable sampler 约束） | 全工程**零 comparison sampler**（§3-5） | 同上（探针内直接出"有阴影/无阴影"两图对照） |
| 3 | （仅"引 FX"路线）把 `${DILIGENT_INSTALL_DIR}` 加进 include 路径后，`ShadowMapManager.hpp` 能否编过、`DiligentFX.lib` 是否含其符号 | §2 的两处**待实测** | 一次最小 TU 编译 + 一个 `Initialize` 调用 |
| 4 | DG 对"深度靶同时作 DSV 与 SRV"的**屏障/状态转换**要求（VK/D3D12 显式 transition） | 四端里 VK/D3D12 最可能踩 | 探针 `P1` 一并验 |

## 11. 实现现状（v7 已落地）与**已知问题**

已实现（RenderSettings::shadow_map_size > 0 开启；默认 0 = 零扰动）：

| 项 | 状态 |
|---|---|
| 深度靶 + depth-only PSO + DSV↔SRV 复用 | ✅ 四端（sg_verification/shadow_probe 固化） |
| 光视图正交基 + 投影（纯数学，含单测） | ✅ include/asg/backend/shadow_math.h |
| 第二趟 depth pass（逐物体 MVP 列表，不复用 DrawItem 槽） | ✅ 同帧、主 pass 之前 |
| 主 pass 采样：comparison sampler + 3×3 PCF，**只衰减直射项** | ✅ VK / D3D11 / D3D12 |
| 双面材质背面法线翻向观察者（含用户 shader 包装源） | ✅ 四端一致 |
| 门禁 | ✅ gpu_shadow_off/on/changes/modern/meta_assert（5 条） |

### 已知问题 1：GL 端影子偏弱 —— **已解决**（GL 改手写比较）

**定位（k 扫描）**：对 `cmp(uv, k)` 取 k = 0.45 / 0.50 / 0.55：

- **受光区**：GL 与 VK **逐值相同**（219 / 225 / 233）⇒ 矩阵、UV、V 翻转、Z 换算、深度值全对；
- **阴影区**：GL 三个不同 k 得到**同一个常数**（0.686）⇒ GL 的 `SampleCmp` 路径没有按 ref 比较。

**修法**：GL 改 **手写比较** —— 普通点采样器 `SampleLevel` 读深度 + shader 内 `ref <= tex`；
其余后端仍走硬件 shadow sampler。统一入口 `asg_shadow_cmp(uv, ref)`。

**结果**：`--scene shadow` 下 GL 与 VK 差异 **max=65 / 0.01% 像素**（此前影子只剩一层浅灰）。

**遗留（仅日志噪音）**：GL 仍打印一条
`Unable to find function stub for g_shadow_map.SampleCmpLevelZero` —— 说明 DG 的 HLSL→GLSL 转换器
对函数体内的 `#if` 条件编译不生效（两分支都会被扫）。实际编译产物走手写分支、渲染正确；
要彻底消掉需把两套比较拆成两个 shader 文件（源级分叉），登记为后续项。

### 已知问题 2：gpu_msaa_diff_toycar 1 像素差

VK vs D3D12 在 MSAA 4× 下有 1 个像素 max=5 的差（既有问题，用"摘掉阴影衰减"的 shader 对照验证过与本功能无关）。
## 12. 待办（**backlog**，等有需求再做）

> 记录时间：2026-10-27。以下两项都**不属于缺陷**：功能与判据已闭环，纯属"锦上添花"。

### 12-1 GL 端一条 stub 日志噪音（优先级低）

现象：GL 启动渲染时会打印

```
ERROR: [dg] Unable to find function stub for g_shadow_map.SampleCmpLevelZero(3 args). GLSL object type: sampler2D
```

- **不影响渲染**（实际编译产物走 `asg_shadow_cmp` 的手写比较分支，GL 与 VK 差异 max=74 / 0.01% 像素）；
- 成因：DG 的 HLSL→GLSL 转换器**对函数体内的 `#if` 条件编译不生效**，`#else` 里那句 `SampleCmpLevelZero` 也会被扫到；
- 彻底消除的做法：把"硬件比较 / 手写比较"做成**两个 shader 文件**（源级分叉，由加载器按后端选），
  代价是 `record.hlsl` 要拆/复制一份，维护成本上升 ⇒ 暂不做。

### 12-2 影子边缘偏硬（优先级低，属观感）

- 现状：3×3 PCF + 2048 图 + 紧贴场景的正交视锥 ⇒ 边缘几乎无过渡；
- 可选做法：
  1. 3×3 → **5×5 / 12~16 tap 泊松盘**（每像素多 7~16 次比较采样）；
  2. 视锥半径 ×1.5（同样 tap 数下更软，代价是有效分辨率下降）；
  3. 加 `--shadow-soft` 之类的显式开关，默认保持当前硬边（零扰动）；
- 触发条件：等出现"PCSS / 软阴影"的实际需求，或某个场景观感明显不达标时再动。

### 12-3 日常门禁口径（已固化，供查阅）

```powershell
ctest --test-dir .build -C Debug -L fast    # 19 条，约 115 秒：结构性判据
ctest --test-dir .build -C Debug -L gpu     # 全量（138 条），提交前跑
```

`fast` 覆盖：ABI 逐位对拍（t1×5）、阴影生效性/跨端一致/元断言（shadow×6）、双面语义（backface×2）、unlit（×3）、io。
**不含** perf 档与 `rg_*`（并行跑偶发，会给假信号）。