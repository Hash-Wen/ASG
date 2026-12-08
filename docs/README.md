# ASG 文档地图 / Documentation Map

> 本文件是 **docs 的单一入口**：目录按「性质」物理分类，文档按「生命期」标注。
> 维护规则（权威源分工 / 里程碑回写清单 / 证据留存）见 `AGENTS.md` §9。
> **文档增删或性质变化时，必须回来更新本表。**

---

## 1. 分类维度

**维度 A · 性质**（= 物理目录，决定内容形态与维护者）

| 目录 | 类别 | 回答的问题 | 更新模式 |
|---|---|---|---|
| `standards/` | ① 约束 | 必须遵守什么 | 低频，改动慎重 |
| `decisions/` | ② 决策 | 为什么这样定 | **只追加，落定即冻结** |
| `planning/` | ③ 规划状态 | 做到哪、下一步做什么 | 随里程碑滚动 |
| `reference/` | ④ 事实参考 | 当前事实是什么（登记表） | 有变动即更新 |
| `troubleshooting/` | ⑤ 排障 | 踩过什么坑 | 只追加，保留痕迹 |
| `verification/` | ⑥ 验证 | 凭什么说它对 / 快 | 随验收更新，须长期可查 |
| `audit/` | ⑦ 审计 | 与参照物的逐项对照事实 + 行动清单 | 审计产出 / 实施后回填 |

**维度 B · 生命期**：`现行`（不更新即视为 bug）/ `归档`（冻结只读）/ `参考`（低频查阅）

> 根目录文件**不参与分类**（位置固定：AI 工具与人类都默认从根目录进）。

---

## 2. 目录结构

```
docs/
├── README.md               # 本文件（文档地图）
├── standards/              # ① 约束
│   └── cpp_project_standard.md
├── decisions/              # ② 决策
│   ├── architecture.md     #   分层架构 + ADR-001~011
│   ├── backlog.md          #   未决决策 / 方向性想法
│   └── decisions.md        #   项目级决策总账（D1~D106 + 待定 P1~P8）
├── planning/               # ③ 规划状态
│   ├── roadmap_v6.md       #   当前规划：质量 / 能力线（v6，D100）
│   ├── roadmap_v5.md       #   已收官（条件收官 2026-10-09）：五大目标总纲 + G5 详案（D98 暂缓；仍留本目录）
│   ├── capability_plan.md  #   能力计划（A：计划清单 · 1/2/3 期）——不含现状，现状见 audit/
│   ├── alpha_blending.md   #   半透明落地评估（v6 批次 1；MASK/BLEND 两档 + 待拍板 A1~A6）
│   ├── texture_webp.md     #   EXT_texture_webp 落地评估（v6 批次 2；形态/依赖/体积悖论 + 待拍板 W1~W5）
│   ├── texture_basisu.md   #   KHR_texture_basisu（KTX2）落地评估（v6 V6.8 三件之三；✅ 读 + 写已落地 = C67）
│   ├── texture_transform.md#   KHR_texture_transform 落地评估（v6 批次 2 G3；碰 T1 冻结面 + 待拍板 TT1~TT4）
│   ├── normal_ao.md        #   法线贴图 / 切线 / AO 落地评估（v6 批次 3 V6.2→V6.9；不碰 T1 + 待拍板 N1~N6）
│   ├── msaa.md             #   MSAA 落地评估（v6 批次 4 V6.4；DG 交换链无采样字段 + 待拍板 M1~M5）
│   ├── mt_upload.md        #   多线程资源上行 / 驻留治理设计要点（v6 批次 4 V6.3；GL 只能走路线 A + 待拍板 U1~U5）
│   ├── shadows.md          #   阴影落地评估（v6 批次 4 V6.6；评估完成·暂缓 D105 + 待拍板 S1~S5）
│   ├── instancing.md       #   实例化（EXT_mesh_gpu_instancing）落地评估（v6 批次 4 V6.5；四端逐实例属性全支持 + GL 折入冲突 + 待拍板 I1~I5）
│   ├── config_options.md   #   配置 / Settings 机制设计要点（v6 §B.3 V6.16；✅ 已拍板 = D106；B2/B3 随 C0/P1 裁定）
│   ├── perf_headroom.md    #   性能余量评估（100× 判定 + CPU/GPU/加载三链路倍数，2026-12-08）
│   ├── repo_readmes.md     #   五仓 README 骨架（V5.0 产出·暂存位，拆仓时各取一节）
│   ├── roadmap_v4.md       #   已收官（2026-09-12）
│   ├── t1_contract_abi.md  #   T1（pls_*() ABI）设计草案，待拍板
│   └── archive/
│       ├── roadmap.md      #   v1
│       ├── roadmap_v2.md   #   v2
│       └── roadmap_v3.md   #   v3
├── reference/              # ④ 事实参考
│   ├── env_variables.md
│   ├── shader_contract.md  #   外部 shader 接入契约（方案甲）
│   ├── gltf_support.md     #   glTF 支持清单（核心 + 扩展 / 暂不支持 / 桥能补什么）
│   └── vsg_migration/      #   VSG→asg 差异档案（冻结）
├── troubleshooting/        # ⑤ 排障
│   └── gl_backend.md
├── verification/           # ⑥ 验证
│   ├── README.md
│   ├── backends_diff.md / perf_slot_channel.md / uniform_cost.md
│   ├── dg_resource_arrays.md / diligentfx_ibl.md / ddx_convention.md / msaa.md / upload_probe.md
└── audit/                  # ⑦ 审计（活的工作区，实施后回填）
    ├── core/               #   core 域 ↔ VSG 逐项对照审计
    ├── nodes/              #   nodes 域真迁移审计（G2·P-b 分类第一轮）
    └── state/              #   state 域（材质/PBR）能力与缺口审计
```

