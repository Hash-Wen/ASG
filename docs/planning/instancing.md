# 实例化（`EXT_mesh_gpu_instancing`）落地评估 —— v6 `V6.5`

> **状态（2026-10-16 更新）**：**评估完成**。**已定**：`I1` = 路线 A（照 VSG）、`I2` = 新节点类型（照 VSG）、`I3` = 只喂内置 VS、`I4` = 写侧默认只进 `extensionsUsed`、`a` = `include/asg/nodes/instancing_node.h` + `asg::InstancingNode`、`b` = 排序键照 DG/VSG（见 §4.1）、`c` = per-draw 槽仍写 `world`（语义 = 实例组的父级世界矩阵）、`d` = GL 只让实例化几何走旁路（以 `I0`-② 探针为准）、`e` = 不做逐实例包围体/剔除。
> **`I5` 亦已定（2026-10-16，用户拍板）**：归属判据修订为「**本体能否承载**」⇒ `EXT_mesh_gpu_instancing`（`Vendor/`）归**库本体**（`decisions.md` `D102` 原地标注修订 + `backlog.md`「2026-10-16：glTF 扩展归属判据修订」）；**✅ §11 的 `I0` 探针已跑通（2026-10-16，四端全绿 ⇒ 见 `verification/instancing.md`）—— 可以动手了**。
> **⚠️ 2026-10-16 更新：步 1（路线 C，§10）已落地（`C104`）** —— 读侧**展开** + 写侧**反向折叠** + 官校门禁（`CHANGELOG` `C104`）；**步 2（现代三端，`C106`）已落地（2026-10-16）/ 步 3（GL 端，`C107`）已落地（2026-10-17）⇒ `V6.5` 实例化四端齐**。
>
> **来源标注（诚实口径）**：⚠️ **本次未能联网核 Khronos 规范原文**（本机访问 `raw.githubusercontent.com` 超时）。
> 下文"规范形态"= **四份本地参照交叉一致**：① **Cesium Native** 的生成式 schema（`ExtensionExtMeshGpuInstancing.h`，逐句带注释）；
> ② **three.js r185** 读写两侧（`GLTFLoader.js` / `GLTFExporter.js`，两处均给出规范路径）；③ **真实资产**两份（three.js `DamagedHelmetGpuInstancing.gltf`、osgEarth `teapots_galore.gltf`）；④ **VSG 1.1.16** 的对应节点设计。
> **仍未拿到原文依据的那一条**（逐实例 TRS 与节点自身 TRS 的合成次序）已单列为 **`I0`-④ 探针 / 待核项**，不当作已核结论。

---

## 0. 结论摘要（先看这个）

1. **可行性没有"GL 结构性不可行"这一刀** —— 与 `V6.3`（多线程上行，GL 路线 A 硬约束）不同：**四端逐个核过，`InstanceDataStepRate` 全部启用**（D3D11/D3D12 `EngineFactoryD3DBase.hpp:239`；GL `RenderDeviceGLImpl.cpp:823` + `VAOCache.cpp:327` 真有 `glVertexAttribDivisor`；VK `EngineFactoryVk.cpp:1150` + `VulkanTypeConversions.cpp:1047-1051`）。**只 WebGPU 禁用**（`EngineFactoryWebGPU.cpp:394`，本仓不涉及）。
2. **但 GL 端与现状正面冲突**：GL 把**世界矩阵烘焙进顶点**（`geometry_cache.h:5-13`），且顶点缓冲键**含世界矩阵的位模式**（`geometry_cache.h:62-73`）⇒ 今天"同几何挂不同 `MatrixTransform`"**已经各存一份完整顶点缓冲**（`geometry_cache_modern.h:7/45`、`modern_path.cpp:562` 的注释都写着"同一几何的多个实例共享"——**GL 端其实共享不了**）。⇒ 实例化在 GL 上要拿到真收益，**必须新增"不折入世界矩阵"的实例化路径**，这会是本次最大的一块改造。
3. **现状对真实资产是"硬拒绝"**：`DamagedHelmetGpuInstancing.gltf` 同时进了 `extensionsUsed` **和 `extensionsRequired`**（该文件 `:2-7`），而本仓对 `extensionsRequired` 里的未支持扩展是 `return nullptr`（`gltf_read.cpp:2585-2591`）⇒ **这份资产今天整份读不进来**（不是"warn + 跳过"）。
4. **三条路线**（§4）：**A** 逐实例属性（VSG 同款，四端可行）/ **B** `SV_InstanceID` + GPU 缓冲（碰 shader 契约 + GL 撞 per-draw 限制，**建议不采用**）/ **C** 只做数据侧（读展开 / 写折叠，**零渲染改动**）。建议 = **C 先起步、A 随后**（C 补"能力线"，A 补"绘制收益"，两者不互斥）。
5. **另有一处口径冲突须点名**（§12）：`EXT_mesh_gpu_instancing` 在 Khronos 仓库的 **`Vendor/`** 目录，而 `D102` 的归属判据按字面是"是不是 **Ratified**"⇒ 它会被判到**桥**；但桥已摘除（`C64`）且 roadmap 把它登记为**库本体**条目。**本页只点名，不擅改决策账本。**

---

## 1. 规范形态（四份本地参照交叉一致）

| 事实 | 来源 |
|---|---|
| 它是**节点级扩展**：`nodes[i].extensions.EXT_mesh_gpu_instancing.attributes` = 「属性名 → accessor 索引」的字典 | Cesium Native `ExtensionExtMeshGpuInstancing.h:26-37`（逐句）；three.js `GLTFLoader.js:1720-1721` |
| `TRANSLATION` = **FLOAT_VEC3**（x/y/z 平移） | Cesium `:29-31` |
| `ROTATION` = **VEC4 四元数，次序 `(x, y, z, w)`（w 是标量）**，分量类型 `FLOAT` **或归一化整型** | Cesium `:31-34` |
| `SCALE` = **FLOAT_VEC3** | Cesium `:34-35` |
| 实例数 = 对应 accessor 的 `count`（三个属性须一致） | three.js `GLTFLoader.js`：逐 accessor 取数后建 `InstancedMesh(count)` |
| 通常同时进 `extensionsUsed` **与 `extensionsRequired`**（表示"不支持就别读"） | 真实资产 `DamagedHelmetGpuInstancing.gltf:2-7` |
| 节点自身 `mesh` 必填（无 `mesh` 则该扩展无意义） | three.js `GLTFLoader.js:1696-1701`（`nodeDef.mesh === undefined` ⇒ 直接放弃） |
| three.js **只支持三角形类拓扑**（TRIANGLES / STRIP / FAN；Points / Lines 放弃） | `GLTFLoader.js:1705-1718` |
| 规范路径含 **`Vendor/`**（不是 `Khronos/`） | three.js `GLTFLoader.js:1678`、`GLTFExporter.js:3529` 两处注释均写 `extensions/2.0/Vendor/EXT_mesh_gpu_instancing` |
| **缺省语义 = 单位变换**：某属性缺失时 = 平移 `(0,0,0)` / 单位四元数 / 缩放 `(1,1,1)`（临时量初值即如此，只在属性存在时覆盖） | three.js `GLTFLoader.js:1756-1784`（`p=Vector3()`、`q=Quaternion()`、`s=Vector3(1,1,1)`） |
| 逐实例变换 = **`T·R·S`** 顺序（three.js `Matrix4.compose`） | three.js `GLTFLoader.js:1784` |
| 实例数取**首个属性**的 `count`，**不校验三者一致**（注释仅写"应相同"） | three.js `GLTFLoader.js:1751`（`// All attribute counts should be same`） |
| `attributes` 为**空对象** ⇒ 视为无效、放弃该节点 | three.js `GLTFLoader.js:1739-1743` |
| ⚠️ `_COLOR_0` 走"逐实例颜色"是 three.js 的**私货用法**（Cesium schema 只描述 TRS） | three.js `GLTFLoader.js:1789-1802` |

