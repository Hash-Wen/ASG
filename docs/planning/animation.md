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

## 9.6 蒙皮布局方案（**待审**，2026-10-22）

### 现状事实（已核对）

| 项 | 值 |
|---|---|
| 现代路径顶点布局 | **4 属性 AUTO offset，stride 44**（pos/uv/color/normal） |
| GL 属性额度 | **4 / 16**（`M7` 后实例矩阵走 SSBO、颜色走 `DrawItem`） |
| `DrawItem` 槽 | **256B 已满**（16×16B），仅剩 spare：`g_surface.zw`、`g_gl_slices.w` |
| 关节数据 | `Skeleton{joints, inverse_bind}` 已解析（`CesiumMan` 19 关节） |
| SSBO 先例 | 实例化：`StructuredBuffer` + `SHADER_RESOURCE_BUFFER` 绑定（四端可用，`V7.1` compute 亦证） |

### 方案

| # | 决策 | 选择 | 理由 |
|---|---|---|---|
| **S1** | `JOINTS_0` 格式 | **`UINT8×4`（非归一化）** | glTF 允许 `UNSIGNED_BYTE`；关节索引 ≤255 覆盖绝大多数角色；属性只占 **4 B** |
| **S2** | `WEIGHTS_0` 格式 | **`UNORM8×4`** | glTF 规范允许 `normalized UNSIGNED_BYTE`；4 B；shader 里直接得到 0~1 |
| **S3** | 顶点布局 | **6 属性，stride 44+8 = 52** | 与既有 4 属性同一套 AUTO offset 机制 |
| **S4** | 关节矩阵传递 | **`StructuredBuffer<float4x4>`（SSBO）+ 每 draw 的 offset** | 无 64 上限；与实例化 SSBO 同构 |
| **S5** | offset 放哪 | 复用 `DrawItem` 的 **spare**（`g_surface.zw` 存 `(offset, jointCount)`） | 槽已满；spare 是本仓既定做法 |
| **S6** | 矩阵算法 | **LBS**：`Σ w_i · (jointWorld_i · inverseBind_i) · pos`，**在世界空间**做（VS 里再乘 `g_world` 的逆？） | 见下方"待定 P1" |
| **S7** | shader | **新增 `record_vs_skinned.hlsl`**（+ 实例化变体稍后） | 不污染既有 VS；按 PSO 变体选择 |
| **S8** | 关节矩阵计算位置 | **CPU，收集期一次算完**（动画已在 CPU 侧） | 与"求值在 CPU、四端同源"一致；避免 GPU 再算一遍层次结构 |

### 待审的三个开放问题

| # | 问题 | 候选 |
|---|---|---|
| **P1** | 蒙皮在**局部**还是**世界**空间做 | ⓐ VS 里先 `pos_local` → 用 `jointWorld·IBM` 得世界坐标，再交给既有 `g_world`（会重复乘 ⇒ 需改）｜ⓑ CPU 端预乘 `inverse(meshWorld)`，VS 里仍走 `g_world`（**改动最小**） |
| **P2** | 每 draw 的关节矩阵**如何切片** | ⓐ 每个 skinned mesh 一个 SSBO（简单、绑定频繁）｜ⓑ 全局一个大 buffer + offset（绑定少、需管理生命周期） |
| **P3** | 无蒙皮物体是否也要绑 | ⓐ 绑定同一张"恒等 1 矩阵"的兜底 buffer（PSO 变体少）｜ⓑ 分 PSO（skinned / non-skinned），避免无谓绑定 |

### 判据（照项目惯例）

| 判据 | 内容 |
|---|---|
| **四端一致** | `CesiumMan` 在固定 `--time` 下四端逐像素一致（同 `gpu_anim_diff`） |
| **确实在蒙皮** | 改 `--time` ⇒ 画面变化（同 `gpu_anim_moves`） |
| **姿态正确性** | 与"CPU 展开参考"比对：把蒙皮结果在 CPU 上算一遍顶点位置，断言与 GPU 输出在容差内一致（或先只做"顶点包围盒随动画变化"） |
| **回归** | 无蒙皮资产（ToyCar）逐像素不变 |

### 9.6.1 评审结论（独立 agent 对着代码审，2026-10-22）

**总体**：方案可落地；`S3/S4/S5/S7/S8 + P1ⓑ` 与现有代码同构，可直接做。
**唯一格式级未知**：`S1`（**非归一化** `UINT8` 顶点属性）**没有任何探针背书** ——
现有唯一先例是 `instancing_probe` 的 **normalized** `VT_UINT8`（`instancing_probe/main.cpp:668-676`，结论见 `docs/verification/instancing.md:18`）。
非归一化整型属性在 D3D 是 `R8G8B8A8_UINT`（HLSL `uint4`）、在 GL 要 `glVertexAttribIPointer`+`uvec4`，
**DG 的 HLSL→GLSL 是否转译未验证** ⇒ 可能"只 GL 错、三端全绿"。**先补探针再落 S1**。