### 根目录（项目级入口，位置固定）

| 文件 | 性质 | 生命期 | 说明 |
|---|---|---|---|
| `README.md` | 入口 | 现行 | 项目概览 + 快速开始 |
| `AGENTS.md` | 约束 | 现行 | **AI 协作唯一入口**：准则 / 分层 / 编码约定 / 工作约定 / 文档维护规则 |
| `CHANGELOG.md` | 状态 | 现行 | 按里程碑的变更流水（**每步 ≤30 行**，D84）：变更要点 + 验收一行结论 + 指向权威文档；**数据表写进 `verification/`** |
| `asg_scene_graph/tests/README.md` | 验证 | 现行 | 单测组织 / 命名 / tag / 运行规范（**在库仓**，根目录无 `tests/`） |

---

## 3. 文档清单

### `standards/` ① 约束

| 文件 | 生命期 | 说明 |
|---|---|---|
| `cpp_project_standard.md` | 参考 | 通用 C++ 规范（低频查阅，非 asg 专属；asg 特有约定以 `AGENTS.md` §6 为准） |

### `decisions/` ② 决策

| 文件 | 生命期 | 说明 |
|---|---|---|
| `architecture.md` | 现行（追加） | 分层架构 + ADR-001~011 |
| `backlog.md` | 现行 | 方向性想法 + 归档移交项（未排期） |
| `decisions.md` | 现行（追加） | **项目级决策总账**（D1~D106 + 待定 P1~P8，附与权威文档的交叉索引）；编号独立于各里程碑内部的局部编号 |

### `planning/` ③ 规划状态

