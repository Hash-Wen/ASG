# 实例化（`EXT_mesh_gpu_instancing`）四端实测 —— v6 `V6.5` 的 `I0` 结果

> **性质**：**实测事实表**（DG 层能力面），供 `planning/instancing.md` 的 `I0` 前置收口。
> **日期**：2026-10-16 ｜ **工具**：`asg_verification/instancing_probe`（不经 asg 封装、直链 DG 四后端）
> **结论**：**四端 7 条判据全绿**（`P6` 规模档需 `--instances N` 按需触发；门禁常跑 `P1`~`P5` + `P7`，
> `gpu_instancing_{d3d11,d3d12,gl,vk}`，合计 **2.1 s**）。
> **边界**：本页只测 **DG 能力面**；"节点 TRS 与实例 TRS 的合成次序"是 **CPU 侧数学**，不在此探针内
> （见 §5）。`P7`（16 属性顶格 + 逐实例矩阵整槽）是 `V6.5` **步 3（GL 旁路）的硬前置** —— 见 §4。

## 1. 结论速览

| 判据 | 问题 | 四端结果 | 对 `V6.5` 的意义 |
|---|---|---|---|
| `P1-instance-attrs` | 逐实例元素（`PER_INSTANCE`，**两个**逐实例槽）+ `DrawIndexed(NumInstances=3)` 能否真跑通且数据正确 | ✅ ok | 实例化**能做**（不是"没崩"，是像素级对上） |
| `P2-instance-rebind` | 同 PSO 连续两次实例化 draw、各自换**实例缓冲**，第二次是否生效 | ✅ ok（**含 GL**） | ⭐ **GL 旁路粒度不必退化**（见 §3） |
| `P3-instanced-pso-noninstanced` | 带逐实例元素的 PSO 用于 `NumInstances=1` | ✅ ok | 实例化 / 非实例化几何**可共享同一 PSO** |
| `P4-dual-layout-pso` | 含 / 不含逐实例元素的两种 InputLayout 各自建 PSO 并共存 | ✅ ok | 逐实例元素属 **PSO 维度**（换布局只多一份） |
| `P5-normalized-instance-attr` | 逐实例属性用**归一化整型**（`VT_UINT8` + `IsNormalized`）传值 | ✅ ok | 规范允许的紧凑 `ROTATION`（BYTE / SHORT normalized）四端可用 |
| `P6-large-scale` | 一次 `DrawIndexedInstanced` 提交 N（`--instances N`，N>3）个实例的**规模与成本**（数据构建 / 缓冲创建 / 提交 / 端到端读回分段计时） | ✅ ok（按需，非门禁常跑） | 回答"一次提交能上多少实体"（**DG 层**成本，不含 asg 生产路径） |
| `P7-matrix-slot-16-attrs` | **16 个输入属性顶格**（GL `GL_MAX_VERTEX_ATTRIBS` 下限）+ 逐实例**矩阵整槽**（3 × `float4` = 4×3）能否建 PSO 并正确绘制 | ✅ ok（**含 GL**） | ⭐ GL 端实例化**唯一可行形态**的硬前置（见 §4） |

## 2. 方法与几何

- 靶：64×64 `RGBA8_UNORM` 离屏 + staging 读回（逐像素统计，**不靠"没崩"**）。
- 几何：一个 16×16 像素的小方块（NDC 半边长 `0.25`）+ 6 个 `UINT16` 索引；位置 = **逐顶点**属性 +
  **逐实例**位移属性；颜色 = **逐实例**属性（与位移分处两个槽 ⇒ 覆盖"多逐实例槽"）。
- 判据 = **颜色出现**（每色 ≥ 200 px，实际恒为 **256 px** = 16×16 整数块）+ **x 重心落在期望位置**
  （`16 / 32 / 48 ± 3`）。位置判据是必要的：只数像素数时"三次 draw 都画在同一处"也会通过。
- 实测数值（D3D11，另三端 `measured` 同样五项全 ok）：

  | 档 | 观测 |
  |---|---|
  | P1 | 红 `count=256 mean_x=15.50`；绿 `256 / 31.50`；蓝 `256 / 47.50` |
  | P2 | 红 `256 / 15.50`（draw 1）+ 蓝 `256 / 47.50`（draw 2） |
  | P3 | 黄 `256 / 31.50` |
  | P4 | 青 `256 / 31.50` |
  | P5 | 红 `256 / 31.50` |
  | P7 | 红 `768 / 31.50`（**三块分开**：每块 16×16=256，合计 768；判据用面积 ≥700 而非单块门限，见 §4） |

