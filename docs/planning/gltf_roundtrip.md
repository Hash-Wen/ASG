# glTF 往返（read ↔ write）—— 独立类别（2026-10-23）

> **状态**：评估（本页只盘面，不改代码）
> **为什么单列**：往返的缺口横跨几何 / 材质 / 扩展 / 动画 / 蒙皮，逐个"顺手补"会让每一条支线都背一份隐性债。
> 按"一类问题、一套判据、一次做完"处理。

## 1. 判据先定：**语义等价**，不是逐字节

写出的文件不可能与输入逐字节相同（节点编排、accessor 复用、`matrix` vs TRS 都会变）。
所以判据只能是**语义等价**：

```
read(A) → write(B) → read(C)
要求：C 与 A 在"我们支持的面"上等价（结构 + 数值容差），且 **B 不触发任何 write warn**。
```

- **结构**：节点树形状、几何 primitive 数、材质数、动画条数/通道数、光源数；
- **数值**：顶点/索引逐值相等（容差 0）、变换容差 `1e-5`、动画关键帧容差 `1e-5`；
- **告警**：`write_gltf` 的每一条 `warn` 都是一处"信息丢失"，必须为 0（或显式白名单）。

## 2. 现状盘点（读 vs 写）

> ⚠️ 本表是**动手前**的快照（`gltf.cpp` 尚未拆分、R1~R4 未做）。已完成的项见 §3 的 ✅；
> 证据列改为**文件名（不带行号）**，指向拆分后的落点，避免行号漂移。

### A. **读得进、写不出**（往返会丢）

| 面 | 读侧 | 写侧 | 证据 |
|---|---|---|---|
| **蒙皮 `skins[]`** | ✅ 解析关节 + IBM，挂 `SkeletonData` | ✅ **现已写**（R1） | `gltf_builder_anim.cpp` |
| **`JOINTS_0` / `WEIGHTS_0`** | ✅ 读进 `Geometry::joints_array` | ✅ **现已写**（R1） | `gltf_builder_scene.cpp` |
| **顶点量化/归一化整型** | ✅ 反量化 | ❌ 只出 float（`UNSIGNED_BYTE/SHORT` 全丢） | `gltf_builder_scene.cpp` |
| **`sparse` accessor** | ✅ 支持 | ❌ 不写（反量化后写成 dense，尚可） | `gltf_read.cpp` |
| **`EXT_meshopt_compression`** | ✅ 支持 | ❌ 不写（解压后写 dense，尚可） | `gltf_read.cpp` |
| **`KHR_texture_transform`** | ✅ | ✅ **现已写**（R4，7 通道） | `gltf_builder_assets.cpp` |
| **`KHR_materials_sheen`** | ✅ | ✅ **现已写**（R4） | `gltf_builder_assets.cpp` |
| **`KHR_texture_basisu`** | ✅（第二源） | ❌ 写出的是解码后的图 | `gltf_read.cpp` |
| **morph targets** | ✅（现已实现） | ✅（现已实现） | `geometry_cache_modern.cpp` |

### B. **写得进、读不出 / 语义不对等**

| 面 | 现象 | 证据 |
|---|---|---|
| 自定义 shader | 写侧**无落点**，静默忽略 | `gltf_builder_assets.cpp` |
| 采样器各向异性 | glTF 无字段 ⇒ 丢 | `gltf_builder_assets.cpp` |
| 采样器 `wrapR` | 按 U 写 | `gltf_builder_assets.cpp` |
| 相机 | 只支持 `maths::perspective()` 的**对称**形态 | `gltf_builder_scene.cpp` |
| 光源类型 | 只出 directional/point/spot | `gltf_builder_scene.cpp` |
| 平面子树包围体 | 尺寸为 0 的轴导致 2.1 `box` 写不出 | `gltf_builder_scene.cpp` |

### C. 已知的**结构性**不对等（最容易被忽视）

1. **`MatrixTransform` 一律写 `matrix`**：读侧要 `decompose` 才能被动画驱动。
   已经因此踩过坑（往返后动画通道全失效，见 `V7.5` 往返单测）。
   ⇒ 写成 **TRS** 更"可动画"（glTF 最佳实践），但会改动既有往返测试的期望。
2. **动画已写、蒙皮未写**：一个带蒙皮的资产往返后**动画还在、蒙皮没了**，
   结果是"动画在驱动关节，但网格不跟着动"——比两者都没有更糟（会误判成"蒙皮坏了"）。

## 3. 建议的推进顺序（按"对称性收益 / 风险"排）

| 批 | 内容 | 判据 |
|---|---|---|
| **R1** | ~~**蒙皮写出**（`skins[]` + `JOINTS_0/WEIGHTS_0`）~~ ✅ **已完成** | CesiumMan 往返后**仍能蒙皮**（复用 `gpu_skin_bind_pose` / `gpu_skin_animates`） |
| **R2** | ~~**`matrix` → TRS**~~ ✅ **已完成**（分解 + 重新组合比对，超容差才退回 `matrix`，`gltf_builder_scene.cpp:66-127`） | 往返后**动画仍可驱动** |
| **R3** | ~~**warn 归零**~~ ✅ **已完成（2026-10-27）**：`tests/io/roundtrip_warn_test.cpp` 两条用例 —— ①全部资产往返**零未归类告警**；②自造探针场景**确实触发**三条规范边界告警并命中白名单（证明白名单不是装饰） | `[io][roundtrip][warn]` 两条用例 |
| **R4** | ~~材质扩展对等~~ ✅ **已完成（2026-10-27）**：`KHR_texture_transform`（7 通道）/ `sheen` / `emissive_strength` 写侧早已实现，本次补**逐字段往返判据**（`tests/io/roundtrip_material_test.cpp`）；实例化无损往返也补上判据（`tests/io/roundtrip_instancing_test.cpp`，含"文件里必须出现 `EXT_mesh_gpu_instancing`"与"回读后仍是 `InstancingNode`"两条反降级断言） | 逐字段往返相等 ✅ |
| **R5** | 顶点格式保真（量化/归一化） | 可选；当前"解量化成 float"语义无损，只是文件变大 |

