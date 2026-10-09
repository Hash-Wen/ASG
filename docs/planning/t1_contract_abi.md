# T1 契约轨：`pls_*()` ABI 设计草案

> **状态（2026-09-11）：T1-P1 / T1-P2 已落地（`CHANGELOG.md` v4 F.4b-4）。**
> §7 的 7 条岔路**已全部定案**（T1-D3 选②，见 §10 第 1 轮审查）；T1-P3 **排除出首期**；
> 工具前置（§6 的"同一次运行内双材质对照"）**已完成**（`scene_diff --scene t1` 的阶段③）。
> 剩余：**T1-P4 —— 已收敛（2026-09-11，经对抗审查；`decisions.md` D82）**：额外纹理**不做**、
> ABI core **冻结**（扩展走 T2 自声明轨）；仅落地「自定义 uniform」且定位**验证实例**。见 §6 T1-P4 行 + §8 R4。
> 落定后：正文并入 `reference/shader_contract.md`（作为 §13），决策记入 `decisions/decisions.md`。
>
> **已达成的验收（摘要）**：T1 四端 PASS（现代三端 max=0；GL↔VK max=1 / 0.0000%）；
> **T1 复刻内置四端逐位一致（BIT-IDENTICAL）**；两条契约负例精确拦截。数据见 `CHANGELOG.md`。
>
> **性质**：规划/设计（③）——本文件回答"T1 要长什么样、有哪些岔路"，不回答"现在做到哪"（状态看
> `CHANGELOG.md`）。
>
> **前置结论（不再重复论证）**：
> - T2（a/b）**不覆盖 GL**：GL 端不只是"读法不同"，纹理变量名/类型/采样器模型全不同
>   （`reference/shader_contract.md` §6.2）；
> - 「自建翻译链让 GL 吃三端 HLSL」已分析并搁置：Slang 的 GLSL 后端面向 Vulkan、DXC 官方不支持
>   GL/ES、SPIRV-Cross 有指令覆盖缺口（见 `CHANGELOG.md` 相关节与 `reference/shader_contract.md` §8）。
>   因此**源级 ABI（T1）是把"一份 HLSL 跑四端"落地的唯一剩余路径**。

---

## 1. 目标与不变量

**目标**：用户用**一份 HLSL** 写出材质逻辑，**四端（VK / D3D11 / D3D12 / GL）**跑出同一视觉效果。

**不变量（继承 v4 口径，不可违反）**：

1. 现代三端是**一等公民**：T1 不得为迁就 GL 改动现代端的资源布局、槽位通道、SRB/PSO 结构；
2. GL 端允许走"扭曲路径"（折入/转发/包装），但**必须复用同一份用户源**（这才是 T1 的意义）；
3. 分叉层职责不变（§MD1）：T1 只**新增一层薄 ABI**，不改变"per-draw 数据如何送达"的两套机制；
4. 共享层（`collect_draw_items` / 材质纯数据 / 光照语义）保持单一实现。

---

## 2. 与 T2 的根本差别（一句话）

| | T2（a/b，已落地） | T1（本草案） |
|---|---|---|
| 用户写什么 | **原始资源声明 + stage 代码**（含 `main`） | **只写一个材质函数** `asg_material()` |
| 资源由谁声明 | 用户按契约名声明（`g_base_tex` / `DrawItem` …） | **asg 声明**（在 ABI 头里），用户不碰 |
| 平台差异谁吸收 | 无人——GL 直接拒绝 | `pls_*()` 的**两端实现**吸收 |
| 覆盖端 | 现代三端 | **四端** |

**关键结构选择：T1 的 PS 入口由 asg 提供**，用户只实现 `asg_material(AsgFragmentIn) → float4`。
这一条同时解决了两个问题：

- **GL 端 PS 拿不到顶点属性** → 由 asg 的入口读 `AsgPSInput`（GL 变体含 `slice` / `emissive_slice`，
  见下）后转成 ABI 输入，用户侧看不到 slice；
- **两端 `AsgPSInput` 字段集不一致**（GL 多 2 个 slice 成员）→ **不再需要"取并集"的用户结构体**：
  用户结构体只含**两端公共**成员，GL 独有部分由 ABI 内部消化。

---

## 3. 分层与文件

```
resources/shaders/
├── asg_abi.hlsli          # 用户唯一 include：按平台转发 + 声明 AsgFragmentIn 与 pls_* 原型
├── asg_abi_modern.hlsli   # 现代端实现：读 AsgPSInput（走甲）+ Texture2D + per-material sampler
├── asg_abi_gl.hlsli       # GL 端实现：读 GL 变体 AsgPSInput（含 slice）+ Texture2DArray
├── asg_ps_modern.hlsl     # asg 提供的 PS 入口（现代）：构造 AsgFragmentIn → 调 asg_material
└── asg_ps_gl.hlsl         # asg 提供的 PS 入口（GL）：同上 + 折入 slice 到 f.asg_slices
```

