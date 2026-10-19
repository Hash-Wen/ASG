# ASG 路线图 v6：质量 / 能力线 / Quality & Capability Line

> **立项**：2026-10-09（用户拍板「新建 V6，把这些没事闲的放到 V6 处理」→ `decisions.md` **D100**）。
>
> **性质**：把 v5 里「**可做、但既不阻塞 v5 交付、也不阻塞任何验收**」的质量 / 能力项**集中收编**到本里程碑
> ⇒ 让 **v5 只留"收官 + 挂起项"**（结转账见 **§D**）。**不是新方向**：所有条目都已在
> `decisions/backlog.md`（P1/P2 基座缺口）、`planning/capability_plan.md`（§1.x 计划项）、
> `planning/target_format_mapping.md`（glTF 2.1 对应）里登记过 ⇒ 本文件只做**收编 + 排序 + 判据**，
> **不复制**那些文档的现状与论证（单向派生，如同 `capability_plan.md` 与 `audit/` 的分工）。
>
> **目标格式不变**：glTF **2.1 优先**（`D90`）⇒ 2.1 的"合规必需"与核心新增是本里程碑的**硬边界**（§B.2）。
>
> **✅ 已条件收官（2026-10-19）—— 活跃剩余 = 0**（同 v5 口径；剩余项全部按需 / 暂缓 / 待触发）。已收口：`V6.1` · `V6.2`（法线 + AO，余 ③ 切线按需）·
> `V6.3` · `V6.4` · **`V6.5` 端到端闭环**（`C104` 数据侧 → `C106` 现代三端 → `C107` GL → **`C108` 读侧双轨**）·
> `V6.6` 剔除·绕序 · `V6.8` 合规必需 · `V6.9` 落盘 · `V6.11` 读侧主体 · `V6.13` · `V6.15` · `V6.16`。
> **仍挂（均"按需 / 暂缓 / 待触发"，无硬任务）**：`V6.6` **阴影**（`D105` 暂缓）· `V6.7` 位通道接线（无消费者，等多趟）·
> `V6.2` 切线（按需）· `V6.8` quantization 写侧（无消费者）· `V6.10` External Assets/Packaged/GLB v3（先有消费者）·
> `V6.11` 余项 + `KHR_texture_transform`（待拍板 `TT1`~`TT4`）· `V6.12` ④ 指针捕获（跨平台未验）· `V6.14` 待重新触发。
> `B.4`（G3/G4/真迁移）本轮不排期。批次划分 / 交叉索引 / 完成定义见 **§C**。

---

## A. 目标 / 边界

| 项 | 内容 |
|---|---|
| **目标** | 把"**四端一致**"从"能显示"推进到"**该有的都能表达**"：材质完整性（半透明 / 法线 / AO）、资源通道（多线程上行 / 驻留预算）、渲染质量（MSAA / 单面剔除 / 阴影）、以及 **glTF 2.1 的合规必需与主要余量** |
| **产出** | 每项 = **可机器判定的门禁**（GPU 对拍 / 官方 glTF 校验器 / 单测）+ 回写（`CHANGELOG` ≤30 行 + 本文状态列） |
| **接管自 v5（2026-10-09 移交；本轮不排期）** | **G3**（View 端挂载 / ImGui / Qt5）· **G4**（远期拆解：GIS / 模型查看器 / LLM Agent）· **`io` / `nodes` 真迁移** —— 由用户拍板**从 v5 移交本里程碑**；性质是"集成 / 规划 / 结构"而非"质量线"⇒ **不排期**，登记见 **§B.4**（G3 的探针 **P-a** 仍未做） |
| **明确不做** | ① 无消费者的项不补（`audit/core/README.md` 口径）；② 不属于本库的策略（LOD 规则 / 视锥剔除 / 瓦片金字塔 / 渲染设置的具体取值）继续留给消费方；③ 不改渲染行为去"讨好"某个资产 |

---

## B. 清单

> 每条字段 = **现状 / 前置 / 判据**。**现状一律以权威源为准**（`audit/<域>/` · `troubleshooting/gl_backend.md` ·
> `verification/`），本文只给指针与排序。

### B.1 渲染基座缺口（`backlog.md` P1 / P2 的剩余部分）