## 4. 门禁形态（建议）

```
gpu_rt_<asset>  :  read → write → read，跑 §1 的三类断言（结构 / 数值 / warn=0）
```
资产集：`InterpolationTest`（动画）、`CesiumMan`（蒙皮 + 动画）、`ToyCar`（材质/贴图/多 primitive）、
外加一个**自造**的"全特性小场景"（灯/相机/实例化/透明/双面），保证覆盖不依赖外来资产。

## 5. 不做的事（明确划界）

- **不追求与输入逐字节一致**（节点编排/accessor 复用本来就不同）；
- **不做 `morph`**（读侧也没有，属能力缺口，不属往返缺口）；
- **不引入压缩写出**（`meshopt`/`draco`）：解压后 dense 写出语义无损，属体积优化。

## 6. R3 回写：`write_gltf` 的 28 条告警分类（2026-10-27）

判据落地为 `tests/io/roundtrip_warn_test.cpp`（两条用例，tag `[io][roundtrip][warn]`）：
**全部资产零未归类告警** + **探针场景确实触发并命中白名单**（防"白名单空转"的假绿）。

| 类别 | 例子（行号为 2026-10-27 快照） | 处置 |
|---|---|---|
| **调用方前置条件**（属"用错了"，报警正确） | 根对象不是 Node（core:51/59）、空数据/非法元素宽（core:195/205/220）、几何缺位置（scene:502） | **不修**：写器应当拒绝而不是猜 |
| **glTF 规范边界**（无对应概念） | 自定义 shader（assets:251）、采样器 `wrapR` 与 U 不同（assets:185）、各向异性（assets:191）、2.1 `box` 零尺寸轴（scene:398）、相机非对称透视（scene:781） | **白名单 + 理由**（已在测试里登记前三条；其余按需增补） |
| **能力缺口（真丢信息，值得后续做）** | `KHR_texture_transform` **未写出**（读侧支持、写侧无落点）；`InstancingNode` 无损写出失败（scene:313/454/476）；贴图文件写失败（assets:89） | **登记为后续项**，不放进白名单 |

**R4 现状**：`KHR_materials_sheen`（两张贴图 + 因子）与 `KHR_materials_emissive_strength` **已写出**；
缺口只剩 **`KHR_texture_transform`** 与实例化的无损往返 —— 这两条是 R4 的实际剩余范围。

**R1/R2 的实现位置**（供复核）：蒙皮 `gltf_builder_anim.cpp:37..95`（`pending_skins_` → `skins[]` + IBM）、
`JOINTS_0/WEIGHTS_0` 在 `gltf_builder_scene.cpp:555..575`；TRS 在 `gltf_builder_scene.cpp:66..127`。
### 6-1. R4 判据回写（2026-10-27）

`tests/io/roundtrip_material_test.cpp`（tag `[io][roundtrip][material]`）：

- 7 个通道各写一份**互不相同**的 `KHR_texture_transform`（offset / rotation / scale / texCoord 全不同）
  ⇒ 回读逐字段相等。用同一组值测不出"通道串位"这类复制粘贴错误，**故刻意取不同值**；
- 同时断言文件文本里**确实出现**三个扩展名 —— 否则"内存里有值、文件没写"会被误判成通过；
- `KHR_materials_sheen`（颜色/粗糙度因子）与 `KHR_materials_emissive_strength` 一并断言。

**副作用观察（写进这里免得以后误判）**：读侧把"每通道变换"折成**唯一一条 UV 的有效变换**（`TT1` A 路线），
当 7 个通道**互不相同**时会 warn「各通道变换不一致或需要多套 UV ⇒ 该变换已忽略（UV 保持原样）」。
数据层字段仍然完整保留（本用例验证的就是数据层），但**渲染不生效** —— 这是既定设计边界，
不是往返缺陷；要真正支持逐通道变换需要多套 UV 通道（`TEXCOORD_1`），属独立能力项。
### 6-2. R4 实例化判据回写（2026-10-27）

`tests/io/roundtrip_instancing_test.cpp`（tag `[io][roundtrip][instancing]`）。写侧有一条**降级路径**：
无单几何子 / accessor 建失败时 warn 并"按普通组写出"（`gltf_builder_scene.cpp:311-316`）。
降级后节点**还在**，但"一次提交画 N 实例"的语义已经丢了 —— 只看"节点数没变"会被骗过。故三条断言：

1. 产物 JSON 里**必须出现** `EXT_mesh_gpu_instancing`（证明走的不是降级分支）；
2. 回读后**仍是** `InstancingNode`（而不是被展开成 N 个 `MatrixTransform`）；
3. 逐实例 T/R/S **逐元素相等**（三个实例刻意取不同值，能发现索引错位）。

实测 75 断言全绿。

**至此 glTF 往返的 R1~R4 全部收口**；仅剩 **R5（顶点量化/归一化保真）**，属可选优化
（当前"解量化成 float"语义无损，只是文件更大）。