**真实资产样本**（`DamagedHelmetGpuInstancing.gltf:232-243`）：

```json
"nodes": [ { "extensions": { "EXT_mesh_gpu_instancing": {
  "attributes": { "TRANSLATION": 4, "ROTATION": 5, "SCALE": 6 } } },
  "mesh": 0, ...
```

另有一份 osgEarth 资产 `teapots_galore.gltf` 同样使用该扩展（可作第二个样本）。

---

## 2. 现状（事实，逐条带 `文件:行`）

### 2.1 glTF 读侧 —— 未支持，且是"硬拒"而非"跳过"

| 事实 | 证据 |
|---|---|
| 支持扩展白名单**不含**它 | `src/io/gltf_read.cpp:137-147`（`kSupportedExtensions`） |
| 节点解析不读节点级 `extensions`（全仓只有两处专读：可见性 / 灯） | `Reader::build_node` `gltf_read.cpp:2264`；`KHR_node_visibility` `:2457-2478`；`KHR_lights_punctual` `:2236-2262` |
| `extensionsRequired` 含不支持扩展 ⇒ **整份 `return nullptr`** | `gltf_read.cpp:2585-2591` |
| `extensionsUsed` 含不支持扩展 ⇒ 一条 warn、几何照读 | `gltf_read.cpp:2594-2604` |
| 节点 `mesh` 读取点（实例化的"被实例化对象"入口） | `:2402-2409`（变换节点之下）、`:2411-2414`（纯几何叶子） |
| 节点 TRS / `matrix` 读取点 | `local_matrix` `:516-560`（`matrix` `:519-534`；TRS `:540-559`）；调用点 `:2304` `:2398` `:2440` |

⇒ **今天读 `DamagedHelmetGpuInstancing.gltf` = 直接失败**；读"仅 `extensionsUsed`"的实例化文件 = 几何照读但**丢掉全部实例**（只剩 1 份）。

### 2.2 glTF 写侧 —— 机制齐备（有节点级先例），但本扩展未做

| 事实 | 证据 |
|---|---|
| 节点写出入口 | `Builder::build_node` `src/io/gltf.cpp:1270` |
| **节点级 `extensions` 合并 helper 已有**（先例 = 可见性 / 灯） | `node_extensions(index)` `gltf.cpp:370-378`；调用点 `:1300`（可见性）、`:1382`（灯） |
| `extensionsUsed` 集中登记（按 `*_used_` 标志位、字母序） | `gltf.cpp:1550-1574` |
| **`extensionsRequired` 不写**（选项 `extensions_required` "留给将来"、未消费） | `gltf.cpp:1542-1546` |
| 材质级扩展写法可对照（直接 `AddMember("extensions", …)`，**无**合并 helper） | `KHR_materials_emissive_strength` `gltf.cpp:939-963`；`EXT_texture_webp` `:751-760` |

### 2.3 场景图 / 绘制侧 —— 每个 draw = 一个 (几何, 世界矩阵) 对

| 事实 | 证据 |
|---|---|
| **无实例化节点**（`include/asg/nodes/` 只有 6 个头，无 `Instance*`） | 目录清单；全仓无 `instanc*` 实现 |
| `Node` 基类**只有可见性掩码**一个数据成员 | `node.h:41-79`（`Mask mask_ = mask_all` `:79`） |
| `Geometry` 成员 = vertex/texcoord/color/normal + indices + image/sampler/material | `geometry.h:32-53` |
| 遍历产物 = `DrawGeometry{ Geometry*, mat4 world }`（**每 draw 一份世界矩阵**） | `src/backend/scene_collect.h:76-80`；`collect_draw_items` `:123-127` |
| per-draw 载荷 = `DrawItemData`（**240 B**，内含 `world` / `normal_matrix` / 材质标量） | `src/backend/draw_item.h:31-68`；唯一填充点 `fill_draw_item` `:112-158` |
| 提交点：现代端 / GL 端 / 编排层 | `modern_path.cpp:508-597` / `gl_compat_path.cpp:400-457` / `record_traversal.cpp:214-220` |
| **槽位通道**（v4 F.3）：240 B payload、256 B 对齐、256 槽/块、**64 块 = 16384 draw 上限**；**无任何"实例数"字段**；payload 余 16 B spare（`g_surface.zw`） | `draw_item.h:79-108`（`k_draw_item_slot_capacity`）、`:70-78`（spare）、`:99-104`（按 draw 序号定位） |
| 槽写入/定位：`write_slot_block` / `set_draw_item_offset` | `modern_pipeline.cpp:855-888` / `:890-925` |

⇒ 现状结构是**"要画 N 个实例就收集 N 个 DrawGeometry"**，与"一次提交画 N 实例"正交。

### 2.4 GL 端 —— 决定成败的一端

| 事实 | 证据 |
|---|---|
| GL 走 **attribute 折入**：世界矩阵**烘焙进位置/法线**，材质主色折进顶点色，纹理打包单 `Texture2DArray` | `gl_compat_path.h:3-7`、`geometry_cache.h:5-13`、`vertex_layout.h:3-14` |
| 顶点布局：stride **120**，属性 **13** 个（`pos/uv/color/normal` + slice/emissive/params/pbr/alpha/occlusion/normal 等） | `vertex_layout.h:9-12` + `:21-71`（现 13 属性，GL 上限 16 ⇒ **余 3**） |
| **顶点缓冲键含世界矩阵的位模式**（⇒ 同几何不同 MT = 各一份缓冲） | `geometry_cache.h:62-73` |
| 现代端键 = 4 个数据裸指针（**不含**世界矩阵 ⇒ 共享得起来） | `geometry_cache_modern.h:47` |
| GL 缓冲创建 / 绑定点 | `geometry_cache.cpp:405`（`commit_interleaved`）/ `:457`（索引）；绑定 `gl_compat_path.cpp:429-456` |
| GL 的 per-draw 不重放限制与既有绕法 | `docs/troubleshooting/gl_backend.md` §8.3 / §8.5（`record_vs_gl.hlsl` 折入路线） |

### 2.5 DG 能力（四端逐个核）

| 端 | `InstanceDataStepRate` | 逐实例绘制调用 |
|---|---|---|
| D3D11 / D3D12 | **ENABLED** — `EngineFactoryD3DBase.hpp:239`；元素转换 `D3DTypeConversionImpl.hpp:423` | 原生 |
| **GL** | **ENABLED** — `RenderDeviceGLImpl.cpp:823`；**真有** `glVertexAttribDivisor` — `VAOCache.cpp:327` | `glDrawElementsInstanced*`/`glDrawArraysInstanced*` — `DeviceContextGLImpl.cpp:1034-1053` `:1082-1087` `:916-925` |
| VK | 条件启用 — `EngineFactoryVk.cpp:1150`；`divisor` 写入 `VulkanTypeConversions.cpp:1047-1051`；PSO 侧特性检查 `PipelineStateVkImpl.cpp:306` | 原生 |
| WebGPU | **DISABLED** — `EngineFactoryWebGPU.cpp:394` | （本仓不涉及） |