| # | 项 | 现状（指针） | 前置 | 判据 |
|---|---|---|---|---|
| **V6.1** | **半透明**：`alphaMode`(OPAQUE/MASK/BLEND) + `alphaCutoff` + PSO `BlendDesc` + **透明队列排序** | 材质 opacity **值已存、渲染层丢**（PS 只取 `.rgb`）；blend / 排序全仓 0 命中 → `audit/state/state_gaps.md` G-1、`backlog.md` P1-4；✅ **评估页 = `planning/alpha_blending.md`**；✅ **MASK 已落地（2026-10-09，C50）**；✅ **BLEND 已落地（2026-10-10，C51）** | ✅ **全部通过**：MASK（字段/桥读/glTF/折入/PS clip）+ BLEND（PS 输出真 alpha + PSO 透明维度 + 远→近排序 + 深度写策略 + 四端对拍） | ① MASK 档 = `clip(a-cutoff)`；② BLEND 档 = 透明队列 + 远→近排序 + 关深度写；③ 双面透明两次绘制**仍为边界**。`V6.1` 已完成，是"文本/UI"前置 |
| **V6.2** | **法线贴图 + 切线 + AO**（**整链 4 段**：原生 glTF 读器 → 材质字段 → 顶点/属性布局 → PS） | ~~桥不读 `aiTextureType_NORMALS`/`_OCCLUSION`（⚠️ 桥只服务**非 glTF** 格式）~~（⚠️ 2026-10-12 `C64`：桥已整体摘除 ⇒ 非 glTF 入口不存在了）；材质无 normal / tangent 字段（AO 已有）；无 `TANGENT`；PS 无法线采样（AO 已乘环境项）⇒ `ToyCar_normal.png` / `Fabric_normal.png` **导入即丢**（state_gaps G-2/G-3）；✅ **评估页已出（2026-10-12）= `planning/normal_ao.md`**（降险结论 = **不碰 T1**）；✅ **步 1「AO 整链」已落地（2026-10-12，`C60`）**；✅ **步 2「法线（`B` 路线）整链」已落地（2026-10-12，`C62`）** ⇒ 余 **步 3 切线（按需 —— `B` 四端一致，无升级信号）** | **前置（步 1 / 步 2 已按此走完，切线仍走）**：① **T1 冻结契约口径** —— ✅ **已消解**（内置 PS **不 include** `asg_abi.hlsli`、不经 ABI 采样 ⇒ 新输入**只喂内置材质** = `N4` ①，`D82` 同向；两次落地均**一行未改** ABI）；② **GL 折入成本先算后做** —— ✅ AO 已实算（合并 `float2` = **+8 B/顶点**、`ATTRIB11`、stride `104 → 112`），法线同款（`ATTRIB12`、`112 → 120`、GL 属性 `12 → 13`；`verification/uniform_cost.md`） | **路线二选一**：**A 显式 `TANGENT`**（四段）vs **B `ddx/ddy` 兜底 TBN**（三段、不动顶点布局，硬边/大 UV 有瑕疵）。试金石 = **`female02`（头发 UV 110）** + ToyCar 法线肉眼可见。✅ **已取 B 并落地**：`gpu_normal_diff`（A/B **differ**）+ ToyCar 2 张法线图四端一致（`vk vs gl max=8`）+ 零扰动构造性成立 |
| **V6.3** | **多线程资源上行**：线程安全通道 + **驻留预算/回收** + 生命周期契约 | `src/backend/` **零 mutex** ⇒ 缓存未同步、后台线程调用即 UB；上传为**首帧一次性**；缓存键**存裸指针**（`backlog.md` P1-5） | ✅ **评估页已出（2026-10-13，`C77` = `planning/mt_upload.md`）—— 待拍板 `U1`~`U5`，拍完再动手**；✅ **`P0` 硬前置探针已着地（2026-10-13，`C76`，`verification/upload_probe.md`）** —— 四端实测：**`CreateBuffer`/`CreateTexture` 并发创建在 D3D11/D3D12/VK 可行**（真读回逐字节/逐像素校验）、⚠️ **GL 结构性不可行**（GL context 只对"使它 current 的线程"有效 ⇒ DG 断言 `Failed to initialize GL object` ⇒ **只走路线 A**）、CPU 侧准备占串行成本 **40~91%**、**deferred context 可承担数据搬运**；⇒ 三个方向都有实测依据（**无剩余未知**）。⚠️ **仍未测 = asg 缓存侧**（生命周期契约 / 驻留预算 / 回收）—— 探针只测 DG 能力边界，不碰 `src/backend/` 缓存。⚠️ **`U1`/`U2`/`U4`/`U5` 已定向（2026-10-13，用户）**：`U1` = **三端优先现代化（路线 `B`：准备 + 创建都并行 + deferred 搬运）/ GL 端独立（路线 `A`：准备并行、创建与淘汰串行渲染线程）**；`U2` = **对齐 VSG**（缓存持 `ref_ptr` 保活且**单向禁环**、淘汰走**帧末延迟队列**、销毁顺序加固）；`U4` = 进 `RenderSettings` 可调（✅ **默认值已落定（2026-10-14，`C86`）= `0` 不限；不做"首帧豁免"**，`D104`）；`U5` = **`A+B`**（**数字只从 `upload_stress` 出**）⇒ 形态、已核坑点（VSG 真范式 / GL 释放线程约束 / 多实例）与 `U3` 选项谱系见 `planning/mt_upload.md` **§9~§13**；**`U3` 仍待拍板**（§11）。**下一步 = `M3`（CPU 准备挪出主线程）** —— ✅ **`M1` 已落地（2026-10-14，`C80`）**：`upload_stress` 载体 + 逐帧 `upload_ms` 记账（`RenderEngine::last_upload_ms()`）+ `gpu_upload_stress_*` **5 条**门禁 ⇒ `gpu` 组 **67/67**（全量 **88**）；✅ **`M2` 已落地（2026-10-14，`C83`）**：四类缓存持源对象保活（`ref_ptr` 保活、**单向禁环**）+ `RenderEngine::Impl` 显式析构顺序加固 + `Pass` 两态类型化（`α`）+ `upload_stress --release` 保活判据（**反证实测有牙齿**）⇒ `gpu` 组 **72/72**（全量 **93**）；`C82` 收口：`B` 载体（`model_viewer --stream`）实测否决并删除、改由 `A` 的 `--model` / `--asset-tex` 承担（`U5` → **`A` 单载体**）；同日修掉 `model_viewer` 近远平面只在"不缩放"时成立的问题 | 后台线程上行用例（可重复、无竞态）+ 回收预算实测；**给机制不给策略**；加速比实测基线：**路线 A 1.28~2.64x**（下限 1.2）/ **路线 B 1.75~3.68x**（下限 1.5，仅现代三端） |
| **V6.4** | **MSAA**：`RenderSettings{sample_count}` + **resolve 后再读** | `SampleCount` 全仓 =1（`backlog.md` P2-6） | ✅ **`P0` 探针全部跑完**（`C69`：`P1`/`P2`/`P3`；`C71`：`P4`）—— **四问已定论**：四端 sRGB resolve **全线性**、多采样深度靶四端可用、**窗口路径同理**、**非边缘区域与 1× 逐位相同**（⇒ **对拍基线不必重建**）；⚠️ 另逼出**两条实现硬约束**（D3D 端多采样靶建 typeless + resolve 显式指定 sRGB 格式；读回 staging 须随后备缓冲纹理格式），见 `planning/msaa.md` §5。⇒ **无剩余未知**；✅ **`M1`~`M4` 已拍板（2026-10-13，`D103`）**：两步走（**先离屏**）/ 硬编码 `1/4` + 能力校验回落 / `RenderSettings` 挂 `WindowTraits`+`initialize_offscreen`（不挂 `View`）/ 仅 `sample_count>1` 进 resolve；✅ **`P1`~`P5` 已落地（2026-10-13，`C72`）** —— `RenderSettings`（落 **`state`** 域）/ 能力协商回落 / 离屏靶 + resolve 插在 `CopyTexture` 前 / PSO 采样数与靶同源；⚠️ **判据口径已修订**（§6 原"半黑白边界"在生产路径**不可判别**，见 `planning/msaa.md` **§6.1**）；✅ **`M1` 第二步已收口（2026-10-13，`C73` 读回口径 + `C75` 窗口路径与 `--msaa`）** —— 窗口路径 = 自建多采样靶 + 帧内 resolve 回后备缓冲（D3D 端 `TYPELESS` + 显式 sRGB RTV）；`viewer` / `gl_minimal` 的 `--msaa`（只支持 `1`/`4`、回落告警、生效值进启动日志；`C78` 把 `--msaa` 补齐到 `model_viewer`）⇒ **`V6.4` 整体收口**（`P0`~`P6` + `M1` 两步） | ✅ 四端 `--msaa 4` 对拍不劣化（`vk` vs `gl` **0.1341%** ≤2%）+ `--msaa 1` 与不带该参数产物 **SHA256 相同** + **MSAA 生效指纹**（下限判据 `gpu_msaa_resolve` + `WILL_FAIL` 元断言）（FXAA/TAA 仍属消费方）；✅ **窗口路径（生产引擎）**：四端 `--msaa 4` 报 `window msaa targets initialized ... (msaa 4x)` 且无 DG 错误（⚠️ **无读回通道 ⇒ 无逐像素判据**，由 `gpu_msaa_*_window` 4 条 + 人眼守，见 `verification/msaa.md` §5.2） |
| **V6.5** | **实例化**：`EXT_mesh_gpu_instancing`（绘制 + 落盘） | 0 命中（⚠️ **且是"硬拒"**：真实资产 `DamagedHelmetGpuInstancing.gltf` 进了 `extensionsRequired` ⇒ `gltf_read.cpp:2585-2591` **整份拒读**）；2.1 External Assets 明说"同一资产可实例化任意多次"（`target_format_mapping.md` §5.2）；✅ **评估页已出（2026-10-16，`C100`）= `planning/instancing.md`** —— 结论 = **四端逐实例属性全支持**（`InstanceDataStepRate` 四端 ENABLED）⇒ **无"GL 结构性不可行"这一刀**；⚠️ 但 **GL"折入世界矩阵"与实例化正面冲突**（顶点缓冲键含世界矩阵值 ⇒ 今天"同几何不同 MT"**已各存一份缓冲**）；三条路线 = **A 逐实例属性**（VSG 同款）/ **B `SV_InstanceID`+缓冲**（撞 GL per-draw 限制）/ **C 只做数据侧**（零渲染改动）⇒ 建议 **C → A 分期**；**`I1`~`I5` 已全部拍定（2026-10-16）**：`I1` = 路线 **A**（`C` 降为可选前置步）、`I2` = **新节点类型**（`asg::InstancingNode`）、`I3` = **只喂内置 VS**、`I4` = 写侧**只进 `extensionsUsed`**、**`I5` = 归库本体**（⚠️ 原「该扩展在 `Vendor/` ⇒ 撞 `D102` 的 Ratified 判据」的冲突**已随判据修订消解** —— 现行 `D102` = 「**本体能否承载**」，2026-10-16）；✅ **`I0` 探针已跑通（2026-10-16，`C103`，四端全绿 = `gpu_instancing_*` 4 条 ≈2.1 s）**：⭐ **GL"同 PSO 连换实例缓冲"可行 ⇒ §8.3 的"不重放"不含顶点缓冲 ⇒ 旁路粒度照最小**；逐实例元素属 **PSO 维度**；归一化整型可用；规范原文已核（次序 = `NodeWorld × Instance`）；⚠️ **`I4` 待重拍**（规范 should 要求写 `extensionsRequired`）⇒ ✅ **步 1（路线 C）已落地（2026-10-16，`C104`）**：读侧**展开**成 N 个 `MatrixTransform`（消掉"硬拒"）+ 写侧 `fold_instancing` **反向折叠**（+ `extensionsUsed`）+ 官方校验器用例 `gltf_external_validate_instancing`（判据 116 = `gpu` 93 + 非 GPU 23）⇒ ✅ **步 2（路线 A，现代三端）已完成（2026-10-16，`C105` 阶段 A/B + `C106` 阶段 C/D）** = `asg::InstancingNode` + 收集层两种落法 + `supports_instancing()` 开关（**现代端 `true`、GL `false`**）+ 实例率顶点槽 1 + `NumInstances = N` + 单列实例化 PSO + `record_instanced.hlsl` 内置 VS 合成 ⇒ **现代三端一次提交画 N 实例**（判据 = 三条门禁 `gpu_instancing_diff*`）⇒ ✅ **步 3（GL 旁路）已完成（2026-10-17，`C107`）** = `record_vs_gl_instanced.hlsl` 不折入 world + 逐实例矩阵整槽（`ATTRIB13/14/15`）+ `GlCompatPath::supports_instancing() = true` ⇒ **四端一次提交画 N 实例**（判据 = `gpu_instancing_diff` 现含 GL，四端同端 `max=0`）⇒ ✅ **读侧产 `InstancingNode`（双轨）已落地（2026-10-19，`C108`）** = 单几何 + 无自定义 shader ⇒ 一个 `InstancingNode`；多 primitive / 自定义 shader ⇒ 展开兜底 ⇒ **`V6.5` 端到端闭环** | V6.2/V6.4 的 PSO 演进经验（加维度要先想清楚变体成本） | N 实例**一次提交**；glTF 侧 `attributes` 落 `TRANSLATION/ROTATION/SCALE` 且过官方校验器 |
| **V6.6** | ~~**单面剔除 + 绕序确认**~~ ✅ **已落地（v4 收官 2026-09-12 + GL 单面变体 2026-09-15）**；**阴影**（有向光起步）**= 本项唯一剩余** | ✅ **校正（2026-10-12）**：原记"`CullMode` 恒 `NONE`、`double_sided` 存在未消费、`FrontCounterClockwise` 全仓 0 命中"**已全部过期** —— 实测现为：`FrontCounterClockwise = True`（显式设定，依据 glTF"正面 = 逆时针"，`scene_pipeline.cpp:314` / `modern_pipeline.cpp:308`）+ 按 `(shader, double_sided, transparent)` 建 PSO 变体（`CullMode = NONE / BACK`）+ **GL 端另用 `record_ps_gl_cull.hlsl` 的 `SV_IsFrontFace` + `discard`**（§8.10：GL 不应用 `CullMode`）；`backlog.md` **P2-7 已明确"本条关闭"**。⚠️ **阴影**仍 ❌（`shadow` 全仓 0 命中）；✅ **评估页已出（2026-10-14，`C89` = `planning/shadows.md`）—— 结论 = **暂缓**（`D105`：排到「动画 / 蒙皮」之后；理由 = 不在 glTF 规范内 / 无落盘判据 / 与 `V6.3` `M4`·`M5` 抢同一条渲染主路径 ⇒ 错峰更省）**；**待拍板 `S1`~`S5`**（范围 / 形态 / 数据落点 / 判据口径 / 排期，本次不拍）；**2026-10-19 明确延后到「动画 / 蒙皮」之后**，回来时**先评估 GL 端内容**（见 `backlog.md` 2026-10-19 条） | ① ~~绕序确认~~ ✅（已显式设定）；② 双面/单面的显示与性能对照；③ 阴影：有向光阴影贴图可见（四端） | ① 绕序断言（一个已知绕序的盒）✅ 已具备；**⚠️ 仍缺"剔除确实生效"的判别用例** —— 封闭体上剔除前后画面**必然相同**（无判别力），须用**开放面片 / 单面 quad**（`backlog.md` 2026-09-15 条"遗留（可选）"）⇒ ✅ **已补齐（2026-10-14，`C88`）**：`gpu_backface_diff`（**开放面片 A/B**：两块水平单面 quad 正反各一 + 仰角恒正的轨道相机 ⇒ 四端 × 三视角差区 **0.69~0.74%**）+ `gpu_backface_identity`（**元断言**，`WILL_FAIL`：A/B 塌缩成"两侧都双面" ⇒ 实测 `max=0` ⇒ `differ` 必判失败）；② 双面/单面对照；③ 阴影：有向光阴影贴图可见（四端） |
| **V6.7** | **可见性剪枝的位通道接线**（多视图：主视图 / 阴影视图 / 拾取视图各一位） | **机制 ✅（C42）+ glTF 落盘 ✅（C43）**；**尚无消费者**（`Inherit::accept` 单点门已备、`collect_draw_items(..., traversal_mask)` 已开参数）；**2026-10-19 随阴影一并明确延后到「动画 / 蒙皮」之后**（见 `backlog.md` 2026-10-19 条） | V6.6（阴影视图）或另一条"多趟遍历"需求 | 同一棵树两个不同 `traversal_mask` 各跑一趟、**互不干扰**（GPU 侧 draw 数对照） |