| 文件 | 生命期 | 说明 |
|---|---|---|
| `capability_plan.md` | **进行中（2026-09-14 建立）** | **能力计划（A · 计划清单）**：能力项（**可观测行为**命名）× **1/2/3 期**（一期=G1+G2 / 二期=G3 / 三期=G4+G5）+ 边界（不做·待触发）+ 候选。**不承载现状**——现状权威源 = `audit/<域>/`（对照+待办）、`troubleshooting/gl_backend.md`（后端边界）、`verification/`（实测）、`CHANGELOG.md`/`decisions.md`/`backlog.md`（交付与取舍）；完成度用**计数**（`➖`/`⏸` 不进分母），不用百分比 |
| `alpha_blending.md` | **MASK + BLEND 全已落地（2026-10-10，C50+C51；v6 批次 1）** | **半透明（alpha）实现证据**：MASK（`alphaMode=MASK`/`alphaCutoff`，GL 折入 `ATTRIB10` +4 B/顶点）+ BLEND（PS 输出真 alpha + PSO `BlendDesc` 维度 + 透明队列远→近排序 + 深度写策略 + 单面凸几何规避自重叠）。§5/§6 记录已执行的 `A1`~`A6` 拍板与判据；双面透明两次绘制仍为边界 |
| `texture_webp.md` | **✅ 已落地（读 + 写，2026-10-13，`C66`）** | **`EXT_texture_webp` 落地评估**：规范形态**已联网核实**（Ratified）—— 它是 **texture 上的第二源**（`extensions.EXT_texture_webp.source` + 原 `source` 作 PNG 回退），不是"换图片格式" ⇒ 存在**体积悖论**（带回落 ⇒ 体积不降反增；不带 ⇒ 须进 `extensionsRequired`）。**依赖**：本机 libwebp **1.6.0**（`WebP::webp`），⚠️ 计数按 `D102` 更正 = 既有四个外部依赖之后的**第 5 个**（`libwebp`）/ 第 6 个（`ktx`），非"第二次破例"。落地口径见 §8：读侧**无条件**、写侧 `image_codec` **默认 `Png`**、编码档**无损**、只进 `extensionsUsed`。`W1`~`W5` 五条均已按「建议」列执行（§6） |
| `texture_basisu.md` | **✅ 已落地（读 + 写，2026-10-13，`C67`）** | **`KHR_texture_basisu`（KTX2 / Basis Universal）落地评估**：规范形态**已联网核实**（Ratified）—— 与 `EXT_texture_webp` **同构**（texture 上的第二源 + 原 `source` 作回退），⚠️ 但**允许"无回退"形态**（核心 `source` 省略 + 进 `extensionsRequired`）⇒ **读侧"支持它" = 必须认得这种形态**，否则那类文件被**整份拒读**。硬约束：宽高**必须是 4 的倍数**（写侧 **fail-closed** 只留 PNG 回退）+ DFD 色彩空间按**材质槽**（色彩 `BT709+SRGB` / 非色彩 `UNSPECIFIED+LINEAR`）。**零新增依赖**（`ktx` 已在位；**不需要 `basisu` 端口** —— 实测 `KTX_FEATURE_WRITE` 已在 `ktx.lib` 内）。编码档 = **UASTC + Zstd（有损）** ⇒ 判据只能是"尺寸 + 容差"（实测往返逐通道偏差 1/255）。⚠️ **不进 `external` 门禁**（官方校验器只报 1 条 Info、**不真解码** KTX2）⇒ 合规自断言的代理 = libktx 自己的 `CHECK_GLTF_BASISU`。§3 记动手前三个未知的**探针实测**（mip 是否强制 / DFD 色彩空间 / 编码确定性） |
| `texture_transform.md` | **评估页已出（2026-10-10，C56；v6 批次 2 缺口 G3；不动代码）** | **`KHR_texture_transform` 落地评估**：规范形态**已联网核实**（Ratified）—— 挂在**每个 `textureInfo`** 上（base color / emissive / MR **各一份** offset·rotation·scale，`matrix = T·R·S`），而 asg **只有一条 `f.uv`** 且契约注释把它定义为"**原始 UV**" ⇒ **三条路线全部碰 T1 冻结面或两端语义**（A 折进顶点 UV = 改 `f.uv` 语义；B 现代端走 per-draw 槽 = 动 D82 冻结的槽 + GL 仍须折入 ⇒ 双轨/复刻轨分叉；C 不支持）。真实资产只有 ToyCar `Fabric` 一处（base color `[3,3]`；两张 "不一致"的挂在 asg 未读的 normal/occlusion 上）且**门禁 55/55 全绿** ⇒ 不紧急。**推荐 A + 只读不做写**。待拍板 `TT1`~`TT4` |
| `normal_ao.md` | **步 1 AO ✅（`C60`）+ 步 2 法线 ✅（`C62`），均 2026-10-12；步 3 切线按需（v6 批次 3 `V6.2`→`V6.9` 主体完成）** | **法线贴图 / 切线 / AO 落地评估**：四段链路（材质→顶点/资源→PS）+ glTF 读写 = **全新通道**（不是"接现有字段"）；**关键降险结论 = 内置 PS 不经 ABI 头、不用 ABI 采样函数 ⇒ "不碰 T1 冻结契约"**（D82 既定：额外纹理不做 / ABI core 冻结 / 扩展走 T2；两次落地均**一行未改** ABI）。TBN 路线 **A 显式 `TANGENT`**（现代 `44→56` / GL `104→116`，各 **+12 B/顶点**，另需读 `TANGENT`=G11）vs **B `ddx/ddy` 兜底**（**零顶点带宽**）⇒ **已取 B 落地**（`asg_tbn.hlsli`；⚠️ **GL 的 `ddy` 须取反**，见 `verification/ddx_convention.md`）。GL 端**不增 PSO 维度**（新增贴图跟随材质采样器，仍 `2×3×2=12`）⇒ 成本只在顶点 slice 属性。`N1`~`N6` 全按「建议」列执行 |
| `mt_upload.md` | **评估页已出（`C77`，2026-10-13；v6 批次 4 `V6.3`；**待拍板** `U1`~`U5`，不动代码）** | **多线程资源上行 / 驻留治理设计要点**：三条缺口（零同步 / 首帧一次性 / 裸指针键无回收，均带 `文件:行`）+ 能力边界（引 `upload_probe.md`）+ 四个设计面向（**通道解耦 / 生命周期契约 / 驻留预算回收 / 四端差异**）+ **判据与"怎么直观看到效果"** + 拆步 `M1`~`M5`。两条关键结论：① ⚠️ **并行上传没有画面差异**（收益 = **消除卡帧**）⇒ **不许**用截图 / 像素对拍当判据，判据必须是**时间线与记账**；**`M1`（可视化载体）是硬前置**。② **GL 只能走路线 A**（context 线程绑定，`C76` 实测）⇒ 必须把「CPU 准备」与「GPU 创建」**解耦** |
| `msaa.md` | **评估页（C68）+ `P0` 探针已定论（C69），均 2026-10-13；v6 批次 4 首项 V6.4；不动代码** | **MSAA 落地评估**：真难点**不是采样数**，是两条 —— ① ⚠️ **DG `SwapChainDesc` 没有采样字段** ⇒ 交换链恒单采样、**窗口路径必须自建多采样靶 + resolve 回后备缓冲**（DG 不代劳）；② **读回口径**（四端对拍全依赖 `render_to_image`：单采样 color → staging → `Map`）⇒ 上 MSAA 必须插 `ResolveTextureSubresource`，而 **`RGBA8_UNORM_SRGB` 上 resolve 的"平均空间"四端是否一致** —— **已定论（`C69` 探针）：四端一律线性空间**。**采样数是 PSO 的一个维度**（变体数 ×2）⇒ 属 §C.3 的"先评估"项。**`P0` 实测（`C69`，`asg_verification/msaa_probe/`）**：`P1` sRGB resolve **四端线性一致**；`P2` 多采样深度靶 + DSV 四端可用、**深度无需 resolve**；⚠️ **但 GL 的 MSAA 采样点布局与 D3D/VK 不同**（覆盖率谱 `137`/`225` vs `188`）⇒ **MSAA 档四端互拍 `max=0` 原理上不可能**。**剩余最高风险 = `P3`**（窗口路径 + **默认 FBO** 的 sRGB resolve；DG 自认坏区 issue **#124**，未测）。待拍板 `M0`~`M5`（`M0` 已给结论 = 默认关闭） |
| `shadows.md` | **评估页已出（`C89`，2026-10-14；v6 批次 4 `V6.6`；结论 = **暂缓** = `D105`；待拍板 `S1`~`S5`，不动代码）** | **阴影（有向光起步）落地评估**：**风险不在"阴影怎么做"** —— `DiligentFX` 现成有 `ShadowMapManager`（级联 + PCF/VSM/EVSM2/EVSM4 + `ConvertToFilterable`）+ `Shadows.fxh`，且 FX **已集成**（`D89`，IBL 在用）⇒ **零新增依赖**（仅需把 `${DILIGENT_INSTALL_DIR}` 加进 include 路径，§2 ⚠️ 待实测）；风险在 asg **缺"第二趟遍历"的基础设施**（§3 十二条，逐条带 `文件:行`）：**无可采样的深度靶**（深度纹理一律只 `BIND_DEPTH_STENCIL`）+ `FrameInput` **单靶单 `view_proj`** + **零 comparison sampler** ⇒ 实质 = "**给渲染主路径加一趟 pass**"，四端各过一遍。**两条有利事实**：① 阴影图 = **全帧唯一一张** ⇒ 天然走**帧级绑定** ⇒ **不吃 GL"per-draw 不重放"的亏**；② GL 折入的是**世界矩阵** ⇒ 第二趟**不必重折顶点**。⚠️ **判据陷阱（本页最值钱一条）**：封闭体 + 光源正对时"有/无阴影"**可能逐位相同**（同 `C88` 之前剔除判据的教训）⇒ **必须**构造性判别器 + 元断言 + 构造性零扰动档；四端**只判阈值、不要求 `max=0`**（同 MSAA：GL 采样点布局不同）。**拆解 `S0`~`S5`**（最小可用面 ≈ **5~7 天**，含四端）+ **§10 动手前探针 4 项（未做）** |
| `gl_unify.md` | **计划（2026-10-20；`V7.4` 重定向；动代码）** | **GL 路径「去分叉」修复计划**：旧结论「DG GL 不重放 per-draw 状态」已被 `dg_gl_replay_probe` **实测推翻**（P1 cbuffer offset / P2 切 PSO / P3 换纹理 / P4 compute 换 UAV，**四端全 ok**；P5 证明 GL 的 indirect 可用）⇒ `GlCompatPath`/`ModernPath` 双实现失去前提。**三档**：① GL 也上 GPU 剔除（3~5 天）② GL 实例化改 SSBO + per-draw UBO，**释放 4 个属性槽**（3~5 天，蒙皮前必做）③ 合并双路径（周级，纯重构、最后做）。分支 `v7/gl-unify`，每档全量门禁 122 + 单测 154 才合 |
| `animation.md` | **评估页已出（2026-10-19；v7 批次 4 `V7.5`；不动代码；待拍板 `A1`~`A6`）** | **动画 / 蒙皮 / morph 评估**：现状 = **完全零支持**（`joint`/`skeleton` 全仓 0 命中；glTF 读写器对 `skins`/`animations`/`targets` 0 命中；`Geometry` 只有 4 路属性；**无"每帧更新"通道**）。**三条支线必须分开**：**C. animation(TRS)** = 驱动器、最便宜（3~5 天，不碰顶点/PSO/ABI）· **B. skinning**（1~1.5 周）· **A. morph**（3~5 天）；全做 ≈3~4 周。**风险**：GL 16 属性上限（蒙皮 +2、morph +1~2 已逼近）· 关节矩阵走 cbuffer 会碰 ABI 冻结面（**建议走 SSBO**，`V7.1` 已证可用）· "每帧更新"是**全新写路径**（定义谁调/顺序/时间源）· 动画判据必须**固定时间点**才可对拍 |
| `compute.md` | **评估页已出（2026-10-19；v7 批次 2 `V7.1`；不动代码；待拍板 `C1`~`C5`）** | **compute shader 支持评估**：DG 侧**四端原生、无需 bindless**（`ComputePipelineStateCreateInfo` + `DispatchCompute` + `BIND_UNORDERED_ACCESS`，源码已核）；asg 侧**零 compute**（`src/backend` 0 命中）⇒ 从零起一个 compute 子域（compute PSO + Dispatch + UAV/SSBO + `Stage::compute` 契约）。**最小面** = 只做能力层（`dispatch()` 给消费方），不做策略；**判据** = **整数/位精确**的"compute 写 → graphics 读" + 元断言 + 四端逐位（避开浮点顺序差异）；**估 ≈ 4~6 天**（`S0`~`S4`） |
| `instancing.md` | **评估页已出（`C100`，2026-10-16；v6 批次 4 `V6.5`；不动代码；待拍板 `I1`~`I5`）** | **实例化（`EXT_mesh_gpu_instancing`）落地评估**：⚠️ **未联网核 Khronos 原文**（超时）⇒ 形态以 **Cesium Native schema + three.js 读写两侧 + 两份真实资产**交叉为准（`ROTATION` = `(x,y,z,w)` 四元数、`TRANSLATION`/`SCALE` = `FLOAT_VEC3`、实例数 = accessor `count`；规范路径在 **`Vendor/`**）。**最关键两条**：① **四端 `InstanceDataStepRate` 全 ENABLED**（`EngineFactoryD3DBase.hpp` / `RenderDeviceGLImpl.cpp` + 真 `glVertexAttribDivisor` / `EngineFactoryVk.cpp`）⇒ **无"GL 结构性不可行"这一刀**（与 `V6.3` 相反）；② ⚠️ **GL"世界矩阵折入顶点"与实例化正面冲突** —— 顶点缓冲键**含世界矩阵位模式**（`geometry_cache_modern.h-73`）⇒ 今天"同几何不同 MT"**已各存一份 120 B/顶点缓冲**（实例化在 GL 最赚，也最费改造）。**现状**：读侧**硬拒**（真实资产进了 `extensionsRequired` ⇒ `gltf_read.cpp-2591` `return nullptr`，不是 warn+跳过）；写侧机制齐备（节点级 `extensions` 合并 helper 已有 = `gltf.cpp-378`），`extensionsRequired` 不写。**路线**：**A** 逐实例属性（VSG 同款：`InstanceNode` + 专用叶子，`InstanceNode.h-31` 的四条子树约束值得抄）· **B** `SV_InstanceID`+缓冲（**建议不采用**：撞 `gl_backend.md` §8.3 + 碰契约）· **C** 只做数据侧（读展开 / 写折叠，**零渲染改动**）⇒ **建议 C → A 分期**。**契约面 = 不碰 T1**（同 `normal_ao.md` §4 的降险）。**判据 5 条**（提交次数对照 / 等价性 `max=0` / `WILL_FAIL` 元断言 / 校验器+往返 / 零扰动）。**§11 探针 `I0` 5 项（未做）** + **§12 点名 `D102` 归属口径冲突**（Vendor 扩展 vs "Ratified" 判据） |
| `perf_headroom.md` | **评估页（2026-12-08；不动代码）** | **性能余量评估「还有 100 倍吗？」**：三链路（CPU 提交 / GPU 帧时间 / 加载上行）实测 + 分档倍数 + 100× 判定矩阵。**核心结论**：三维度均达不到 100×；**历史 10.8~13.7 µs/draw 基线不可作分母**（同机 Debug 28~35 µs/draw、Release **0.74~1.9 µs/draw**，Debug 放大约 **18~38×**）；Release 下 1500 draw **并行无收益/负收益**（VK 1.10 → 1.74 ms；Debug 下仍有 1.64×），crossover 在 1500~10000 之间。现实余量：CPU **2~4×（保守）/ 15~35×（GPU-driven，破四端契约）**、GPU **2~5×**、加载**增量** **3~6×**（IBL 磁盘缓存单项 ~50~80×）。⚠️ **GPU 侧为纯推算**（无 timestamp；`vsync` 默认开 + 240 Hz ⇒ 帧率不可反推 GPU 段）
| `config_options.md` | **已拍板（2026-10-15；v6 §B.3 `V6.16`；= `decisions.md` **`D106`** 八条口径；✅ **`C1` + `C2` 已落地（2026-10-15 = `CHANGELOG` `C91`/`C92`）**：新 `config` 域 + 链 + 名字表 + 编译期把关 + `set<T>`/`find<T>`（**逐键合并**）+ io 域 **JSON 后端** + **`Configuration` 三层组链** + **`C3` 全部**（首个真消费者 = Trackball 的 `TrackballSettings` / `apply_options` / `capture_options` + `C94` 的 `X6`：`WindowTraits::render_settings` 持 `ref_ptr<Settings>`、`RenderSettings` 补 `read`/`write` 成真配置块、`initialize*` 构造期读链）；门禁 107 → **108**；**`C3` 余项 = `C96`（命令行样板收成一份 = `config::CommandLine` + `asg::backend_from_name`）**、**`C4` = `C97`（`V6.15` 4 个孤儿字段全删 + `V6.12` ③ 缩放下限护栏）**、**`C5` = `C98`（判据固化：对每个已登记块自动跑 + 判据清单与名字表 `static_assert` 锁死）**，**余步 = `C6`（io 改名 `IoOptions`）**）** | **配置 / `Settings` 机制设计要点**：机制**形态早已定**（`C38` + `backlog` 2026-10-08 复访：三层 `Configuration`/`Options`/对象 + **各功能自带配置块**（**不设胖基类**）+ 链式继承 + 对象侧三入口 `apply_options`/`update_options`/`capture_options`；**优先级 = 链的深度**（`默认 → env → 文件 → CLI`，`find()` 由近及远 ⇒ "配置文件 > 环境变量 > 默认值"**零判定代码**））⇒ **三处难点已全部落定**（`D106` + `C0` 探针）：① **机制名** = `Settings`（io 那块改名 `IoOptions`）② **JSON 落域** = 新开 `config` 域（第 9 个）+ **JSON 版 `Input`/`Output`**（`B2`/`B3`；⚠️ 敞口判据是"公共头是否暴露 `rapidjson::*`"，**与落域无关**）③ **存储** = 纯值类型块（容器只存"每段 JSON 文本" ⇒ **零类型擦除**，原 `std::any` 方案作废）。**本次核查修账**：`io::IoOptions` 的空转字段是 **4 个**（账本记 3 个）—— 除 `file_cache` / 两个坐标系字段外，**`map_rgb_to_rgba_hint` 也是孤儿**（注释写"bridge 消费"而**桥已摘除** = `C64`）⇒ `V6.15` 范围随之修订。**首个真消费者 = Trackball**（**17** 个 public 可调项）**+ 顺带收 `V6.12` ③ / `V6.15`**；`WindowTraits` 内嵌 → 引用为显式决策点。**判据 5 条**（JSON 往返**+ must-differ 反向断言** / 优先级逐层压过 / 元断言防恒真 / fail-closed / 零扰动**构造性**）；**拆步 `C0`~`C6`**（最小可用面 ≈ **5~7 天**；含 io 改名与**块序列化新写**）+ **§11 探针（`P1`/`P3` 已做；`P2` 不再需要）**；**待定清单见 §8.3** |
| `repo_readmes.md` | **暂存位（2026-09-14 建立；2026-09-29 扩为五仓）** | **五仓 README 骨架（V5.0 产出）**：`asg` / `asg_scene_graph` / `asg_data_bridge`（⚠️ **该仓实现已整体摘除、只剩占位 = `C64`，2026-10-12 ⇒ 本节内容已过时**）/ `asg_examples` 四节即各仓将来 `README.md` 初稿（**第 5 仓 `asg_verification` 的 README 已就位为真实文件**，本节只给指针）+ 许可证核对表（DG Apache-2.0 / glfw3 zlib / assimp BSD-3 / stb MIT\|PD / **RapidJSON MIT**（含上游随附 BSD 组件 `msinttypes/`；`bin/jsonchecker/` 的 JSON License 部分未入仓，见 D94）/ Catch2 BSL-1.0 / VSG MIT）+ 版本策略（MD4）。**拆仓（G5）时各取一节，本文件随之删除或改为指针** |
| `roadmap_v7.md` | **立项（2026-10-19，v6 条件收官后）** | **下一里程碑：渲染能力 / 运行时基建 / 质量基建** —— `compute shader`（V7.1）· GPU 剔除 demo（V7.2）· 分层 / 多 bin + 透明排序（V7.3）· DG GL patch（V7.4，条件）· **动画 / 蒙皮 / morph**（V7.5）· sanitizers / fuzzing / 静态分析（V7.6~V7.8）· README quickstart（V7.9）；**场景数据库（OSGB 组织形式）= V8 候选**。**口径**：机制给机制不给策略（无消费者不补）；评估 → 拍板 → 动手；门禁 = 判据 |
| `roadmap_v6.md` | **✅ 已条件收官（2026-10-19；立项 `D100`）** | **质量 / 能力线**：把 v5 里「可做但不阻塞交付」的项集中收编 —— 渲染基座缺口（半透明 → 法线·切线·AO → 多线程资源上行 / MSAA / 实例化 / 单面剔除·绕序 / 阴影 / 可见性位通道接线）＋ **glTF 2.1 余量**（三件"合规必需" / `normalTexture`·`occlusionTexture` / External Assets·`Packaged`·GLB v3 / 读侧补强）＋ 技术债。含**§D v5 结转账**（v5 活跃剩余 = **0**；G3/G4/真迁移**已移交本里程碑 §B.4**）与 **§C 执行梳理**（批次表 / 交叉索引 / 完成定义）。**边界**：无消费者不补；涉及 T1 冻结契约或已实测成本（GL 折入）的先出评估 |
| `roadmap_v5.md` | **✅ 已收官（条件收官，2026-10-09；挂起项随 `D98` / `D99`）** | **五大目标总纲**（`A`~`C` 节）：**G1** 能力清单 → **G2** glTF+PBR + 域真迁移 → **G3** View 挂载 / ImGui / Qt5 → **G4** 远期拆解（GIS / 模型查看器 / LLM Agent）→ **G5** 建仓拆仓（**必须最后**）。`§0`~`§8` = **G5 详案**（四库拆分全文：MD1~MD6 + 28 项任务清单 + 6 条跨仓断裂点），编号与内容原样保留；本阶段新增口径 = A.3（**MD7~MD10**）。**收官结论（2026-10-09，`CHANGELOG` C46）**：**活跃剩余 = 0** —— G1 能力计划已立、**G2 的 glTF 文件读写 + PBR 材质侧 + G3 的 IBL 已落地**、`V5.3.3` 人眼抽验已收口；**质量 / 能力线 + G3 / G4 / `io`·`nodes` 真迁移 已移交 `roadmap_v6.md`（D100）**；**G5 搬迁 ⏸ 暂缓（D98）**、**CI ⏸ 暂缓（D99）**。⚠️ **本文件留在 `planning/`（不进 `archive/`）**：§0~§8 的 G5 详案是拆仓重启时的**执行原案** |
| `roadmap_v4.md` | **已收官**（2026-09-12） | GL 与现代化的分离（后端策略分叉）——里程碑 F 全部完成；其后续 = v5（**已条件收官 2026-10-09**）⇒ **现行 = `roadmap_v6.md`** |
| `auxiliary_split.md` | **现行（2026-09-17 建立；M1~M3 已落地）** | **`Auxiliary` 职责拆分设计稿 → 已实施**：把「**元数据容器**（要落盘成 glTF `extras`）」与「**观察者断链钩子**（纯运行时、不可落盘）」拆开 —— 含现状持有协议与全量调用面、**两半持有方式必须不同的硬约束**、形态 A/B 对比（同实例 vs 两对象：`Object` +8B／省下每对象的锁与容器）、元数据值域收窄（提案 1）、**拍板点 A1~A8**、五步迁移（每步独立可验收）与影响↔既有测试对照。**不含实现代码**；上游 = glTF 2.1 `extras` 落盘。**状态（2026-09-18）**：A1/A2/A3 已拍板；**M1~M3 已落地**（新增 `Metadata` → 转发切换 → `Auxiliary` 瘦身并改名 `ObserverHook`；验收 `ctest -LE gpu` **5/5**，**当时口径**——现为 **17** 条），M4~M5 待续 |
| `t1_contract_abi.md` | 现行（待拍板） | **T1 契约轨（`pls_*()` ABI）设计草案**：一份 HLSL 跑四端（含 GL）的唯一剩余路径；含 ABI 表面、GL 实现要点、校验规则、分阶段、决策表与前置验证项。落定后并入 `reference/shader_contract.md` |
| `target_format_mapping.md` | **现行（2026-09-16 建立）** | **asg 计划项 × glTF 2.1 对应表**：把 `capability_plan.md` 全期计划项（§1.1~1.6 / §2 / §3 / §4 / §5）+ `audit/nodes/nodes_mapping.md` 26 项分类 + `audit/state/state_mapping.md` 材质链，**逐条**与 **glTF 2.1（Complex Scenes）** 做对应（对应等级 ★核心/★扩展/▲晋升·2.1 合规必需/○extras/⏸不在 2.1/—）。含：2.1 新增清单（External Assets / Packaging / Unified File References / UID / Shapes / BVH `boundingVolume` / Thumbnails / 64-bit GLB v3 / 四项扩展晋升）、**弃用项（Multiple Scenes）**、**私有 extras 面积测算**（六类升级为标准落点）、决策修订（`TF1~TF11` + 新增 `TF12~TF14`）、时序风险、**§16 深坑评估 × 三提案 × 双档输出**（`TF12` 已登记为总账 `decisions.md` **D90**）。⚠️ 文件内 `TF1~TF14` 是**局部编号**（原名 `D1~D14`，2026-09-16 因与总账撞号改前缀）。取代 `TEMP_target_format_mapping.md` |
| ~~`TEMP_target_format_mapping.md`~~ | **已不在仓内**（2026-09-16 被 `target_format_mapping.md` 取代后**删除**；本行保留为历史索引） | **目标格式对接清单（旧版）**：VSG 全 18 域类型 × asg 现状 × glTF / 3D Tiles / Blender + 决策属性标记 + 11 项待决清单（原编号 `D1~D11`；后续版本已改前缀为 `TF`，见上行）+ asg 九项硬缺口 + "不自造格式"三条安全边界 + §9 VSG 的 IO/写出器清单。**保留为核对痕迹**（含 vsgXchange 误判的更正记录 §9.4）；后续以 `target_format_mapping.md` 为准 |
| `gltf_export_modes.md` | **现行（2026-09-22 建立；命名 / UUID 口径 / 首期已定 → D95）** | **glTF 导出模式设计稿**：把"导出模式"拆成两条轴（**语义档** `GltfProfile{Compat,Native}` × **容器** `GltfContainer{External,Embedded,Binary,Packaged}`）⇒ 六个组合**读作一句话**，不硬造六个名字；含四个正交开关（`pretty_json` / `images` / `shared` / `extensions_required` / `glb_version`）、`GltfWriteOptions` 与 `write_gltf()` API 草案、**与 `asg::write` 插件入口的关系**（阶段 7）、**明确排除**（单出 `.bin` 不是 glTF 姿态 / 多场景 / "全内嵌"）、**待定三项**（UID·`name` 载体 / `External`(TF13) / ⚠️ **GLB header·chunk 布局未核**）与首期子集验收口径。**命名口径**：`Native`/`Compat`；版本号归 `asset.version` 与 `GlbVersion{Auto,V2,V3}` |
| `archive/roadmap.md` | 归档 | v1：里程碑 A（最小可用 Viewer + 多后端） |
| `archive/roadmap_v2.md` | 归档 | v2：架构纠正 + 里程碑 B/C/D + 完整 core |
| `archive/roadmap_v3.md` | 归档 | v3：里程碑 E 渲染演进 + ST 场景变换 |