## 3. ⭐ 关键结论：GL 的"不重放"**不含顶点缓冲**

`troubleshooting/gl_backend.md` §8.3 记录的 DG GL 后端缺陷是「**同一个 PSO 的连续 draw 之间，任何变化都不
按 draw 重放**」，已实测的失效面是 **per-draw 换纹理 / dynamic uniform offset / `SetBufferRange` / inline
constants** 四类（asg 侧因此才有 texture array + attribute 折入的绕开路线）。

**本探针的 P2 把"顶点缓冲"这一面钉死了**：同一 PSO、`SetPipelineState` **只调一次**、两次
`SetVertexBuffers(SET_VERTEX_BUFFERS_FLAG_RESET)` + 两次 `DrawIndexed(NumInstances=1)`，各绑不同实例缓冲
⇒ GL 端读回**同时**出现左红（draw 1）与右蓝（draw 2）= **第二次的缓冲绑定确实按 draw 生效**。

⇒ **结论（对 `V6.5` 直接可用）**：GL 侧"同一 PSO + 每 draw 换实例缓冲"是**可行**的，
**不需要**把旁路粒度退化成"每 draw 一个 PSO"；实例化在 GL 上可以走"一次 PSO + N 次 draw（每次换实例
缓冲）"的常规形态。

> ⚠️ 该结论的适用范围：**只覆盖顶点缓冲（含逐实例槽）**；纹理 / SRB / uniform 槽的 per-draw 切换禁令
> **依旧成立**（§8.3 未被推翻，只是划清了边界）。

## 4. 辅助结论

- **逐实例元素属 PSO 维度**（P4）：`InputLayout` 含逐实例元素 ⇒ 该 PSO 与其"纯逐顶点"版本是**两个** PSO。
  换句说：GL 旁路若按布局分 PSO，成本是"每个布局**一份**"，**不随实例数增长**（不是乘性膨胀）。
- **共享 PSO**（P3）：带逐实例元素的 PSO 也能跑 `NumInstances=1`；此时 DG 走非实例化路径但实例槽按
  instance 0 取数据 ⇒ 实例化几何与普通几何**可以共用一份 PSO**（省一份变体）。
- **归一化整型可用**（P5）：`VT_UINT8` + `IsNormalized`（= `R8G8B8A8_UNORM` 语义）经 `InputLayout` 声明后，
  VS 侧按 `float4` 读到的值正确 ⇒ 规范允许的 `ROTATION` **BYTE / SHORT + normalized** 紧凑形态
  （见 §5）在四端都没有额外坑；asg 侧只需在读器做"整型 → 四元数反量化"（`C57` 已有的通用反量化路径）。
- **矩阵整槽可行**（P7）：16 个输入属性顶格（13 逐顶点 + 3 个逐实例 `float4` = 4×3 矩阵）+ 步进率 1，
  四端都能建 PSO 并正确绘制（三块 `count=768 / mean_x=31.50`）⇒ GL 端"CPU 预乘 `parent·T·R·S` 后按
  3 个 `float4` 整槽传下来"的形态**成立** —— 这是 `V6.5` **步 3（GL 旁路）的硬前置**，也是
  `record_vs_gl_instanced.hlsl` 布局（`ATTRIB13/14/15`）的依据。⚠️ 判据用**面积**（三块分开 ≥700 px）
  而非单块门限：只画一块 / 三块重叠 / 平移没生效时，覆盖仍 ≈256 会**假通过**。

## 5. 规范与三方实现核实（`I0` 的 ④，CPU 侧语义）

`planning/instancing.md` §14.2 记的"**Khronos 规范原文未核**"**已核**（2026-10-16 联网取原文
`extensions/2.0/Vendor/EXT_mesh_gpu_instancing/README.md`）：

| 项 | 规范 / 实现给出的答案 |
|---|---|
| **合成次序** | **`WorldPosition = NodeWorldXform * InstanceXform * VertexPosition`** —— 实例变换**先作用于顶点**，节点世界变换（含祖先链）在后；「Transformation Order」一节明确 |
| **实例 TRS 内部次序** | `InstanceXform = Translation * Rotation * Scale`（与普通节点局部 TRS 同序） |
| **缺失属性** | `TRANSLATION` / `ROTATION` / `SCALE` 全部**可选**（公式带 "(if present)"）⇒ 缺失等价单位值（规范未逐字写"视为单位值"，但语义等价） |
| **`ROTATION` 组件类型** | `VEC4`：FLOAT，或 **BYTE(normalized)**，或 **SHORT(normalized)** ⇒ 对应本页 P5 的实测面 |
| **`count` 一致性** | 同节点内所有属性 accessor **必须**同 `count` |
| **`extensionsRequired`** | ⚠️ 规范用 **should**："该扩展**没有非实例化回退机制**，使用它的文件**应当**把扩展写进 `extensionsRequired`" |
| **裁剪建议** | 实例按批绘制 ⇒ 建议把实例分组为"同位置单元"节点（各自带该扩展），**按节点包围盒裁剪** |
| **已知限制** | 同批次内**不能**给不同实例不同材质；**不能**对单个实例做动画 |