**必须修改的四处（评审指出，我原方案漏了）**

| # | 位置 | 问题 |
|---|---|---|
| 1 | `modern_pipeline.cpp:497` `LayoutElement merged_elements[8]` | 现在 4 顶点 + 4 实例 = 8 **正好顶格**；加 2 顶点 ⇒ 10 **越界**。必须扩到 `[12]` |
| 2 | 属性语义编号 | 实例元素已占 **`ATTRIB4`~`ATTRIB7`** ⇒ 新顶点属性只能用 **`ATTRIB8`/`ATTRIB9`**（否则 shader 拿到错槽字节） |
| 3 | `geometry_cache_modern.cpp:178` `VertexBufferKey` | 必须加 joints/weights 两个 `Data*`，否则跨网格**错命中缓存** ⇒ "改了没效果"式哑巴 bug |
| 4 | `modern_pipeline.cpp:405-419` 资源变量追加 | `g_joints` 必须**只在 skinned 时**加入；无条件加会让非 skinned PSO 因"变量在 shader 中不存在"**建失败** |

**同时确认/修正的点**

- `P1ⓑ`（CPU 预乘 `inverse(meshWorld)`）✅ 推荐：`g_world`/`g_mvp`/`ps_output.world` 语义完全不变，PS 零改动。
  限制要写死：`g_normal` 的逆转置只在 meshWorld 无剪切/非均匀缩放时严格（CesiumMan 近似单位，可接受）。
- `P2`：**每 mesh 一个 buffer + DYNAMIC 变量**（与 `dg_gl_replay_probe` P6 同构）；"全局 buffer + byteOffset 视图"**无探针背书** ⇒ 不采用。
  关节数据**不进 `MaterialKey`**（逐帧变），避免重演 IBL 那类"该不该入键"的坑。
- **buffer 不能用 `USAGE_IMMUTABLE`**（`modern_path.cpp:643` 的实例缓冲是静态的）；关节每帧变 ⇒ `USAGE_DEFAULT + UpdateBuffer`，帧首统一上传。
- `g_surface.zw` 可用（恒 0），**不要用 `g_gl_slices.w`**（GL 专用，现代三端读不到）。
- 新 PSO 记得**预热 SRB**（`modern_path.cpp:361-372`），否则 draw 被静默跳过（表现为"模型没了"）。
- 门禁可复用 `--scene toycar --model <gltf> --time`；CesiumMan 还需在 `asg_verification/assets` 放一份（R2 审计：资产随消费仓自带）。

**据此调整的实施顺序**

| 批 | 内容 | 判据 |
|---|---|---|
| **M1** | **探针**：`instancing_probe` 加 `VT_UINT8 IsNormalized=false`，shader 读 `uint4`，四端回读比对 | 四端一致 ⇒ S1 成立；否则回退 `FLOAT32×4`（stride 60） |
| M2 | 顶点布局 +2 属性（`ATTRIB8/9`）+ 读侧 `JOINTS_0`/`WEIGHTS_0` + 缓存键 | `asg_io` 单测：属性读入正确（字节/反量化） |
| M3 | CPU 骨架求值（LBS）+ `g_surface.zw` 传 offset/count + `pso_skinned_` + skinned VS | CesiumMan `--time` 变化 ⇒ 画面变化；四端一致 |
| M4 | 参考比对（CPU LBS 展开 vs GPU） | 需新增 `--dump-vertices`（当前无载体） |

---

## 9.7 M3-c 方案（蒙皮渲染，**待审**，2026-10-22）

**已就位**：`Geometry::joints_array/weights_array`（M2a）、顶点 `ATTRIB8/9`（M2b）、
`Group::set_skin` → `DrawGeometry::skin`（M3-a）、`skin_matrices()`（M3-b）。

