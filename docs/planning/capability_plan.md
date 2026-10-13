# ASG 能力计划（A：计划清单 · 1/2/3 期）/ ASG Capability Plan

> **本文件定位（先读这段）**：本文件是 **「A · 计划」**——只回答"**接下来做哪些能力、分几期**"。
> **不承载现状事实，不重复结论**，以免与下面这些权威源双维护、必然漂移。
>
> **「B · 现状」的权威源（一律以它们为准）**：
>
> | 权威源 | 回答什么 |
> |---|---|
> | `audit/<域>/`（现有 `audit/core/`：`core_mapping.md` + `core_different.md` + `core_todo_list.md` + `core_test.md`） | **VSG ↔ asg 逐项对照**（图例 `✅` 完整对应 / `🟡` 形态差异 / `➖` 无对应（有意）/ `❌` 缺失）+ 待办 P0/P1/P2；**规程见 `audit/core/README.md`** |
> | `reference/vsg_migration/01~16_*_mapping.md`（9 个域档） | 各域 VSG 差异档案（**2026-09-07 起冻结**：只记差异，**不维护当前状态**） |
> | `troubleshooting/gl_backend.md` §2/§8.x/§9 | **GL 端能力边界**与已排除路线（含 §8.10 GL 不应用 CullMode 等） |
> | `verification/`（`README.md` + 4 个数据文件） | 实测证据（对拍 / 性能 / uniform 成本 / DG 资源数组） |
> | `CHANGELOG.md`（各节「边界」「明确不做」）、`decisions.md`（项目级总账）、`decisions/backlog.md` | 交付事实 / 取舍理由 / **"不做（有理由）"** |
>
> **基线锚**：VSG **1.1.16**（本地 `VulkanSceneGraph`）｜Diligent master **`bf9b8ae`**｜计划快照 **2026-09-14**

---

## 0. 编制规则

### 0.1 行 = 能力项，用「可观测行为」命名

行**不得**用内部机制名（如「StateGroup」「槽位通道」），必须写成**可观测的行为**，判据是：**能否落到一个「有 / 没有 / 不做」的判定**上。例：不写"StateGroup"，写"逐节点级状态覆盖：同一组内不同材质/剔除的网格共存且四端画面一致"。

### 0.2 参照来源必须可追溯（三源 + 一判据）

| 参照层 | 回答 | 版本锚 |
|---|---|---|
| ① **VSG**（形态） | 该长什么样、叫什么 | VSG **1.1.16**（可穷举、可复核） |
| ② **Diligent**（可行性） | 四端能不能做、代价多少 | DG **`bf9b8ae`** |
| ③ **原生 API**（语义） | DG 不足时的语义真相 | 仅在 ② 不足时启用 |
| **判据** | **该不该进库**：去掉它，消费者会不会被迫 fork 库或复制库内部代码？ | — |

**追溯不到来源的项不进正式表** → 进 §5「候选 / 待定」。**不拿产品（UE / Unity / Filament）当标尺**——只借其**格式**，不借**内容**。

### 0.3 期口径（= `roadmap_v5.md` 五目标）

| 期 | 含盖目标 | 出口判据（**必须可机器验证**） |
|---|---|---|
| **一期** | **G1 + G2** | ① 能力计划与域审计资产落盘；② PBR **四端对拍 PASS**；③ `io`/`nodes` 迁移**族审计闭环**（`audit/` 回填） |
| **二期** | **G3** | ① View 挂载 + **ImGui** + **Qt5** 示例可独立运行；② 窗口缩放两项缺陷修复有**反证**；③ 四端可见性按探针结论**如实标注** |
| **三期** | **G4 + G5** | ① GIS / 模型查看器 / LLM Agent 三份规划各含**触发条件**；② **五仓（+ 总集）可 clone + 一条命令拉起 + 陌生人判据实测通过** —— ⏸ **G5 暂缓（`D98`，单仓管理）**，判据随之挂起 |

#### 0.3.1 里程碑映射（2026-10-09 对齐 —— `decisions.md` **D100** / `roadmap_v6.md`）

⚠️ **本文件的"期"不是里程碑编号**。v5 已**条件收官**（2026-10-09，活跃剩余 0）⇒ 各期的**执行落点**如下：