### B.2 glTF 2.1 余量（`target_format_mapping.md` 的未决项）

| # | 项 | 现状 | 前置 | 判据 |
|---|---|---|---|---|
| **V6.8** | **2.1「合规必需」三件**：`KHR_materials_emissive_strength` · `EXT_texture_webp` · `KHR_mesh_quantization` | ✅ **① 已落地（2026-10-10，C52）**：`Material::emissive_strength` + 材质级扩展写/读 + 官方校验器用例（`gltf_external_validate_emissive`）。✅ **② 已落地（2026-10-13，`C66`）= `EXT_texture_webp` 读 + 写**（库内 `libwebp`；`GltfImageCodec::WebP` 默认 `Png` ⇒ 零扰动；同图双出 ⇒ 只进 `extensionsUsed`）；✅ **同批额外落地（`C67`）= `KHR_texture_basisu`（库内 KTX2 / UASTC + Zstd，读 + 写）** —— 二者归属依据 = `D102`（官方 Ratified 节 ⇒ 归库本体）。**③ `KHR_mesh_quantization`：读侧已支持（2026-10-10，C57**：`BYTE`/`SHORT` 系 + `normalized` 反量化，见 §B.2 `V6.11` **G8）**；**写侧未做**（无消费者）。另：几何压缩扩展**读侧**已落地 = **`C64b`**（draco + meshopt） | ② ✅ **评估页已出（2026-10-10，C53）= `planning/texture_webp.md`**（不动代码）：规范形态已联网核实（Ratified，= texture 上的**第二源** + PNG 回退）；**依赖已就位**（本机 libwebp 1.6.0，`WebP::webp`/`WebP::webpdecoder`）但属 `io` 域**新增外部依赖**（计数见 `D102`：现为第 5 / 第 6 个）；核心难点是**体积悖论**（带回落 ⇒ 体积不降反增；不带 ⇒ 须进 `extensionsRequired`）⇒ ⚠️ **归属已定（2026-10-13，`D102`）= 归库本体**（`EXT_texture_webp` 属官方 Ratified 节）；**`W1`/`W2` 已拍板（2026-10-13）：`W2` 取 ②「读 + 写」** —— 用户否决"只读侧先做"的折中（原话："就俩原则，一个是读入时支持…第二是要求写出 webP 的时候也能够支持，不要求的情况下就写默认的"）；③ 出现真实资产需求再动 | 官方校验器 `numErrors=0` + 往返；扩展进 `extensionsUsed`、**不进** `extensionsRequired`（同 C43 口径） |
| **V6.9** | **`normalTexture` / `occlusionTexture` 落盘** | ✅ **两键均已落盘 = `V6.9` 完成**：① **`occlusionTexture`（2026-10-12，`C60`）**：`strength` 只能挂在贴图**内部** ⇒ 无贴图则整键不写、默认 `1.0` 不写（逐字节确定 + 往返保真）；非法 `strength`（<0 / NaN）只写 `index` + 提示一次；② **`normalTexture`（2026-10-12，`C62`）**：同款纪律（无贴图不写键、默认 `1.0` 不写），⚠️ 但 `scale` **规范无下限 ⇒ 负值合法、照写**（只拦 NaN）—— 与 `strength` 的 `minimum: 0` **不同** | **V6.2**（引擎侧先有字段） | 校验器 + 往返（`texCoord` 省略 = 默认 0）；与已有的三张贴图管线**复用**（第四/第五张是机械活）。✅ 遮蔽：`gltf_external_validate_occlusion`；✅ 法线：`gltf_external_validate_normal`（含**负 `scale`** 路径）+ `[gltf]` 读写往返单测 |
| **V6.10** | **External Assets / 顶层 `files` / `Packaged` 容器 / GLB v3**（`TF13`） | `Packaged` 与 `GLB v3` 均**显式拒绝**（fail-closed）；`External` 自研外链与 2.1 形态**不同构**（§11.3） | 先定"虚拟文件系统 / 分页"的形态（是 2.1 的核心价值，但**先有消费者再做**） | 自包含包可被校验器读 + 往返；v3 容器头逐字节核对（规范 GLB 章未核） |
| **V6.11** | **读侧补强**：~~`sparse`~~ · ~~`byteStride`（交错）~~ · ~~**多 primitive**~~ · ~~非灯节点 TRS~~ · ~~多 `buffer`~~ · ~~accessor 分量类型（`BYTE`/`UBYTE`/`SHORT`/`USHORT` + 量化反量化，含 `VEC4`/`UBYTE` 索引）~~ · `HALF_FLOAT` / `DOUBLE` / `INT64`/`UINT64` · Non-Sequential Attributes · ~~`primitive.mode`~~ · ~~相机 `aspectRatio` 可选~~ · `KHR_texture_transform` | ✅ **已落地（2026-10-10）**：**C54** `byteStride`/TRS/`mode` · **C55** 多 `buffer`/多 `primitive` · **C56** 相机 `aspectRatio` 可选（`= 1.0` 占位，绑定窗口后由 `Camera::set_aspect_ratio` 纠正；`zfar` 仍必填 —— 其缺省语义是无限远平面，本引擎表达不了）· **C57** accessor 分量通用（量化**读侧反量化**、`UNSIGNED_BYTE` 索引拓宽、`VEC4` 取前三、`SCALAR` 只表索引）+ **`sparse`**（基底可缺省 ⇒ 全零）· **C58** `mode` 5/6（STRIP/FAN）**精确三角面片化**（**取代 C54 的「非 4 全跳过」**；**无开关**，0~3 仍跳过）+ **G10** 缺 `NORMAL` 补法线（`GltfReadOptions::missing_normal`：`None`/`Smooth`/`Flat`）。**`KHR_texture_transform` = 评估页已出（C56 = `planning/texture_transform.md`）**，三条路线全碰 T1 冻结面 ⇒ 待拍板 `TT1`~`TT4`。余项（`HALF_FLOAT`/`DOUBLE`/64 位整型 / Non-Sequential）= **warn + 跳过**（fail-closed，`gltf_read.cpp` 逐条有警告） | 余项：**出现真实资产需求时按需**（无消费者不补） | 每项一条往返用例 + 校验器（C54：34 断言 + ToyCar 三条 GPU 门禁回绿；C55 / C56 / C57：各一至两条单测；**均含全量 55/55**；**C58**：三角面片化 + 补法线一条单测，GPU 组待复跑） |

