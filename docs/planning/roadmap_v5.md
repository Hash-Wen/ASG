# ASG 路线图 v5：（总纲）五大目标 —— 能力 / 迁移 / 集成 / 远期 / 建仓

> ✅ **已收官（2026-10-09，**条件收官**，`CHANGELOG.md` C46）**：**活跃剩余 = 0** —— `V5.3.3`（四演示人眼抽验）已收口（C45）；
> **质量 / 能力线**（半透明 / 法线·AO / 多线程上行 / MSAA / 实例化 / 阴影 / glTF 2.1 余量 / 技术债）**已整体移交 v6**；
> **未开工目标**（G3 View 挂载·ImGui·Qt5 / G4 远期拆解 / `io`·`nodes` 真迁移）**已移交 v6**（`decisions.md` **D100**）；
> 其余全部为**触发式挂起** —— ⏸ 随 **D98**（拆仓 / 发布）· ⏸ 随 **D99**（CI，触发 = Diligent 进 vcpkg）。
> ⚠️ **本文件保留在 `planning/`（不进 `archive/`）**：`§0`~`§8` 的 **G5 详案**是拆仓重启时的**执行原案**（`D98` 明文"按原案执行"）。
> 结转账与后续执行见 `roadmap_v6.md`（**§D** = v5 结转账）。

> **状态（2026-09-16）：总纲已立、V5.0 零搬迁部分已落地并验收；G2 的材质/PBR 侧与 G3 的 IBL 已落地；仍未搬迁任何目录**。
> ⚠️ 上面这段是**立项期的历史快照**（保留不删）；**现行状态以上方"已收官"横幅为准**。
> - **已落地**：五目标总纲（`A`~`C`）+ 能力计划（`planning/capability_plan.md`）+ **V5.0**
>   （`LICENSE`(MIT) / 消费方模板 `cmake/consumer_template/` / 四仓 README 骨架 `planning/repo_readmes.md`）
>   —— **V5.0 验收完成**：模板**三关复跑全通**（不接 vcpkg、仅 install 产物）+ **反证**（缺 `plsd.dll` → 静默失败、`0xC0000135`），证据 → `docs/verification/README.md`；
> - **已落地（G2 能力侧，2026-09-14~15）**：PBR 材质全量语义（`pbrMetallicRoughness` + MR 贴图，**D86**）、多光源 `LightArray` / 点光 / 聚光（**D87**）、灯改为场景图节点（**D88**）；**（G3）split-sum IBL + 天空盒 + HDR 环境图**（**D89**）；全量门禁 **33/33**（**当时口径**；现为 **48** = 非 GPU 17 + gpu 31）→ `CHANGELOG.md` v5 G2 / G3 各节。
> - **未开始**：**glTF 文件读写**（G2 名中的 "glTF" 至今只兑现了**材质语义**，文件级实现未排期 → `decisions.md` **D12** 仍记 `backlog.md`）、`io` / `nodes` 域**真迁移**、`G3` 的 `View` 挂载 / ImGui / Qt5（前置探针 `P-a` 未做）；以及 **`G5` 的全部搬迁**（`V5.1`~`V5.5`）——按 §A.2，`G5` **须等 G2 / G3 定型**。
>   ⚠️ **本行是立项期（2026-09-16）快照**：其中 **glTF 文件读写已落地**（写/读两侧 + 官方校验器，见 `CHANGELOG` C8 起的 glTF 各节与 **C43** 的 `KHR_node_visibility`）；`G5` 全部搬迁 = **⏸ 暂缓（`D98`）**；`io`/`nodes` 真迁移与 G3 其余 = **已移交 v6**。**现行状态以上方"已收官"横幅为准。**
> **目标模型格式 = glTF 2.1**（`decisions.md` **D90**，2026-09-16 拍板）：**2.1 优先的内部模型 + 双档输出**；计划项逐条对应表 = `planning/target_format_mapping.md`（其内部编号 `TF1~TF14`）。
> v4（后端策略分叉）**已收官**。
>
> **V5 = 五大目标**（用户 2026-09-12 拍板）——**「四库拆分」只是其中之一（G5），且排在最后**。
> **顺序**：`G1 能力清单` → `G2 glTF + PBR + 域真迁移` → `G3 View 挂载 / ImGui / Qt5` →
> `G4 远期拆解` → `G5 建仓拆仓`。
>
> ⏸ **G5 拆仓：暂缓（2026-10-08 拍板，`decisions.md` D98）** —— 转为**单仓管理**：五仓以**目录**形态共存于
> 同一仓，`add_subdirectory` 组装；**不上 `FetchContent`**、不建五仓远端。子仓化成果（各自 CMake / presets /
> `vcpkg.json` / 包配置 / README / LICENSE + 独立可构建 + `find_package` 可用）**保留为增益**。
> 远端 = **GitHub 私库 `Hash-Wen/ASG`**。**重启条件**：出现第一个外部消费者 / 第二个长期协作者 /
> 需库仓独立发行（届时只拆相关 1~2 仓）。**§0~§8 详案保留**，重启时按原案执行。
>
> **本文件两层结构**：
> - **总纲 = `A`~`C` 节**（五目标与顺序 / 前置探针 / G1~G4 骨架）——本阶段新增内容；
> - **G5 详案 = `§0`~`§8` 节**（原「四库拆分与开源发布」全文）——**编号与内容原样保留**，
>   含 MD1~MD6 决策表与 28 项任务清单 + 6 条跨仓断裂点。
>
> **决策状态**：许可 **MIT**（D85）；CI 范围（MD3）；连接方式 / 版本策略 / 文档归属（MD2 / MD4 / MD6）
> 已定；**MD1（验证 / 工具目录归属）= ✅ 已定（2026-09-29）**：选「**独立第 5 仓**」⇒ `tools/` → **`asg_verification/`**
> （`decisions.md` **D96**；同时把 D80 的「四库」修订为「**五仓 + 总集**」，P8 收口）；**MD5 切分方式待拍板**。
> **本阶段新增口径 = A.3（MD7~MD10）**。
>
> **先验决策与事实引用（不再重复论证，V5 级）**：
> - `decisions.md` **D80**：四库 + FetchContent 总集（**取代**早期"examples 单独迁出"设想）——**已由 D96 修订为「五仓 + 总集」**；
> - `decisions.md` **D79**：验证/工具独立为 `tools/`（今 **`asg_verification/`**），门禁资产不随示例出走；
> - `decisions.md` **D96**（本次新登记）：`tools/` → **第 5 仓 `asg_verification/`**（五仓定型；命名判据 = 名字必须与身份一致）；
> - `decisions.md` **D82**：T1 ABI core 冻结 → 迁出摩擦不会被高频契约改动放大；
> - `decisions.md` **D85**（本次新登记）：许可证 = **MIT**，四仓统一；
> - `decisions/backlog.md` 2026-09-11「`examples/` 独立成工程（前置清单，已"试抽"探明）」；
> - v4 交付的库发布能力 → `CHANGELOG.md`「asg 包导出」「data_bridge 包导出」两节。
>
> ⏭ **后续里程碑 = v6（`roadmap_v6.md`，`decisions.md` **D100**，2026-10-09 立项）**：v5 的**质量 / 能力线**
> （半透明 / 法线·切线·AO / 多线程资源上行 / MSAA / 实例化 / 单面剔除 / 阴影 / glTF 2.1 余量 / 技术债）
> **已整体收编到 v6** ⇒ ✅ **v5 的活跃剩余 = 0**（`V5.3.3` 人眼抽验已于 2026-10-09 收口）；其余为 ✅ 或**触发式挂起**
> （`D98` 拆仓 / `D99` CI）。✅ **G3（View 挂载 / ImGui / Qt5）· G4（远期拆解）· `io`·`nodes` 真迁移
> 已于 2026-10-09 移交 v6**（用户拍板；见 `roadmap_v6.md` **§B.4**，仍**不排期**；G3 的探针 `P-a` 未做）
> ⇒ **v5 名下不再有未开工项**。逐项结转账见 `roadmap_v6.md` **§D**。

---

## A. V5 五大目标与顺序

**顺序 = ① 能力清单（尺子）→ ② glTF+PBR + 域真迁移（能力）→ ③ View 挂载 / ImGui / Qt5（宿主）→ ④ 远期拆解（规划）→ ⑤ 建仓拆仓（工程结构，不可逆）**