| # | 决策 | 方案 | 理由 |
|---|---|---|---|
| **T1** | 关节世界矩阵从哪来 | 每次收集时**顺带记录**遍历到的 `MatrixTransform* → world`（只记骨架里的关节，用指针集合过滤） | 节点无父指针；`collect_draw_children` 里天然有 `parent_world` |
| **T2** | 关节矩阵怎么传 | **每个（几何, 骨架）一份 SSBO**，`USAGE_DEFAULT + UpdateBuffer`，每 draw `Set` **DYNAMIC 变量** | 与 `dg_gl_replay_probe` P6 同构；DYNAMIC ⇒ **不进 `MaterialKey`**，SRB 不会膨胀 |
| **T3** | 是否需要 `g_surface.zw` | **不需要**（比原方案更简单）：每网格一份 buffer ⇒ 关节索引可直接索引，**offset 恒 0、count 由 buffer 决定** | 少一处 `DrawItem` 改动与契约变更 |
| **T4** | PSO 变体 | `pso_skinned_[双面][透明]`（照 `pso_instanced_` 的写法）；`g_joints` **条件加入**变量表 | 无条件加会让非 skinned PSO 因"变量不存在"建失败 |
| **T5** | shader | 新增 `record_vs_skinned.hlsl`（只换 VS，PS 复用）：`pos = Σ w_i · M_{joint_i} · pos`，之后照旧走 `g_world` | 契约零改动（P1ⓑ） |
| **T6** | 权重归一 | 若 `Σw` 明显偏离 1（资产不严谨），**shader 内归一** | 避免"整体缩放"式错误 |

### 9.7.1 评审结论（独立 agent 逐行核对，2026-10-22）

**可以照做**；`T2/T3/T4/T5` 与现有 `g_instances`（SSBO + DYNAMIC）逐项同构。但**必须改四处**：

| # | 必改 | 依据 |
|---|---|---|
| 1 | **`T1` 的钩子换成"独立一趟"** `collect_transform_worlds(root, map, mask_all)`（形状照 `collect_light_children`），**不要**塞进 `collect_draw_children` 递归 | 递归里的掩码剪枝会把"不可见但仍是关节"的 MT 跳过；且展开档在 `:215` 把实例 TRS 折进 `world`，关节世界矩阵不可能含它 |
| 2 | **`state` 没转发给 `collect_instancing`**（真 bug，已修） | `InstancingNode` 子树里的几何 `skin` 恒为 `-1` ⇒ 蒙皮静默丢失 |
| 3 | **上传必须落在"帧首 + 立即 context"段**（`modern_path.cpp:458-460` 之后新增阶段 1f）；`draw_item` 里只允许 `Set` | `draw_item` 在 worker/deferred context 上 |
| 4 | **蒙皮 PSO 必须预热**（`modern_path.cpp:361-373`）+ `g_joints` 走**条件追加表** | 漏预热 ⇒ `material_srb` 返 nullptr ⇒ draw **静默跳过**（网格消失，不报错） |

**另外三条发现**

- `T3` 成立：`JOINTS_0` 原样读入（`gltf_read.cpp:2040-2042`），`Skeleton.joints` 严格按 `skin.joints` 顺序（`:3360-3367`）⇒ **不需要 offset**。
  但两个边角：① 关节若无 TRS 且不是动画目标 ⇒ `nullptr`（要补单位 MT）；② skin 缺 `joints` 时 `skeletons` 下标会**前移**，`DrawGeometry::skin` 会指错骨架 ⇒ 需对齐。
- ~~`StructuredBuffer<float4x4>` 在 GL 上无先例~~ ⇒ **已决：走「矩阵自由」路线**：SSBO 存 `float4`（每关节 4 行），
  shader 里用 4 次 `dot` 还原 `M·p`（与 `g_instances` 同一形态，GL 已有先例），**彻底绕开** `float4x4` 的转置坑。
- 原顾虑（保留记录）："拼矩阵"退路正撞已知 GL 转置坑 ⇒ **先做最小探针**。
- **门禁有盲区**：四端共用同一份 CPU 求值与 HLSL，任何约定错误（漏乘 `inverse(mesh_world)`、IBM 顺序反、矩阵转置）都"四端一致地错" ⇒ `gpu_anim_diff` 恒绿。
  ⇒ 必须加**绑定姿态恒等门**：`--skin off` 与蒙皮后的绑定姿态**逐像素相同**（1 个开关 + 1 条 `compare_files`，一击命中全部错法）。

---

**待审问题**

1. `T1` 的钩子放哪最稳（`collect_draw_children` 里加参数 vs 单独一趟遍历）？实例化/嵌套变换下会不会漏？
2. `T3` 的推断对不对：每网格一份 buffer 后，**真的**不需要 offset 吗？（glTF 的 `JOINTS_0` 是 skin 的 joint 列表索引）
3. 新 shader 文件如何注册（`shader_loader` 的 ABI 表 / 资源拷贝）？`ASG_IS_GL` 宏是否需要注入 VS？
4. PSO 预热路径（`modern_path.cpp` 的 prewarm）需要加什么？
5. 门禁：CesiumMan 固定 `--time` 下四端一致 + 改 `--time` 画面变化；是否需要"CPU 展开参考"？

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