### B.3 技术债 / 决策待办

| # | 项 | 现状 | 判据 |
|---|---|---|---|
| **V6.12** | **Trackball 残留两条**（C38 已结案其余） | ① 旋转漂移 / ② 坐标系 / ⑤ 左键反向 ✅ 已修、手感常量**已外露**（C37 / **C38**）；③ ✅ **已结案（`C97`）**：**缩放下限护栏**（`zoom_min_distance_ratio`，默认 1% 参考距离；`0` = 关 = 严格 VSG 行为）—— 用户拍板"加护栏 + 默认生效"；**仅剩**：④ **指针捕获**（Windows 隐式捕获掩盖本机现象 ⇒ **跨平台未验证**） | ③ ✅（`[zoom]` 4 段断言：钳住 / 方向不翻 / 设 0 即关 / 参考距离随 `set_viewpoint` 刷新）；④ 显式捕获 / 跨平台判据 |
| **V6.13** | ~~`Camera::Viewport` / `set_viewport` 死代码（接上 or 删除）~~ **✅ 已结案（C38，2026-10-08）** | **已接上** —— 成为 Trackball 的「**渲染区**」首选来源，**顺带支撑多视口**（与 V6.7 位通道接线同源） | 无需处置（保留为历史条目） |
| **V6.14** | 导入侧默认材质 `double_sided` 是否改双面 | `backlog.md` 待决（容忍第三方绕序不规范 ⇄ 那类资产不再剔背面）。⚠️ **现状精确化（2026-10-12 校）**：后端只在**完全没有 material** 时按**双面**（`material_util.h::double_sided()`：`geometry.material ? 字段 : true`）；而**数据桥**对 OBJ/FBX 会**产出一个 aiMaterial**（即使文件里没有材质），其中 `AI_MATKEY_TWOSIDED` **取不到 ⇒ `double_sided = false`** ⇒ **实际后果是"带 mtl 的 OBJ 一律剔背面"**（第三方绕序不规范 ⇒ 破面/消失的真凶在此，不是后端）。⚠️ **2026-10-12 `C64`：桥已摘除 ⇒ OBJ/FBX 入口随之消失，该论据不再成立**（当前只吃 glTF，`doubleSided` 直接可用）⇒ **本项降级为"待重新触发"** | 拍板：`double_sided_policy`（跟随文件 / 强制双面 / 强制单面）+ 一条资产显示口径对照 |
| **V6.15** | ~~`io::IoOptions` 空字段收拾~~ **✅ 已结案（`C97`，2026-10-16）** | **4 个全删**（用户拍板）：`file_cache` / `map_rgb_to_rgba_hint` / `scene_coordinate_convention` / `format_coordinate_conventions`（两个坐标字段**成对**）+ 构造函数坐标系默认表 + `io_options.h` 去掉 `<map>` / `maths/transform.h` 依赖 ⇒ `io::IoOptions` 活字段 = `paths` / `find_file_callback` / `check_filename_hint` / `extension_hint` / `reader_writers`。原记录（保留）：空字段已登记；**与 V6.16 是同一处机制** ⇒ 二者同期做。⚠️ **实为 4 个（2026-10-15 `C90` 核查修正）**：`file_cache` / `scene_coordinate_convention` / `format_coordinate_conventions` / **`map_rgb_to_rgba_hint`** —— 后者头注释写"**bridge 消费**"，而**桥已整体摘除（`C64`）** ⇒ 也成孤儿（四者只在构造 / 拷贝 / `compare` 里自引用，全仓零功能消费者）⇒ 处置 = **要么给消费者、要么删**（纪律：字段 = 有消费者才进） | 门禁不变 |
| **V6.16** | **配置 / Options 机制**（**v5 期间已明确"归档 v6"的项** —— `CHANGELOG` **C38**（2026-10-08）+ `backlog.md`「2026-10-08 复访」条；`roadmap_v5.md` §8 的"v6 候选"即此条） | **v5 明确不做**（用户原话：「不着急，归档到下个里程碑去做」）。**形态要求已定**：**各功能自带配置块（不设胖基类）**+ **有继承则链式继承/覆盖**（子层未设则上溯父层）+ 对象侧统一入口（`apply_options` / `capture_options`）；三层结构 `Configuration`(输入) / `Options`(可派生上下文) / 对象；读取优先级 = **本地配置文件 > 环境变量 > 默认值**；抽象 `asg::Application` 收口配置来源 / 合成 / 注入 + 示例主循环样板；`rapidjson` **已在 `vcpkg.json` 显式声明** ✓（`C64` 后 assimp 已移除，"assimp 传递依赖"这一情形不复存在）。⚠️ **三个待拍板点**（**已随 `D106` 全部拍定**，见本节末）：① **机制名**（`asg::Options` 已被 io 占用 ⇒ io 那块改名 `IoOptions`，或机制叫 `Settings`）② **键方案**（**字符串 + 块自带 `k_options_name`**，推荐：跨 DLL 稳定）③ **存储**（先 `std::any`，**跨 DLL 一致性待实测**，否则换自研槽）；✅ **设计要点已出（2026-10-15，`C90` = `planning/config_options.md`）**：三问摆成 `X1`~`X6`（含倾向）+ **判据 5 条**（JSON 往返 / 优先级逐层压过 / 元断言防恒真 / fail-closed / 零扰动**构造性**）+ 拆步 `C0`~`C6`（≈ **5~7 天**；`C2` 因 B3「JSON 版 `Input`/`Output` 须新写」由 1.5 天订正为 2~2.5 天）；⚠️ **本次核查另修账**：`io::IoOptions` 的空转字段实为 **4 个**（账本记 3 个）—— 多出的 `map_rgb_to_rgba_hint` 在**桥摘除（`C64`）后成了孤儿** ⇒ **`V6.15` 范围随之修订**。✅ **已拍板（2026-10-15 = `decisions.md` `D106`，八条口径：机制名 `Settings` + io 改名 `IoOptions` / 键方案 = 短名 + 集中名字表 + **编译期**双向把关 / 存储 = 纯值类型块 + 容器只存"每段 JSON 文本" / JSON 落点 = 复用 io 通道 / 首个消费者 = Trackball + `V6.15` + `V6.12`③ 同批 / `WindowTraits` 持 `ref_ptr<Settings>` / **链的读取 = 构造快照** / 值约定 = `D94` 表 + 5 条）**；✅ **已开工 —— `C1`（`C91`）+ `C2`（`C92`）均已落地（2026-10-15）**：新 **`config` 域**（`Settings` 链 / `set<T>`·`find<T>`（**逐键合并**）/ `Configuration`（env / 文件 / CLI 三层组链）+ 块名字表 + 编译期把关；`RenderSettings` 已登记段名 `"render"`）+ io 域 **JSON 后端**（`json_input` / `json_output`，PIMPL ⇒ 敞口未扩），门禁 107 → **108**；余步 = 示例样板收口（三份 `parse_backend` 收成一份；落点待定）/ `C4` / `C5` / `C6` —— 四者已分别落地（`C96` / `C97` / `C98` / `C99`）。✅ **`C3` 已全部落地（`C93` + `C94`）** —— `C94`（2026-10-16）= `WindowTraits::render_settings` 改持 `ref_ptr<Settings>`、`RenderSettings` 补 `read`/`write` 成真配置块、`RenderEngine::initialize*` 构造期读链（空链 ⇒ 块内默认值 ⇒ 零扰动构造性）；`C93` = 首个真消费者 = **Trackball**（`TrackballSettings` 段名 `"trackball"` + `apply_options` / `capture_options`）| ① 拍板 ✅ → ② 机制落地 + **至少一个功能真用上**（首选 Trackball 参数：与 V6.12 联动）+ ③ **JSON 往返 + 优先级**用例 |