| 序 | 目标 | 性质 | 主要产出 | 依赖 |
|---|---|---|---|---|
| **G1** | **能力清单**：现代化渲染引擎「该有什么」×「现在有没有」的对照与规划 | 尺子 / 判据 | 能力矩阵（能力 × 四后端），**区分「无（待办）」与「不做（有理由）」** | 无（素材已散在 6 处，属聚合） |
| **G2** | **glTF + PBR 材质四端可见** + `io` / `nodes` 等域**真迁移** | 能力实现 | PBR 链路四端一致 + `audit/<域>/` 迁移审计资产 | G1（矩阵给出范围） |
| **G3** | **View 端挂载** + **ImGui** + **Qt5** 集成示例 | 宿主 / 集成 | 平台窗口后端抽象 + 两个集成示例 | G2（要有东西可渲）+ 探针 **P-a**；⇒ **2026-10-09 移交 v6**（`D100`，未排期） |
| **G4** | **远期目标拆解**：GIS 引擎 / 模型查看器 / **LLM Agent 操控场景** | 规划产物（**不实现**） | 远期路线图 + 触发条件清单 | G1（远期项回流矩阵）+ G3（演示载体）；⇒ **2026-10-09 移交 v6**（`D100`，未排期） |
| **G5** | **建仓 / 拆仓**（四库 + 总集 + 发布） | 工程结构（**不可逆**） | 四仓 + 总集 + 发布 | **须等 G2 / G3 / G4 定型**（见 A.2） |

### A.1 顺序理由

1. **G1 先 = 先有尺子**：后四项的取舍（做哪个、不做哪个、先后）都要靠它的判据回答——**「去掉它，消费者会不会被迫 fork 库或复制库内部代码？」**。且它是**聚合**不是研究（素材已在 6 处），投入小、对全局有杠杆。
2. **G2 次 = 补库本体**：G3 要有可渲的载体；G4 的「模型查看器」直接依赖它。
3. **G3 第三 = 接宿主**：引入新依赖与新示例 → **会改变「示例」的边界**。
4. **G4 第四 = 定远期**：产出**双向回流**——远期项回流 G1 矩阵的「不做 / 待触发」列；GIS / Agent 可能引入**新域** → 回流 G5 的仓边界。
5. **G5 最后**：不只是优先级低，而是**必须等 G2~G4 定型**（见 A.2）。

### A.2 为什么 G5 必须最后（三条依据）

- 拆仓低摩擦的前提「契约冻结（D82）」**只在 G2 完成后才成立**；
- **G2 真迁移会大改 `include/` + `src/`**：VSG `io` + `nodes` 两域（1.1.16）共 **101 文件 / 509 KB**，asg 现有 **44 文件 / 170 KB**（体积约 VSG 的 **33%**）→ 迁移期间拆仓 = 灾难；
- **G3 的窗口模型会改变依赖边界**：MD9 定了 `glfw3` 从库**下移到示例层** → 直接改 `asg_scene_graph` 的 `vcpkg.json` 与 install 产物（`asg.dll` 不再带 `glfw3.dll`）；
- 且拆仓是**不可逆**动作，**做两次是最坏情况**。

### A.3 本阶段新增口径（2026-09-12 用户拍板）

> 与 G5 详案 §3 的 `MD1~MD6` **同属 V5 里程碑内局部编号**（该节已声明 MD 为里程碑内编号），故续编。

| # | 口径 | 结论 | 影响 / 约束 |
|---|---|---|---|
| **MD7** | **`io` / `nodes` 真迁移口径** | **按 VSG 形态搬，逐族判定「必搬 / 可缓」**（**≠ 整域搬齐**） | 与 core 域审计口径一致（"无消费者不补"，`audit/core/core_todo_list.md`）；避免 G2 变无限工程。**但"真迁移"必须逐族审计**（`audit/<域>/` 四件套，规程照 `audit/core/README.md`），否则搬完证明不了**编译测不出的契约失真** |
| **MD8** | **`nodes` 迁移与 GIS 的关系** | **不由 G4-GIS 反推**——`nodes` 属纯数据 / 数学形态，按 VSG 文件族**独立推进** | G2 与 G4 解耦、可独立排期；带渲染状态语义的族（`StateGroup` / `Compilable` / `InstrumentationNode`）在逐族判定中自然落「可缓」，**不搬实现** |
| **MD9** | **窗口模型（G3）** | **GLFW 窗仅 `viewer.exe` 使用**；库内抽**平台窗口后端接口**，由宿主传入原生句柄（HWND 等） | ① `glfw3` 依赖从 `asg` 库**下移到示例层**；② **直接改变 G5 的仓边界与 `vcpkg.json`**；③ 抽接口处**一并修** backlog P0 窗口缩放两项缺陷；④ ⚠️ 头号风险 = **DG 的 GL 后端能否复用外部上下文** → 由探针 **P-a** 判定 |
| **MD10** | **G4 的「AI 接入」** | = **LLM Agent 经库 API 操控场景**，**仅规划**（不做实现） | 库**不引入推理运行时**（全仓 0 AI 依赖，已实测）；真正前置 = **机器可读的库契约**——现有 `ObjectFactory` 只能 create + 全量 read/write，**不能枚举可写字段** → 与 **G1** 合并（样板：`backend/shader_contract.h` 的「单一真源 + 加载期校验」） |

### A.4 各目标边界（明确不做）

- **G1**：不做"能力实现"，只做**对照与登记**；**不得退化为无限待办**（必须分「无」/「不做（有理由）」——这是"拿产品比库"的病症）；
- **G2**：**B 档不搬实现**（`StateGroup` / `Compilable` / `InstrumentationNode` / `io/glsl` / `io/spirv` —— 绑 Vulkan 状态与管线语义，撞 v4 `RenderPath` 红线）；不接 IBL 预滤波（随 DiligentFX 另评估）；
- **G3**：不把 Qt 完整依赖树引进库（只做**示例**集成）；
- **G4**：**只出规划**，不实现 GIS / 查看器 / Agent；
- **G5**：沿用 §0 的"明确不做"（不改渲染行为 / 不换构建系统 / 不重写历史）。

---

## B. 前置探针（不属任何大目标，但须在对应目标开工前完成）

| # | 探针 | 为什么必须先做 | 服务于 | 成本 |
|---|---|---|---|---|
| **P-a** | **DG 外部窗口 / 上下文探针**：不经 asg 封装、直链 DG + 外部 HWND / 上下文，四端各验一次（照 `asg_verification/dg_array_probe` 的模式） | **G3 的头号风险**：DG 的 GL 后端需窗口 + 现成 WGL 上下文才能建 GL 设备；宿主为 Qt5（`QOpenGLWidget` / `QWindow` 自带上下文）或 ImGui 时，DG 能否复用**未经实测**。若不成立 → Qt / ImGui 集成**仅现代三端可用**，与"四端可见"口径**直接冲突** | G3（并决定其实现顺序） | 小（1 个工具） |
| **P-b** | **`io` / `nodes` 迁移分类清单**：逐文件定 A（可直接搬）/ B（须重写语义）/ C（不进库） | MD7 的"逐族判定必搬 / 可缓"要有**落盘的分类依据**；同一份清单同时是 **G1 能力矩阵**的输入 | G1 + G2 | 中（只读 + 文档） |
| **P-c** | **迁移许可合规动作**：保留 VSG 版权声明（**MIT**，Copyright © 2018 Robert Osfield，已核实 `LICENSE.md`）+ 逐文件标注来源 | VSG 许可与 D85（MIT）**兼容**，故真迁移可行；**但 MIT 要求保留版权声明**，漏了即违规 | G2 / G5（`LICENSE` 与 README 声明） | 小 |

---

## C. G1~G4 骨架（目标 / 产出 / 依赖 / 验收）

> 按用户要求「**先确定要做什么，再确定每一项里有什么**」——本节**只立骨架**，子项待逐项目确认后再展开填入。
>
> **A 类计划清单已独立成 `planning/capability_plan.md`（2026-09-14）**：能力项（可观测行为）× **1/2/3 期** + 边界（不做·待触发）+ 候选。
> 本节只保留「目标 / 产出 / 依赖 / 验收」；**现状**（做了什么、四端如何、凭什么）**不在本文件**，权威源见 `C.1` 的产出行。

### C.1 G1 能力清单与现状对照