**与既有内置程序的关系（勿留歧义）**：

| 文件 | 服务于 | 关系 |
|---|---|---|
| `record.hlsl`（现代）、`record_ps_gl.hlsl` + `record_vs_gl.hlsl`（GL） | **内置材质**（`Material::shader` 为空） | **保持不动**（`CHANGELOG.md` v4 F.4b-1/2 已验收的基线） |
| `asg_ps_modern.hlsl`、`asg_ps_gl.hlsl` | **T1 用户材质**（`Material::shader` include 了 ABI 头） | **新增文件**；与内置程序**并存但互斥使用**（不同材质 → 不同 PSO），不替代、不删除内置程序 |

两者都遵守「**一变体一文件、禁止 `#ifdef` 双变体**」的既有约束（`gl_backend.md` §8.7 第 5 条）：
每个文件只含一个变体的入口。**`asg_ps_gl.hlsl` 不是 `record_ps_gl.hlsl` 的修改版**，
而是并行的第二个 GL PS（一个跑内置材质逻辑，一个跑用户 `asg_material`）。

用户文件（唯一需要用户维护的）：

```hlsl
#include "asg_abi.hlsli"

float4 asg_material(AsgFragmentIn f)
{
    const float3 albedo = asg_sample_base(f.uv).rgb * f.color;
    const float3 em     = asg_sample_emissive(f.uv).rgb * f.emissive;
    return float4(albedo * asg_light(f.normal_ws, f.world_pos) + em, 1.0);
}
```

> ⚠️ 用户文件**不含入口点**（`main` / `#pragma`）——入口由 asg 追加的包装源提供，
> 加载器把「用户源 + asg 包装源」拼成一个编译单元（T2 的 pragma 切分逻辑在此不适用）。

---

## 4. ABI 表面（草案 v0）

**设计原则**：**插值数据用结构体成员，操作（采样/光照）用函数**。
理由：片元数据天然是"当前片元状态"，做成函数会迫使实现依赖"全局暂存"技巧；而采样/光照确实需要
吸收平台差异，必须封装成函数。

### 4.1 输入结构体（成员名为契约；两端同名同义）

```hlsl
struct AsgFragmentIn
{
    float2 uv;        // 原始 UV（未做任何 tiling/atlas 变换）
    float3 color;     // 顶点色 × 材质主色（两端都已乘好）
    float3 normal_ws; // 世界空间法线（未归一化；world 的逆转置变换后结果）
    float3 world_pos; // 世界空间位置
    float3 emissive;  // 自发光系数（per-draw 常量，flat 语义：不参与插值）
};
```

- **公共成员两端同名同义**（上表）；**平台可加内部成员**：GL 端实现额外含 `float2 asg_slices`
  （`.x` = 主色 slice，`.y` = 自发光 slice）。命名用 `pls_` 前缀（**不用 `__` 前缀**——双下划线在
  HLSL/C 系属保留标识符，见 PL2303 类风险），且该名字进 §5 的**禁用清单**（用户源出现即拒绝，
  因为它只在 GL 端存在）；⚠️ 它是**成员名**，**不属于**可调用函数白名单。这与 `AsgPSInput` 已有
  先例一致（GL 变体比现代端多 `slice`/`emissive_slice`）；
- ⚠️ 内部成员**经结构体传递**，**不使用 `static` 全局量/隐藏状态**——理由见 §4.3 与 T1-D3；
- 语义与 `AsgPSInput`（T2 用）**一致但不共用**：`AsgFragmentIn` 是"给材质函数的最小公共集"，
  `AsgPSInput` 是"asg 内部两 stage 之间的接口"（含平台独有字段）。两者边界清楚，勿合并。

### 4.2 操作函数（v0 最小集）

**调用约定**：**需要 per-draw 上下文的函数收 `AsgFragmentIn`，纯数值函数收显式参数。**

```hlsl
// 采样：需要上下文（GL 端 slice 藏在 f.__slices 里）→ 收整个 f
//       吸收 GL: Texture2DArray + slice  vs  现代: Texture2D + per-material sampler
float4 asg_sample_base(AsgFragmentIn f);
float4 asg_sample_emissive(AsgFragmentIn f);

// 光照：只依赖两个数值 → 显式参数（不需要上下文）
//   = ambient + directional * (lambert + spec)   （Blinn-Phong；dir 为"表面→光源"）
float3 asg_light(float3 normal_ws, float3 world_pos);
```