| 本文件"期" | 原归属 | **现行落点** | 排期 |
|---|---|---|---|
| **一期**（G1 + G2） | `roadmap_v5.md` G1 / G2 | ✅ 已完成部分见 `CHANGELOG.md`；**剩余能力项 = `roadmap_v6.md` §B.1~B.3**（V6.1 起）；**`io`·`nodes` 真迁移 = 同文件 §B.4** | **已排**（v6 首批）/ 真迁移未排期 |
| **二期**（G3） | `roadmap_v5.md` G3 | **`roadmap_v6.md` §B.4**（2026-10-09 移交） | **未排期**（前置 = 探针 `P-a`） |
| **三期**（G4 + G5） | `roadmap_v5.md` G4 / G5 | **G4 → `roadmap_v6.md` §B.4**（未排期）；**G5 → 仍挂 v5 且 ⏸ 暂缓（`D98`）**，执行原案 = `roadmap_v5.md` §0~§8 | 未排期 / **触发式** |

⇒ 因此"一期做完了吗"这个问法应换成："**一期里尚未实现的项**（`roadmap_v6.md` §B.1~B.3 + §B.4 的真迁移）做到哪了"。

### 0.4 完成度怎么读（**本文件不报完成度**）

- 逐项状态：读 `audit/<域>/` 的图例 + `core_todo_list.md` 的 P0/P1/P2 分档；
- 聚合口径：**计数，不用百分比**——`必做项 N：✅ x / 🟡 y / ❌ z / 🔬 待实测 w`；**`➖ 不做` 与 `⏸ 待触发` 不进分母**（边界不是欠账）；
- 每项须有**证据指针**（断言 > 文档 > 代码），**无证据不得标 `✅`**；快照须带**日期 + commit**。

### 0.5 本表的「状态权威源」列

该列是**将来回填完成度证据的位置**（`audit/nodes/nodes_mapping.md` 表示"证据将落在这里"），**不是状态本身**。

---

## 1. 一期 —— 基座可独立消费（G1 + G2）

### 1.1 基础设施（core / maths）

| 能力项（可观测行为） | 参照来源 | 状态权威源 |
|---|---|---|
| 对象模型 / 侵入式引用计数 / 访问者 / 内存池 / 数学与包围体（AABB·Sphere）——**加固与缺口收口** | ① VSG `vsg/core/*`、`vsg/maths/*` | `audit/core/`（现行，唯一有审计工作区的域） |
| 对象**指针安全**：缓存/索引不持裸指针（防对象销毁后悬垂） | ③ 原生语义 | `→ audit/core/` + `backlog.md` 2026-09-12 P1 第 5 项 |
| 能力计划与域审计规程（本文件 + `audit/<域>/` 四件套） | 判据 | 本文件；`audit/core/README.md`（规程样板） |

### 1.2 场景图（nodes）

| 能力项（可观测行为） | 参照来源 | 状态权威源 |
|---|---|---|
| 变换族补全：绝对变换 / 坐标系（层级变换已具备） | ① VSG `AbsoluteTransform` / `CoordinateFrame` | `audit/nodes/nodes_mapping.md`（待建） |
| 条件可见性切换（同一棵树按开关显示不同子树） | ① VSG `Switch` | `audit/nodes/nodes_mapping.md` |
| **可见性剪枝（机制 + 落盘）**：节点带 mask，遍历前剪整棵子树；同一棵树可同时喂主视图 / 阴影视图 / 拾取视图 | ① VSG `Mask` + visitor 携带 mask（asg 把判定收在 `Inherit::accept` 单点）；③ `asg::Mask` | **✅ 已落地（C42 机制 / C43 落盘）**：`Node::mask` + `Visitor::traversal_mask` / `override_mask`；glTF 侧 `KHR_node_visibility`（写出 + 读入 + **官方校验器** `gltf_external_validate_visibility`）；判据 `tests/nodes/node_mask_test.cpp` + `tests/io/gltf_test.cpp`。⚠️ 位通道（多视图并行）不落盘（glTF 无落点）⇒ `target_format_mapping.md` §2.3 |
| 节点级显式剔除组 / 感兴趣区域（**声明式机制**，非自动策略） | ① VSG `CullGroup` / `CullNode` / `RegionOfInterest` | `audit/nodes/nodes_mapping.md` |
| LOD（按屏幕占比/距离选子节点；morph 另行评估） | ① VSG `LOD` | `audit/nodes/nodes_mapping.md` |
| 合并/批组几何（同材质多网格一次提交） | ① VSG `QuadGroup` / `Bin` | `audit/nodes/nodes_mapping.md` |
| 几何表达评估：独立顶点/索引绘制与现有 `Geometry` 分离数组的**并存或收敛** | ① VSG `VertexDraw` / `VertexIndexDraw` | `audit/nodes/nodes_mapping.md` |