### B.4 **接管自 v5 的未开工目标**（2026-10-09 移交；**本轮不排期**，需单独排期）

| 项 | 为什么本轮不排期 |
|---|---|
| **G3**：View 端挂载 + ImGui + Qt5 | 属"宿主集成"，不是"质量线"；且**探针 `P-a` 未做**（DG 能否复用外部 GL 上下文 = 头号风险）⇒ 有前置未清 |
| **G4**：远期拆解（GIS / 模型查看器 / LLM Agent） | 只出**规划**、不实现 ⇒ 性质不同 |
| **G2 的 `io` / `nodes` 真迁移** | 大改 `include/`+`src/` 的结构性工程（`audit/nodes/` 仅第一轮草案、`io` 域**无审计目录**、`t1_contract_abi.md` 待拍板）⇒ 与"质量线"正交，且会与 V6.2 的 ABI 前置**抢同一个决定** |

---

## C. 执行梳理（批次 / 交叉索引 / 完成定义）

### C.1 批次表（每批 = 一个可独立验收的语义单元）

| 批次 | 项 | 为什么在这一批 | 门槛（先满足什么才能动手） | 判据类型 |
|---|---|---|---|---|
| **批次 1** | **V6.1 半透明** | ① **解锁下游**（文本 / UI 的前置）；② **值已在**（材质 opacity 存了、PS 丢）⇒ 起点最近；③ MASK 档可**折入顶点**、BLEND 档新增 PSO 维度 | ✅ **全部落地（2026-10-09 C50 + 2026-10-10 C51）**：MASK + BLEND（PS 输出真 alpha + PSO 混合 + 透明队列排序 + 深度写策略） | 四端对拍（多视角）+ **`cutoff=0` 零扰动反证** + **`alpha=1` 零扰动反证** + 官方校验器 + 往返 |
| **批次 2（便宜且对齐 2.1）** | V6.8（三件"合规必需"） | 便宜、纯粹对齐目标格式（D90 = 2.1 优先） | 无硬门槛；`webp` / `quantization` 需先定"**编码器 / 转换从哪来**" | 官方校验器 `numErrors=0` + 往返 |
| **批次 3（要评估的重活）** | V6.2 法线·切线·AO → **V6.9**（`normalTexture` / `occlusionTexture` 落盘） | 收益最大，但**碰 T1 冻结契约 + 已实测成本** | **必须先出一页评估**：TBN 路线 **A/B** + 走 **T1-P4 还是 T2** + GL 折入成本实算 + 试金石判据（`female02` 硬边 / UV 110）（✅ **已出 2026-10-12 = `planning/normal_ao.md`**；降险结论 = **不碰 T1**、GL 端不增 PSO 维度）；✅ **步 1 AO 已落地（2026-10-12，`C60`）**；✅ **步 2 法线（`B` 路线）已落地（2026-10-12，`C62`）** ⇒ 本批次**主体完成**，余步 3 切线（按需） | 四端对拍（ToyCar）+ 校验器 + 往返。✅ AO 档：`gpu_ao_diff`（程序化 `R=0`，A/B **必须不同**）+ `gpu_ao_asset`（FlightHelmet 真资产四端一致）+ **零扰动**（无 AO 贴图场景逐位不变）+ 官方校验器 / 往返；✅ 法线档：`gpu_normal_diff`（程序化 32° 扰动图，A/B **必须不同**；兼 GL `ddy` 回归断言）+ ToyCar **2 张** `normalTexture` 经 `gpu_rg_toycar_*` 四端一致 + **零扰动**（`effective_normal_scale == 0` 构造性）+ 官方校验器（含负 `scale`）/ 往返 |
| **批次 4（渲染质量 / 资源通道）** | V6.4 MSAA → V6.3 多线程上行 → V6.6 剔除·绕序·阴影 → V6.5 实例化 → V6.7 位通道接线 | 互相有前置：MSAA 改**读回口径**；实例化沿用 PSO 演进经验；**位通道接线要等"第二趟遍历"**（= 阴影视图） | V6.4 / V6.5 先评估；V6.6 的**绕序确认必须先做**（否则剔除即翻车）—— ✅ **`V6.4` 已整体收口；`V6.5` 评估页已出（2026-10-16，`C100`）⇒ `I1`~`I5` 已拍定 + 步 1（`C104`）/ 步 2（现代三端，`C106`）已落地 ⇒ 余步 3（GL 旁路）** | 四端对拍 + draw 数对照 + 读回正确性 |
| **批次 5（按需 / 随手）** | V6.11 读侧补强 · V6.10 External Assets·`Packaged`·GLB v3 · V6.12~V6.15 技术债 · **V6.16 配置 / Options 机制**（**v5 归档 v6 项**，C38） | **无消费者不补** ⇒ 按真实需求触发；**V6.16 不同**：形态与要求**已定**、**八条口径已拍（2026-10-15 = `decisions.md` `D106`）** ⇒ ✅ **已开工：`C1`~`C5` 已落地**（`C91` / `C92` / `C93`+`C94` / **`C3` 余项 `C96`** / **`C4` = `C97`** / **`C5` = `C98`** / **`C6` = `C99`**）** —— **`C1`~`C6` 全部落地（2026-10-16）** | 出现真实资产 / 分发需求；V6.16 = **`C1`~`C5` 已落地 ✅**（`C91`/`C92`/`C93`+`C94`/`C96`/`C97`/`C98`） | 每项一条往返 / 或"门禁不变"；V6.16 = JSON 往返 + 优先级用例 |