> **采样为什么收整个 `f` 而不是 `(uv, slice)`**：`uv` 与 slice 都在 `f` 里，收整个结构体
> （a）不必把 slice 暴露成用户可见形参，（b）不必依赖"全局暂存"技巧，（c）ABI 将来加字段不必改签名。
> 这也贴近 Unity SRP 的**参数显式**风格（`SAMPLE_TEXTURE2D(tex, samp, uv)`），而非全局状态风格。

**为什么光照也进 ABI**：四端视觉差异的**主要来源不是采样而是光照/数据语义**（GL 的 `pos`/`normal`
是 world 空间、`color` 已折入主色）。把光照留在用户侧，用户要自己处理这些语义差异，T1 就失去意义。

**首期不放**：用户自定义变换/顶点阶段（见 §6 T1-P3）、额外纹理与自定义 uniform（T1-P4）。

### 4.3 两端实现要点（草案）

| | 现代端 | GL 端 |
|---|---|---|
| `asg_sample_base(f)` | `g_base_tex.Sample(g_base_sampler, f.uv)` | `g_tex.Sample(g_tex_sampler, float3(f.uv, f.asg_slices.x))` |
| `asg_sample_emissive(f)` | `g_emissive_tex.Sample(g_emissive_sampler, f.uv)` | `g_emissive_tex.Sample(g_emissive_tex_sampler, float3(f.uv, f.asg_slices.y))` |
| `asg_light(n, p)` | 读 `LightParams`（帧粒度 cbuffer，**两端同布局**） | 同左 |
| `AsgFragmentIn` 填充 | 从 `AsgPSInput`（pos/uv/color/normal/world/emissive）直接映射；**无** `asg_slices` | 同左，另填 `asg_slices = (ps_input.slice, ps_input.emissive_slice)`；`color`/`normal`/`world` 已是 world 空间/已折主色（CPU 侧行为），故映射后语义天然一致 |
| slice 来源 | 无（`Texture2D`） | asg 的 GL VS **已**从 `ATTRIB4/5` 转发到 `AsgPSInput`（**已存在**，见 `record_vs_gl.hlsl`），入口再折进 `f.__slices` |

> ⚠️ **本轮对抗审查的 HIGH 修复点（2026-09-11）**：早期版本曾设计"ABI 内部 `static` 全局量 +
> 入口 SETUP"传 slice。该机制**无任何实测或 DG 源码证据**，却支撑着"用户看不到 slice"这条核心
> 设计（对照：更简单的 `nointerpolation` 在 `shader_contract.md` §4.2 有
> `HLSL2GLSLConverterImpl.cpp:2334-2338` 行号证据）→ 被判 **HIGH：未验证前提被当作设计基线**。
> **现改为结构体内部成员传递（T1-D3 选②），彻底移除该依赖。**

---

## 5. 契约校验规则（T1 模式）

T1 把用户**声明**的契约换成用户**调用**的契约，校验规则随之变为（草案）：

| 规则 | 内容 | 违反后果 |
|---|---|---|
| 必须有 `#include "asg_abi.hlsli"` | 轨道判据（T1 vs T2 的分轨） | 判为 T2 轨道 |
| 必须定义 `asg_material` | 入口由 asg 包装调用 | 拒绝（报缺失） |
| **禁止**在**用户源原文**中声明 §2.1 的原始资源名 + `SceneAttribs` | 它们由 ABI 头 / 包装源 / 内置 VS 声明；用户重复声明 → 重复绑定或重复 cbuffer | 拒绝（报禁用符号） |
| **禁止**在用户源中出现 ABI 内部成员名（`asg_slices`） | 内部成员两端成员集不同（GL 有、现代端无）→ 用户写了会在现代端编译失败 | 拒绝（报禁用符号）。⚠️ 它是**禁用项**，**不进**函数白名单（两张独立的表） |
| `pls_*` 符号必须在**白名单**内 | 防拼写错误（`asg_sample_bass` 会静默编译失败） | 拒绝（报未知符号） |
| SM ≤ 5.1 | 同 T2（D3D11 无 DXC） | 拒绝 |

> ⚠️ **校验对象的分工（第 1、2 轮审查共同修复点，务必按此实现）**
>
> 现有 `validate_contract`（`src/backend/shader_loader.cpp:244-299`）对 **include 展开后的整份文本**做
> 子串 `find`，而 `expand_file`（同文件 `:218`）是**先递归展开 `#include`、再校验**。T1 下
> `asg_abi` 的实现头**必然**声明 `LightParams` / 纹理名 / `SceneAttribs`（否则用户源根本无法编译）——
> 所以若沿用"对展开后文本查禁用名"，**合法的 T1 输入会被误判为违约**：矛盾只是从"整份源"挪到了
> "展开后的用户源"，**并未解决**。正确口径是按 **展开前 / 展开后** 分工：