---

## 3. 参照实现（各自的方案形态）

- **VSG 1.1.16（本项目的架构参照，用户 2026-10-16：「参考着来」）—— 一条完整竖切：新节点 + 逐实例缓冲 + 实例率顶点输入**

  **文件与接线点（全部核过本地源码）**：

  | 层 | 位置 |
  |---|---|
  | 节点 | `include/vsg/nodes/{InstanceNode,InstanceDraw,InstanceDrawIndexed}.h` + `src/vsg/nodes/*.cpp`（三份完整实现，copyright **2025** ⇒ 1.1.16 内新增） |
  | 录制遍历 | `src/vsg/app/RecordTraversal.cpp:487-502`（`apply(InstanceNode)` 设 `commandBuffer->instanceNode` 后递归；`apply(InstanceDraw)` → `state->record()`） |
  | 命令缓冲 | `include/vsg/vk/CommandBuffer.h:45` `const InstanceNode* instanceNode` |
  | 顶点数组状态 | `src/vsg/state/ArrayState.cpp:111-128`（`InstanceNode` → **固定绑定槽 6/7/8/9**；两个 Draw → `applyArrays(firstBinding, arrays)`） |
  | 资源需求 | `src/vsg/vk/ResourceRequirements.cpp:327-355` |
  | 序列化 | 三节点均实现 `read/write`，并注册进 `io/ObjectFactory` / `io/Options` |
  | 构建 / 公共头 | `src/vsg/CMakeLists.txt`、`include/vsg/all.h` |
  | **剔除 / 包围体侧** | `include/vsg/state/ArrayState.h:119-238` 的 `TranslationArrayState` / `TranslationRotationScaleArrayState` / `TranslationAndDisplacementMapArrayState` / `BillboardArrayState`（`vertexArray(instanceIndex)` **逐实例展开顶点**）⇒ 供 `utils/ComputeBounds` / Intersector 用 |

  **运行机制（三步，Vulkan 原生）**：① 编译期 `InstanceNode::compile()`（`InstanceNode.cpp:118-138`）把 `translations/rotations/scales/colors` **合并成一个缓冲**，用法 = **`VK_BUFFER_USAGE_VERTEX_BUFFER_BIT`**（**不是** SSBO）；② 录制期 `InstanceDraw::record()`（`InstanceDraw.cpp:131-169`）把「逐顶点数组 + `instanceNode` 的 4 个逐实例数组」**依次塞进一个 `vkBuffers`**，然后 **一次 `vkCmdBindVertexBuffers` + 一次 `vkCmdDraw(cmd, vertexCount, instanceNode->instanceCount, firstVertex, firstInstance)`**（`:165` / `:168`）；③ 管线侧要求这些槽是 **`VK_VERTEX_INPUT_RATE_INSTANCE`**，由配套 **ShaderSet** 声明（`ArrayState.cpp:113` 注释：*"bindings set by Phong/PBR ShaderSets"*）。

  **另有更老的一条路线并存（老 `Builder` 路线）**：`include/vsg/utils/Builder.h:32-34`（`StateInfo::instance_colors_vec4` / `instance_positions_vec3` / `billboard`）+ `:91-93`（`GeometryInfo::positions/colors`）+ `:141-142`（`instancePositions()` / `instanceColors()`）+ `src/vsg/utils/Builder.cpp:102-116`（`enableArray("vsg_Translation"/"vsg_Color", VK_VERTEX_INPUT_RATE_INSTANCE, …)`）。**"单值 → 实例率属性"这个技巧还被文字（`src/vsg/text/CpuLayoutTechnique.cpp:311-318`）与瓦片（`src/vsg/io/tile.cpp:489-493`）在用。**

  **它的自述约束（值得抄）**：子树不得含 ① `Transform` 节点 ② `Culling` 节点 ③ 嵌套 `InstanceNode` ④ 普通 `Geometry` / `VertexIndexDraw` 叶子 —— **只允许 `InstanceDraw` 叶子**（`InstanceNode.h:27-31`）。

  **⚠️ 它的未完成痕迹（照抄时要避开）**：① `InstanceDraw.cpp:164` 明写 **TODO**：*"…combining the **inherited** InstanceNode values with local arrays"* ⇒ **继承 / 嵌套组合没做**；② `RecordTraversal::apply(InstanceNode)` 对 `commandBuffer->instanceNode` **只设置不恢复**（`RecordTraversal.cpp:493`）⇒ 与"禁嵌套"一致，但**只能一层**；③ 缺 `InstanceNode` 时 `record()` 只 `vsg::info(...)` 后 **静默 return**（`InstanceDraw.cpp:136-138` / `InstanceDrawIndexed.cpp:170-174`）⇒ 用错位置**不报错**；④ 配套 ShaderSet **不在核心仓**（本仓只剩 `include/vsg/utils/ShaderSet.h:114`，`PhongMaterial` / `PbrMaterial` 类已不在）⇒ **绑定 6..9 是否真落地未核**；⑤ 本仓**无 `examples/`、无 `tests/`**（示例在独立仓 vsgExamples）⇒ 官方示例是否演示了它，本仓查不到；`docs/` 里实例化 **0 命中**。

  **抄什么 / 不抄什么（asg 口径）**：**四件值得抄** —— ① **新节点类型**（不污染 `Geometry`）② **逐实例数据走"实例率顶点输入"**（不是 SSBO）③ **一次提交画 N 实例**（`instanceCount`）④ **固定槽位 + 专用 PSO / ShaderSet**（⇒ 只有内置 VS 支持实例化）。
  ⚠️ **一件没有对应物、不能照搬**：`InstanceDraw` / `InstanceDrawIndexed` 是 VSG **命令式架构的产物**（它的叶子本身就是"下发 `vkCmdDraw` 的命令"）；asg 的绘制是 `collect_draw_items` 产出 **`(Geometry*, world)`** 的**数据式模型**（`scene_collect.h:76-80` / `:123-127`）⇒ asg **不需要"实例化专用叶子"**，只要让**收集阶段认得实例节点**即可（见 §14「是否要专用叶子」条）。
- **three.js r185**：读侧 `GLTFMeshGpuInstancing.createNodeMesh`（`GLTFLoader.js:1682+`）把逐实例数组喂给 `InstancedMesh`；写侧 `GLTFMeshGpuInstancing.writeNode`（`GLTFExporter.js:3533+`）对每个 `InstancedMesh` 的逐实例矩阵做 `decompose`，分别写 `translationAttr`(3) / `rotationAttr`(4) / `scaleAttr`(3) 三个 `Float32Array`。
- **Cesium Native**：只有 schema（`ExtensionExtMeshGpuInstancing.h`），即"读取面"的 JSON 语义（上文 §1 的逐句即出自此）。
- **DG 官方**：未见 instancing 专用 sample（本次未逐行核 `DiligentSamples`）；能力面以 §2.5 的**源码事实**为准。

---

## 4. 三条路线（**核心拍板点 `I1`**）