### 1.3 状态与材质（state）

| 能力项（可观测行为） | 参照来源 | 状态权威源 |
|---|---|---|
| **PBR 材质**：glTF `metallicRoughness`（baseColor / metallic / roughness / normal / occlusion / emissive 贴图 + 对应 factor），**四端一致** | ① VSG `Material`（VSG 无 PBR，取形态）；客观标准 = **glTF 2.0 规范**；② DG 可行性 | ✅ **六项全落地**：base color / emissive（+ `KHR_materials_emissive_strength` C52）/ MR（C8·真贴图档 `gpu_t1mr`）/**occlusion（C60）**/**normal（C62）**；切线 `TANGENT` 明确不做（TBN 取屏幕导数，`planning/normal_ao.md`）。权威源 = `audit/state/state_mapping.md` + `verification/backends_diff.md` |
| **半透明**：alpha 混合可见 + 透明队列排序；与双面/剔除的相互影响 | ✅ **已落地（2026-10-09 C50 + 2026-10-10 C51）** —— MASK（`alphaMode=MASK` / `alphaCutoff`，PS `clip`；GL 折入 `ATTRIB10`，**不新增 PSO 维度**）+ BLEND（PS 输出真 alpha + **PSO `BlendDesc` 维度**（开混合 + 关深度写）+ 透明队列排序 + GL 折入扩到 float3）。⚠️ **与原表述的两处偏差**：① 排序键**由库内自算**（当前 View 的相机距离），不是"由消费方提供"——消费方未提该诉求、`View` 已够（`planning/alpha_blending.md` §5 `A2` 选 ③）；② **双面透明两次绘制仍是边界**（未做） | ① VSG `DepthSorted` + 渲染队列；③ 原生语义 | `audit/state/`（缺口与成本分岔）+ `backlog.md` 2026-09-12 P1 第 4 项 + `planning/alpha_blending.md` |
| **灯光可放置**：灯的位置/朝向由所在节点决定（而非全局常量），用户可把灯挂到场景任意处 | ① VSG `lighting/Light`（`Inherit<Node, Light>`，由 RecordTraversal 收集）；③ 原生语义 | **已落地** → `decisions.md` **D88** + `verification/README.md`（`gpu_lights_ab`） |
| 光照扩展：点/聚光灯、多光源（**✅ 已落地：环境 + 平行 / 点 / 聚光，各类型多盏**，走 `LightArray` cbuffer —— `decisions.md` **D87**；旧表述"每类型仅取最后一盏"已作废） | ① VSG `lighting/PointLight` / `lighting/SpotLight` + `DirectionalLight::angleSubtended`；客观标准 = 前向光照常规 | `→ audit/state/` + `backlog.md` 2026-09-14 |
| 材质参数带宽**先算后做**：GL 端折入成本（实测 1 个 per-draw 标量 = +16B/顶点） | ② 实测 | `verification/uniform_cost.md` |

### 1.4 io / 序列化 / 资产