**姿态**：本里程碑**没有外部截止日期** ⇒ 每项都按"**评估 → 拍板 → 动手 → 判据**"走完，**不为进度牺牲口径**。

### C.2 交叉索引（每条 → 权威源；本文件不复制现状与论证）

| 项 | 权威源（现状 / 论证 / 口径） |
|---|---|
| V6.1 | `audit/state/state_gaps.md` **G-1** · `decisions/backlog.md` 2026-09-12 **P1-4** · `target_format_mapping.md` **§3.7** |
| V6.2 | `state_gaps.md` **G-2 / G-3** · `backlog.md`（法线贴图 = "真实需求驱动翻新"之例）· `target_format_mapping.md` **§3.1** · **`planning/t1_contract_abi.md`**（契约口径）· `verification/uniform_cost.md`（折入成本） · **`planning/normal_ao.md`**（评估页：不碰 T1 的降险结论 + TBN `A`/`B` + 成本对照） |
| V6.3 | `backlog.md` **P1-5** · `target_format_mapping.md` §5.1 · **`planning/mt_upload.md`**（评估页：设计要点 + 判据口径 + 待拍板 `U1`~`U5`）· **`verification/upload_probe.md`**（`P0` 实测：并发创建可行性 / 路线 A·B 加速比） |
| V6.4 | `backlog.md` **P2-6** · `target_format_mapping.md` §5.4 |
| V6.5 | `target_format_mapping.md` **§2.6 / §5.2**（`EXT_mesh_gpu_instancing`）· **`planning/instancing.md`**（评估页：四端能力面逐个核 / GL 折入冲突 / 三条路线 / 判据 5 条 / 探针 `I0` / **`I1`~`I5` 已拍定（2026-10-16；`I5` = 归库本体 = `D102` 判据修订）**）· `troubleshooting/gl_backend.md` **§8.3 / §8.5** |
| V6.6 | `backlog.md` **P2-7**（剔除，**已关闭**）/ **P2-8**（实例化·阴影·天空盒）· `troubleshooting/gl_backend.md` **§8.10 / §8.16** · **`planning/shadows.md`**（评估页：FX 可用性 + asg 缺口带行号 + 判据陷阱 + 待拍板 `S1`~`S5` + 动手前探针） · `decisions.md` **D105**（暂缓） |
| V6.7 | `backlog.md` **P1-3**（机制已落地 C42 / C43）· `target_format_mapping.md` §2.3 |
| V6.8 | `target_format_mapping.md` **§3.3 / §3.4 / §3.5** · **§11.10~11.12** |
| V6.9 | `target_format_mapping.md` **§3.1**（`normalTexture` / `occlusionTexture`） |
| V6.10 | `target_format_mapping.md` **§11.1~11.3**（External Assets / `files`）· **§11.8**（GLB v3）· `planning/gltf_export_modes.md`（容器轴） |
| V6.11 | `src/io/gltf_read.cpp` 的 fail-closed 警告清单（逐条即一项）· `target_format_mapping.md` §11.13 / §11.14 |
| V6.12~V6.16 | `backlog.md`（Trackball **残留两条** / 导入侧默认材质 / `io::IoOptions`）· `CHANGELOG` **C38** + `backlog.md`「**2026-10-08 复访：配置 / Options 机制**」条（形态 + 三拍板点）· `decisions.md` **P5**（配置 JSON 化）· `roadmap_v5.md` §8「v6 候选」· **`planning/config_options.md`**（`V6.16` 设计要点：三问 `X1`~`X6` + 判据 5 条 + 拆步 `C0`~`C6` + 探针 3 项） |