| 路线 | 做法 | 现代三端 | **GL 端** | 契约面 | 成本 |
|---|---|---|---|---|---|
| **A 逐实例属性**（VSG 同款） | 新增"实例化节点"持逐实例 T/R/S 数组；逐实例数据作为 **`INPUT_ELEMENT_FREQUENCY_PER_INSTANCE`** 顶点槽（`InstanceDataStepRate = 1`）；内置 VS 里按实例属性合成世界矩阵 | 直接支持（§2.5） | **必须新增"不折入世界矩阵"的路径**：新几何缓存键（不含世界矩阵）+ 逐实例槽 + **一个实例化版 GL VS**（放在 `record_vs_gl.hlsl` 同族）；DG 已暴露 `glVertexAttribDivisor` ⇒ 路径存在**但本仓未实测**（`I0`-①②） | 只动**内置 VS 的输入布局**（T1 用户 shader 不参与实例化）⇒ 与 `V6.2` 同款降险（§5） | **中~大** |
| **B `SV_InstanceID` + GPU 缓冲** | 逐实例矩阵放 structured/uniform buffer，VS 用 `SV_InstanceID` 索引 | 支持（需新 buffer 绑定） | GL 需 SSBO/UBO 绑定；**同一 PSO 连续两个实例化 draw 组换 buffer = "draw 之间的变化"** ⇒ 正撞 §8.3 限制（须探针 `I0`-②）；且逐实例数据在 GL 侧必须**随几何折入**才能绕，逻辑上自相矛盾 | **碰 SRB / shader 契约**（新绑定变量），与 `D82` 冻结 ABI 的边界要重新审 | 中（**风险高**） |
| **C 只做数据侧** | **读**：按实例数**展开**成 N 个 `MatrixTransform` 子节点（复用现有通道，零渲染改动）；**写**：把"同几何 + 一组 MT"**反向折叠**回扩展 | 零改动 | 零改动 | 零 | **小** |

**建议（待用户拍板）**：

1. **B 不采用** —— GL 高风险（撞已实测的 per-draw 不重放）+ 碰契约 + 收益不明确（省下的顶点带宽，路线 A 也能省）。
2. **C 与 A 不互斥，按 C → A 分期**：C 补"**能力线**"（格式能读进来 / 能写出去，把 §2.1 的"硬拒"消掉），验收便宜且可独立判定；A 才拿"绘制收益"（**N 实例一次提交 + 顶点带宽从 N× 降到 1×**）。
3. **落点形态照 VSG**（`I2` = ✅ **已定，2026-10-16 用户「参考着来」**）：**新节点类型**（而非给 `Geometry` 加实例字段）—— 理由：VSG 的约束自述（`InstanceNode.h:27-31`）表明"实例化子图"与"普通几何"是**两条语义不同的通道**；给 `Geometry` 加字段会让"这个几何到底是 1 份还是 N 份"变成运行时状态，与"库给机制不给策略"相悖。⚠️ 但 VSG 的**"专用叶子"物不抄**（asg 是数据式收集，见 §3 末）。
4. **命名（`a` = ✅ 已定，2026-10-16 用户）**：文件 **`include/asg/nodes/instancing_node.h`**（用户点名）；类型名 **`asg::InstancingNode`** —— 与 `C6` 刚立的"**文件随主类型名**"惯例一致（`instancing_node.h` ⇄ `InstancingNode`）。⚠️ VSG 的原名是 `InstanceNode`（文件 `InstanceNode.h`）；若将来想与 VSG **逐字对齐**，则应把文件一并改成 `instance_node.h`（**一处改名，不阻塞**）。

### 4.1 透明队列的排序键（照 **DG / VSG** 核实后的定论，2026-10-16）

**先看两家实际怎么做**：

| 家 | 做法 | 证据 |
|---|---|---|
| **DG** | ⚠️ **根本不做深度排序** —— 只把图元按材质 **`OPAQUE → MASK → BLEND` 分三组、BLEND 最后画**，代码里就留着 `// Transparent primitives - last (TODO: depth sorting)` | `DiligentFX/PBR/src/GLTF_PBR_Renderer.cpp:567-572` |
| **VSG** | 键 = **包围球中心**（不是变换原点），且 `DepthSorted` 节点**由使用方显式提供 `dsphere bound`**（+ `binNumber` 定桶）；注释自述"其**包围球**与视锥测试…典型用于需**由远及近排序**的半透明对象" | `include/vsg/nodes/DepthSorted.h:21-35` |
| **asg 现状** | 键 = **世界矩阵的平移分量**（`item.world * vec3(0,0,0)`）→ 视空间距离，远→近；注释已写明"不是世界 z、也不是 NDC 深度" | `record_traversal.cpp:49-88`（键在 `:72-76`） |

**定论（照两家，且不破坏已有判据）**：

1. **非实例化 draw ⇒ 键的取法「不动」**（继续用世界矩阵平移分量）。理由：DG 连排序都没有（asg 已比它多）；VSG 的 bound 方案**前提是使用方先给 bound**，asg 没有"应用提供 bound"这套机制 —— 照搬等于**引入新机制**，且会动到 `V6.1` 已立的"非透明项逐位不变"判据。⇒ **不引入**。
2. **实例化 draw ⇒ 键 = 该实例组的「聚合包围球中心」**（正是 VSG 的思路：为实例组取一个 bound）。asg 手上就有逐实例 T/R/S ⇒ 算聚合 AABB 很便宜；**退化情形（实例数 = 1）结果与现状一致** ⇒ 零扰动仍成立。
3. **不拆实例**（不把一个实例化 draw 拆成 N 个排序项）—— 那等于放弃"一次提交"的收益，与本条目标直接冲突。

---

## 5. 契约面：建议**不碰 T1**（对应拍板点 `I3`）

| 事实 | 证据 |
|---|---|
| 内置 VS/PS **不 include** ABI 头，自持声明（现代端走 `cbuffer DrawItem`，GL 端走 `record_vs_gl.hlsl` 折入） | `resources/shaders/record.hlsl:34-48`（`g_world` `:36`、`mul(g_world, …)` `:61`）；`record.hlsl:16-18`（GL 不复用本文件） |
| ABI 头只服务 `Material::shader`（T1 用户源） | 全仓仅 `user/t1_replica.hlsl` include `asg_abi.hlsli` |
| `D82` 已定：**ABI core 冻结**、扩展走 **T2 自声明轨** | `decisions.md` `D82`；`planning/t1_contract_abi.md` |
| `V6.2` 的同类降险结论（新输入只喂内置材质 ⇒ ABI 零改动） | `normal_ao.md` §4；`roadmap_v6.md` `V6.2` 行（`N4` ①） |

**结论（建议）**：把逐实例属性限定在**内置几何路径**（`record.hlsl` / 实例化 GL VS）⇒ **ABI 面零改动、不触发 T1-P4 复议**。若将来要让 T1 用户 shader 也支持实例化，那是**另一件事**（走 T2 自声明轨，且要重新评估 GL 折入通道）。

⚠️ **待核的一条**：`InputLayout` 加 `PER_INSTANCE` 元素之后，**是否会让"实例化/非实例化"成为 PSO 变体键的新一维**（现有键见 `scene_pipeline.h:104-112/165`（GL，2×3×2=12 份）与 `modern_pipeline.h:83-86/204-205`（现代，2×2=4 份））。**倾向 = 单列一张实例化 PSO**（不进现有矩阵），避免变体矩阵乘性膨胀；这点要进 `I0` 探针（③）。

---

## 6. 成本与收益口径