| 能力项（可观测行为） | 参照来源 | 状态权威源 |
|---|---|---|
| **域真迁移（按 MD7）**：`io` / `nodes` 逐族判定「必搬 / 可缓」+ 逐族审计 | ① VSG `vsg/io/*`（26 .h + 24 .cpp）② 可行性 | `reference/vsg_migration/08_io_mapping.md`（冻结）+ `→ audit/io/`（待建） |
| JSON 读写（配置与元数据的通用载体） | ① VSG `json.h` / `JSONParser.h`；③ D12（对齐 glTF/json 化） | `→ audit/io/` + `backlog.md` 2026-09-08 B 项 |
| 内存流 / 逐行读 / 文本读写 | ① VSG `mem_stream.h` / `read_line.h` / `txt.h` | `→ audit/io/` |
| 异步分页加载（不阻塞主循环的资产上行） | ① VSG `DatabasePager.h`；② DG 上行约束 | `→ audit/io/`（与三期分页瓦片共用机制）；⚠️ **能力前置 = `V6.3`（上行通道）** —— 其 `P0` 探针已实测（`verification/upload_probe.md`，`C76`） |
| 瓦片机制（切片/索引/合并） | ① VSG `tile.h` | `→ audit/io/` |
| glTF 资产**读写两侧**对齐（**✅ 两侧均已落地**：写出 `{Compat, External/Embedded/Binary}` + `{Native, External/Binary}`（2.1）/ 读入自身往返 / 官方校验器 **8** 条；**余量** = `roadmap_v6.md` §B.2） | ① 无（asg 扩展）；③ glTF 2.0 规范 | `→ audit/io/` + `decisions.md` D12 |

### 1.5 渲染后端 / 桥接层（backend）

| 能力项（可观测行为） | 参照来源 | 状态权威源 |
|---|---|---|
| **资源上行线程安全 + 驻留预算/回收**：后台线程可安全送入几何/纹理；缓存不持裸指针；内存有上限与回收 | ③ 原生语义 + ② DG 约束（**能力边界已实测**：并发创建 D3D11/D3D12/VK **可行**、**GL 结构性不可行**；路线 A 1.28~2.64x / 路线 B 1.75~3.68x） | `→ audit/backend/` + `backlog.md` 2026-09-12 P1 第 5 项 + **`planning/mt_upload.md`**（评估页：设计要点 + 判据口径 + 待拍板 `U1`~`U5`，2026-10-13 `C77`）+ **`verification/upload_probe.md`**（`V6.3` 的 `P0` 硬前置，2026-10-13 `C76`） |
| 实例化绘制（同几何多实例一次提交） | ① VSG `InstanceNode` / `InstanceDraw` / `InstanceDrawIndexed` | `→ audit/backend/` + `backlog.md` 2026-09-12 P2 第 8 项 |
| 天空盒（可用 `Texture2DArray` + slice 绕开 cubemap） | ② 实测结论（bindless 不成立 → 走 array） | `verification/dg_resource_arrays.md` |
| 抗锯齿（基座留口）：`sample_count` 可设 + **MSAA 需 resolve 后再读回**（对拍依赖读回） | ② DG 能力 + ③ 原生语义 | ✅ **已落地（`V6.4`，2026-10-13 `C72`+`C73`+`C75`）**：`RenderSettings` + 能力协商回落 + 离屏靶/`resolve` + PSO 采样数同源 + **窗口路径**（自建多采样靶 + 帧内 resolve 回后备缓冲）+ `viewer` / `gl_minimal` 的 `--msaa`；⚠️ **窗口路径无读回通道 ⇒ 无逐像素判据**（由 `gpu_msaa_*_window` + 人眼守）⇒ `planning/msaa.md`（§6.1 判据修订 / **§13 窗口口径**）+ `verification/msaa.md` §5.1 / §5.2 + `backlog.md` 2026-09-12 P2 第 6 项 |
| 阴影（有向光阴影贴图起步） | ① 无直接对应（属 asg 扩展） | `→ audit/backend/` |
| 多视口 / 多相机 | ① VSG `View` 架构 | `→ audit/app/` |

### 1.6 工程 / 发布（一期收口）

| 能力项（可观测行为） | 参照来源 | 状态权威源 |
|---|---|---|
| 消费方接入三条坑固化：`/utf-8`、DLL 整目录拷、`MAP_IMPORTED_CONFIG` | ② 实测 | `roadmap_v5.md` §2 前置 1~3；`decisions/backlog.md` 2026-09-11 条 |
| 迁移**许可合规**：保留 VSG 版权声明（MIT）+ 逐文件来源标注 | ① VSG `LICENSE.md`（MIT） | `roadmap_v5.md` **P-c** |
| `LICENSE`(MIT) + **五仓** README + 弃用/占位清理 | 判据；D85 | `roadmap_v5.md` **V5.0** |

---

## 2. 二期 —— 能被宿主集成（G3）

