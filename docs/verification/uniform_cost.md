# 自定义 uniform 的成本实测（R4 验证实例）/ Custom Uniform Cost Evidence

> **来源**：自 `CHANGELOG.md`「[v4 F.4 收尾] 自定义 uniform 验证实例（R4 实测）」搬出（2026-09-12），
> 数字逐字保留。
>
> **性质（重要）**：这是**验证实例，非需求驱动**——目的是把 `planning/t1_contract_abi.md` §8 **R4**
> 的风险从"试算估计"变成**实测数字**。`decisions.md` **D82** 的结论不变（ABI core 冻结、扩展走 T2
> 自声明轨）；本实例是**一次**为取得成本数据而做的扩展。

## 实测数字（R4 的答案）

| 维度 | 现代三端 | GL 端 |
|---|---|---|
| per-draw 传输 | 槽 payload **176 → 192B**（槽 256B，**余 64B**）；**顶点打包零改动**（不折入） | **折入顶点**：stride **64 → 80（+25% 顶点带宽）**、属性 **7 → 8**（上限 16，**未触限**） |
| 缓冲容量 | 每块 256 槽 / 16384 draw **不变** | 顶点缓冲按几何重打包 |
| 缓存键 | 不涉及 | **必须按值入键**（+1 处：它挂在同一 Material 上，仅靠指针无法区分"就地改值"） |
| 改动面 | **19 个实现文件**（9 shader + 9 C++ + 1 工具）+ 1 处 CMake 注册 | 同左（两端共担） |

**结论**：一个 per-draw 标量的成本 ≈ **19 个文件 + GL 端 +25% 顶点带宽**（现代端近零）。
→ 印证 R4 的判断「扩展成本**高度不对称**」→ **故"ABI 冻结、扩展走 T2 自声明"是正确选择。**

## 实现链路

`Material::shader_params`（`vec4`，默认恒等）→ `DrawItemData`（payload 192B）→

- **现代端**：per-draw 槽（`pack_draw_item` +4 floats）→ cbuffer `DrawItem.g_params` → 内置 VS →
  `PlsPSInput.params` → `PlsFragmentIn.params`；
- **GL 端**：`GeometryCache` 折入顶点（ATTRIB7）→ `record.hlsl` → `PlsPSInput.params` →
  `PlsFragmentIn.params`；
- **工具**：`scene_diff --params r,g,b,a` + `--expect-replica {match|differ}`；样例
  `user/t1_replica.hlsl` 乘 `f.params.rgb`（默认 `× 1.0f` **浮点精确** → 仍与内置逐位一致）。

## 验收（A/B 双向 + 回归）

| 项 | 命令 | 结果 |
|---|---|---|
| **默认恒等不扰动**（本轮最有价值的证据） | `ctest -L gpu`（含 `gpu_t1` 逐位一致 + 4 场景 × t0/4） | ✅ **17/17**，全量 **20/20** |
| **A：非恒等参数会改变画面** | `--scene t1 --params 0.8,1,1,1 --expect-replica differ` | ✅ **四端**副本与内置均产生差异（`max=24`、`over(1)=8.6215%`），`state=active` ×4，exit 0 |
| **B：恒等参数逐位精确**（**证据强度锚点**） | `--scene t1 --expect-replica differ`（默认恒等） | ✅ 四端逐位相同 → differ 断言判 **FAIL**，exit 1 |

**"默认恒等逐位一致"这一条证明整条新管道**（槽布局 176→192、cbuffer 字段、PSInput 插槽、GL stride 80、
InputLayout 8 元素、缓存键）**零扰动**——既有 15 条 GPU 用例一条未改即全绿。

## 判据的边界（对抗审查 MED-003 后如实标注）

**A 单独不能**区分「0.8 送达」与「未送达被读成 0」——两者都使副本 ≠ 内置。**B 才是强度锚点**：它要求
恒等值**逐位精确**送达，参数若被读成 0（或任何非 1 值）B 必失败。故 A+B 联合**排除"参数未送达 /
被读成常量"**。

**未覆盖**：数值量级被篡改（如 0.8 变 0.5）——该失效模式在代码上不成立，因为整条路径**无任何算术**
（`memcpy` → cbuffer / 顶点属性 → 结构体逐字段赋值），且已逐处核对三处布局（CPU 结构体 ↔ 打包偏移 ↔
cbuffer 字段顺序）与 GL AUTO offset 的一致性。

## 对抗审查记录（2026-09-11，攻击 → 辩护 → 裁决，三方独立子代理）

**HIGH = 0 → 通过**（无渲染错误 / 跨端不一致 / 崩溃）。10 条新发现全为 MEDIUM/LOW：

| 处置 | 条目 |
|---|---|
| **本轮已修** | **MED-001** `compare_vec4` 用 `!=`/`<`，NaN 下**非自反** → 破坏 `std::map` 严格弱序 → 改走**位模式全序**；**MED-002** `VertexBufferKey` 直接存 `float`，NaN 破坏 `std::map` 序 → 改存**位模式**（并顺带把 `factor`/`emissive` 一并按值入键，消除"一个按值、两个按指针"的不一致）；LOW `k_gl_attribute_count` 7→8 + 契约 §2.4/§9.1/附录同步；LOW 契约 §5.2「谁写谁读」措辞（实为 **VS 写入**）；LOW `--params` 补场景门禁；LOW 按 MED-003 如实收窄 A 用例的表述 |
| **未覆盖（已如实标注）** | **MED-003**：A 单独**不判别**「0.8 送达」与「未送达读 0」——**B 才是强度锚点**；数值量级篡改不在覆盖内（整条路径无算术，已逐处核对三处布局与 GL AUTO offset） |
| **转待办** | **ADV-004**：`compare` 进比较而 `read/write` 不序列化的不对称（与 `shader` 同策略、非本轮引入）；**ADV-007**：CPU 结构体 / 打包硬编码偏移 / cbuffer 字段顺序**三处无编译期校验**（结构性，当前一致） |
| **未发现明显问题（3）** | cbuffer 三处布局逐字段一致；GL stride 80 与 InputLayout AUTO offset 一致；**默认恒等零扰动成立** |

**修复后复验**：`ctest` **20/20** ✓。（审查三份报告为临时产物，未入库。）

## 已知隐患（既有行为，本轮未改）

`GeometryCache` 的顶点缓冲键现已含自定义参数（按值），但 **`base_color_factor` / `emissive_factor`
仍只靠 material 指针区分**——**就地改值不会重新打包**（静默错渲染）。见 `src/backend/geometry_cache_modern.h`
注释与 `docs/decisions/backlog.md` 待办。
