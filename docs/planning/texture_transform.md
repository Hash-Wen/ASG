# `KHR_texture_transform` 落地评估（缺口 G3）

> **归属**：v6「质量 / 能力线」→ §B.2 **V6.11 读侧补强**（缺口 **G3**；来源 = 原生读器接管 glTF 后的真实资产清单
> `.ai_scratch/gltf_native/red_list.md`）。
> **日期**：2026-10-10（**仅评估 —— 本页不动代码**）。规范形态**已联网核实**（见 §1）。
> **结论要旨**：收益单一（真实资产里只有一处）、但**三条实现路线全部碰 T1 冻结面或两端语义** ⇒
> 先拍板 `TT1`~`TT4`（§6），**不建议现在动手**。

---

## 1. 规范形态（2026-10-10 联网核实）

来源：`KhronosGroup/glTF` → `extensions/2.0/Khronos/KHR_texture_transform/README.md`。

| 项 | 结论（原文口径） |
|---|---|
| 状态 | **Complete, Ratified by the Khronos Group** |
| 挂载位置 | **只能挂在 `textureInfo`**（`pbrMetallicRoughness.baseColorTexture` / `emissiveTexture` / `normalTexture` / `occlusionTexture` **各自一份**） |
| `offset` | `array[2]`，默认 `[0.0, 0.0]`（"UV 原点偏移，按**纹理尺寸比例**"） |
| `rotation` | `number`（弧度），默认 `0.0`；**绕原点逆时针**旋转 UV（等价于图像顺时针旋转） |
| `scale` | `array[2]`，默认 `[1.0, 1.0]` |
| `texCoord` | `integer`，**无默认值**；"提供且消费端支持时**覆盖** `textureInfo.texCoord`" |
| 矩阵 | 原文 `matrix = translation * rotation * scale` ⇒ 实际作用序：**先 scale → 再旋转 → 最后平移**；`uv' = (matrix * vec3(uv, 1)).xy` |
| 值域约束 | 值**无界**，但只有采样器 `wrap` 为 **REPEAT**、或变换结果落在 `[0,1]` 内才"合理"（原文） |
| UV 原点 | `(0,0)` = 纹理图像**左上角**（核心规范） |
| 实现建议（原文，非规范） | 导出器宜同时给两套 UV（"变换后"进 `texCoord`、"变换前"进扩展）⇒ 不支持该扩展的引擎仍能正确渲染；**否则应把该扩展列入 `extensionsRequired`**（体积权衡） |

**动机（原文 §Overview）**：把多个物体的低分辨率纹理打包进**一张图集**，每个物体取图集的一块 ⇒ 用 offset/scale 表达。

---

## 2. asg 现状（证据）

| 位置 | 现状 |
|---|---|
| `src/io/gltf_read.cpp` 的 `kSupportedExtensions` | **不含**该扩展 ⇒ 读侧 warn 一次、几何照读（`textureInfo` 上的变换**被忽略**） |
| 写出器 `src/io/gltf.cpp` | **不产**该扩展（自身往返不受影响） |
| **消费点只有一处** | `resources/shaders/asg_abi.hlsli:21` 与 `asg_abi_gl.hlsli:15`：`float2 uv;  // 原始 UV（未做任何 tiling/atlas 变换）` |
| 三张贴图**共用这一条 UV** | `asg_sample_base` / `asg_sample_emissive` / `asg_sample_mr` 全部用 `f.uv`（`asg_abi_gl.hlsli:78/83/91`） |
| GL 端折入先例 | `src/backend/geometry_cache_modern.cpp-161`：主色 / emissive / PBR / alpha **折进顶点属性**，且**以位模式入缓存键** |
| 现代端"静态缓冲"不变式 | `src/backend/geometry_cache_modern.cpp:67-69`：键只有 `{pos, uv, col, nrm}`，注释明写"**材质/变换/纹理变化都不影响本缓冲内容**" |

---

## 3. 三条必须先定的口径

1. **`f.uv` 的语义是冻结面的一部分。** 契约把它定义为"**原始 UV**"，而该扩展的语义**恰恰就是** tiling/atlas
   变换 ⇒ 无论"折进顶点"还是"新开成员"，都会动到 T1 冻结面（`decisions.md` **D82**：ABI core 冻结、
   扩展走 T2 自声明）。
2. **一个 UV 表达不了三份变换。** 三张贴图的 `textureInfo` **各有一份** offset/rotation/scale，而 `f.uv` 只有一条
   ⇒ **任何路线都只能表达"材质级单一变换"**；三份不一致时只能丢弃（见 §5 的降级口径）。
3. **GL 端没有 per-draw uniform。** `troubleshooting/gl_backend.md` **§8.5** 已定论：DG GL 后端的三种官方
   per-draw 机制**全部失效** ⇒ 折入顶点是 GL 的**唯一**路径。若现代端改走槽位，则**两端 `f.uv` 含义分叉**，
   而 `user/t1_replica.hlsl` 是**逐位复刻 GL** 的（`shader_contract.md`）⇒ 复刻轨要跟着分叉。

---

## 4. 三条路线对比