| 项 | 现代三端 | GL 端 |
|---|---|---|
| 逐实例数据 | 独立顶点槽（`PER_INSTANCE`），**不进**逐顶点缓冲 | 同左；**首次出现"不折入世界矩阵"的几何缓冲**（新键） |
| 每实例字节 | T(12) + R(16) + S(12) = **40 B**（可选 color +12） | ⚠️ **属性预算吃紧（硬约束）**：GL 现 **13** 个属性、上限 **16**（`vertex_layout.h:9-12` + `:21-71`）⇒ 不压缩的 `T/R/S` 三属性 = **13+3 = 16 = 顶格、零余量**；压成 `float4 × 2 = 32 B`（**+2**）⇒ **15**，留 1 个余量。**这直接挤压后续 normal/AO 那类新通道的空间**，须在 `I0`-③ 一并与 PSO 变体一起定 |
| **收益（可量化）** | N 实例的**顶点缓冲从 N 份 → 1 份**；draw 提交从 N → 1 | **GL 端最赚** —— 现状是"同几何不同 MT 各一份 120 B/顶点 × 顶点数"（`geometry_cache.h:62-73`），实例化后**只留 1 份** |
| PSO 变体 | 见 §5 待核项（倾向单列 1 张） | 同左；GL 另有 per-geometry PSO 机制可承载（`gl_compat_path.h:114-127`） |
| 槽位通道 | **不占**（实例数据走属性/缓冲，不走 240 B per-draw 槽）；实例化后 per-draw 槽**只写一次/组** | 同左 |

---

## 7. 判据设计（**先定判据，再动手**）

| # | 判据 | 为什么有牙齿（`D84` 口径） |
|---|---|---|
| 1 | **提交次数对照**：N 实例场景的 draw 提交 = **1**（对照"展开成 N 个节点"场景 = N） | 结构判据 —— "折入顶点的假实例化"会在这里**必然露馅**（仍是 N 份缓冲/N 次提交） |
| 2 | **等价性逐像素**：实例化场景 vs "同一场景展开成 N 个 `MatrixTransform`"场景，四端对拍 **同源档 `max = 0`** | 强判据：同时验正确性与"没走形"；复用现成 `scene_diff` 基建 |
| 3 | **元断言（`WILL_FAIL`）**：把逐实例 T/R/S 换成**互不相同**的值；若实现"只画第一个实例"或"所有实例用同一矩阵"，对拍**必须 differ** | 防"看起来在工作的空判据"（同 `V6.6` `gpu_backface_identity` / `V6.4` `gpu_msaa_resolve` 的手法） |
| 4 | **官方校验器 + 往返**：写出文件 `numErrors = 0`；读回后**实例数 + 逐实例 TRS 逐值一致** | 落盘侧（走 `tests/CMakeLists.txt` 的 `gltf_external_validate_*` 注册模式） |
| 5 | **零扰动**：不含该扩展的场景，产物 **SHA256 不变** | 与既往每条同款 |

> **判据落地**（2026-10-16，`C106`）：①/②/③ 已落成 `scene_diff --scene instanced|instancedbase` +
> 三条门禁 —— `gpu_instancing_diff`（现代三端，`--expect-draws 1` = ①，同端 replica 对照 = ②）、
> `gpu_instancing_diff_meta`（`WILL_FAIL` = ③ 的"判据不能空转"元断言）、`gpu_instancing_diff_gl`
> （GL 本步仍走展开档 ⇒ 只有跨实现档 `gl vs vk` 能给 GL 一侧判别力）。判据 ① 的读数来自
> `RenderEngine::last_draw_calls()`（本帧**提交**的 `Draw`/`DrawIndexed` 次数）。
> ⚠️ **判据 ② 实测比本页原预期更强**：同端两侧 **`max = 0`（逐位相同）**，现代三端一致 —— 本页原按
> "CPU 矩阵式 vs GPU 向量式浮点次序不同"预留了 ≤1 容差档，实测未出现任何差异（`build_instanced`
> 仍按"可能差 1"写注释、判据档仍是 ≤1：**收紧到逐位会让未来的合法实现变更假红**）。
> ④/⑤ 是**步 1（读/写侧）**的判据，已在 `C104` 落地。

---

## 8. 明确不做（写清以便反驳）

1. **Points / Lines 的实例化**（three.js 同款放弃；`GLTFLoader.js:1705-1718`）。
2. **`_FEATURE_ID_*` 等自定义逐实例属性**（属 `EXT_mesh_features` 范畴，另立条目）。
3. **2.1 External Assets 的"文件级多实例"** —— 那是 `V6.10`，与本节**不同轴**（2.0 期扩展 vs 2.1 核心；官方原文"1000 实例只加载一次"指的正是 External Assets）。
4. **实例化 + 蒙皮 / 动画**（本库无蒙皮）。
5. **实例化 + LOD / 剔除 / 分批策略**（库给机制不给策略）。
6. 不为实例化去改 GL 的 texture array 路线（两条正交）。
7. **逐实例包围体展开 / 让实例化参与视锥剔除**（VSG 有 `ArrayState` 子类逐实例展开供 `ComputeBounds`/Intersector 用；asg 把剔除与 LOD 留给消费方 ⇒ **照此不做**，判据里也不收）。
8. **不改非实例化 draw 的透明排序键**（继续用"世界矩阵平移分量"⇒ `V6.1` 的"非透明项逐位不变"判据继续成立，见 §4.1）。

---

## 9. 待拍板（`I1`~`I5`）

| # | 问 | 选项 | 建议倾向（**本页不拍板**） |
|---|---|---|---|
| **I1** | **路线** | ① 只 C（数据侧）② 只 A（绘制）③ **C → A 分期** ④ B（`SV_InstanceID` + 缓冲） | ✅ **已定（2026-10-16「参考着来」）= 路线 A**；`C` 降级为 **A 的可选前置步**（只补读/写落盘、消掉"硬拒"）；**反对 ④** |
| **I2** | **落点形态** | ① **新节点类型**（VSG 同款）② 给 `Geometry` 加实例字段 ③ 复用 `MatrixTransform` + 约定（不入库） | ✅ **已定（2026-10-16「参考着来」）= ①**；⚠️ 但 VSG 的**"专用叶子"不抄**（见 §3 末 / §14） |
| **I3** | **契约面** | ① **只喂内置 VS**（ABI 零改动）② 同时让 T1 用户 shader 支持 | ✅ **已定 = ①**（照 DG/VSG：实例化本身就是"**专用管线**"—— VSG 把逐实例数组绑到固定槽 6..9 且需专用 ShaderSet ⇒ 不是普通材质顺带能用），见 §5 |
| **I4** | **写侧口径** | ① 默认**写**（+ `extensionsUsed`、**不进** `extensionsRequired`，同 `C43`/`C66` 口径）② 默认不写、显式选项才写 ③ 也支持进 `extensionsRequired` | ✅ **已定 = ①**（写侧默认只进 `extensionsUsed`，降级友好）；**读侧无论如何必须认 `required` 写法**（真实资产就那么写）。⚠️ **2026-10-16：规范原文给出反向 should（无回退机制 ⇒ 应当写 `extensionsRequired`）⇒ 待重拍**（见 §14.4 与 `verification/instancing.md` §5） |
| **I5** | **归属口径（与 `D102` 的冲突点）** | ① 判据维持"**Ratified**"字面 ⇒ 该扩展属**桥**（但桥已摘除 ⇒ 无处落）② 判据改为"**有官方规范文本 + 主流实现共识**" ③ 明确"2.0 期 `Vendor/` 扩展**也归库本体**" | ✅ **已定（2026-10-16，用户拍板）**：判据改为「**本体的 `nodes` / 贴图 / 几何等能否承载该扩展**」（比 ②③ 更彻底 —— **默认归库**，只有"本体承载不了"才外放）⇒ 本条归**库本体**；`D102` 原地标注修订 + `backlog.md`「2026-10-16」专条（见 §12） |