| 检查 | 对象 | 适用模式 | 说明 |
|---|---|---|---|
| 轨道判据（是否 include ABI 头） | **用户源原文**（展开前） | T1 | 必须出现 `#include "asg_abi.hlsli"` |
| 是否定义 `asg_material` | **用户源原文**（展开前） | T1 | 包装入口要调用它——这是 T1 下**唯一**要求用户提供的东西 |
| `forbidden`（§2.1 原始资源名 + `SceneAttribs` + `asg_slices`） | **用户源原文**（展开前） | **仅 T1** | 用户**自己**不得声明；**ABI 头里的声明不算违规** |
| 可调用符号白名单（`pls_*` 函数） | **用户源原文**（展开前） | T1 | 白名单只列**可调用的函数**；拼错即拒绝 |
| `required`（`LightParams` + 纹理名 + `SceneAttribs`） | **包装源 + ABI 实现头的展开结果** | T1（**asg 侧自检**） | 见下方说明——它**不约束用户**，只保证包装源与 ABI 头齐备 |

**两条易错点的明确口径（第 3 轮审查修复点）**：

1. **`required` 是 asg 侧自检，不是用户校验**：T1 下这些名字**必然**由包装源/ABI 头声明，故该检查
   恒通过——它的价值只是"包装源或 ABI 头被改坏时早失败"。**用户侧的 required 只有两项**：
   定义 `asg_material`、include ABI 头。
2. **`required` 必须按平台分列**（否则 GL 必然误报）：

   | 平台 | required 名单 |
   |---|---|
   | 现代（VK/D3D11/D3D12） | `LightParams` + `g_base_tex` + `g_emissive_tex` + `g_base_sampler` + `g_emissive_sampler` + `SceneAttribs` |
   | GL | `LightParams` + `g_tex` + `g_emissive_tex` + `SceneAttribs` |

   （对应 `src/backend/shader_loader.cpp:253-282` 既有的 platform 分支口径。）
3. **白名单 vs 禁用清单不能混**：`asg_slices` 以 `pls_` 开头但**不是可调用函数**，只出现在
   **禁用清单**（用户源出现即拒绝），**不进**函数白名单——两者是两张独立的表。

- 「展开前文本」在实现上直接取 `read_text_file` 的原始内容（`shader_loader.cpp:32-53` 已有），
  **不需要**给 `expand_file` 加"片段边界"——这正是现有实现里缺的切分锚点；
- **待验证项（不写成结论）**：用户若把自声明资源放进**自建的 `.hlsli`** 再 include，则"展开前文本"
  检查不到 → **预期**在编译期以"重复声明/重复 cbuffer"暴露。该"预期"**尚未实测**（列 P2 验证项，
  勿当已知事实）；若某后端按名查找 cbuffer 只取其一 → 会变成**静默错误**，届时需补一层扫描；
- `pls_*` 函数白名单需在**真源** `src/backend/shader_contract.h` 新增常量（现无任何对应数据）。

**轨道互斥**：同一文件**不得**混用 T1 与 T2（既 include `asg_abi.hlsli` 又声明原始资源）。
理由：判定与校验都简单，且避免"半封装"的歧义（见 §7 T1-D1）。

---

## 6. 分阶段实施（建议顺序）