| 项 | 内容 |
|---|---|
| **产出（已拆为两类，勿混）** | **A · 计划清单** = `planning/capability_plan.md`（**2026-09-14 已建立**：能力项 × 1/2/3 期，**不含现状**）；**B · 现状** = `audit/<域>/`（逐项对照 + 待办 P0/P1/P2，规程照 `audit/core/README.md`）+ `troubleshooting/gl_backend.md`（后端边界）+ `verification/`（实测）。⚠️ **不再另建 `docs/reference/capabilities.md`**——它会与上述权威源双维护、必然漂移 |
| **来源 = 三源 + 一判据** | ① **VSG**：形态（D3 已定）② **DG 四端实测**：可行性（如 `verification/dg_resource_arrays.md`）③ **自己的 D / MD 决策**：取舍；判据 = **不实现它，消费者会不会被迫 fork 库或复制库内部代码** |
| **素材已散在 6 处（只做聚合）** | `reference/vsg_migration/`（冻结差异档）／`roadmap_v4.md` §1 承接清单／`decisions.md` D1~D85／`backlog.md`（含 2026-09-12 九类能力审计）／`troubleshooting/gl_backend.md` §8.x／`CHANGELOG.md` 各节「明确不做」 |
| **验收** | ① A（计划）能回答"接下来做哪些、分几期、参照是什么"；② B（现状）能回答"某能力四端有没有 / 凭什么 / 为什么不做"，且**「无」与「不做（有理由）」分列**；③ 两者**单向派生**（A 只写指针，不复制 B 的结论）；④ G4 的远期项能回填 A 的三期与 B 的「不做 / 待触发」 |

### C.2 G2 glTF + PBR 四端可见 + 域真迁移

| 项 | 内容 |
|---|---|
| **现状** | glTF **读**已具备（assimp，ToyCar 实测）；材质为 Phong 系（`base_color_factor` + emissive + `double_sided` + `sampler`）；**PBR / IBL 全仓 0 命中**（已实测） |
| **产出** | ① PBR 材质链**四端一致**（glTF `metallicRoughness`：贴图 + factor）；② `io` / `nodes` 按 **MD7** 真迁移 + **逐族审计**（`audit/io/`、`audit/nodes/`，规程照 `audit/core/README.md`） |
| **关键约束（v4 继承，必须写进子项）** | ① **GL 端带宽成本先算**：实测"一个 per-draw 标量 = GL **+16B/顶点**"（stride 64→80，**+25%**，见 `verification/uniform_cost.md`）→ PBR 参数变多会放大；② **bindless / 资源数组四端不成立**（`verification/dg_resource_arrays.md`）→ 多贴图（roughness / metalness map）不能靠资源数组解决；③ IBL 需 cubemap / 预滤波（随 DiligentFX 另评估） |
| **验收** | 四端对拍（同源档 / 跨实现档，口径照 v4 §3 MD6）+ 迁移族审计结论回填 `audit/`；`ctest` 全绿 |

### C.3 G3 View 端挂载 + ImGui + Qt5 集成示例

| 项 | 内容 |
|---|---|
| **窗口模型（已定 MD9）** | GLFW 仅 `viewer.exe`；库内抽**平台窗口后端接口**，宿主传入原生句柄 |
| **开工前须定的设计点** | ① **原生句柄不得把平台头泄漏进公共接口**（AGENTS §6.1.6）→ 建议 `NativeWindowHandle`（platform 枚举 + 不透明句柄），并覆盖 Linux（`xcb_window_t` / `wl_surface`），否则接口变 Windows-only；② 与 backlog **P5 `asg::Application`** 抽象是同一件事，**建议合并考虑**；③ `asg_verification/scene_diff`（GL 离屏借**隐藏 GLFW 窗口**取 context）与 `gl_minimal` / `dg_array_probe` 的 GLFW 使用者身份须另行安置——建议 GLFW 后端实现保留为**可选独立 target**，库本体不依赖 |
| **顺带修（backlog P0 真 bug）** | **无 resize 回调**（拖拽时"拖着不动、松手才跳"）+ **`aspect` 是编译期常量**（窗口拉伸）→ 抽接口处**一并修** |
| **现成资产** | `ui/` 域 13 个事件类**已平台无关**，只需"后端 → asg 事件"适配层，**零改动** |
| **依赖** | **P-a 探针结论**（决定 Qt5 / GL 是否可行及其排序） |
| **验收** | 两个集成示例可独立运行；**四端可见性按 P-a 结论如实标注**（不假装已覆盖） |

### C.4 G4 远期目标拆解（GIS / 模型查看器 / LLM Agent）

| 项 | 内容 |
|---|---|
| **性质** | **规划产物，不实现** |
| **GIS 引擎** | 分页瓦片体系（VSG 侧参照：`nodes/PagedLOD`、`nodes/TileDatabase`、`nodes/Layer`、`io/DatabasePager`、`io/tile`、`CullGroup` / `CullNode` / `DepthSorted`）。⚠️ **不反推 G2 的 nodes 迁移范围（MD8）**，仅在其产出后按需引用 |
| **模型查看器** | 现有 `examples/model_viewer` 的**正式化**（当前是示例） |
| **LLM Agent 操控场景（MD10）** | 仅规划；核心是**机器可读契约**（可枚举可写字段 + 单一真源），非 AI 自身；库**不引入推理运行时** |
| **验收** | 三份远期规划各含**触发条件**（不做僵尸项）+ 对 G1 矩阵的回填 |

---

# G5 详案：四库拆分与开源发布 / G5 Detail: Four-Repository Split & Open-Source Release

> ⬇️ 以下 `§0`~`§8` 为该部分全文（**编号与内容原样保留**）。§3 的 MD1~MD6 属 G5 局部决策；
> 其"MD 为里程碑内局部编号"的声明与 A.3 的 MD7~MD10 同源。

---

## 0. 背景与范围

**背景**：v4 做完后端分叉后，瓶颈从"渲染架构"转到**库的对外形态**：当前单仓承载库 + 数据桥 + 示例 +
工具 + 文档，既无法独立发布，也无从回答"陌生人能否消费"。D80 已定目标形态：

```
asg（总集，最外层）
 ├── FetchContent ──> asg_scene_graph   （库本体：场景图 / 渲染后端 / app）
 ├── FetchContent ──> asg_examples     （示例）
 └── FetchContent ──> asg_data_bridge  （数据桥）
```

**要解决的**：四仓可独立 clone / configure / build / tag；总集一条命令拉起全部；四仓在 GitHub 开源。

**范围边界（明确不做）**：

- ❌ 不重写提交历史（不做 `filter-branch` 级改写；用 `subtree split` 或新仓首提交，见 MD5）；
- ❌ 不换构建系统（仍 CMake + vcpkg manifest），不接 vcpkg port / Conan 等分发渠道（本期只保证
  `find_package` 与 FetchContent 两条消费路径）；
- ❌ **不改任何渲染行为**：纯工程结构 + 文档，`ctest` 判据与四端对拍结果必须与 v4 一致。

---

## 1. 动工前已具备（v4 遗产，勿重复做）

| 能力 | 证据 |
|---|---|
| 库可被 `find_package(asg CONFIG REQUIRED)` 消费（`asg_DIR` / `asg_VERSION` / `asg_SHADER_DIR`） | 试抽探针三关全通；`CHANGELOG.md`「asg 包导出」节 |
| `asg_data_bridge` 包导出（含 `find_dependency(asg, assimp)` + `MAP_IMPORTED_CONFIG` 修法） | 试抽探针 2（走 vcpkg）；「data_bridge 包导出」节 |
| shader 契约资产随库安装到 `share/asg/shaders` | `asg_SHADER_DIR` 暴露 |
| `install` 产物**自包含**（`asg.dll` 运行期依赖随库装） | 同上 |
| `asg_verification/` 已与 `examples/` 分家，且不引用 `${CMAKE_SOURCE_DIR}`（抽取预留） | **D79**；`asg_verification/CMakeLists.txt` |
| 契约已冻结 → 不会天天"改库→装库→编示例" | **D82** |

---

## 2. 剩余前置（来自 backlog，动工前补齐）