### C.3 每项的完成定义（DoD —— 三件齐才算完）

1. **改动**（代码 / 资产 / 示例）；
2. **机器判据** —— 四端对拍 / **官方 glTF 校验器** / 单测 / 台账断言，至少一条是**能主动报警的断言**（`D84`：文字会烂，断言不会）；
3. **回写** —— 本文件对应行打 ✅（含日期 + `CHANGELOG` 编号）+ `CHANGELOG` ≤30 行 + 同步 `capability_plan.md` / `audit/<域>/` 的指针。

**评估门槛（先评估再动手）**：凡"碰 **T1 冻结契约** / 有**已实测成本** / 改变 **PSO 维度**"的项 —— **V6.2 · V6.4 · V6.5 · V6.10** —— 一律先出**评估页** → 用户拍板 → 再动代码（同 `D65` / `D66`）。

---

## D. v5 结转账（V6 之后 v5 还剩什么）

| v5 项 | 状态 | 处置 |
|---|---|---|
| **V5.3.3 画面人眼抽验**（`viewer` / `checker_texture` 四后端 + `data_bridge_demo`） | ⬜ **v5 唯一活跃项**（用户本人） | **留在 v5**；做完 ⇒ v5 的"活跃工作 = 0" |
| V5.4.1 总集 `FetchContent` | ⏸ 随 **D98**（拆仓暂缓） | 挂起（触发 = 拆仓重启） |
| V5.4.3 的"按仓门禁分配" | ⏸ 随 **D98** | 同上（总集侧门禁注册**已 ✅**） |
| V5.4.4 CI（MD3） | ⏸ 随 **D99** | 触发 = **Diligent 进入 vcpkg** |
| V5.4.5 "待 CI 落地后复核" | ⏸ 随 **D99** | 口径已立（`verification/README.md` §6），当前即准确 |
| V5.5.1~V5.5.4 发布验收 | ⏸ 随 **D98** | 触发 = 拆仓重启或用户提出公开；⚠️ **远端已建**：GitHub 私库 `Hash-Wen/ASG`、`main` 已推（132 commits） |
| **配置 / Options 机制**（`CHANGELOG` **C38**，2026-10-08） | ⏸ **v5 明确不做**（`roadmap_v5.md` §8 登记为"v6 候选"） | ✅ **已登记 v6** ⇒ **§B.3 的 `V6.16`**（形态要求 + 三个待拍板点；与 `V6.15` 的 `io::IoOptions` 同属一处机制）—— ⚠️ **三个待拍板点已于 2026-10-15 拍定（= `decisions.md` `D106`）** |
| **G3 / G4 / `io`·`nodes` 真迁移** | ⬜ 未开工 | **2026-10-09 由 v5 移交 v6**（见 §B.4；仍**不排期**）⇒ **v5 名下不再有未开工项** |

> 一句话：**v5 的活跃剩余 = 0**（`V5.3.3` 人眼抽验已于 2026-10-09 收口）；其余要么 ✅、要么是
> **触发式挂起**（`D98` / `D99`）；**未开工的大目标（G3 / G4 / 真迁移）已于 2026-10-09 移交本里程碑**；
> 另有一项 **v5 期间就已明确"归档 v6"** 的机制（**配置 / Options**，C38）⇒ 落点 `V6.16`。

---

## E. 交接说明（供下一次会话直接开工）

