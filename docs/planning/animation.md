# 动画 / 蒙皮 / morph targets —— 评估页（`V7.5`）

> **状态**：评估（2026-10-19）｜**不动代码**｜**待拍板 `A1`~`A6`**
> **一句话**：这是 asg **唯一的真能力缺口**，且是**阴影（`D105`）**与**位通道接线（`V6.7`）**的前置。
> 三条支线（morph / skinning / animation）**必须分开做**，其中 **animation 是驱动器**，最便宜、收益最直观。

---

## 1. 现状：**完全零支持**（逐条事实，非推测）

| 事实 | 证据 |
|---|---|
| **无骨骼/关节概念** | 全仓 `joint` / `skeleton` = **0 命中**（`src` + `include`） |
| **glTF 读写器不碰动画** | `gltf_read.cpp` / `gltf.cpp` 对 `"skins"` / `"animations"` / `"targets"` / `JOINTS_0` / `WEIGHTS_0` / `MORPH` = **0 命中** |
| **几何数据面只有 4 路** | `Geometry`：`vertex_array`(vec3) / `tex_coord_array`(vec2) / `color_array`(vec3) / `normal_array`(vec3) + `indices` |
| **无"每帧更新"通道** | 只有 `RecordTraversal::record(view)`（画）；`FrameEvent` 有 `time_`/dt，但**只派发给 UI handler**（Trackball 在用），不驱动场景 |
| **无第二套 VS** | 现代端只有 `record.hlsl` / `record_instanced.hlsl` / `record_vs_ssbo_instanced.hlsl`；GL 端同理 |

⇒ 这是 **greenfield**：数据模型、I/O、运行时、shader、PSO 全部从零。

---

## 2. 三条支线（**不能一起做**）

| 支线 | 是什么 | 依赖 | 观感收益 |
|---|---|---|---|
| **C. animation（时间轴）** | 关键帧采样 + 插值，驱动**节点 TRS**（或 weights） | 时间源 + 更新通道 | ⭐⭐⭐⭐⭐ 一眼就"活" |
| **B. skinning（蒙皮）** | `JOINTS_0` / `WEIGHTS_0` + 关节矩阵，VS 做 LBS | 骨骼层级 + 矩阵上传 + 新 VS | ⭐⭐⭐⭐ 角色动起来 |
| **A. morph targets** | 多组顶点偏移按权重混合（表情/形变） | 顶点属性 + 权重 uniform | ⭐⭐⭐ |

**关键判断**：**C 是驱动器，A/B 是被驱动者**。
先做 C（只驱动节点 TRS）就能立刻看到"动"，且**不碰顶点布局、不碰 PSO 变体、不碰 ABI** —— 这是性价比最高的一步。

---

## 3. glTF 侧事实（规范面）

| 规范元素 | 内容 | 对本项目的影响 |
|---|---|---|
| `animations[].channels[].target.path` | `translation` / `rotation` / `scale` / `weights` | 前三个**只动节点 TRS**（C 支线全部）；`weights` 才是 A 支线 |
| `animations[].samplers` | `LINEAR` / `STEP` / `CUBICSPLINE`，输入 = 时间 accessor | 需要"按时间求值"的采样器 |
| `skins[]` | `joints`（node 索引数组）+ `inverseBindMatrices` + `skeleton` | 骨骼 = **node 子集**；需要"节点集合"概念 |
| `meshes[].primitives[].targets[]` | morph 目标（POSITION/NORMAL/TANGENT 偏移） | 顶点数据 ×N 倍 |
| `mesh.weights` / `node.weights` | 默认权重 | 未播放时的基线 |
| 官方校验器 | 对以上**全部**有校验 | ⇒ **往返 + 校验器**是最硬的判据 |

---

## 4. 影响面（按模块）