| # | 前置项 | 状态 |
|---|---|---|
| 1 | 消费方 CMake 模板必须带 `/utf-8`（否则 asg 头文件里的 UTF-8 CJK 注释可能被解出行连接、吞代码） | ✅ 已写进 `cmake/consumer_template/` + 根 `README.md`（2026-09-14） |
| 2 | DLL 拷贝策略：`$<TARGET_RUNTIME_DLLS:>` **不递归** → 整目录拷 `asg_RUNTIME_DIR` 或自带 vcpkg（否则加载期 `0xC0000135`，无可读报错） | ✅ 已写进模板（同上） |
| 3 | 多配置生成器的未安装配置 → 生成期 `IMPORTED_IMPLIB not set` | ✅ 包配置已修（`MAP_IMPORTED_CONFIG_<配置>` 目标属性）＋ ✅ 模板内已说明（同上） |
| 4 | 各仓自己的 `vcpkg.json`（glfw3 / catch2 / assimp / stb） | ✅ **四仓齐全**：`asg_scene_graph`（C3）/ `asg_data_bridge`（C7）/ `asg_verification`（V5.6.2）/ **`asg_examples`（V5.3.1，2026-10-08）** |
| 5 | `asg_verification/gl_minimal` 直链 DG 四后端 → 需自带 `DILIGENT_INSTALL_DIR` 一类配置 | ✅ **已落地（V5.6.1/2，2026-09-29）**：第 5 仓自带 presets，`DILIGENT_INSTALL_DIR` 走环境变量；独立 configure/build **EXIT=0** ✓ |
| 6 | 搬迁本身（`git subtree split` 或 `git mv`） | ⬜ V5.1~V5.4 |
| 7 | **`asg_deploy_shaders()` 随包导出**——现定义在仓根 `CMakeLists.txt:96`，仅仓内可见，拆仓后 `asg_examples` / `asg_verification` 拿不到 | ✅ **V5.0 已定形态（2026-09-14）**：采纳「**模板内给等价 `add_custom_command` 片段**」——`asg_SHADER_DIR` 已由包配置暴露，**无需改库**；另两案（随包安装 `cmake/asg-deploy.cmake` / 库侧 target 级函数）**记为将来可选**（**§4.2 ①**、V5.0.3） |
| 8 | **运行期资产跨目录相对复制**——`asg_verification/CMakeLists.txt:31` / `examples/CMakeLists.txt:49` 按 `../asg_data_bridge/resource/...` 拷 ToyCar / female02 | ✅ **已收口（2026-10-08，V5.2.4）**：各归消费仓（验证仓自带 `assets/`；示例改用同仓 `box.obj`）⇒ 耦合审计**豁免清零** |
| 9 | **`DILIGENT_INSTALL_DIR` 相对默认值**（`src/CMakeLists.txt:32`）脱离现布局即失效 | ✅ **已落地（V5.1.4，2026-09-24）**：库仓改**显式必填**、不再猜相对布局；伞仓负责给默认值（仓根相邻，见根 `CMakeLists.txt`） |

---

## 3. 里程碑内决策（MD1~MD6；状态截至 2026-09-29）

> 编号为**里程碑内局部编号**（`MD`），与 `decisions.md` 的项目级编号（`D` 开头，编号源见该文件）独立，引用时须注明来源
> （与 `roadmap_v4.md` §3 同规矩）。**拍板前不动工**——**MD1 已于 2026-09-29 拍板**（独立第 5 仓），其余早已可执行。

| # | 决策 | 结论 | 状态 |
|---|---|---|---|
| MD1 | **验证 / 工具目录归属** | ✅ **独立第 5 仓**：`tools/` → **`asg_verification/`**（`decisions.md` **D96**，修订 D80 的「四库」为「五仓」） | ✅ **已拍板（2026-09-29）**。落地两段：**① 本轮** = 决策 + 改名 + `README`/`LICENSE` + 五仓文档同步 + 耦合审计纳入；**② 独立化** = 顶层 `project(asg_verification)` 双形态 + `CMakePresets.json` + `vcpkg.json` + 独立 configure/build 验收（**V5.6**，见 §4.3）。原"影响 V5.3/V5.4 放置与 `gl_minimal` DG 路径配置（§2 前置 5）"的顾虑**随之消解** |
| MD2 | **总集与三仓的连接方式** | 发布态：`FetchContent` + `GIT_TAG <tag>`（不用分支）；开发态：保留 `FETCHCONTENT_SOURCE_DIR_<NAME>` 指向本地源码树 —— 免"改库→装库→编示例"摩擦，须写进总集 CMake 与 README | ✅ 按建议采纳 |
| MD3 | **CI 范围** | Windows + Linux 托管 runner：配置 + 构建 + **单元测试** + **文档断言**（`doc_changelog_length`）；**GPU 门禁（`gpu` 组 / 四端对拍）不上托管 CI**（无 GPU）→ 本地 / 自托管跑，并把"谁在什么环境跑"写进 `docs/verification/README.md` | ✅ **已拍板（2026-09-12）** |
| MD4 | **版本策略** | 三仓各自 semver（`0.1.0` 起）；总集以 **tag pin**；契约变更须同步 bump 库 minor + 更新总集 pin | ✅ 按建议采纳 |
| MD5 | **历史与许可证** | 许可：**MIT，四仓统一**（→ `decisions.md` **D85**）。历史：`git subtree split --prefix=<dir>` **保留提交史**（便于 blame） | 许可 ✅ **已拍板**；切分方式 ⬜ 待确认（建议保史） |
| MD6 | **文档归属** | 随库：`shader_contract.md`、`env_variables.md`、`troubleshooting/gl_backend.md`（后端能力边界属库知识）、`resources/shaders/`；留总集：`decisions/`、`planning/`、`verification/`、`standards/`；`AGENTS.md` 的编码/文档规范部分**复制**到各仓 | ✅ 按建议采纳 |

**各仓边界（MD1 已定 ⇒ 五仓 + 总集）**：

- `asg_scene_graph`：现 `include/` + `src/` + `resources/shaders` + `cmake/` 包模板 + `tests/`；
- `asg_data_bridge`：现 `asg_data_bridge/`（**纯代码**；大资产**不带** —— `resource/` 已于 2026-10-08 迁出，见 V5.2.4）；
- `asg_examples`：现 `examples/`；
- **`asg_verification`**：现 `asg_verification/`（6 个验证 / 基准 / 排障目标 + `gpu` 门禁注册）；**自带 `assets/{ToyCar,female02}`**（**V5.2.4 定案，2026-10-08**：消费仓自带、零跨仓）；
- `asg`（总集）：组装用 CMake + `docs/` + 五仓 FetchContent。
- 命名：**D80「不改名」已被推翻**（2026-09-25 口径校正）—— 现行名 = `asg_scene_graph` / `asg_data_bridge` / `asg_examples`，
  见 `CHANGELOG.md` 的 C2 与 C10~C14（`asg` 包名 / 目标 / 契约 / 配置面 / 数据键全部统一 ✓；**不保留 `pls_*` 兼容** ✓）。
  总集**工作副本目录名** = `asg_project/`（CMake **工程名** `project(asg_engine)` 与目录名无关）；
  **命名口径**（2026-09-29 拍板）见根 `README.md`：**品牌写 `ASG`**（展开 = Agnostic Scene Graph）、
  **代码标识符保持小写 `asg`**、**旧名 `pls` 全局弃用**。

---

## 4. 任务清单（拍板后执行）

### 4.1 总览与依赖

| # | 步骤 | 验收 |
|---|---|---|
| V5.0 | 消费方模板与文档：CMake 模板（`/utf-8` + DLL 策略 + `MAP_IMPORTED_CONFIG` 说明）+ `LICENSE`(MIT) + 各仓 README 骨架 | 模板可被探针工程直接套用；LICENSE 就位 |
| V5.1 | `asg_scene_graph` 独立（目录切分 + ~~`subtree split`~~ + 独立 build / install / 包导出） | ✅ **目录切分 / 独立 configure·build·install / 包导出探针均已通过**（V5.1.2~V5.1.6，V5.1.2 于 **C40** 收尾）；⏸ **`subtree split`（真正的搬迁）随拆仓**（**D98**） |
| V5.2 | `asg_data_bridge` 独立（包导出已具备，补 `vcpkg.json` 与资产策略） | 同上 |
| V5.3 | `asg_examples` 独立（含 V5.0 模板落地） | 示例可独立构建运行 |
| **V5.6** | **`asg_verification` 独立**（2026-09-29 新增 · **MD1 定论**；与 V5.3 并列） | ✅ **「独立可构建」已落地（2026-09-29）**：独立 configure → build **EXIT=0**、注册 31 条 `gpu` 用例；⬜ 遗留 = **V5.6.3 资产归属**（依赖 V5.2.4） |
| V5.4 | 总集成型（~~FetchContent 四仓~~ → **单仓 `add_subdirectory`** + `docs/` + 门禁 + **CI**） | ⏸ **V5.4.1（FetchContent）已暂缓（D98）**；**V5.4.4 CI 仍可做**（单仓 + 私库即可） |
| V5.5 | 发布验收 + 五仓 GitHub 建库 / 推送 / tag | ⏸ **已暂缓（D98）** —— 属"拆仓之后"；远端已建 = **GitHub 私库**（单仓形态） |