### `reference/` ④ 事实参考

| 文件 | 生命期 | 说明 |
|---|---|---|
| `env_variables.md` | 现行 | 运行期环境变量登记 |
| `shader_contract.md` | **现行** | **外部 shader 接入契约**（方案甲：asg 约定名）：硬/软约束、顶点语义 `ATTRIB<N>`、四条接入轨（T0/T1/T2a/T2b）、入口点拆分、命名对照表。实现状态见 `CHANGELOG.md` |
| `gltf_support.md` | **现行（2026-10-16 建立）** | **glTF 支持清单**：核心规范（容器 / 几何与顶点 / 图片·采样器·纹理 / 材质 / 场景图·相机，逐项标**读 vs 写**）+ 扩展逐条（**已支持 11 个**、官方 Ratified 里**未支持**的、Multi-Vendor / In-progress / Vendor 节、未注册的 `EXT_texture_avif`）+ 「**桥能补什么**」（= 只有**非 glTF 格式**，且桥当前已摘除）+ 依赖矩阵 + 门禁指针。**细节以 `planning/target_format_mapping.md` 为准** |
| `vsg_migration/` | **归档（冻结）** | VSG→asg 迁移**差异档案**：只记录差异 / 裁剪决策，**不维护当前实现状态**（状态权威在 `CHANGELOG.md`） |