⚠️ **上表最后两行里的 `extensionsRequired` 一条与既有拍板冲突**：`planning/instancing.md` 的 **`I4`**
（"写侧只进 `extensionsUsed`"）与规范的 **should** 相反 —— 规范的理由（无回退机制、不支持方会渲染出错误
结果）是硬的。**待用户重拍 `I4`**（本探针只负责把事实摆出来，不改决策）。

**三方实现对照**（`I0` ④ 要求的"三分"）：

| 实现 | 合成次序 | 证据 |
|---|---|---|
| Khronos 规范原文 | `NodeWorldXform * InstanceXform` | 上表（联网取到原文） |
| **three.js r185** | 实例矩阵写进 `InstancedMesh.instanceMatrix`，节点 TRS 由 `mesh.matrixWorld` 承担 ⇒ 渲染时 `modelMatrix(=matrixWorld) × instanceMatrix` | `examples/jsm/loaders/GLTFLoader.js` 的 `GLTFMeshGpuInstancing`（本地源码） |
| **Babylon.js** | thin instance 承载：节点 / 祖先世界矩阵 × 实例矩阵（`world_instance = meshWorldMatrix × instanceMatrix`） | 官方仓库 `glTF/2.0/Extensions/EXT_mesh_gpu_instancing`（联网核） |

⇒ 三方一致：**节点（及祖先）世界矩阵 × 实例矩阵**，实例变换在**内层**。

## 6. 复现

```powershell
# 单端全判据（自判 + 断言同一条）
.build\bin\Debug\instancing_probe.exe -m d3d11      # 或 d3d12 / gl / vk
# P6 规模档（按需）：一次提交 N 个实例并分段计时
.build\bin\Debug\instancing_probe.exe -m d3d12 --instances 100000
# 门禁（4 条，2026-10-16 实跑 ≈2.1 s）
ctest --test-dir .build -C Debug -R gpu_instancing --output-on-failure
```

判据键：`P1-instance-attrs` / `P2-instance-rebind` / `P3-instanced-pso-noninstanced` / `P4-dual-layout-pso` /
`P5-normalized-instance-attr` / `P6-large-scale`（`--instances N`）/ `P7-matrix-slot-16-attrs`。
退出码：`0` 全过；`1` 自判失败；`2` `--expect` 不符。

## 7. 边界与未覆盖

- **未测**：逐实例 `float4x4`（**16 float** = 4 × `float4`）矩阵槽 —— P7 已覆盖 **4×3**（3 × `float4`）
  整槽，但那是 GL 属性预算（13 + 3 = **16 顶格**）下的**最大**形态；`float4x4` 再占 1 个属性槽 ⇒ **GL 上
  放不下**（超 16 上限），现代三端也不走矩阵整槽（走 T/R/S 向量合成）⇒ asg 设计**不需要**它，不补测；
- **未测**：`FIRST_INSTANCE_LOCATION`（`DrawIndexedAttribs::FirstInstanceLocation`）语义 —— 当前设计不需要；
- **未测**：实例数与裁剪的交互（规范建议的"同位置单元分组 + 逐节点包围盒裁剪"）—— 属 asg 侧实现决策；
- **CPU 侧**：合成次序的三方一致（§5）是**实现对照**，不是 GPU 实测；asg 侧落地后应由对拍用例（与
  "把实例矩阵预先 CPU 合成成普通节点"的等价场景比对）钉住 —— 记入 `V6.5` 实现期的判据。

## 8. 复核触发条件

出现下列任一情形，回来重跑本页：

1. DG 升级（尤其 GL 后端）⇒ **P2 必须重测**（本页结论是"顶点缓冲重放正常"，它一旦变化，GL 旁路粒度
   的整个前提就翻了）；
2. 转译器 / 后端支持的 `VALUE_TYPE` 集合变化 ⇒ 重测 **P5**；
3. 改动 GL 端逐实例**矩阵整槽布局**（`ATTRIB13/14/15` 顶格 16）或引入 `FIRST_INSTANCE_LOCATION` ⇒
   回来补测 P7 / 补 §7 的未覆盖项。