| 阶段 | 内容 | 验收（可判定的硬指标） |
|---|---|---|
| — | **状态（2026-09-11）**：**P1 ✅ / P2 ✅**（`CHANGELOG.md` v4 F.4b-4）；**P3 ⛔ 排除**；**P4 ✅ 已收敛（不做额外纹理；仅 uniform 验证实例）**；"单次运行双材质对照"工具模式 ⬜ 后续 | — |
| **T1-P1** | ABI 骨架：`asg_abi.hlsli` + 两端实现头 + 两个 asg PS 入口 + 采样/光照函数（签名见 §4.2）；**VS 复用内置**（现代：`record.hlsl` 的 VS 区；GL：`record_vs_gl.hlsl`）→ 无需新 VS 文件 | 用户写 T1 版"复刻内置效果"，**分三个比较对象判定**：① **现代三端**：同源档 **max=0**；② **GL(T1) vs GL(内置)**：**同一实现、同一数据** → 走 `exact` 档（≤1/255，逐位一致更佳）——**这才是能抓住 ABI 语义错误（world/model 反、主色未折）的锚点**；③ **GL(T1) vs VK(T1)**：跨实现档 **超限占比 ≤ 2%**（GL 无 mip + 边缘像素差可达 255，见 `roadmap_v4.md` §3 MD6）。⚠️ **不得**用 ③ 的宽松档去判 ② |
| **T1-P1 前置（工具）** | **比较对象②需要一个"同场景双材质对照"模式**：`scene_diff` 原为"每后端只渲一次、只出一张图" → 已新增**阶段③**：同一场景分别用内置材质与 T1 材质各渲一次（同运行内），再逐后端互比 | ✅ **2026-09-11 完成**：`[replica] builtin vs t1: max=0` × 4 端（`--scene t1` 自动启用阶段③） |
| **T1-P2** | ① 加载器新增 **T1 形态**：`load_shader_program` 追加 Platform 分支装载 asg 包装源并与用户源拼接——**用户源（含其 include 展开）在前、asg 包装入口在后**（入口调用 `asg_material`，HLSL 先声明后使用；**ABI 的声明随用户源的 include 已在最前**，不是"用户代码在前"）；② 校验器切 T1 规则（§5，**按展开前/展开后分工**）；③ `Material::shader` 按 include 自动分轨 + 轨道日志 | 故意写错的 T1 文件被精确拒绝（缺 include / 缺 `asg_material` / 用户源声明禁用名 / 用户源引用 `asg_slices` / 拼错 `pls_*`）各一例；且**ABI 头与包装源内的契约名不被误报** |
| **T1-P3** | ⛔ **排除出 T1 首期范围**：用户自定义 `pls_vertex()`。原因：两端顶点输入**语义基数不同**（现代 4 属性 / stride 44 / 模型空间 vs GL 7 属性 / stride 64 / pos·normal 已 world + color 已乘主色），跨端一致性无法保证 → 若要做须**单独设计**（届时或在 GL 端强制"反向还原"到模型空间） | —（不计入 T1 验收） |
| **T1-P4** | ✅ **已收敛（2026-09-11，经对抗审查；`decisions.md` D82）**：① **额外纹理：不做** —— 与 F.2b「独立纹理 + per-material SRB」是**输出契约类型差异**（`texture_cache.h:41` 的 `ensure_srv` 返回单个 `ITextureView*`），**不存在"array 并存"形态**；整体 array 化 = 回退 F.2b（**MD1 架构红线**）。② **ABI core 冻结**，扩展能力走 **T2 自声明轨**（§8 R4 的既定退路）。③ 仅落地「自定义 uniform」，定位**验证实例**（非需求驱动，用于取得 R4 的实测数字） | ① 不做（无验收）；③ 的验收 = **A/B 双条件**：默认参数**逐位回基线** + 改参数**画面必须变化**；并记录 GL stride 80 实跑（含后端硬限）✅ **2026-09-11 已落地**：`CHANGELOG.md` v4 F.4 收尾「自定义 uniform 验证实例」节（R4 实测数字：19 文件 / GL +25% 顶点带宽 / 现代端近零；默认恒等零扰动，`gpu` 20/20） |

**P1 的验收设计要点**：用"**T1 复刻内置**"当第一个用例——它把验收变成**与既有基线对比**，
不需要人工判断画面好不好，且能立刻暴露 ABI 语义错误（例如 world/model 空间搞反）。
**但必须分档**：现代三端逐像素（max=0），GL 走跨实现档（≤2%）。早期草案把两者写成一句
"四端与内置逐位一致"，被判**自相矛盾（MEDIUM，已修）**。

---

## 7. 待拍板的岔路（决策表）

> **本表已经一轮对抗审查（2026-09-11）**：HIGH×4 / MEDIUM×3 / LOW×1 / 驳回×2。
> **T1-D3 由"建议①"改为已定②**（① 因"未验证前提当设计基线"被判 HIGH）；其余 6 条确认不变。
> 审查与修复记录见 §10。

| # | 问题 | 选项 | 建议 | 影响面 |
|---|---|---|---|---|
| **T1-D1** | T1/T2 能否混用 | ① 互斥（include 为分轨判据）② 允许半封装 | **①**（实现前提：校验按**用户源片段**做，见 §5） | 校验器复杂度；用户心智 |
| **T1-D2** | 数据传递形式 | ① 结构体成员 ② `pls_*()` 函数 | **①** | 是否被迫用"全局暂存"技巧 |
| **T1-D3** | GL 的 slice 如何进 ABI | ① ABI 内部 `static` 变量 + 入口 SETUP ② **作为结构体内部成员**（`AsgFragmentIn.__slices`，采样函数收整个 `f`） | **② 已定（2026-09-11）** | GL 实现复杂度 vs 用户可见字段 |
| **T1-D4** | 首期是否含用户自定义 VS | ① 只做 PS ② 同时做 | **①**；且 T1-P3 **明确排除出 T1 首期**（两端顶点语义基数不同，需单独设计） | GL 端 VS 差异最脏，先拿"四端可跑" |
| **T1-D5** | ABI 命名风格 | ① 函数式 `asg_sample_base` ② 宏式 `PLS_SAMPLE_TEXTURE2D`（贴近 Unity SRP） | **①**，但**需实测**转换器对重载/内联函数的处理 | 用户迁移手感 |
| **T1-D6** | 光照是否进 ABI | ① 进（`asg_light`）② 用户自写 | **①** | 不进则四端一致性无法保证 |
| **T1-D7** | 是否强制全体用户走 T1 | ① 不强制：T1 是"要 GL 才用"的可选轨 ② 统一走 T1 | **①** | **用户习惯培养成本**（见下） |