| 能力项（可观测行为） | 期/归属 | 参照来源 | 状态权威源 |
|---|---|---|---|
| **探针 P-a**：外部原生窗口/上下文下 DG **四端**能否建渲染目标（尤其 GL 复用外部上下文） | G3 前置 | ② 实测（照 `asg_verification/dg_array_probe` 模式） | `→ verification/` |
| 平台窗口后端接口：宿主传入原生句柄（HWND 等，Windows + Linux 各自对应物），**不泄漏平台头进公共接口** | G3 | ③ 原生语义；AGENTS §6.1.6 | `→ audit/app/` |
| 库**不依赖** GLFW：GLFW 仅 `viewer.exe` 使用，依赖下移到示例层 | G3 | `roadmap_v5.md` **MD9** | `→ roadmap_v5` G3 节 |
| 窗口缩放两项缺陷修复：resize 响应 + 投影按窗口比例自适应（现 `aspect` 为编译期常量） | G3 | ③ 原生语义 | `backlog.md` 2026-09-12 P0 第 1 项 |
| **ImGui 集成示例**（UI 覆盖层 + 与场景渲染共存） | G3 | ① 无对应（属集成）；② DG | `→ examples/`（将来 `asg_examples`） |
| **Qt5 集成示例**（挂载 asg 渲染结果到 Qt 窗口/控件） | G3 | 同上 | 同上 |
| 应用抽象收口：配置来源/合成/注入 + 主循环样板（与窗口后端同一件事） | G3 | ① VSG `vsg/app` 形态；③ D12/P5 | `decisions.md` **P5**；`backlog.md` 2026-09-08 B 项 |

---

## 3. 三期 —— 远期与开源（G4 + G5）

| 能力项（可观测行为） | 期/归属 | 参照来源 | 状态权威源 |
|---|---|---|---|
| **GIS 引擎规划**：分页瓦片体系（分页 LOD / 瓦片库 / 图层 / 调度策略） | G4（**只规划**） | ① VSG `PagedLOD` / `TileDatabase` / `Layer` + `io/DatabasePager` / `tile` | `→ planning/`（远期规划文件） |
| **模型查看器规划**：现 `examples/model_viewer` 的建设目标正式化 | G4 | 现状示例 | 同上 |
| **LLM Agent 操控场景规划**：机器可读契约（**可枚举可写字段** + 单一真源），库**不引入推理运行时** | G4 | `roadmap_v5.md` **MD10**；样板 `backend/shader_contract.h` | 同上 |
| **五仓（+ 总集）拆分与发布**：各仓可 clone、一条命令拉起、tag pin —— ⏸ **暂缓（`D98` 拆仓 / `D99` CI）**；远端**已建**（GitHub 私库 + `main` 已推） | G5 | `roadmap_v5.md` `§0`~`§8` 详案（重启原案） | `roadmap_v5.md` `§4` 28 项任务清单 |
| CI（Win + Linux 托管 runner：配置 + 构建 + 单元测试 + 文档断言；**GPU 组不上托管 CI**） | G5 | `roadmap_v5.md` **MD3** | `→ roadmap_v5` `§4.3` V5.4.4 |
| 陌生人判据实测（仅凭 README 从零 clone 到跑起示例） | G5 | 判据 | `roadmap_v5.md` `§5` 验收 3 |
| ~~后处理链 / IBL 预滤波（随 DiligentFX 评估）~~ → **IBL 环境光照已落地**（v5 G3）；**后处理链**仍待触发 | ~~G4~~ → **G3** | ① VSG 无直接对应（属 asg 扩展）；② DG FX 可用性（已实测） | **已落地** → `decisions.md` **D89** + `verification/diligentfx_ibl.md` + `CHANGELOG.md` v5 G3 |
| WebGPU 后端评估 | G4（**待触发**） | `decisions.md` **P6** | `backlog.md` 2026-09-09（触发条件） |

---

## 4. 边界（**不做 / 待触发**——不占期，不计入缺口）

> 这一节是**防止清单退化为无限待办**的部分。每条必须带理由与出处。