---

## 10. 分期建议（若 `I1` 取 ③）

| 步 | 内容 | 判据 | 估时 |
|---|---|---|---|
| **步 1（C）** | ✅ **已落地（2026-10-16，`C104`）** —— 读侧：`attributes` → 逐实例 TRS，**展开成 N 个 `MatrixTransform`**（零渲染改动、共享同一份 mesh）+ 该扩展进 `kSupportedExtensions`（消掉"硬拒"）；写侧：`Builder::fold_instancing` **反向折叠** + `extensionsUsed`；`build_accessor` 补 `VEC4`（`ROTATION`） | ✅ §7-④ 校验器（`gltf_external_validate_instancing`，`numErrors = 0`）+ 往返（折叠稳定 + 逐字节确定）；✅ §7-5 零扰动（不同几何 / 单子节点**不折**） | ~1 天（实际 ≈1 天） |
| **步 2（A，现代三端）** | ✅ **已完成（2026-10-16）**：`C105` = 阶段 A/B（`asg::InstancingNode` 三数组 + `instance_count()` + 序列化 · 收集层两种落法 + `RenderPath::supports_instancing()` · `ObjectFactory` 补 `Vec4Array`/`MatrixTransform`/`InstancingNode`）；`C106` = **阶段 C/D**（实例率顶点槽 1 + `NumInstances = N` + 单列实例化 PSO + `record_instanced.hlsl` 的内置 VS 合成 + 实例缓冲缓存/脏检查/保活 + `ModernPath` 翻开关 ⇒ **现代三端真的走一次提交**；GL 仍 `false` ⇒ 继续展开） | ✅ §7-①/②/③（门禁 3 条，GL 侧只有跨实现档） | ~1.5~2 天（实际 ≈2 天） |
| **步 3（A，GL 端）** | ✅ **已完成（2026-10-17，`C107`）** —— 不折入世界矩阵的实例化路径 + 实例化版 GL VS（矩阵整槽 `ATTRIB13/14/15` + 惰性实例化 PSO + `DrawIndexed(NumInstances=N)`）；⚠️ 途中定位 DG GL 端 HLSL→GLSL **矩阵构造器被转置**（`troubleshooting/gl_backend.md` §8.18）⇒ VS 改逐分量点积 | ✅ §7-1/2/3（四端齐；四端同端 replica **`max=0` 逐像素相同**） | ~1~1.5 天（实际 ≈1 天） |
| — | **前置** | **✅ `I0` 探针已跑通**（§11，2026-10-16，四端全绿，`gpu_instancing_*` 4 条） | — |

### 10.1 步 1 的落地口径（`C104`，作为口径真源记录）

| # | 口径 | 落点 |
|---|---|---|
| 1 | **读侧 = 展开**：逐实例 `M_i = T_i · R_i · S_i` 各建一个 `MatrixTransform`，全部挂**同一份** `mesh` 节点（只 `build_mesh` 一次）⇒ **零渲染改动**、画面正确。节点自身 TRS 在**外层**（`MatrixTransform` 或 `Group`），扩展给的逐实例 TRS 在**内层** | `src/io/gltf_read.cpp::read_instance_matrices` / `add_mesh_or_instances` |
| 2 | **属性缺省 = 单位变换**（规范）；`ROTATION` **非单位先归一**（否则 `rotate()` 带进缩放）、**零四元数** ⇒ 该实例按无旋转 + warn 一次；三个属性 `count` 不一致 ⇒ warn 一次并取**最小值**（不越界）；未知属性名（`_COLOR_0` 等私货）⇒ 忽略 + warn | 同上 |
| 3 | **读侧必须认 `extensionsRequired` 写法**（真实资产就这么写）⇒ 该扩展进 `kSupportedExtensions`；**写侧仍只进 `extensionsUsed`**（`I4`；规范另有反向 `should` ⇒ **待重拍**，见 §14.4） | `gltf_read.cpp:138-149` / `gltf.cpp` 的 `extensionsUsed` 块 |
| 4 | **写侧 = 反向折叠**（`Builder::fold_instancing`）：子节点是「**≥ 2 个** `MatrixTransform`、各自**恰好 1 个**子节点、且都指向**同一份** `Geometry` **对象**（指针相等）」⇒ 折回扩展（该 node 写 `mesh` + `attributes` 三个 accessor，被折的子节点**不再**单独写出）。**判据刻意收窄**：出现**第二种几何** / 只有**一个**子节点 / 矩阵**镜像或退化**（行列式 ≤ 0 或 `decompose` 失败）⇒ **一律不折**（保持原样 ⇒ 零扰动） | `src/io/gltf.cpp::fold_instancing` |
| 5 | ⚠️ **顺带的口径后果**：用户**手写**的「同一组下 ≥ 2 个变换共享同一 `Geometry` **对象**」会被写出器折成实例化（语义等价、但 JSON 形态变了）。这是**有意的**（读→写往返要保持"实例化"这件事本身），也在 `reference/gltf_support.md` 登记；若将来要求"绝不自动折叠"，应加**显式选项**（当前无消费者 ⇒ 不做） | 本条 |
| 6 | 逐实例属性**总是写满三件套**（`TRANSLATION` / `ROTATION` / `SCALE`）⇒ 产物确定、逐字节可重复；每实例 **40 B** + 3 个 accessor / 3 个 bufferView | 同上 |

### 10.2 步 2 的落地口径（`C106`，作为口径真源记录）