### `troubleshooting/` ⑤ 排障

| 文件 | 生命期 | 说明 |
|---|---|---|
| `gl_backend.md` | 现行（追加） | GL/DG 后端能力边界与踩坑（**原 `debug_black_screen.md` 已并入本文件 §9**——该文件本身已不存在，勿当成失效链接） |

### `verification/` ⑥ 验证

| 文件 | 生命期 | 说明 |
|---|---|---|
| `README.md` | 现行 | 验证证据登记（性能基线 / 对拍基准的存放位置与结论）+ **门禁运行环境与责任人**（§6） |
| `backends_diff.md` | 现行 | v4 F 系列四端对拍 / 验收数据表（含容差档 `MD6` 校准依据、T2 分轨表、T1 契约细节） |
| `perf_slot_channel.md` | 现行 | 并行录制性能（里程碑 E / E3-v）与槽位通道吞吐（F.3），含容量上限与"逐 draw 重绑"代价 |
| `uniform_cost.md` | 现行 | 自定义 uniform 成本实测（R4 验证实例）+ A/B 判据边界 + 对抗审查处置 |
| `dg_resource_arrays.md` | 现行 | **DG 资源数组 / descriptor indexing 支持度实测**（四后端 × 5 量级 + 失败原因原文；对应 5 条 `gpu_dgarrays_*` 断言） |
| `diligentfx_ibl.md` | 现行 | **DiligentFX IBL 预计算四端实跑**实测（BRDF LUT / 两个 cube 的像素级断言；`D89` 的地基；对应 4 条 `gpu_ibl_*` 断言） |
| `ddx_convention.md` | 现行 | **`ddx / ddy` 四端导数约定实测**：GL 的 `ddy` 整体取反（D3D/VK 为 y 向下）+ MSAA 4× 一致性 + 对步 2 TBN 的处置与复核触发条件；对应 6 条 `gpu_ddx_*` 断言 |
| `upload_probe.md` | 现行（2026-10-13 建立） | **资源上行线程安全 / 成本四端实测**（`V6.3` 的 `P0` 硬前置，探针 `asg_verification/upload_probe/`）：① `CreateBuffer`/`CreateTexture` **并发创建在 D3D11/D3D12/VK 可行**（64/64 句柄 + 缓冲逐字节 / 纹理逐像素读回内容正确）——⚠️ **下限判据**，非"DG 线程安全"的证明；② ⚠️ **GL 结构性不可行**（GL context 只对"使它 current 的线程"有效 ⇒ DG 断言 `Failed to initialize GL object`）⇒ **只走路线 A**；③ 加速比 **路线 A 1.28~2.64x / 路线 B 1.75~3.68x**（CPU 侧准备占串行成本 40~91%；**D3D12 是路线 A 收益最小的一端**）；④ deferred context 可搬运上传（三端读回正确）。对应 5 条 `gpu_upload_*` 断言 |
| `msaa.md` | 现行（2026-10-13 建立） | **MSAA 语义四端实测**（`V6.4` `P0` 探针 `asg_verification/msaa_probe/`）：① `RGBA8_UNORM_SRGB` 靶上的 MSAA resolve **四端全部线性空间**（D3D11/D3D12/VK 中间值全 188；GL 均值 181）= `P1` 定论；② **多采样深度靶 + DSV 四端可用、深度测试生效、深度无需 resolve** = `P2` 定论；③ ⚠️ **GL 的 MSAA 采样点布局与 D3D/VK 不同**（GL 出 `1/4`+`3/4` 覆盖 `137`/`225` 各 64；D3D/VK 只有 `1/2` 覆盖 `188` 共 128）⇒ **MSAA 档四端逐像素对拍 `max=0` 原理上不可能**，只能走"超限占比"阈值；对应 4 条 `gpu_msaa_*` 断言。`P3`（窗口路径 + 默认 FBO 的 sRGB resolve）**未测**，为剩余最高风险 |