### 关于 T1-D7（用户习惯）——这是 T1 最大的非技术风险

- **不接受**："为了用 asg 必须学 `pls_*`"。市场现实是重新培养书写习惯不现实；
- **可接受**："想要 GL 端也生效 → 走 T1（一个函数 + 3 个调用）；只做现代端 → 走 T2，原生 HLSL 手感"；
- 参照系：Unity SRP 的 `SAMPLE_TEXTURE2D` / `_BaseColor`、UE 的材质节点，**都是"平台抽象 API"**——
  用户并非不接受抽象，而是不接受"**没有收益的抽象**"。T1 的收益明确：**一份源覆盖 GL**。
- 因此 T1 的对外说法应是"**跨 GL 的可移植轨**"，而不是"asg 的标准写法"。

---

## 8. 风险与前置验证（动手前必须先验掉）

| # | 风险 | 验证方式 | 失败后的退路 |
|---|---|---|---|
| ~~R1~~ | ~~转换器不支持 `static` 全局量（GL 端 slice 传递）~~ | **已消除**：T1-D3 改为结构体内部成员传递（②）后，不再依赖 `static`/全局状态 → 该风险不存在 | — |
| R1' | `AsgFragmentIn` 含平台内部成员（`asg_slices`）后，**同一份用户源**能否在两端都编译通过并使用公共成员 | **这不是"动手前的前置验证"，而是 T1-P1 的验收本体**（若失败即 T1 前提不成立）：用同一份用户源在两端编译 + 出图 | 退为"采样函数显式收 slice 形参"（用户可见，代价更大） |
| R2 | 函数式 ABI 被转换器重写后行为异常（重载/内联/顺序） | 同 T1-P1 用例，观察 GL 出图 | 退化为宏式（T1-D5 选②） |
| R3 | GL 端 `AsgPSInput` 字段与 ABI 输入的映射语义出错（world/model 空间、主色折入） | "T1 复刻内置"用例的对拍（P1 验收） | 在 GL ABI 实现里显式换算 |
| R4 | 维护成本：ABI 每加一个函数，GL 端都要在折入通道里找数据来源 | ✅ **2026-09-11 已完成试算**（经对抗审查）：成本**高度不对称**——现代端 per-draw 值走槽位通道（payload 176B / 槽 256B，**余 80B**），新增 1 个 `vec4` 近乎免费；GL 端每加 1 个 per-draw 值 = **+16B/顶点**折入带宽。**结论：ABI 表面冻结**，扩展走 T2 自声明轨 | 冻结 ABI 表面，扩展走"用户自声明"的后门 |
| R5 | 生态：`pls_*` 是 asg 专有 API，外部资源/教程不可直接搬 | 对照表（T2 已有 Unity/UE → asg 映射） | 保持 T2 为"原生手感"轨，T1 仅作可移植轨 |

---

## 9. 与现状的衔接

- **T2 不受影响**：T2a/T2b 已落地（`CHANGELOG.md` v4 F.4b-2 / F.4b-3），继续作为"现代三端 + 原生手感"轨；
- **GL 端现状可复用**：`record_vs_gl.hlsl` 已经把 slice/emissive 从 `ATTRIB4/5/6` 转发到 `AsgPSInput`
  ——T1 的 GL 实现直接消费这个既有事实，**不需要动 GL 的顶点布局**；
- **内置着色程序不动**：T1 首期只作为**用户轨**存在，不把内置 PS 改写成 T1 形式（避免为验证 ABI
  而扰动已验收的基线）；
- **`Material::shader` 继续单字段**：与 T2 一样，按文件形态（是否 include ABI 头）自动分轨。

---

## 10. 对抗审查记录（2026-09-11）

### 第 1 轮（首轮 + 逐条处置）

**范围**：本草案全文 + §7 的 7 条决策。**方法**：攻击者 → 辩护者 → 裁决者三个独立子代理（只读，
逐条带锚点）。**结论**：**HIGH×4 / MEDIUM×3 / LOW×1 / 驳回×2**。