```
V5.0（零搬迁，风险最低）
  ↓
V5.1 asg_scene_graph ──┬──> V5.2 asg_data_bridge ──┐
                      ├──> V5.3 asg_examples ─────┤
                      └──> V5.6 asg_verification ──┤   （2026-09-29 新增：MD1 定论）
                                                  └──> V5.4 总集 ──> V5.5 发布
```

> **顺序建议**：V5.0 不依赖任何未决项 → **首个动作从 V5.0 开始**，风险最低。
> **不可逆动作**（`subtree split` / 仓库搬迁）集中在 V5.1 之后：必须**先在临时目录演练**并核对文件树与
> 构建结果，再触碰正式仓。
> **V5.2 / V5.3 / V5.6 彼此无依赖**（都只依赖 V5.1），可并行推进。

---

### 4.2 跨仓断裂点清单（2026-09-12 逐文件读 CMake 后的新发现；**动 V5.1 前先处置**）

> 这些都是**现在能跑、拆仓即断**的隐含耦合——不在 §2 的 6 条前置里（那 6 条是"消费方视角"的坑，
> 这里是"本仓自身结构"的坑）。

| # | 断裂点 | 位置（现状） | 拆仓后后果 | 处置（落到哪一步） |
|---|---|---|---|---|
| ① | **`asg_deploy_shaders()` 只活在仓根 CMake** | `CMakeLists.txt:96-102`（`ASG_SHADER_SOURCE_DIR` 默认值 `:91-94`） | `asg_examples` / `asg_verification` 拆出后**没有这个函数**，shader 部署断（运行期找不到 `shaders/`） | V5.0 定形态（三选一：随包安装 `cmake/asg-deploy.cmake` 并由 `asg-config.cmake` include ／ 模板里给等价 `add_custom_command` 片段 ／ 库侧暴露 target 级函数）→ V5.1 实现 |
| ② | **DG install 路径是"相对本仓"的默认值** | `src/CMakeLists.txt:32-34` = `${CMAKE_CURRENT_LIST_DIR}/../../.github_codes/DiligentEngine/INSTALL` | 独立仓布局不同 → configure 期找不到 DG 头/库 | V5.1：改为**显式必填** + README 文档化；`asg_verification/gl_minimal` 同因（§2 前置 5） |
| ③ | **运行期资产按相对路径跨目录拷** | `asg_verification/CMakeLists.txt:31-35`（ToyCar）／`examples/CMakeLists.txt:49-53`（female02，另 `:36-39` box.obj） | `../asg_data_bridge/resource/...` 不存在 → 对拍场景 / 示例资产缺失 | ✅ **已收口（2026-10-08，V5.2.4）**：资产**各归消费仓**（验证仓 `assets/{ToyCar,female02}`；示例用同仓 `box.obj`）⇒ 零跨仓路径 |
| ④ | **`${PROJECT_SOURCE_DIR}` 语义变了** | `src/CMakeLists.txt:125/273/298`、`asg_data_bridge/CMakeLists.txt:65` | 现写法假定"顶层工程 = 仓根"；独立后 `PROJECT_SOURCE_DIR` 变成各仓根 → 包模板 / 头目录指向错位 | ✅ **已落地（V5.1/V5.2，2026-09-24）**：`asg_scene_graph/cmake/asg-config.cmake.in` 与 `asg_data_bridge/cmake/asg_data_bridge-config.cmake.in` 均**已随各自仓** |
| ⑤ | **门禁与文档断言无仓根聚合点** | `CMakeLists.txt:61-68`（`doc_changelog_length`）+ `CHANGELOG.md` + `cmake/check_changelog.cmake` + `include(CTest)`（`:54`） | 拆仓后断言无处注册、CHANGELOG 归属不明 | V5.4：留总集（MD6）；各仓自建 `enable_testing()` |
| ⑥ | **单一 manifest 装了四类依赖** | `vcpkg.json`（catch2 / glfw3 / assimp / stb） | 各仓拉无关依赖 | ✅ **已落地（2026-10-08）**：四仓各自 `vcpkg.json` 齐备（库：catch2/glfw3/rapidjson/stb；桥：assimp/stb；验证：glfw3/assimp；示例：glfw3/assimp）⇒ 不再互相拖无关依赖 |

---

### 4.3 各步任务清单

#### V5.0 消费方模板与文档（**零搬迁风险；首个动作**）

| # | 任务 | 内容 / 产出 | 依赖 | 验收 |
|---|---|---|---|---|
| V5.0.1 | `LICENSE`(MIT) + 第三方依赖声明 | 四仓统一 MIT（D85）；README 逐项列出 **DiligentEngine / glfw3 / assimp / stb / Catch2** 的许可证与链接方式（**须逐个核对上游 LICENSE 原文，不得凭印象**） | 无 | ✅ **2026-09-24（C6）**：四仓 `LICENSE`（MIT，同一版权行）就位；根 README 依赖表补"链接方式"列；上游原文已复核（Diligent `INSTALL/Licenses/` + vcpkg `share/<port>/copyright` 抽查） |
| V5.0.2 | 消费方 CMake 模板 | 固化三条实测坑：① 必带 `/utf-8`；② DLL **整目录拷** `asg_RUNTIME_DIR`（`$<TARGET_RUNTIME_DLLS:>` **不递归**）；③ `MAP_IMPORTED_CONFIG` 说明。含 `find_package(asg)` + `asg_SHADER_DIR` 部署 | 无 | ✅ **2026-09-14**：落地 `cmake/consumer_template/`，三关复跑全通（configure/build/run）+ 反证（删 DLL ⇒ `0xC0000135`）；见本表下方状态段 |
| V5.0.3 | shader 部署的**对外形态定案** | `asg_deploy_shaders()` 的替代形态（§4.2 ① 三候选选一） | 无 | ✅ **2026-09-14**：采纳「**模板内给等价 `add_custom_command` 片段**」（`asg_SHADER_DIR` 已由包配置暴露，无需改库）；另两案记为将来可选。**2026-10-08 全部落地**：`asg_examples` / `asg_verification` 各自自带等价函数，伞仓那个已删除 |
| V5.0.4 | 四仓 README 骨架 | 各仓"从零 clone → 配置 → 构建 → 跑"最短路径；总集 README 含四仓关系图 | V5.0.2 | ✅ **2026-09-14**：`planning/repo_readmes.md`；**2026-10-08**：四仓 README **全部为真实文件**（§4/§5 已由骨架转为指针，见该文 §6 维护约定） |
| V5.0.5 | 版本策略落地 | 三仓 `project(<name> VERSION 0.1.0)` 写法 + 总集 pin 规则（MD4）；契约变更须 bump 库 minor | 无 | ✅ **2026-09-14**：写进 `repo_readmes.md` §6（MD4）；四仓 `project(... VERSION 0.1.0)` 与 `vcpkg.json` `version-string` 均 **0.1.0** ✓（2026-10-08 复核） |

> **状态（2026-09-14）**：✅ V5.0.1（`LICENSE`(MIT) + **依赖许可逐项核对上游原文**）；✅ V5.0.3（**采纳「模板内给等价片段」**——`asg_SHADER_DIR` 已由包配置暴露，**无需改库**；另两案「随包安装 `cmake/asg-deploy.cmake`」与「库侧 target 级函数」**记为将来可选**）；✅ V5.0.4（`planning/repo_readmes.md`）；✅ V5.0.5（版本策略写入四仓 README 骨架）。
> ✅ **V5.0.2 已完成并验收（2026-09-14 实测）**：模板落地（`cmake/consumer_template/` + `main.cpp` + `README.md`）；**三关复跑全通**——不接 vcpkg、仅 install 产物：configure ✅ / build ✅ / run ✅（`linked OK` + `root children = 1`），运行目录含 `plsd.dll` + `glfw3.dll` + `shaders/`（13 文件）。**反证**：删 `plsd.dll` → 静默无输出、退出码 **`0xC0000135`** ⇒ 「整目录拷贝」非装饰。证据 → `docs/verification/README.md`。
> **V5.0 至此全部完成**（V5.0.1~V5.0.5 皆 ✅）；**未开始** = V5.1~V5.5（含全部不可逆搬迁）。