### `audit/` ⑦ 审计

| 文件 | 生命期 | 说明 |
|---|---|---|
| `core/` | 现行 | core 域 ↔ VSG 逐项对照审计工作区：规程（`README.md`）/ 26 文件映射总清单（`core_mapping.md`）/ 差异明细含全局发现 G-1（`core_different.md`）/ P0-P2 待办（`core_todo_list.md`）/ 测试盘点（`core_test.md`）。**以本目录为准**；`reference/vsg_migration/01_core_mapping.md` 为历史迁移档（不回填） |
| `state/` | 现行（2026-09-15 建立） | **state 域（材质 / PBR 切片）能力与缺口**：规程引用 `core/README.md`（本项目审计样板）/ 能力总清单含 `文件:行` 证据与**门禁覆盖**列（`state_mapping.md`）/ 缺口明细 G-1~G-4（`state_gaps.md`）/ P1-P2 待办（`state_todo_list.md`）；`state_test.md` **待建**。**首轮结论**：PBR **光照链已齐**（baseColor / MR 贴图与系数 / emissive / IBL split-sum / 多光源），**缺**法线贴图·切线·AO·clearcoat·ior/specular（**整链缺**）与**透明**（材质 opacity **值已存、渲染层丢弃**；`alphaMode`/`alphaCutoff`/blend/排序全无） |
| `nodes/` | 现行（2026-09-15 建立，**第一轮草案**） | **nodes 域真迁移审计（G2 的 P-b 前置产出）**：26 个 VSG `nodes` 文件 ↔ asg 现状 + 族划分 + **A/B/C 分类草案**（`nodes_mapping.md`，含汇总计数 4/9/8/3/2）/ 族级待办草案（`nodes_todo_list.md`）；`nodes_different.md`、`nodes_test.md` **待建**。⚠️ **逐族与用户确认后才定稿，确认前不得据此排期开工**；另记有 `roadmap_v5.md` A.4 与 P-b 的**字母口径冲突**（README §2） |

---

## 4. 归档时间线

| 版本 | 范围 | 归档日期 |
|---|---|---|
| `roadmap.md` | 里程碑 A（最小可用 Viewer + 多后端渲染） | 2026-08-30 |
| `roadmap_v2.md` | 架构纠正 + 里程碑 B/C/D + 完整 core | 2026-09-07 |
| `roadmap_v3.md` | 里程碑 E（多线程录制 / HLSL 外置 / 材质 / 光照）+ ST 场景变换 | 2026-09-10 |
| `roadmap_v4.md` | GL 与现代化的分离（后端策略分叉）——里程碑 F 全部完成，**已收官** | 2026-09-12 |

---

## 5. 维护约定（摘要，权威见 `AGENTS.md` §9）

- **同一信息只在一处维护**，其他位置用引用；
- **里程碑结束必须回写**：当前 roadmap 状态列 + `CHANGELOG.md` + `reference/env_variables.md` +
  `troubleshooting/gl_backend.md`；
- **证据不引用 `.ai_scratch/`**（临时、不入库、随时可清）：需长期留存的数据写进正文或 `verification/`；
- 文档增删或性质变化 → 回来更新本表。