| | 做法 | 收益 | 代价 |
|---|---|---|---|
| **A 两端都折进顶点 UV**（推荐） | 两条路径的**打包期**把材质级 2×3 变换折进 UV；键加 6 个 float（按位入键，先例充分） | **零 ABI 形状变化**（守 D82）· **单机制无双轨** · **零字节增加**（改的是已有 UV 值）· 两端语义一致 | `f.uv` **文档语义**从"原始 UV"变为"材质级变换后 UV"（须记 D + 改契约注释）；现代端顶点缓冲不再"材质无关"（同几何 + 不同变换 ⇒ 两份缓冲；**键加值即可，正确性有保证**） |
| **B 现代端 per-draw 槽 + GL 折入** | 现代端把变换放进 per-draw 槽 | 现代端保住"顶点缓冲材质无关" | 动 **T1 冻结槽位**（T1-P5 还是 T2 自声明 = 要拍板）+ **双轨**（GL 折入 / 现代走槽）⇒ 两端语义分叉、复刻轨分叉。**成本最高** |
| **C 只登记不支持** | 维持现状（warn 一次，几何照读） | 零成本零风险 | ToyCar `Fabric` 的贴图 tiling 不生效（贴图只铺一格）；缺口继续挂 V6.11 |

**推荐 A**：本项目已确立"**每几何一份、draw 内恒定的差异用顶点属性冗余表达**"（`gl_backend.md` §8.5 架构结论），
且 `geometry_cache_modern.cpp` 的**按值入键**机制正是为这类折入准备的 ⇒ A 是既有模式的自然延伸；B 为"一个 UV 变换"
付 T1 契约成本并引入双轨，不划算。

---

## 5. 真实资产实测 ⇒ 降级口径可接受

`asg_verification/assets/ToyCar/glTF/ToyCar.gltf`（材质 `Fabric`，:557-606）：

| textureInfo | 变换 | asg 是否消费 |
|---|---|---|
| `baseColorTexture` | `scale: [3, 3]` | ✅ 消费（贴图数组 slice 0） |
| `normalTexture` | `scale: [3, 3]` | 🟡 **贴图本身已读（`C62`）；变换仍未读** |
| `occlusionTexture` | `scale: [1, 1]` | 🟡 **贴图本身已读（`C60`）；变换仍未读** |

⇒ 在 **"只在**实际存在的贴图彼此变换一致**时才折入"**这条口径下（评估当日 `C56`）：ToyCar 落在**可折**一侧
（三张里只有 base color 被消费 ⇒ 无冲突），而两张"不一致"的恰好是 asg **根本没有的字段**。
⚠️ **2026-10-12 起该口径变化（`C60` / `C62`）**：法线 / 遮蔽两字段**已落地并参与着色** ⇒ 这两张
`textureInfo` 的 `KHR_texture_transform` **现在真会被消费方看到**（ToyCar 的 `normalTexture.scale [3,3]`
与 `occlusionTexture.scale [1,1]` **彼此不一致** ⇒ "只在实际存在的贴图彼此一致时才折入"这条降级口径
**不再成立**）。⇒ 本页 `TT1`~`TT4` 的拍板**优先级上升**（仍不阻塞验收：门禁全绿，只是 ToyCar 上会
**看不出一处本应可见的 UV 不一致**）。

**现状门禁：全量 55/55 全绿**（非 GPU 18 + GPU 37）⇒ 本缺口**不阻塞任何验收**，不紧急 —— 这也是"先拍板、
不急动手"的理由。

> 相关既有结论：规范要求变换仅在 **REPEAT** 下合理，而 GL 端曾有"材质阵列采样器丢寻址模式（Repeat 被 CLAMP
> 采成边沿单色）"的缺陷 —— **已修**（`gl_backend.md` §8.16）；即 REPEAT 前提在四端已具备。

---

## 6. 待拍板

| # | 问题 | 建议 |
|---|---|---|
| **TT1** | 做不做（A / B / C） | **A**（守 D82、单机制、零字节；代价仅为 `f.uv` 语义变更） |
| **TT2** | `f.uv` 语义变更怎么记 | `decisions.md` 新增 D（"`f.uv` 由原始 UV ⇒ 材质级变换后 UV"）+ 同步 `reference/shader_contract.md` 与 `asg_abi*.hlsli` 注释 |
| **TT3** | 降级口径 | 仅在**实际存在的贴图**变换一致时折入；不一致 / `texCoord != 0`（多套 UV 未支持，V6.11 `Non-Sequential Attributes`）⇒ **warn + 不折**（UV 与今天逐位相同） |
| **TT4** | 写侧是否也产 | 建议**只读、不做写**（同 C43 / C53 口径"无消费者不补"；写出器继续不产该扩展 ⇒ 自身往返不变） |

---

## 7. 若做（判据）

- **可折**：ToyCar `Fabric` 的 base color 变换折入生效（单测断言折入后 UV = `uv * scale + offset`，含 `rotation` 用例）；
- **不可折**：不一致 / `texCoord != 0` ⇒ warn 且**不折**（UV 与今天**逐位相同**）；
- **不回归**：四端对拍（`t1` / `t1mr` 逐位）+ 全量 **55/55**；
- **契约**：`f.uv` 语义变更已进 `decisions.md`，注释与 `shader_contract.md` 同步。

---

## 8. 参考

- 规范：`https://github.com/KhronosGroup/glTF/tree/main/extensions/2.0/Khronos/KHR_texture_transform`（2026-10-10 拉取）
- 证据文件：`asg_scene_graph/include/asg/io/gltf.h`（读侧覆盖面注释）· `src/io/gltf_read.cpp`（`kSupportedExtensions`）·
  `resources/shaders/asg_abi.hlsli` / `asg_abi_gl.hlsli` · `src/backend/geometry_cache_modern.cpp` / `geometry_cache_modern.cpp` ·
  `docs/troubleshooting/gl_backend.md` §8.5 / §8.16 · `docs/reference/shader_contract.md`
- 上游缺口清单：`.ai_scratch/gltf_native/red_list.md`（G3）