#### V5.1 `asg_scene_graph` 独立

| # | 任务 | 内容 / 产出 | 依赖 | 验收 |
|---|---|---|---|---|
| V5.1.1 | 跨仓耦合审计（**只读，先行**） | 全仓 CMake 清点 `${PROJECT_SOURCE_DIR}` / `${CMAKE_SOURCE_DIR}` / `../` / `PROJECT_*`（已知清单见 §4.2） | 无 | ✅ **2026-09-24（C4）**：做成 `repo_coupling_audit` 用例（棘轮式允许清单，新增即失败）；并修掉两处真实越权（Diligent 相对默认值、库侧够伞仓工具位）。归属落定（可加"零命中"断言）。**2026-10-08 已达成"零命中"**（豁免清零，见 §2 前置 8） |
| V5.1.2 | 仓内文件清单定稿 | `include/` + `src/` + `resources/shaders/` + `cmake/asg-config.cmake.in` + `tests/` + `vcpkg.json`(glfw3 / catch2 / rapidjson) + `AGENTS.md` 编码约定节 | V5.1.1 | ✅ **2026-10-08（C40）**：**唯一缺口（`AGENTS.md` 编码约定节）已随仓** ⇒ 新增 `asg_scene_graph/AGENTS.md`（编码规范 + 本仓特殊约定 + 构建/门禁/校验器开关 + 提交与判据纪律；**总集内以根 `AGENTS.md` 为真源、拆仓后即该仓真源**，库仓 `README.md` 已互指）。此前：2026-09-24（C3）除该节外全部就位 |
| V5.1.3 | `subtree split` **临时目录演练** | 演练 + 核对文件树 + 演练产物能 configure / build | V5.1.2 | ✅ **2026-09-24（C3b）**：分支 `c3bb17c`，树内顶层 = V5.1.2 清单（无夹带）；导出到**另一路径**后 configure / build 成功 |
| V5.1.4 | 独立顶层 CMake | `project(asg_scene_graph VERSION 0.1.0)`；`DILIGENT_INSTALL_DIR` 改**显式必填**（停用相对默认值）；自建 `include(CTest)` / `enable_testing()`；shader 部署等价入口（包侧 `asg_SHADER_DIR` + 模板片段；伞仓内侧为 `asg_deploy_shaders`） | V5.1.3、V5.0.3 | ✅ **2026-09-24（C3）**：独立仓 configure / build / install 成功 |
| V5.1.5 | install / 包导出复验 | 独立 `install` → 干净探针 `find_package(asg)` 编译 / 链接 / 运行三关 | V5.1.4 | ✅ **2026-09-24（C3）**：探针 `EXIT=0`（并抓到/修掉两个导出缺陷：C++20 属性、`find_dependency(RapidJSON)`） |
| V5.1.6 | 单元测试独立跑通 | `ctest -LE gpu`（`asg_tests` 按归属） | V5.1.4 | ✅ **2026-09-24（C3b）**：独立仓 `ctest -C Debug -LE gpu` ⇒ **10/10**（6 external + 4 单测；**当时口径** —— 现为 **13/13** = 8 external + 5 单测）；顺带修掉独立树 DLL 落点缺陷 |

#### V5.2 `asg_data_bridge` 独立

| # | 任务 | 内容 / 产出 | 依赖 | 验收 |
|---|---|---|---|---|
| V5.2.1 | 包配置模板**随仓** | `cmake/asg_data_bridge-config.cmake.in` 搬进本仓（现经 `${PROJECT_SOURCE_DIR}` 指仓根，§4.2 ④） | V5.1.5 | ✅ **2026-10-08 复核**：模板**已随仓**（`asg_data_bridge/cmake/`，见其 README 内容节）；独立 configure 无路径错位（C7 实测） |
| V5.2.2 | 自己的 `vcpkg.json` | assimp + stb（去掉 catch2 / glfw3） | V5.1.5 | ✅ **2026-09-25（C7）**：manifest 安装通过（`vcpkg install - done`）；并补顶层 `project()` / C++20 / `/utf-8` 与 `if(NOT TARGET asg::scenegraph) find_package(asg)` **双形态**⇒ 独立 build 产出 `asg_data_bridge.lib` ✓ |
| V5.2.3 | 与 `asg_scene_graph` 的连接 | 开发态 `FETCHCONTENT_SOURCE_DIR_*` / 发布态 `find_package(asg)`（MD2、MD4） | V5.2.1 | ✅ **2026-10-08**：**两种模式各跑通一次** —— 发布态（`CMAKE_PREFIX_PATH`=install 前缀）与开发态（`FETCHCONTENT_SOURCE_DIR_ASG`=库仓源码树）**均 configure+build EXIT=0**（开发态从源码编出 `asgd.dll`）。开发态需 vcpkg feature **`dev-library-from-source`**（宿主 manifest 覆盖库仓依赖）+ `DILIGENT_INSTALL_DIR` |
| V5.2.4 | **资产归属定案** | `resource/model/`（`gltf/ToyCar` 5.56 MB、`obj/female02` 0.7 MB；`test_2quad` **已不存在**）去留：大资产**不进库仓**；拆仓后 `../asg_data_bridge/resource/...` 复制路径的替代（§4.2 ③） | — | ✅ **口径已定（2026-09-29，`decisions.md` D97）**：默认资产 = **ToyCar**（CC0、三通道全齐、4 扩展储备）；高细节（DamagedHelmet 2048²）**不进仓**、走**可选外部档**；资产缺失 ⇒ **跳过 + 打印原因**（实测 31 ↔ 26）。✅ **已收口（2026-10-08）**：**物理位置 = 消费仓自带** —— `asg_verification/assets/{ToyCar,female02}`；**female02 许可声明已补**（`assets/female02/LICENSE.md`）；示例侧弃用 female02、改用同仓 `box.obj` ⇒ 耦合审计**豁免清零（命中 0）** |
| V5.2.5 | 包导出探针复跑 | 试抽探针 2（含 `MAP_IMPORTED_CONFIG` 那条坑） | V5.2.4 | ✅ **2026-10-08**：探针 2（照 `consumer_template`）**三关全通** —— configure / build / **run `PROBE OK`**，`write_png` **落盘 PNG（84 B）** ✓；**坑③回归**：显式 `CMAKE_CONFIGURATION_TYPES=Debug;MinSizeRel;RelWithDebInfo`（仅安装 Debug）⇒ Configuring/Generating done ✓ |

> **状态（2026-10-08）**：**V5.2 全部完成**（V5.2.1~V5.2.5 皆 ✅）。桥仓现支持**三种连接**：总集 `add_subdirectory` /
> 发布态 `find_package`（安装产物）/ **开发态** `FETCHCONTENT_SOURCE_DIR_ASG`（本地源码树；需 vcpkg feature
> `dev-library-from-source` 提供库仓依赖 + `DILIGENT_INSTALL_DIR`）。⚠️ 开发态的远端 URL 仍是**占位**
> （五仓建库 = V5.5.2 后替换）。

#### V5.3 `asg_examples` 独立

| # | 任务 | 内容 / 产出 | 依赖 | 验收 |
|---|---|---|---|---|
| V5.3.1 | 按 V5.0 模板接入 | `find_package`（或 FetchContent）取 asg / asg_data_bridge；`/utf-8` + DLL 整目录拷 + `asg_SHADER_DIR` 部署 | V5.1.5、V5.0.2 | ✅ **2026-10-08**：**双形态**（总集 `add_subdirectory` / 独立 `find_package`）+ 自带 `CMakePresets.json` / `vcpkg.json`；**两条路径都实跑** —— 总集 build 四 exe ✓、独立 configure/build **EXIT=0** ✓ |
| V5.3.2 | 演示资产就位 | `viewer` / `checker_texture` / `data_bridge_demo`（`box.obj` 随仓）/ `model_viewer`（**默认改用同仓 `box.obj`** —— V5.2.4 定案已弃用 female02；复杂模型走命令行） | V5.2.4 | ✅ **2026-10-08**：资产**随本仓**（`box.obj` 两处部署）、**零跨仓路径**；独立运行目录实测含 `shaders/`(14) + 资产 ✓ |
| V5.3.3 | 四演示独立构建运行 | 四后端 `-m` **手工抽验**（**不作为托管 CI 项**，MD3） | V5.3.2 | ✅ **收口（2026-10-09，用户本人人眼抽验）**：`viewer` 四后端（d3d11/d3d12/gl/vk）**起窗存活 + 画面正确** ✓；`checker_texture` 四后端 ✓；`model_viewer`（含 `-q` 四端同屏联动）✓；`data_bridge_demo`（控制台，无需 GPU）输出场景树 + `total geometries` 后正常退出 ✓。**结论：无异常**。唯一观感项 = **`checker_texture` 贴近时偏糊** ⇒ **已定性为预期，非缺陷**（`make_checker_image(256, 32)` 的 256² 贴图 + `Sampler` 默认 `mag_filter = Linear` ⇒ 每格 32 texel 放大到 100+ 屏幕像素，bilinear 只对 2×2 加权、无细节可还原；改 `Nearest` 会变块状。缩小侧有**全 mip 链**（`build_mip_chain_rgba8`）⇒ 远看不闪）。⚠️ 运行须知：示例默认资产按 **CWD** 解析 ⇒ 须在 exe 目录下运行（README 已注明） |