| 模块 | 改动 | 量级 |
|---|---|---|
| `nodes/geometry.h` | `joints_array` / `weights_array` / `morph_targets` | 小 |
| `nodes/`（新） | `Skeleton`（或"节点索引表"）· `Animation`（sampler + channels） | 中 |
| `io/gltf_read.cpp` | 解析 `skins` / `animations` / `targets` | **大**（三个数据结构） |
| `io/gltf.cpp` | 写出 + 往返保真 | 中 |
| **运行时** | **更新通道**（见 `A5`）：遍历场景 → 按时间求值 → 写节点 TRS | 中 |
| `backend/modern_pipeline` | **skinned VS 变体**（新 PSO 维度）· 关节矩阵 cbuffer/SSBO | 中 |
| `backend/scene_pipeline`（GL） | 同上 + **属性额度**（见 §6 风险） | 中 |
| `shader_contract` | 若走 cbuffer：新增固定资源名（**碰 ABI 面**） | 小但敏感 |

---

## 5. 待拍板（`A1`~`A6`）

| # | 问题 | 选项 | 建议 |
|---|---|---|---|
| **A1** | **范围** | ① 只做 animation(TRS) ② + skinning ③ 全做（+ morph） | **①** 先做，验证"更新通道"这条地基；再按需加 ②③ |
| **A2** | **更新通道形态** | ① 新 `UpdateVisitor`（每帧遍历一次场景）② 由 `FrameEvent` 直接驱动（handler 里改节点） ③ `Animation` 对象挂在 `View` 上 | **①**：与 `collect_draw_items` 同构（同为"遍历 + 累乘"），可复用掩码门 |
| **A3** | **关节矩阵传递** | ① cbuffer（上限 ~64 关节/材质槽）② SSBO（无上限，**`V7.1` compute 已证 SSBO 可用**） | **②**：无上限、且与实例化 SSBO 同一套（`bind_srv` 已具备） |
| **A4** | **蒙皮算法位置** | ① VS 逐顶点 LBS（简单、四端通吃）② compute 预处理（顶点 → 变形后缓冲） | **①**：先 VS；② 等有"顶点数爆炸"的真实需求 |
| **A5** | **morph 上限** | ① 固定 4 个目标（属性槽 ×4）② 只支持 POSITION ③ 支持任意目标数（走 SSBO） | **①**：先固定 4，够覆盖绝大多数表情资产；属性额度见 §6 |
| **A6** | **写出（往返）** | ① 只读不写 ② 读写都做（往返 + 官方校验器） | **②**：与 `C43`/`C110` 同口径 —— 只要读了就该能写出（否则 round-trip 判据缺一半） |

> **建议组合：`A1=①` + `A2=①` + `A3=②` + `A4=①` + `A5=①` + `A6=②`**。

---

## 6. 风险（真实存在的，不是凑数）

| 风险 | 说明 |
|---|---|
| ~~**GL 的 16 属性上限**~~ | ✅ **已大幅缓解（2026-10-22，`M7` 收官后重估）**：GL 已走 `ModernPath`，属性额度 **4/16**（实例矩阵走 SSBO、逐实例色走 DrawItem、GL 专属 shader/`GlCompatPath`/`TextureBank` 已**物理删除**）。**蒙皮 +2（JOINTS/WEIGHTS）后 = 6/16**，morph +1~2 仍有余量。 |
| ~~GL 没有 per-draw UBO~~ | ✅ **已被实测推翻**：`M6-b` 把逐几何常量搬进 `DrawItem` cbuffer 在 GL 上跑通；`dg_gl_replay_probe` P6/P7 证明 **SSBO 绑定与 cbuffer 偏移在 GL 上都按 draw 重放**。⇒ 关节矩阵走 SSBO 在 GL 上没有障碍。 |
| **ABI 面** | 若关节矩阵走 cbuffer，会新增固定资源名 ⇒ 碰 `shader_contract` 的冻结面（同 `D82`）。走 SSBO 可避开（SSBO 名不算 T1 ABI） |
| **"每帧更新"是新概念** | asg 至今**没有**"场景状态随时间变"的机制（`record` 是纯读）。引入 `A2` 等于给引擎加一条**写路径**，要定义：谁调、什么顺序（更新 → 收集 → 录制）、时间从哪来 |
| **PSO 变体** | skinned vs static 是**输入布局维度** ⇒ 与实例化一样要单列一张表（不进 `[双面][透明]` 矩阵，理由同 `V6.5`） |
| **确定性判据** | 动画天生"随时间变" ⇒ 判据必须**固定时间点**（如 `t=0.5s` 的确定性采样），否则四端对拍无法收敛 |