1. **开工前先读**：`decisions/backlog.md` P1/P2（基座缺口原文）、`audit/state/state_gaps.md`（材质缺口 G-1~G-4）、`planning/t1_contract_abi.md`（V6.2 的前置口径）；
2. **上一动作已收口 = 批次 4 首项 `V6.4` MSAA **整体完成** ✅（2026-10-13：`C72` 离屏线 `P1`~`P5` + `C73` 窗口读回口径 + `C75` 窗口路径与 `--msaa` + `C78` `model_viewer` 的 `--msaa`）** —— 评估 / 拍板见 `planning/msaa.md` + `decisions.md` `D103`（`M1`~`M4`）；`P0` 探针 = `C69`/`C71`（`verification/msaa.md` §1~§5）。⚠️ 落地时**修订了两处口径**：`RenderSettings` 落 `state` 域（非 `app`）、PSO 变体键**不加**采样数维度（`planning/msaa.md` §12），且 §6 的"半黑白边界"判据在生产路径**不可判别**（§6.1）—— 接手前**必读**。
   **`V6.4` 剩余**：**无**（`M1` 第二步已收口；⚠️ 唯一遗留 = 窗口路径**无读回通道 ⇒ 无逐像素判据**，由 `gpu_msaa_*_window` + 人眼守，见 `verification/msaa.md` §5.2）。**批次 3 剩余**：③ 切线（**按需**，无信号）+ `female02` 硬边**人眼目视**。**下一个批次** = 批次 4 续（`V6.3` → `V6.6` → `V6.5` → `V6.7`），按 §C.1 门槛 **`V6.5` 先出评估页** —— ✅ **已出（2026-10-16，`C100` = `planning/instancing.md`）**，且 ✅ **`I1`~`I5` 已全部拍定（2026-10-16）**：`I1` = **路线 A** / `I2` = **新节点类型**（`asg::InstancingNode`）/ `I3` = **只喂内置 VS** / `I4` = 写侧**只进 `extensionsUsed`** / **`I5` = 归库本体**（`D102` 判据同日修订为「**本体能否承载**」，见 `CHANGELOG` **`C101`**）⇒ ✅ **`I0` 探针已跑通（2026-10-16，`C103` = 四端全绿）** ⇒ ✅ **步 1（路线 C）已落地（2026-10-16，`C104`）**：读侧把逐实例 TRS **展开**成 N 个 `MatrixTransform`（`EXT_mesh_gpu_instancing` 进允许列表 ⇒ 消掉真实资产的"硬拒"）+ 写侧 `fold_instancing` **反向折叠**回扩展 + 官方校验器新用例 ⇒ ✅ **步 2（路线 A，现代三端）已落地（2026-10-16，`C106`）**：`asg::InstancingNode` + 实例率顶点槽 1 + `NumInstances = N` + 单列实例化 PSO + `record_instanced.hlsl` 内置 VS 合成 ⇒ **现代三端一次提交画 N 实例**（判据 = §7-①②③ 三条门禁；实测实例化档 **1** 次提交 vs 展开档 **8** 次）⇒ **下一步 = 步 3（GL 端：不折入世界矩阵的实例化路径 + 实例化版 GL VS）**（⚠️ `I4` 仍待重拍：规范 should 要求写 `extensionsRequired`）。⚠️ **`V6.3` 评估页已出（`C77` = `planning/mt_upload.md`）⇒ `U1`/`U2`/`U4`/`U5` 已定向（`U3` 未定）、其 §7 的 **`M1`（可视化载体）已落地（2026-10-14 `C80`）** 与 **`M2`（生命周期契约：四类缓存持源对象保活 / `Impl` 显式析构顺序 / `Pass` 两态 / `upload_stress --release` 保活判据）已落地（2026-10-14 `C83`）** ⇒ **`M3a`（CPU 准备挪出主线程）已落地（2026-10-14，`C84`）**：贴图 mip 链三段式（现代三端）+ `TextureBank` 逐层 resize/mip 并行（GL）+ "小任务不并行"成本线 + `--prep-bench` 收益判据（实测 d3d11 p50 1.51~1.61x / vk 1.36~1.64x / gl peak 1.31~1.60x；判据口径由 `p99` 修订为 **p50 / peak**）⇒ ✅ **`M3b`（跨帧摊开 + 分帧额度 `U4`）已落地（2026-10-14，`C86`）**：`RenderSettings::upload_budget_per_frame`（默认 `0` = 不限，`D104`）+ **无状态分帧**（额度只决定"本帧收不收这个 job"，被挡住的未命中资源下帧自然重新收集 ⇒ 无待办队列、`β` 仍不做）+ 录制期改「**只查不建**」（贴图白兜底 / 几何跳过该 draw ⇒ "预热段是唯一创建点"）+ GL 端**显式忽略**额度（整张 array 重建，剪细净负）+ `upload_stress --budget / --budget-bench` ⇒ **8 条**新门禁（3 构造性 + GL 反向 + 2 收益 + 2 元断言）；实测 `budget-speedup` p50 **d3d11 4.25x / vk 6.13x**（阈值 2.0；⚠️ **peak 抖动 4 倍不可判** ⇒ 只记录）。⇒ **`M3` 全线完成（`M1`/`M2`/`M3a`/`M3b`）**，**下一个开工项 = `M4`（预算 / 回收，卡 `U3`）/ `M5`（worker 创建 / deferred 搬运，仅现代三端）**（均**按需**）；全量门禁 **113** = `gpu` **90** + 非 `gpu` **23**（整组实跑 90/90（408.3 s）+ 23/23，2026-10-16 `C104`）⇒ ✅ **`V6.6` 的「剔除确实生效」判别用例也已补齐（2026-10-14，`C88`）**：`scene_diff` 新场景 `backface` / `backfacebase` + `gpu_backface_diff`（**开放面片 A/B**，四端 × 三视角差区 0.69~0.74%）+ `gpu_backface_identity`（**元断言** `WILL_FAIL`：A/B 塌缩 ⇒ 实测 `max=0` ⇒ 必判失败）⇒ **`V6.6` 只余「阴影」**（有向光起步，需先出评估页）。⚠️ `M3a` 遗留：`--prep-bench` 的 GL `peak` 判据**偶发红**（本轮 4 次里 1 次）⇒ 建议单独收口（处置 = 多轮取中位，`planning/mt_upload.md` §16.5）。✅ **`V6.3` 的 `P0` 硬前置已落地（2026-10-13，`C76`）** —— 四端实测的**并发创建可行性 / 路线 A·B 加速比 / deferred 搬运**已进 `verification/upload_probe.md` 并有 5 条 `gpu_upload_*` 门禁；⚠️ 接手前必读：**GL 只能走路线 A**（context 线程绑定）、**D3D12 的路线 A 收益最小**（创建本身占串行 ~60%）；
3. **纪律照旧**：每步 = 改动 + 判据 + 回写（本文状态列 + `CHANGELOG` ≤30 行）；涉及契约/成本先出评估；
4. **回写要求**：完成一项 → 本表状态列打 ✅（含日期 + `CHANGELOG` 编号）+ 顺手更新 `capability_plan.md` 对应行的现状指针。