#### V5.6 `asg_verification` 独立（2026-09-29 新增 · MD1 定论）

> **前身 = `tools/`**（D79 时期"随库留在本仓"）；**MD1 定论 = 独立第 5 仓**（`decisions.md` **D96**）。
> **第一段已完成（2026-09-29）**：目录改名 + `README`/`LICENSE` + 五仓文档同步 + 耦合审计纳入；
> 下表是**第二段：独立化**。

| # | 任务 | 内容 / 产出 | 依赖 | 验收 |
|---|---|---|---|---|
| V5.6.1 | 顶层 CMake **双形态** | `project(asg_verification VERSION 0.1.0)`；`if(NOT TARGET asg::scenegraph) find_package(asg)`（照 `asg_data_bridge` 的双形态）；`asg_deploy_shaders()` 的替代（**V5.0.3** 形态：`ASG_SHADER_SOURCE_DIR` / `asg_SHADER_DIR` 的等价物） | V5.1.5、V5.0.3 | ✅ **2026-09-29**：两条路径均实测 —— 伞仓 `add_subdirectory` 构建 **EXIT=0**；独立 `-S` configure **10.6s → build EXIT=0**（6 目标全产出）|
| V5.6.2 | 自带 presets / `vcpkg.json` | `CMakePresets.json`（`VCPKG_ROOT` / `ASG_PREFIX_PATH` / `DILIGENT_INSTALL_DIR` 走环境变量）+ `vcpkg.json`（`glfw3` + `assimp` —— 后者因桥仓包配置 `find_dependency` 它） | V5.6.1 | ✅ **2026-09-29**：按 presets 独立 configure 成功；`find_package(asg)` / `find_package(asg_data_bridge)` 均命中 install 前缀 |
| V5.6.3 | 资产策略落地 | `ToyCar` / `female02` 现按 `../asg_data_bridge/resource/...` 相对拷（§4.2 ③）⇒ 按 **V5.2.4** 定案改为路径变量 / 消费侧提供 | V5.2.4 | ✅ **大体落地（2026-09-29，D97）**：`ASG_VERIFICATION_ASSET_DIR`（可覆盖）+ **缺失即跳过并打印原因**（覆盖**全部 5 条**依赖资产的用例：ToyCar 部署 / `gpu_t1mr` / `gpu_rg_toycar_t0,t4` / `gpu_blob_criterion` / `gpu_uv_tiled`；实测 31 ↔ **26**）+ **高细节外部档** `ASG_VERIFICATION_HIFI_MODEL`（实测 +1 ⇒ **27**）。✅ **已收口（2026-10-08，V5.2.4）**：物理位置 = **本仓 `assets/`**（`ToyCar` + `female02`，含许可声明）；默认值 = `${CMAKE_CURRENT_SOURCE_DIR}/assets`；实跑 5 条依赖资产用例 **5/5 Passed** |
| V5.6.4 | 独立构建 / 测试验收 | 独立 `configure` + `build` + `ctest -N` 注册核对；**`gpu` 组仍在总集跑**（MD3：GPU 不进托管 CI） | V5.6.1~V5.6.3 | ✅ **2026-09-29**：独立仓注册 **31** 条 `gpu` 用例、运行目录含 `shaders/`（20 = 契约 18 + fixtures 2）与 `ToyCar/`；**总集回归** 非 GPU **14/14** + GPU 组 **31** 条不变 |
| V5.6.5 | 文档与包边界收口 | `README.md`（角色 / 跑法 / **独立构建** / 门禁注册 / 依赖）/ `LICENSE`（MIT，五仓同一版权行）/ `repo_readmes.md` 骨架 / 耦合审计扫描面 | V5.6.4 | ✅ **2026-09-29**（骨架节 + 审计扫描面已在 C21 落地；本节补「独立构建」）|

---

#### V5.4 总集成型

| # | 任务 | 内容 / 产出 | 依赖 | 验收 |
|---|---|---|---|---|
| V5.4.1 | 总集 CMake | FetchContent **四仓**（`asg_scene_graph` / `asg_data_bridge` / `asg_examples` / `asg_verification`）：发布态 `GIT_TAG <tag>`（**不用分支**）/ 开发态 `FETCHCONTENT_SOURCE_DIR_*`（MD2） | V5.1~V5.3、V5.6 | 一条命令 configure / build 拉起四仓 |
| V5.4.2 | `docs/` 留总集 + 链接修订 | MD6 归属；搬迁后全量查 docs 链接（**可加"零悬空"断言**，同 `doc_changelog_length` 的做法） | V5.4.1 | ✅ **2026-09-28（C15）**：做成 `doc_links` 用例（`cmake/check_doc_links.cmake`）；45 活文档 / 21 相对链接 / **悬空 0** ✓（排除历史面：`archive/`、`roadmap_v4.md`、`CHANGELOG.md`） |
| V5.4.3 | 门禁归位 | `asg_verification/` 门禁注册（**MD1 已定**，详见 **V5.6**）+ `doc_changelog_length` + `gpu` 组注册 + `gl_minimal` 的 DG 路径配置（§2 前置 5） | V5.6 | ✅ **总集侧已完成**（2026-10-08 复核：`asg_verification` 门禁注册 **31** 条 = V5.6；`doc_changelog_length` / `doc_links` / `repo_coupling_audit` / `asset_tracking_audit` 均已注册并绿；`gl_minimal` DG 路径随 V5.6 落定）；⏸ **「按仓门禁分配」随拆仓**（D98） |
| V5.4.4 | CI（MD3） | GitHub Actions：Win + Linux 托管 runner → 配置 + 构建 + **单元测试** + 文档断言；**GPU 组不上托管 CI**（无 GPU） | V5.4.3 | ⏸ **暂缓（2026-10-08，用户拍板 → `decisions.md` D99）**；**触发条件 = Diligent 进入 vcpkg**（DG 一旦可用 `vcpkg install` 即得，CI 退化为「一行依赖 + 一个 workflow」）。**成本已拆清**（唯一贵的是 DG 产物）+ **重启前置已备**（私库 D98 / presets env 化 C36）⇒ 完整方案与两条路线见 `decisions/backlog.md` 2026-10-08「CI 方案」条 |
| V5.4.5 | 验证口径公示 | `verification/README.md` 写明"哪类门禁在什么环境跑、谁跑"（**不假装已覆盖**） | V5.4.4 | 🟡 **口径已立**（2026-10-08）：见 `docs/verification/README.md` **§6**（两条硬约束 + "非 GPU 组 = **16** 条"对照基准）；⏸ **"待 CI 落地后复核"随 V5.4.4 暂缓**（D99）—— §6 已按"现阶段全部本机跑"的实况写明，故**当前即准确** |

#### V5.5 发布验收

| # | 任务 | 内容 / 产出 | 依赖 | 验收 |
|---|---|---|---|---|
| V5.5.1 | §5 五条逐条复核 | — | V5.4 | 五条全绿（含"行为不变"：四端对拍与 v4 一致） |
| V5.5.2 | 五仓建库 / 推送 / tag | GitHub 建 `asg` / `asg_scene_graph` / `asg_examples` / `asg_data_bridge` / **`asg_verification`**；`v0.1.0` tag | V5.5.1 | 五仓可 clone、tag 可取 |
| V5.5.3 | **陌生人判据实测** | 全新目录、仅凭 README 从零 clone → 跑起示例 | V5.5.2 | 成功（= 把"试抽探针"变成对外承诺） |
| V5.5.4 | 回写收口 | `CHANGELOG.md`（每步 ≤30 行，D84）+ 本文状态列 + `docs/README.md` 地图 | V5.5.3 | `ctest` 全绿、文档零悬空 |