---

## 7. 判据设计（照项目惯例）

| 判据 | 形式 |
|---|---|
| **确定性** | 固定 `t`（不依赖墙钟）⇒ 同一帧逐位相同；`--expect-draws` 不变 |
| **元断言** | 时间**不动** ⇒ 画面必须与静态基线逐位相同（证明"不播就不动"）；时间动 ⇒ 必须变（证明"真的在播"） |
| **四端一致** | 现代三端同源档；GL 属性路径单独容差档 |
| **glTF 往返** | `skins`/`animations`/`targets` 三段读写往返 + **官方校验器** |
| **蒙皮正确性** | 与 CPU 参考实现（LBS）逐顶点对比，容差档（浮点结合次序不同） |

---

## 8. 工作量（按支线）

| 支线 | 内容 | 估时 |
|---|---|---|
| **C. animation（TRS）** | 更新通道 + 采样器（LINEAR/STEP）+ glTF 读写 + 判据 | **3~5 天** |
| **B. skinning** | `Skeleton` + JOINTS/WEIGHTS + 关节矩阵 SSBO + skinned VS + 四端 | **1~1.5 周** |
| **A. morph** | targets 数据 + 权重 uniform + VS 混合 | **3~5 天** |
| 合计（全做） | | **≈3~4 周** |

---

## 9. 建议路线

```
① animation(TRS)   ← 3~5 天，先把"更新通道"这条地基打通，立刻能看
        ↓
② skinning         ← 1~1.5 周，真正解锁角色；顺带把 skinned PSO 变体做掉
        ↓
③ morph targets    ← 3~5 天，表情/形变
        ↓
④ 阴影（D105）      ← 有了"每帧更新 + 多趟"两条地基后才好做
```

**为什么先 ①**：它**不碰顶点布局 / 不碰 PSO 变体 / 不碰 ABI**，只在"节点 TRS"上做文章 ——
用最小代价验证"更新通道"这个全新概念是否站得住。若 `A2` 的形态选错，损失也最小。

---

## 10. 关联

`roadmap_v7.md`（`V7.5`，批次 4）· `decisions.md` **`D105`**（阴影延后到动画之后）·
`backlog.md` 2026-10-19（阴影 + 位通道延后）· `planning/shadows.md`（回来时的 `S0` 探针）·
`planning/compute.md`（SSBO 能力已就绪，`A3` 走 SSBO 的地基）

---

## 9. 2026-10-22 更新：M7 收官后重估（**结论：前置障碍已清零，可以开工**）

| 原本的障碍 | 现在的事实 | 影响 |
|---|---|---|
| GL 属性额度紧（16 上限，已用 7） | **GL 已走 ModernPath，属性 4/16**；实例矩阵/颜色都不再占槽 | 蒙皮 +2 ⇒ 6/16，**不再是阻碍** |
| GL 没有 per-draw UBO | M6-b 的 DrawItem cbuffer + dg_gl_replay_probe P6/P7 **已在 GL 上跑通** | 关节矩阵走 SSBO 无障碍 |
| 双实现（GlCompatPath + ModernPath）导致每条支线要做两遍 | 老路径**已删除**，只剩一条 | 工作量**从"四端 × 两实现"降为"一条路径 × 四端" |

**因此 A1~A6 的建议保持不变，但工作量估计下调**：

| 支线 | 原估 | 重估（单路径后） |
|---|---|---|
| **C. animation（TRS）** | 3~5 天 | **2~3 天** |
| B. skinning | 1~1.5 周 | **4~6 天** |
| A. morph | ~1 周 | **3~4 天** |