| 编号 | 定级 | 问题 | 处置 |
|---|---|---|---|
| ADV-002 | **HIGH** | GL 的 `static` 全局量传 slice **无实测/源码证据**却支撑核心设计（未验证前提当基线） | **改决策**：T1-D3 选②结构体内部成员（§4.1/§4.3/§7） |
| ADV-003 | **HIGH** | §4.1 断言"不含 slice"与 `asg_psinput_gl.hlsli:21-22` 实际含 `slice`/`emissive_slice` **直接矛盾** | **改表述**：改为"公共成员一致 + 平台可加内部成员"（§4.1） |
| ADV-005 | **HIGH** | §5"禁止声明原始资源名"与 `validate_contract`（现代端 PS 的 **required 恰是**那 5 个名字，且对整份源做子串 find）**直接互斥**；`pls_*` 白名单在真源中不存在 | **改规则**：校验按**用户源片段**拆分；白名单入 `shader_contract.h`（§5） |
| ADV-006 | **HIGH** | 同上根因的 **required 侧漏报**：ABI 头声明 `LightParams` 会掩盖"用户漏声明" | 与 ADV-005 共用修复（裁决明确**不合并**两条） |
| ADV-001 | MEDIUM | §6 T1-P1 验收"四端与内置**逐位一致**"与"落在跨实现档内"**自相矛盾** | 拆两档（§6） |
| ADV-004 | MEDIUM | §3 称"加载器拼接用户源 + 包装源"，但现有 `load_shader_program` 无 Platform 分支装载包装源，且 §6 P2 漏列该改动项（改动边界缺失） | P2 补加载器改动项（§6） |
| ADV-007 | MEDIUM | T1-P3 用户自定义 VS 在两端**语义基数不同**（stride 44/模型空间 vs stride 64/world+已折主色），跨端一致性不保证 | P3 **排除出首期**（§6） |
| ADV-009 | LOW | 未列"已排除/已知边界"清单 | 见下方"已知边界" |
| ADV-008 / D5 | 驳回 | 编号歧义（`decisions.md:7-9` 已声明体系独立）／宏式 API 等价条件编译（被禁的是 `#ifdef` 双 `main`，`gl_backend.md:326` 明确宏可用） | 不修，记录以免下轮重复 |

### 第 2 轮（复审修复 + 攻击修复引入的新问题）

| 编号 | 定级 | 问题 | 处置 |
|---|---|---|---|
| ADV2-001 | **HIGH** | 第 1 轮对 §5 的修复**未真正解决**矛盾：`expand_file`（`shader_loader.cpp:218`）**先展开 include 再校验**，而 `asg_abi` 实现头**必然**声明 `LightParams`/纹理名 → 展开后的"用户源"里出现这些名字 → **合法 T1 输入被误判违约**（矛盾只是从"整份源"挪到"展开后的用户源"） | **改口径**：按**展开前 / 展开后**分工——`forbidden`/白名单/`asg_material` 查**用户源原文**（`read_text_file` 原始文本），`required` 查**包装源 + ABI 头的展开结果**（§5） |
| ADV2-002 | **HIGH** | "片段"未定义是展开前还是展开后；现有实现无切分锚点 → 方案不可执行 | 同上；并说明**不需要**给 `expand_file` 加片段边界（§5） |
| ADV2-003 | **HIGH** | `asg_ps_gl.hlsl` 与既有 `record_ps_gl.hlsl` 的关系未定义（共存/替代/删除）→ 留下"两个 PS 源"歧义 | §3 增表：**并存但互斥使用**（内置材质用内置程序、T1 材质用包装源），互不替代；两者都守"一变体一文件" |
| ADV2-004 | **HIGH** | P1 验收丢掉"**GL(T1) vs GL(内置)**"（同实现、同数据 → 应走 `exact` 档），只用跨实现档 2% 判 → 语义错误幅度 <2% 时会被放行 | §6 P1 验收改为**三个比较对象**（现代三端 max=0 / GL(T1) vs GL(内置) 走 exact / GL vs VK 走跨实现档），并明令不得用宽松档判同实现比较 |
| ADV2-005 | MEDIUM | "用户源在前"与 include 展开序冲突（ABI 声明实际上在用户代码之前） | §6 P2 明确：**用户源（含其 include 展开）在前、包装入口在后**；ABI 声明随 include 已在最前 |
| ADV2-006/007 | MEDIUM | 内部成员名 `__slices` 用双下划线（HLSL/C 系保留标识符，PL2303 类风险），且未纳入白名单/禁用检查 | 改名 **`asg_slices`**，纳入 §5 白名单与禁用检查（用户源出现即拒绝） |
| ADV2-008 | MEDIUM | `SceneAttribs` 归属未定义（T1 首期无用户 VS，由谁声明） | §5 `forbidden` 名单补 `SceneAttribs`；`required`（包装源侧）也补上 |
| ADV2-009 | MEDIUM | R1' 又成"未验证前提当基线" | R1' **重定性为 T1-P1 的验收本体**（失败即 T1 前提不成立），不是"动手前的前置验证"（§8） |