---

### 4.4 每步回写要求（沿用 v4 纪律）

- 每完成一步 → 更新本文状态列 + `CHANGELOG.md`（**≤30 行**，`doc_changelog_length` 会拦）+ `docs/README.md`（文档增删时）；
- 结论尽量固化为**会主动报警的断言**（样板：`doc_changelog_length`、`gpu_dgarrays_*`）；
- 数据与判据写进 `docs/`，不留在对话里。

---

## 5. 验收口径（拟）

1. 五仓各自 `configure && build` 通过（Windows + Linux）；
2. 总集一条命令拉起四仓，`ctest` 通过（含 `doc_changelog_length`；`gpu` 组按环境可用性跳过并**打印跳过原因**）；
3. **陌生人判据**：不看不问，仅凭 README 从零 clone 到跑起示例成功（= 把 v4 的"试抽探针"变成对外承诺）；
4. **行为不变**：四端对拍结果与 v4 一致（本地跑 `scene_diff`）；文档链接零悬空；
5. 无新增 lint / 构建无 `error`。

---

## 6. 风险与缓解

| 风险 | 缓解 |
|---|---|
| 跨仓改动摩擦（改契约动两仓） | 契约已冻结（D82）＋ MD2 的开发态 `FETCHCONTENT_SOURCE_DIR_*` |
| 托管 CI 无 GPU → GPU 门禁无自动化 | MD3 已明确"本地 / 自托管跑"，并写入 `verification/README.md`（**不假装已覆盖**） |
| 历史切分**一次性不可逆** | 先在临时目录演练切分 → 核对文件树与构建 → 再推远端（§4 注） |
| 资产体积（`resource/` 总计 6.27 MB；ToyCar 单项 **5.56 MB**） | ✅ **已定案（V5.2.4，2026-10-08）**：大资产**不进库仓**（桥仓回归纯代码）；`ToyCar` + `female02` **随验证仓** `asg_verification/assets/`（消费仓自带、零跨仓） |
| **子仓独立构建能力无人使用会腐烂**（**单仓管理**下总集门禁**保护不到**它） | 缓解：**release 前各仓独立 `configure` 低频复验**（`decisions.md` **D98**）；跨仓越界仍由 `repo_coupling_audit` 守住 |
| 拆分后文档出现悬空链接 | 每次搬迁后全量检查 docs 链接（**可加断言**，同 `doc_changelog_length` 的做法） |

---

## 7. 引用

`decisions.md` **D79** / **D80** / **D82** / **D85** / **D96**（第 5 仓）；`decisions/backlog.md` 2026-09-11 条；
`planning/roadmap_v4.md`（已收官）；`CHANGELOG.md` 两条包导出节；`verification/README.md`。

---

## 8. 交接说明（供下一次会话直接开工）

**开工前必读**：本文件 §1~§5 ｜ `decisions/backlog.md` 2026-09-11「试抽探明」条（剩余前置的
由来与三条实测坑）｜ `decisions.md` **D79 / D80 / D82 / D85 / D96** ｜ `docs/verification/README.md` §4
（对拍怎么跑）。

**当前仓库状态（2026-10-08）**：**单仓，且已定为长期形态** —— G5 拆仓**暂缓**（`decisions.md` **D98**：
单仓管理、**不上 `FetchContent`**、不建五仓远端；**重启条件** = 第一个外部消费者 / 第二个长期协作者 /
需库仓独立发行）。远端 = **GitHub 私库**。v4 已收官；`CHANGELOG.md` 按 D84 精简（每步 ≤30 行，
**`doc_changelog_length`** 会拦）；五个仓以**目录**形态共存，**四仓均可独立构建**（库仓 / 桥仓 / 示例仓 /
验证仓）；**验证 / 工具目录已由 `tools/` 改名为 `asg_verification/`**（MD1 定论 = 独立第 5 仓，
`decisions.md` **D96**），与 `examples/` 早已分家（D79）。

**决策状态一眼清单**

- ✅ 已定：MD3（CI 范围）、MD5 的许可（**MIT**，D85）、MD2 / MD4 / MD6（按建议采纳）、
  **MD1（`asg_verification` = 独立第 5 仓 —— D96，2026-09-29）**、**D98（G5 拆仓暂缓 = 单仓管理，2026-10-08）**；
- ✅ 已完成（截至 2026-10-08）：V5.0（全部）、**V5.1**（库仓独立）、**V5.2**（桥仓独立，含 **V5.2.4** 资产定案）、
  **V5.3**（示例仓独立）、V5.4.2（`doc_links`）、**V5.6**（第 5 仓独立 + 资产随仓）；
- ⏸ 已暂缓（**D98**）：V5.4.1（`FetchContent` 总集）、V5.4.3 的按仓门禁分配、V5.5（建库 / tag / 陌生人判据）；
- ⏸ 已暂缓（**D99**）：**V5.4.4 CI** —— 触发条件 = **Diligent 进入 vcpkg**；V5.4.5 的"待 CI 复核"随其挂起；
- ⬜ 可做（**不依赖拆仓与 CI**）：**质量 / 能力线** —— ✅ **可见性剪枝已落地（机制 C42 + glTF 落盘
  `KHR_node_visibility` C43，含官方校验器门禁；DAG 导出口径同步收口）**；余下：半透明、多线程资源上行、
  MSAA、实例化 / 阴影 / 天空盒；Trackball 手感微调；`io::IoOptions` 空字段收拾（半天小事）。

**下一步（2026-10-09）**：✅ **v5 的活跃剩余 = 0** —— `V5.3.3` 人眼抽验已收口（本步）。**v5 转入"只剩挂起项"状态**：
⏸ 随 **D98**（拆仓 / 发布）、⏸ 随 **D99**（CI，触发 = Diligent 进 vcpkg）；**G3 / G4 / `io`·`nodes` 真迁移
已于 2026-10-09 移交 v6**（未排期）。**质量 / 能力线与上述未开工目标的执行都已在 v6** ⇒ `roadmap_v6.md`
（`decisions.md` **D100**）。
CI 已暂缓（**D99**，成本拆解与两条路线见 `decisions/backlog.md` 2026-10-08「CI 方案」条），
**故主线转为质量 / 能力线**（上一条 bullet）。

**⚠️ 暂缓期间的必做项**：各仓独立 `configure` **低频复验**（release 前一次）—— 单仓门禁**保护不到**独立构建路径。

**拆仓重启待办（登记，免得将来漏）**：① 子仓**根配置**（`.gitignore` / `.gitattributes` / `.clang-format` /
`.editorconfig`，现只在总集）；② `.gitignore` 规则**按仓重写** —— 现有豁免与反忽略链带**总集前缀**
（`!/asg_scene_graph/.tools/gltf_validator/README.md`、`!asg_verification/assets/**/*.obj`、
`!asg_examples/**/*.obj`），**抄错即在示例仓复现 C35 的「`box.obj` 从未入库」事故**；③ 门禁**随仓**
（`asset_tracking_audit` 等现只在总集注册）；④ **随库文档指针**（库仓约 20+ 处引用总集 `docs/`，见 C36）。

**归档到下个里程碑（v6 候选）—— 配置 / Options 机制**：**各功能自带配置块**（不设胖基类）+
**链式继承与覆盖**（子层未设则上溯父层 ⇒ 优先级链即链的深度）+ 对象侧统一入口
（`apply_options` / `capture_options`）。设计形态已定，见 `decisions/backlog.md`
**2026-10-08「复访」** 条（含**三条待拍板点**：机制名 / 键方案 / 存储）与 2026-09-08「资产格式与工程配置化方向」**B 条**。
**v5 不做**（用户 2026-10-08 拍板：「不着急，归档到下个里程碑去做」）。
✅ **2026-10-09 已登记 v6** ⇒ `roadmap_v6.md` **§B.3 的 `V6.16`**（连带 `V6.15` 的 `io::IoOptions` 空字段 = 同一处机制）。

**纪律提醒（沿用 v4 教训）**：数据与判据写入 `docs/`（`CHANGELOG` 每步 ≤30 行）；结论尽量固化为
**会主动报警的断言**（样板：`doc_changelog_length`、`gpu_dgarrays_*`）；不可逆动作先演练再执行。