**建议的第一刀**：A1① = **只做 animation(TRS)**（2~3 天）。理由：
1. 它给引擎补上**唯一缺失的基础设施**——"每帧可变的场景状态"（现在 ecord 是纯读）；
2. 不碰顶点格式、不碰属性额度 ⇒ **风险最低**；
3. skinning / morph 都建在它上面；做完再评估是否继续。

**第一刀的具体交付（建议）**：
- UpdateVisitor（A2①）：每帧 	ime → 求值 → 写节点 TRS，顺序固定为 **update → collect → record**；
- glTF：读 nimations（samplers / channels，LINEAR + STEP 两种插值）；
- 门禁：**同一时间点的四端逐像素一致** + **时间推进后画面必须变化**（同 gpu_bins_bin_has_effect 的"有牙齿"写法）；
- 写出（A6②）与动画同批做，保证 round-trip。
---

## 9.5 **第一刀（TRS 动画）已落地（2026-10-22）**

| 交付物 | 位置 |
|---|---|
| 数据层 | `include/asg/animation/animation.h`（`Animation` / `AnimationChannel` / 三种插值 / `AnimationSet` / `NodeRestPose`） |
| 解析 | `io/gltf_read.cpp`：`Reader::build_animation_set()` + `read_float_accessor()`（时间轴是 FLOAT SCALAR，`build_accessor` 会拒绝 ⇒ 单独实现） |
| 求值 | `include/asg/animation/animation_player.h`：`apply_animation(set, time)`（STEP / LINEAR / CUBICSPLINE；旋转 slerp） |
| 绑定 | glTF 节点索引 → `MatrixTransform*` + 静止 T/R/S；**无 TRS 的节点自动补单位变换**（`InterpolationTest` 的 node 0） |
| CLI | `scene_diff --time <秒>`；`model_viewer` 按墙钟**循环播放** |
| 门禁 | `asg_io`（解析+绑定单测）、`gpu_anim_render_t0/_t1`、**`gpu_anim_moves`（两帧必须不同）**、**`gpu_anim_diff`（四端逐像素一致）** |

**踩过的两个"哑巴 bug"**（都会表现为"改了没效果"）：
1. **二次读取**：先 `asg::read` 拿场景、再为取动画读一遍 ⇒ 动画写进**被丢弃的那份场景图**（两帧图 MD5 相同）。
   ⇒ 必须**只读一次**，用 `read_gltf(..., &AnimationSet)` 的侧通道。
2. **漏改头文件签名**：`.cpp` 改成 `AnimationSet*`、`.h` 仍是 `std::vector<Animation>*` ⇒ 链接期"未解析的外部符号"。

**下一刀（未做）**：skinning（`JOINTS_0`/`WEIGHTS_0` + 关节矩阵 SSBO + skinned VS），资产用 `CesiumMan`。

---

## 10. 主流对照：VSG 的动画体系（已读源码，2026-10-22）

| VSG 类型 | 位置 | 职责 | 我们第一刀对应 |
|---|---|---|---|
| AnimationSampler（抽象 Visitor） | include/vsg/animation/Animation.h:23 | update(double time) / maxTime() —— 按时间采样并**写入场景图对象** | UpdateVisitor |
| Animation | 同文件 :43 | 名字 + Mode（ONCE/REPEAT/FORWARD_AND_BACK）+ samplers + 时长 | Animation{name, duration, channels} |
| AnimationGroup（节点） | AnimationGroup.h:23 | 挂一组动画 | 暂挂 Scene/View |
| AnimationManager | AnimationManager.h:23 | 播放控制 | 暂用 --time <秒> |
| FindAnimations | FindAnimations.h | 遍历收集 | 解析时直接建表 |

**关键参照**：vsgXchange 的 glTF 加载器**真的读动画**并把它们装进 AnimationGroup
（.deps/vsgXchange/source/src/gltf/Builder.cpp:2360-2363）⇒ glTF 动画在 VSG 侧是一等公民，
我们的读写器补齐后与它对等。

**第一刀的范围（有意砍掉的部分）**：播放管理器、循环模式（先端点 clamp，等价 ONCE 一次）。
这两块都不影响**数据格式**与**采样正确性**，随时可补。