| # | 口径 | 落点 |
|---|---|---|
| 1 | **实例缓冲布局固定 40 B / 实例**（`T` 12 B + `R` 16 B + `S` 12 B，元素偏移 0 / 12 / 28，**不压缩、不变体**），与 `modern_pipeline` 的 `instance_elements`（槽 1、`InstanceDataStepRate = 1`）**一一对应** ⇒ 着色器无分支。缺省的逐实例分量写**单位值**（`t = 0` / `q = (0,0,0,1)` / `s = 1`） | `src/backend/vertex_layout.h::k_instance_stride` · `geometry_cache_modern.cpp::pack_instances` · `modern_pipeline.cpp::instance_elements` |
| 2 | **一个 `InstancingNode` 的逐实例数据 = 一份缓冲**，纳入几何缓存既有机制：键 = **三个数组的数据指针**（`tuple`）、脏检查 = 三个 `ModifiedCount` + 实例数、**保活** = 条目持三个数组（键不悬空）。⚠️ 与顶点缓冲的**关键差异**：逐实例数据是**可动数据**（逐帧改 `T/R/S` 就是动画）⇒ 数据一变就**重建**，故**故意不进**分帧额度（`budget_left`）—— 纳入只会让动画"逐帧长出来"，省不下东西 | `geometry_cache_modern.h/.cpp` 的 `ensure_instances` / `find_instances` / `InstanceProbe` |
| 3 | **创建点唯一**：主线程的 `render_frame` 预热段（阶段 1d）调 `ensure_instances`（**建**）；绘制期（含 worker）一律 `find_instances`（**只查不建**，未命中即跳过该 draw）—— 与顶点缓冲 `M3b` 口径同款。`query_instances` 走 `map::find`（**不**用 `operator[]`：它是"只查"语义且可能被多 worker 并发进入） | `modern_path.cpp` 阶段 1d / `draw_item` |
| 4 | **fail-closed（`I3`）**：逐实例属性**只喂内置 VS** ⇒ 带**自定义 shader** 的几何即使挂了 `InstancingNode` 也**不走实例化**（`draw_item` 直接跳过该 draw）—— 它的 PS/VS 没有逐实例输入，画出来必错；实例化 PSO 建失败时同样跳过（**不**退回普通档：槽 1 无人读时 `NumInstances > 1` 会把同一位置重复画 N 遍） | `modern_path.cpp::draw_item` |
| 5 | **实例化 PSO 的 per-material SRB 必须单独预热**（SRB 缓存键含 PSO）⇒ 阶段 1b 对 `item.instancing != nullptr` 且 `shader_name` 为空的项额外预热一份；预热实现抽成单点 lambda（普通档 / 实例化档只有 PSO 一项不同） | `modern_path.cpp` 阶段 1b |
| 6 | **透明队列排序键**：实例化项 ⇒ **逐实例平移 `T_i` 的 AABB 中心**经 `world` 变换（一个 draw 覆盖 N 个位置 ⇒ 给它一个原点）；非实例化项 ⇒ `world` 的平移分量（**逐位不变**）。⚠️ 不是 VSG 那种"包围球"：那需要**使用方显式提供 `dsphere` bound**，asg 没有这套机制（§8-7）⇒ 退化为"聚合中心" | `src/backend/scene_collect.h::sort_origin` · `record_traversal.cpp::sort_transparent_to_back` |
| 7 | **提交次数可读**（判据 ① 的唯一载体）：`RenderEngine::last_draw_calls()` = 该帧实际下发的 `Draw`/`DrawIndexed` 次数（`true ⇔ 恰好一次提交`：无顶点几何改为返回 `false` ⇒ 计入 `skipped_draws` 而不是 `submitted_draws`）。并行路径**按 worker 分槽**汇总后再并入进程级全局（非原子全局，worker 直写即数据竞争） | `render_engine.h/.cpp` · `upload_stats.h::submitted_draws` · `modern_path.cpp::draw_item`/`record_parallel` · `gl_compat_path.cpp` |

---

## 11. 附录：动手前必须实测的探针（`I0`，**✅ 已跑通 2026-10-16，四端全绿**）

> **结果落点**：工具 `asg_verification/instancing_probe`；事实表 `docs/verification/instancing.md`；
> 门禁 `gpu_instancing_{d3d11,d3d12,gl,vk}` **4 条**（实测 ≈2.1 s）。

| # | 探针 | 为什么要测 / **实测结果** |
|---|---|---|
| ① | **四端最小实例化 PSO 真跑通**：`PER_INSTANCE` 元素 + `DrawIndexed(NumInstances > 1)`，读回逐像素校验 | §2.5 只是"DG 有代码路径"，**本仓从未跑过** ⇒ **✅ 四端像素级正确**（每色恰 **256 px** = 16×16 整数块，x 重心 15.5 / 31.5 / 47.5） |
| ② | **GL：同一 PSO、连续两个实例化 draw 组、各自不同实例缓冲** | 决定 GL 侧是"照 A 做"还是"再绕一层" ⇒ **✅ 四端都按 draw 生效（含 GL）** —— §8.3 那条"不重放"**不含顶点缓冲** ⇒ **照 A 做**，**不必**退化成"每 draw 一 PSO" |
| ③ | **逐实例元素是否进 `InputLayout` → PSO 变体**：建 PSO 时是否报错 / 是否必须新变体 | 定 §5 的变体成本 ⇒ **✅ 属 PSO 维度**（含 / 不含逐实例元素的两种布局各自建 PSO 并**共存** ⇒ 换布局只**多一份**，**非乘性膨胀**）；且带逐实例元素的 PSO 也能跑 `NumInstances=1`（可与非实例化几何**共用**） |
| ④ | **合成次序**：节点自身 TRS 在外层、逐实例 TRS 在内层（`M_world,i = M_parent × M_node × (T_i·R_i·S_i)`） | **✅ 已核**（2026-10-16 取到原文「Transformation Order」：`WorldPosition = NodeWorldXform * InstanceXform * VertexPosition`）+ 三方实现（three.js / Babylon）**一致** ⇒ 本项是 **CPU 侧数学**，不属 DG 探针范围 |
| ⑤ | 逐实例 `ROTATION` 的**归一化整型**（`BYTE`/`SHORT` normalized）在本仓反量化路径上是否已可用 | **✅ 已确认**：DG 层 `VT_UINT8` + `IsNormalized` 四端传值正确（探针 `P5`）；原文明确 `ROTATION` 允许 FLOAT / **BYTE(normalized)** / **SHORT(normalized)**；本仓读侧 `C57` 已有通用反量化 ⇒ 只需接上 |

---

## 12. 点名：归属口径与 `D102` 的字面冲突（**本页不擅改决策账本**）

| 事实 | 证据 |
|---|---|
| `EXT_mesh_gpu_instancing` 的规范文档路径在 **`extensions/2.0/Vendor/`** | three.js `GLTFLoader.js:1678`、`GLTFExporter.js:3529` 两处注释 |
| 对照：`EXT_texture_webp` / `KHR_texture_basisu` 等在 **`extensions/2.0/Khronos/`**（`D102` 把它们判归**库本体**） | `decisions.md` `D102`；`roadmap_v6.md` `V6.8` 行 |
| `D102` 的字面判据 = "**是不是 Khronos 注册（Ratified）**的 glTF 扩展" | `decisions.md` `D102` |
| 但 roadmap 已把本条登记为**库本体**条目，且**桥已整体摘除**（只剩占位仓、不产出 target） | `roadmap_v6.md` §B.1 `V6.5`；`CHANGELOG` `C64` |

⇒ 若按目录（`Khronos/` vs `Vendor/`）严格判，本扩展会落到**桥**，而**桥今天不存在** ⇒ 无处落。**✅ 已收口（2026-10-16，用户拍板）**：用户直接**换掉判据** —— 现行 `D102` 判据 = 「**本体的 `nodes` / 贴图 / 几何等数据结构与渲染机制能否承载该扩展**」（**默认归库本体**，因目标是**全面支持 glTF**；只有"本体实在承载不了"才外放桥 / assimp / 三方）⇒ **目录归属（`Khronos/` vs `Vendor/`）不再是判据**，本条归**库本体**。回写 = `decisions.md` `D102`（原地标注）+ `backlog.md`「2026-10-16：glTF 扩展归属判据修订」。

---

## 13. 交叉索引

`roadmap_v6.md` §B.1 `V6.5` / §C.1 批次 4 / §C.2 · `planning/target_format_mapping.md` **§2.6**（合并/批组几何 → `EXT_mesh_gpu_instancing`）· **§5.2**（实例化绘制，标注"先评估：会加 PSO/绘制维度"）· **§11.1~11.3**（External Assets，`V6.10` 那条轴）· `troubleshooting/gl_backend.md` **§8.3 / §8.5**（GL per-draw 不重放 + attribute 折入）· `decisions.md` **`D82`**（ABI 冻结）/ **`D84`**（判据口径）/ **`D102`**（归属判据 —— 2026-10-16 修订为「**本体能否承载**」= `I5` **收口**）· `planning/normal_ao.md` §4（"不碰 T1"的同类降险先例）· `planning/msaa.md`（"单列变体 vs 乘性膨胀"的先例）