### 第 3 轮（末轮：终检修复 + 攻击修复引入的新问题）

> 第 3 轮仍出 3 条 HIGH → 按审查规程（最多 3 轮）**停止循环**，逐条定案后**不再重跑审查**
> （2026-09-11 用户决策：「按建议来，开始动工，不必再审查」）。

| 编号 | 定级 | 问题 | 处置 |
|---|---|---|---|
| ADV3-001 | **HIGH** | P1 的"比较对象②（GL(T1) vs GL(内置)）"在现有 `scene_diff` 内**不可执行**——每后端只渲一次、只出一张图，同运行内产不出两张 GL 图 | §6 增 **T1-P1 前置（工具）**：新增"同场景双材质对照"模式（内置材质 / T1 材质各渲一次后互比） |
| ADV3-002 | **HIGH** | `asg_slices` 被**同时**要求"进 `pls_*` 白名单"（§4.1）与"出现即拒绝"（§5）→ 同一名字两条相反规则 | §4.1/§5：明确**白名单只列可调用函数**，`asg_slices` 属**禁用清单**（两张独立的表） |
| ADV3-003 | **HIGH** | 改后的 `required`（查"包装源 + ABI 头展开结果"）对包装源**恒通过**、退化为恒真语句；且"4 个纹理名"未按平台分列（GL 是 `g_tex`，`shader_loader.cpp:279-280`） | §5：`required` 定性为 **asg 侧自检**（不约束用户），并按**平台分列**（现代 5 名 + `SceneAttribs`／GL 2 名 + `SceneAttribs`）；用户侧 required 只有两项 |
| ADV3-004 | MEDIUM | "用户自建头内声明会在**编译期**报错"无证据却写成结论 | §5 改为**待验证项**（列 P2 验证；若后端容忍则变静默错误，需补扫描） |
| ADV3-005 | MEDIUM | §5 的 `forbidden` 含 `SceneAttribs`，但未声明**仅适用 T1**（T2b 用户 VS **必须**声明它，`shader_contract.md:448`） | §5 表增"**适用模式**"列：`forbidden` 标明**仅 T1** |

### 已知边界（T1 首期不覆盖，ADV-009）

| 边界 | 说明 |
|---|---|
| `double_sided` | `Material` 有槽未消费（`roadmap_v4.md:47` 未排期）→ T1 不承诺 |
| 自定义采样器 | `Material::sampler` 在**现代端**生效；GL 端采样器是 **immutable**（烘焙进 PSO）→ 用户自定义采样状态在 GL **不生效** |
| mip | GL 端**无 mip**（小图放大）→ 计入跨实现档，T1 不消除 |
| 无贴图兜底 | 无贴图时两端绑白纹理 + 系数 0（`modern_pipeline` / `scene_pipeline` 既有行为）→ ABI 采样函数沿用 |
| SM 版本 | ≤ **5.1**（D3D11 无 DXC）→ 同 T2 约束 |

---

## 附录：草案依据的事实（均已在代码/文档核对）

| 事实 | 位置 |
|---|---|
| GL 端 PS 经 `AsgPSInput` 获得 `slice` / `emissive_slice`（VS 从 `ATTRIB4/5` 转发） | `resources/shaders/record_vs_gl.hlsl`、`record_ps_gl.hlsl` |
| GL 端 `pos`/`normal` 为 world 空间、`color` 已乘主色（CPU 折入） | `resources/shaders/record_vs_gl.hlsl` 注释、`reference/shader_contract.md` §3.2 |
| 现代端 PS 读 `AsgPSInput`（含 `emissive`，无 slice）；`DrawItem` 为 VS-only（走甲） | `resources/shaders/asg_psinput.hlsli`、`reference/shader_contract.md` §4.2 |
| GL 端 PS 的纹理为 `Texture2DArray` + immutable sampler（名字/类型与现代化端都不同） | `record_ps_gl.hlsl`、`reference/shader_contract.md` §6.2 |
| `DILIGENT_MAX_LAYOUT_ELEMENTS = 16`；GL 现用 **8**（`ATTRIB0..7`，`ATTRIB7` = F.4 收尾的自定义参数）⇒ **余量 8** | `reference/shader_contract.md` §2.4（**权威值**；本条原写"7 / 余量 9"是 F.4 收尾**前**的数，2026-10-09 对齐） |
| `LightParams` 两端同布局（帧粒度，20 floats） | `src/backend/light_params.h`、`reference/shader_contract.md` §5.3 |