| 项 | 判定 | 理由 / 出处 |
|---|---|---|
| VSG 式状态组 / 渲染图（状态继承与覆盖、渲染图） | **不做** | asg 用 `RenderPath` 双轨（现代端 per-draw 槽 + per-material SRB；GL 端 attribute 折入）**替代**；`ADR-011`、`decisions.md` D8/D82 |
| 视锥剔除 / 四叉树 / LOD 选择规则 / 瓦片金字塔 | **不做（策略属消费方）** | 库给**机制**，不给**策略**；`backlog.md` 2026-09-12 P1 第 5 项 |
| bindless / descriptor indexing / 资源数组 | **不做** | 四端实测**均不成立**（D3D11/GL 无能力；VK 需 opt-in 且 glslang 不支持 `NonUniformResourceIndex`）；`verification/dg_resource_arrays.md`、D82 |
| 契约轨额外纹理扩展 | **不做** | 与"独立纹理 + per-material SRB"是输出契约类型差异；`decisions.md` **D82** |
| shader 热重载 | **关闭（附触发条件）** | `decisions.md` **D83**（触发：改 shader 须即时可见且重跑不可接受） |
| 命令图（CommandGraph） | **不恢复** | v3 D2 结案（选 DG deferred 路线） |
| 文本渲染 | **独立层** | 对齐 `vsgText`；`backlog.md` 2026-09-12 P3 第 9 项（依赖半透明） |
| 粒子系统 | **独立层** | 与库本体正交；`roadmap_v4.md` §0 边界 |
| 逐 draw 任意光栅状态（dynamic state） | **待触发** | DG 无运行期光栅状态 API（四端只能多份 PSO）；变体数有界时**已够用**；`backlog.md` 2026-09-12 条 |
| 槽位通道容量无界化（>16384 draw/路径） | **待触发** | 现为病态场景安全阀，非真实瓶颈；`backlog.md` 2026-09-11 条 |
| 中文路径（argv / assimp `aiFileIO` / stb UTF8） | **随手项（待触发）** | 触发 = 真实中文路径/资产需求；`backlog.md` 2026-09-10 条 |
| 动态场景分级（A/B/C：顶点每帧变 / 蒙皮实例 / 拓扑变） | **待触发** | 随实例化与资源上行能力成熟后评估；`backlog.md` 2026-09-09 条 |
| Android 平台 | **范围外** | 跨平台只到 Windows / Linux；AGENTS §6.1.6 |
| **GL 端已知边界**（**不是计划项，是事实**）：逐 draw 不重放、不应用 PSO `CullMode`、忽略 deferred context、无 mip | **已知边界** | `troubleshooting/gl_backend.md` §8.3 / §8.5 / §8.10 / §8.2；GL 定位为**一等复刻实现**（验收口径不含剔除收益） |

---

## 5. 候选 / 待定（**来源不可追溯，暂不进正式表**）

> 来源 = 外部建议（AI 生成的功能清单）或内部未成熟想法。**未核实，不得当依据**；核实后按 §0.2 补参照来源，再升入正式表。

| 候选 | 来源 | 需核实什么 |
|---|---|---|
| `CommandRecorder` 独立抽象（遍历→命令列表→批量提交） | 外部建议 | 与现有 `RenderPath` 分叉 +"先写槽再录 draw"的结构是否重复 |
| `ShaderSet` / 变体抽象 | 外部建议 | 与现有「一变体一文件 + 契约校验 + 四条接入轨」是否重复（⚠️ 外部建议的 `#define` 宏变体与实测结论冲突） |
| `PSOCache` 独立化 | 外部建议 | 现有 PSO 缓存键已含 shader + 双面，SRB 键含 PSO 指针 → 是否只需文档化 |
| 遮挡剔除（硬件 Query） | 外部建议 | 属策略还是机制；DG `IQuery` 支持度**未实测** |
| 调试工具集成（RenderDoc / Tracy） | 外部建议 | 与 `ASG_BENCH` / DG debug callback 的关系 |
| 动画 / 蒙皮 / 动画混合 | 外部建议 | 是否有真实需求；与实例化的关系 |

---

## 6. 维护约定

- **本文件只承载「计划」**：新增行必须带 §0.2 的参照来源；**不得**把现状结论写进来（现状只写指针）；
- **期变更**（例如把某项从三期提到一期）**必须同步** `roadmap_v5.md` 的对应目标与出口判据；
- **域审计推进时**（新增 `audit/<域>/`）→ 回来把本表「状态权威源」列的 `（待建）` 改为实际路径；
- **文档增删** → 回来更新 `docs/README.md` 文档地图。