---

## 14. 仍不确定的清单（2026-10-16 整理；三类 = 未核 / 未实测 / 未拍板 + asg 特有）

> 口径：能当场查的都查了（下表 ✅ 已消）；**剩下的每一条都要么需联网/外部信息，要么需实机探针，要么需你拍板** —— 不写"大概没问题"。

### 14.1 已当场消掉的（原不确定项 → 结论）

| 原不确定 | 结论 | 来源 |
|---|---|---|
| 某属性缺失时的语义 | **缺省 = 单位变换**（平移 0 / 单位四元数 / 缩放 1） | three.js `GLTFLoader.js:1756-1784` |
| 逐实例变换的相乘顺序 | **`T·R·S`**（three.js `Matrix4.compose`） | three.js `GLTFLoader.js:1784` |
| 三属性 `count` 不一致怎么办 | 参照实现**只取首个、不校验** ⇒ asg 可自行决定（建议 **fail-closed 拒绝**，比参照更严） | three.js `GLTFLoader.js:1751` |
| 空 `attributes` | 参照实现**视为无效**（放弃该节点） | three.js `GLTFLoader.js:1739-1743` |
| 拿 three.js 的 `DamagedHelmetGpuInstancing.gltf` 当测试资产 | ❌ **不可** —— 该目录下**无 LICENSE 文件**（`search_file LICENSE*` = 0 命中）⇒ 许可不明 | 本地核查 |
| 校验器注册怎么加 | 模式已明确：`tests/CMakeLists.txt:60-63` 的 `ASG_GLTF_VALIDATOR` 缓存变量 + 逐条 `add_test`（仿 `:130`），资产由 `[io][gltf]` 用例写出并保留 | 本地核查 |

### 14.2 未核（信息缺口，需联网或仓外信息）

| # | 不明项 | 影响 | 处置 |
|---|---|---|---|
| 1 | **Khronos 规范原文**（逐实例 TRS 与节点自身 TRS 的**合成次序**；是否 Ratified；`count` 一致性是否强制） | **✅ 已核（2026-10-16）**：次序 = `WorldPosition = NodeWorldXform * InstanceXform * VertexPosition`（「Transformation Order」）；状态 = **Complete, Ratified**（规范文档虽在 `Vendor/` 目录 —— 正是 §12 那个"**目录 ≠ 注册状态**"的事实）；`count` **必须**一致；`ROTATION` 允许 FLOAT / **BYTE(normalized)** / **SHORT(normalized)**；⚠️ 且规范用 **should** 要求把该扩展写进 `extensionsRequired` ⇒ **与 `I4` 冲突**（见 §14.4） | **✅ 已消**（摘要与出处见 `verification/instancing.md` §5） |
| 2 | VSG 配套 ShaderSet 的**绑定 6..9** 是否真落地 | 只影响"抄 VSG 抄到什么程度" | 查 vsgExamples / 相关仓（非本仓） |

### 14.3 未实测（探针 `I0`）

- **✅ ①~⑤ 已全部跑通（2026-10-16，四端全绿）**：逐条实测结果见 §11 表；事实表
  `verification/instancing.md`；门禁 `gpu_instancing_{d3d11,d3d12,gl,vk}` **4 条**已注册。
- **⑥ 官方校验器对实例化的校验强度**（是否校 `attributes` 的 `count` 一致 / 是否认得该扩展）—— **仍未做**：
  需要一份带该扩展的资产（等写侧落地或手工造）；写侧判据 §7-④ 的"牙齿"取决于它。⚠️ 但规范原文已明写
  "用该扩展的文件**应当**写进 `extensionsRequired`" ⇒ 校验器大概率只报 Info（同 `EXT_texture_avif`
  的形态），**期望值应放低**。

### 14.4 未拍板（口径 + **asg 特有且必须现在想清的四条**）

| # | 问题 | 为什么是 now-or-never |
|---|---|---|
| `I3` | 契约面：只喂内置 VS（不碰 T1）还是也让 T1 用户 shader 支持 | ✅ **已定 = 只喂内置 VS**（照 DG/VSG，§5） |
| `I4` | 写侧：默认写 / 只进 `extensionsUsed` / 是否也支持写 `extensionsRequired` | ✅ **已定 = 默认只进 `extensionsUsed`**（降级友好）；读侧认 `required` 写法。⚠️ **2026-10-16 新事实（规范原文已核）**：规范用 **should** 要求"用该扩展的文件**应当**写进 `extensionsRequired`" —— 理由是**该扩展没有非实例化回退机制**，不支持的加载器会渲染出**错误结果** ⇒ **本项待重拍**（① `extensionsUsed`（现定）/ ② `extensionsRequired`（合规范）/ ③ 由选项开关；详见 `verification/instancing.md` §5） |
| `I5` | 归属口径（`Vendor/` vs `D102` 的"Ratified"；桥已摘除 ⇒ 无处落） | ✅ **已定（2026-10-16）**：判据修订为「**本体能否承载**」⇒ 归**库本体**（`D102` 原地标注 + `backlog.md`「2026-10-16」专条，§12） |
| **a** | 新类型叫什么、放哪 | ✅ **已定（2026-10-16 用户）**：文件 `include/asg/nodes/instancing_node.h`、类型 `asg::InstancingNode`（合 `C6` 的"文件随主类型名"；与 VSG 逐字对齐的另一选择 = 文件 `instance_node.h`） |
| **b** | ⚠️ 透明队列的排序键（实例化后一个 draw 覆盖 N 个位置） | ✅ **已定（照 DG/VSG）= 见 §4.1**：非实例化**保持现状**（世界矩阵平移分量 ⇒ 不动 `V6.1` 的逐位判据）；实例化 ⇒ **实例组聚合包围球中心**；**不拆实例** |
| **c** | ⚠️ `DrawItemData.world` 在实例化下的语义 | ✅ **已定**：槽里**仍写 `world`**，语义 = **该实例组的父级世界矩阵**（= 父链 × 实例节点自身 TRS），着色器里再乘逐实例 `T·R·S` ⇒ **240 B 载荷零改动**（与 §3 的合成次序一致；`normal_matrix` 亦在着色器里与逐实例旋转/缩放复合） |
| **d** | ⚠️ GL 端"不折入世界矩阵"的粒度 | ✅ **已定（`I0`-② 实测后，2026-10-16）**：**只让实例化几何走旁路**（既有 GL 路径**逐位不变**，合"零扰动"纪律）—— 探针已证"同 PSO 连换实例缓冲"在 GL **可行**（§11-②）⇒ **不需要**"每 draw 一 PSO"那种更粗的粒度；旁路面**越小越好** |
| e | 包围体 / 剔除：要不要像 VSG 那样**逐实例展开**供剔除用 | ✅ **已定 = 不做**（asg 把剔除/LOD 留给消费方）⇒ 已写进 §8 第 7 条 |
| f | 实例化与 `V6.6`（阴影视图）/ `V6.7`（位通道接线）的组合 | ⏭ **不是现在要定**（属 `V6.7` 的消费者时机；照"必要再讨论"） |
