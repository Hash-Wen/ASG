# ASG Shader 契约（外部 shader 接入规范）

> **状态（2026-09-11）**：契约**已定义**且**全部轨道已落地** —— F.4a（单一真源 `backend/shader_contract.h`
> + `load_shader` 加载期校验 + `AsgPSInput` 走甲）、F.4b-1（单文件双入口 P1 自动拆分）、F.4b-2（T2a 开放）、
> F.4b-3（T2b 开放；GL 端对 T2 **显式拒绝**）、F.4b-4（**T1 契约轨四端通用**，复刻内置**逐位一致**）。
> **T1-P4 扩展已收敛**（`decisions.md` **D82**）：额外纹理**不做**、**ABI core 冻结**、扩展走 T2 自声明 → 见 **§13**。
> 本文档是契约的**唯一权威**，实现状态与验收数据见 `CHANGELOG.md`。
>
> **性质**：对外接口事实（`reference/` ④）。兼具**约束**属性（用户必须遵守的名字与语义），
> 但因其描述的是"asg 与外部 shader 之间的接口事实"，故置于 `reference/`。
>
> **权威来源**：本文件是 shader 契约的**唯一权威**。`gl_backend.md` 只维护 GL 后端能力边界；
> 实现状态以 `CHANGELOG.md` 为准。

---

## 0. 本文档定义什么

**方案甲**：外部 shader 必须使用 **asg 约定名**（不自由命名资源）。asg 不做源重写、不做名字映射，
按约定名直接绑定。**约定就是契约**，越界即绑定失败。

本文档定义：

1. **用户接入的四条轨道**（T0 / T1 / T2a / T2b）与各自的覆盖端；
2. **硬约束**（必须逐字照抄的名字与语义）；
3. **软约束**（可自取但类型/顺序锁定的部分）；
4. GL 端的差异与推荐做法。

**本文档不定义**：T1 契约（`pls_*()` 函数 ABI）的细节——那是另一份设计（见 §8）。
**也不定义**：GL 端 shader 通道的技术路线（DG 转换器 vs 自建 SPIRV-Cross 链）——见 `roadmap_v4.md`。

---

## 1. 四条接入轨道

| 轨 | 用户写什么 | 覆盖端 | 约束强度 | 状态 |
|---|---|---|---|---|
| **T0 内置材质** | 不写 shader，只填材质参数（base_color / emissive / 贴图） | 四端 | 无 | 可用 |
| **T1 契约 shader** | 写材质函数 `asg_material()`，调用 asg 契约符号（`pls_*()`） | 四端（含 GL） | 中（需学契约符号） | ✅ **已落地（F.4b-4）**：`Material::shader` 按 include 自动分轨 |
| **T2a 仅 PS** | 写一个像素着色函数 + 资源声明（VS 由 asg 固定） | **D3D12 / Vulkan / OpenGL / WebGPU** | 低 | ✅ **已落地（F.4b-2）**：`Material::shader` |
| **T2b 完整 VS+PS** | 写顶点 + 像素两个函数（同文件 `#pragma vertex` / `#pragma fragment`） | **D3D12 / Vulkan / OpenGL / WebGPU** | 中 | ✅ **已落地（F.4b-3）**：**同一** `Material::shader` 字段，由文件形态自动分轨 |

**关键边界**：

- **T2（a/b）不覆盖 GL**。原因见 §8：GL 端不只是"读法不同"，连**纹理变量名与采样器模型都不同**。
- **T1 才能四端跑**，且是**唯一**能让同一份用户 shader 在 GL 端生效的方式。
- 因此 **T2 与 T1 不是二选一，而是"要不要 GL"的分水岭**：只要非 GL，用 T2；要 GL，用 T1。

---

## 2. 硬约束速查

### 2.1 资源名（DG 按名字绑定，**一个字符都不能改**）

来源：`src/backend/modern_pipeline.cpp:134-143`（ResourceLayout 声明）与 `:282-289`（SRB 逐名查找）。

| 名字 | 类型 | 阶段 | 变量类型 | 用途 |
|---|---|---|---|---|
| `SceneAttribs` | cbuffer | VS | DYNAMIC | 帧粒度 MVP |
| `LightParams` | cbuffer | PS | DYNAMIC | 帧粒度灯参 |
| `DrawItem` | cbuffer | **仅 VS**（走甲 §4.2 后 PS 不再声明；GL 端无此 cbuffer） | DYNAMIC | per-draw 数据槽 |
| `g_base_tex` | `Texture2D` | PS | MUTABLE | 主色贴图 |
| `g_emissive_tex` | `Texture2D` | PS | MUTABLE | 自发光贴图 |
| `g_mr_tex` | `Texture2D` | PS | MUTABLE | MR 贴图（**线性 UNORM**；G=roughness / B=metallic；v5 G2 收尾，D86） |
| `g_clearcoat_tex` | `Texture2D` | PS | MUTABLE | 清漆层**强度**（**线性**；R 通道；v8 ②c-1） |
| `g_clearcoat_roughness_tex` | `Texture2D` | PS | MUTABLE | 清漆层**粗糙度**（**线性**；G 通道；v8 ②c-2） |
| `g_clearcoat_normal_tex` | `Texture2D` | PS | MUTABLE | 清漆层**独立法线**（线性；**不叠加**基材法线；v8 ②c-5） |
| `g_specular_tex` | `Texture2D` | PS | MUTABLE | specular **强度**（**线性**；A 通道；v8 ②c-3） |
| `g_specular_color_tex` | `Texture2D` | PS | MUTABLE | specular **颜色**（**sRGB**；RGB；v8 ②c-4） |

> v8 ②c 的五张材质贴图**各自带同名 `_sampler`**（`g_clearcoat_sampler` / `g_clearcoat_roughness_sampler` /
> `g_clearcoat_normal_sampler` / `g_specular_sampler` / `g_specular_color_sampler`），绑定规则与
> `g_base_sampler` 完全一致（per-material MUTABLE）。**sRGB 口径**：只有 `g_specular_color_tex`
> 是颜色数据；其余四张都是线性数据（按 sRGB 采会把强度/粗糙度解码错）。
| `g_base_sampler` | `SamplerState` | PS | MUTABLE | 主色采样器（per-material） |
| `g_emissive_sampler` | `SamplerState` | PS | MUTABLE | 自发光采样器（per-material） |
| `g_mr_sampler` | `SamplerState` | PS | MUTABLE | MR 采样器（per-material） |
| `g_ibl_irradiance` | `TextureCube` | PS | MUTABLE | IBL 漫反射辐照度（v5 G3 / D89） |
| `g_ibl_prefiltered` | `TextureCube` | PS | MUTABLE | IBL 镜面预过滤（**mip 级 = 粗糙度**） |
| `g_ibl_brdf` | `Texture2D` | PS | MUTABLE | BRDF LUT（split-sum 项2：`(N·V, roughness) → (a,b)`） |
| `g_ibl_irradiance_sampler` | `SamplerState` | PS | MUTABLE | IBL 采样器（linear+clamp；三张共用同一 desc） |
| `g_ibl_prefiltered_sampler` | `SamplerState` | PS | MUTABLE | 同上（契约名要求逐纹理一个） |
| `g_ibl_brdf_sampler` | `SamplerState` | PS | MUTABLE | 同上 |

**IBL 三张图（v5 G3）的特殊性**：它们是**全局唯一**资源（整帧不随材质/draw 变化），与上面
per-material 的 base/emissive/mr 不同——现代端只是"每个 per-material SRB 绑同样的指针"，
GL 端则挂在**帧级 SRB**（`ScenePipeline::bind_texture`）上，**不折顶点**。类型两端一致
（cube 无法进 `Texture2DArray`）。判据（D86 澄清）：**只由 asg 声明**（用户源经 ABI 头间接
获得）⇒ 允许，不踩 §13.2 红线。**校验器口径**：同 `g_mr_tex`——只加在 T1 自检的
`abi_surface` 分支，**不要求 T2 用户源声明**（否则会拒绝既有 T2 源）。

- 现代端**无 immutable sampler**（`modern_pipeline.cpp:150-151`）：采样器全部由 SRB 绑定，支持 per-material；
- 现代端**必须** `UseCombinedTextureSamplers = False`（纹理与采样器是两个独立变量）；
- **`DrawItem` 仅在 VS 声明**（走甲 §4.2：PS 所需的 per-draw 值经 `AsgPSInput` 传入）；
  ⚠️ PS 里声明 `DrawItem` 会被校验器**直接拒绝**（现代端 PS 的 forbidden 名单，见 `shader_loader.cpp`）。

### 2.2 入口点

- 每个 shader 对象的入口名默认为 `main`（`ShaderCreateInfo::EntryPoint`）；
- **VS 与 PS 是两个独立的 shader 对象**（DG 硬约束：一个 shader 一个 stage + 一个入口）；
- 但**用户可以只写一个文件**——由 asg 自动拆分，见 §7。

### 2.3 顶点输入语义：必须用 `ATTRIB<N>`

来源：`DiligentCore/Graphics/GraphicsEngine/interface/InputLayout.h:71-82`：

```
/// Default value (`"ATTRIB"`) allows HLSL shaders to be converted
/// to GLSL and used in OpenGL backend as well as compiled to SPIRV and used
/// in Vulkan backend.
/// Any value other than default will only work in Direct3D11 and Direct3D12 backends.
const Char* HLSLSemantic DEFAULT_INITIALIZER("ATTRIB");
```

**这不是 asg 的风格偏好，而是 DG 的跨后端硬要求**：

- 写 `ATTRIB0` / `ATTRIB1` … → 四端可用；
- 写 `POSITION` / `TEXCOORD0` / `NORMAL` 等 → **只有 D3D12 / Vulkan 可用，GL / WebGPU 端不可用**。

`ATTRIB<N>` 的 `N` 在三端统一：D3D 是 semantic index（`InputLayout.h:79-82`）、
VK 映射为 `location`（`VulkanTypeConversions.cpp:1043`）、GL 映射为 attribute index（`VAOCache.cpp:318-320`）。

### 2.4 布局上限

来源：`InputLayout.h:40` —— `DILIGENT_MAX_LAYOUT_ELEMENTS = 16`（**DG 硬编码上限**，非 GL 独有）。

- 现有现代端占 **4** 个（`ATTRIB0..3`）→ 余量 12；
- 现有 GL 端占 **10** 个（`ATTRIB0..9`：`ATTRIB3` = world normal、`ATTRIB4/5` = 主色/自发光 array slice、
  `ATTRIB6` = 自发光系数、`ATTRIB7` = F.4 收尾的自定义参数、`ATTRIB8` = PBR metallic/roughness、`ATTRIB9` = MR array slice）
  → **余量 6**；证据 = `modern_pipeline.cpp` + `resources/shaders/record.hlsl`
  （本行原写"8 个（`ATTRIB0..7`）/ 余量 8"是 v5 G2 之前的数，**2026-10-09 按实测更正**）；
- 契约扩展（新增 per-draw 折入通道）受此上限约束，且 **GL 端是短板**。

### 2.5 禁止项

1. **禁止自定义顶点输入布局**（`VSInput` 的语义与顺序）；
2. **禁止修改 §2.1 的资源名**（含 v5 G3 新增的 6 个 IBL 名字；数量不在此硬编码，以免加一项就过期）；
3. **禁止 SM 版本超过 5.1**（三端全通上限，见 §9.2）。

### 2.6 绕序与双面（2026-09-12 补齐）

- **正面 = 逆时针**：管线**显式**设 `FrontCounterClockwise = True`（依据 glTF 2.0 规范「正面三角形的
  绕序为逆时针」）。⚠️ 此前该字段全仓 0 命中——而 **D3D 默认 `False`（顺时针为正面）、GL 默认逆时针
  为正面**，不显式设置则两端"正面"定义相反。
- **自定义几何生成器必须按逆时针产出正面三角形**（`create_box` 已符合，实测见 `CHANGELOG.md`）。
- **双面开关**：`Material::double_sided` 决定剔除模式（`true` → 不剔除 / `false` → 背面剔除），
  解析统一走 `src/backend/material_util.h` 的 `double_sided()`；**它是 PSO 状态**，故按
  `(shader, double_sided)` 缓存两份 PSO —— 不是 per-draw 数据，不占顶点属性、不进 DrawItem 槽。
- ⚠️ **GL 端边界（2026-09-12 实测）**：**DG 的 GL 后端不应用 PSO 的 `CullMode`** ⇒ 双面开关在 GL 端
  **无视觉效果**（GL 始终双面渲染）。要在 GL 端体现单/双面，须在**几何 / 着色器层**解决，不能依赖
  管线状态 —— 见 `docs/troubleshooting/gl_backend.md` **§8.10**。

---

## 3. 顶点输入契约

### 3.1 现代端（D3D12 / Vulkan / OpenGL / WebGPU）—— T2a / T2b 使用

来源：`modern_pipeline.cpp:122-127`、`src/backend/vertex_layout.h:34`。

| 语义 | 内容 | 分量 | 字节偏移 | stride |
|---|---|---|---|---|
| `ATTRIB0` | pos（模型空间） | float3 | 0 | |
| `ATTRIB1` | uv | float2 | 12 | **44** |
| `ATTRIB2` | color（顶点色） | float3 | 20 | |
| `ATTRIB3` | normal（模型空间） | float3 | 32 | |

**用户只需写这 4 个**。

### 3.2 GL 端（asg 内部）—— 用户通常不接触

来源：`modern_pipeline.cpp`、`vertex_layout.h`。

| 语义 | 内容 | 分量 | 字节偏移 | stride |
|---|---|---|---|---|
| `ATTRIB0` | pos（**world 空间**，CPU 已烘焙世界变换） | float3 | 0 | |
| `ATTRIB1` | uv | float2 | 12 | |
| `ATTRIB2` | color（**顶点色 × 材质主色**，CPU 已折入） | float3 | 20 | |
| `ATTRIB3` | normal（**world 空间**） | float3 | 32 | **64** |
| `ATTRIB4` | 主色贴图 array slice | float | 44 | |
| `ATTRIB5` | 自发光贴图 array slice | float | 48 | |
| `ATTRIB6` | 自发光系数 | float3 | 52 | |

**折入映射**（CPU 侧行为，见 `src/backend/draw_item.h` 顶部注释）：
world → pos/normal；`base_color.rgb` → color；slice / emissive_slice / emissive → `ATTRIB4/5/6`。

---

## 4. VS → PS 接口契约（`AsgPSInput`）

### 4.1 契约定义

T2a 用户**不写 VS**，只写 PS。VS→PS 的接口由 asg 提供的结构体规定：

```hlsl
// asg_psinput.hlsli —— asg 提供，用户 #include
struct AsgPSInput
{
    float4 pos    : SV_Position;
    float2 uv     : TEXCOORD0;   // 材质级 UV（`KHR_texture_transform` 已折入；不一致/多 UV 集时=原始 UV，D107）
    float3 color  : COLOR0;      // 顶点色 × 材质主色（VS 已乘）
    float3 normal : TEXCOORD1;   // 世界空间法线（已用逆转置变换）
    float3 world  : TEXCOORD2;   // 世界空间位置
    nointerpolation float3 emissive : TEXCOORD3;   // 自发光系数（per-draw 常量）
    nointerpolation float4 params   : TEXCOORD4;   // 自定义参数（§13.3 验证实例，per-draw 常量）
};
```

**契约载体是「成员名」，不是「语义索引」**（理由见 §4.3）。

### 4.2 决策（2026-09-11）：走甲

| 方案 | 做法 | 结论 |
|---|---|---|
| **甲 ✅** | 扩展 PSInput 新增 `emissive`；T2a 用户**完全不碰 `DrawItem`** | **采纳** |
| 乙 | T2a 用户仍需自行声明 `DrawItem`（仅为读 `g_emissive`） | 否决 |

采纳理由：

1. **一致性**：`base_color` 已在 `COLOR0`（VS 已乘），`emissive` 不在——这是**不一致**，不是"少改一处"；
2. **用户心智模型**：走乙会让用户声明 5 字段 cbuffer 只用其中 1 行，并被迫问"为什么 base_color 不用声明"；
3. **性能代价为零**：`nointerpolation` 使 emissive 不参与插值（等价 uniform 传递）；
4. **"接口冻结"被高估**：新增字段是**追加成员**（§4.3），不影响既有用户代码。

**`nointerpolation` 支持性（已确认，无需实测）**：DG 的 HLSL→GLSL 转换器完整实现插值限定符——
`nointerpolation` 解析见 `HLSL2GLSLConverterImpl.cpp:2334-2338`，输出 GLSL `flat` 见 `:2895-2897`，
且对整型 varying 自动补 `flat`（`:2908-2914`）；DG 官方测试覆盖该特性
（`Tests/DiligentCoreAPITest/assets/shaders/HLSL2GLSLConverter/VS_PS.hlsl004-1026`）。

### 4.3 契约载体：成员名（不是语义索引）

两端**语义索引可以不同**，只要**成员名相同**：

| 成员 | 现代端语义 | GL 端语义 |
|---|---|---|
| `pos` | `SV_Position` | `SV_Position` |
| `uv` | `TEXCOORD0` | `TEXCOORD0` |
| `params` | `TEXCOORD4`（`nointerpolation`） | `TEXCOORD6`（折入 ATTRIB7） |
| `color` | `COLOR0` | `COLOR0` |
| `normal` | `TEXCOORD1` | `TEXCOORD1` |
| `world` | `TEXCOORD2` | `TEXCOORD2` |
| `emissive` | `TEXCOORD3`（**新增**） | `TEXCOORD5`（**保持不变**） |

因此结构体有两份实现（成员名相同、语义索引各自分配），由 `shader_loader` 按后端 include 展开：

| 文件 | 用途 |
|---|---|
| `resources/shaders/asg_psinput.hlsli` | 现代端（D3D12 / Vulkan / OpenGL / WebGPU） |
| `resources/shaders/asg_psinput_gl.hlsli` | GL 端 |

**收益**：GL 端 shader 零改动；用户侧只依赖成员名（语义索引是 D3D 特有概念，易写错），
且后续新增字段只需追加成员，不破坏既有用户代码。

### 4.4 连带改动（走甲的必要工作量）

走甲后现代端 `DrawItem` 变成 **VS-only**（PS 不再需要：`base_color` 已在 `COLOR0`、`emissive` 改走 PSInput）：

| 文件 | 改动 |
|---|---|
| `resources/shaders/record.hlsl`（VS 区） | 新增 `ps_output.emissive = g_emissive.rgb;` |
| `resources/shaders/record.hlsl`（PS 区） | 删 `DrawItem` 声明；`g_emissive` 改从 PSInput 读 |
| `src/backend/modern_pipeline.cpp` | `DrawItem` 资源变量由 `VERTEX\|PIXEL` 改为**仅 `VERTEX`** |
| `resources/shaders/record.hlsl` | **不改**（已携带 emissive） |

> 现代端原为 `record_vs.hlsl` / `record_ps.hlsl` 两个文件；**F.4b（P1）起合并为单文件
> `record.hlsl`**（`#pragma vertex` / `#pragma fragment` 双入口，由加载器切分），旧文件已删除。

**验收**：语义等价的纯重构 → 对拍应与重构前**基线逐位一致**。

---

## 5. cbuffer 成员契约

**成员名可自取**（绑定按 cbuffer 整体进行，成员名不参与查找），
**但类型与顺序严格锁定**——CPU 侧布局是写死的。

### 5.1 `SceneAttribs`（64 B）

| 顺序 | 类型 | 字节 | 内容 |
|---|---|---|---|
| 1 | `float4x4` | 0–63 | MVP（projection × view，列主序） |

### 5.2 `DrawItem`（192 B；来源 `src/backend/draw_item.h`）

| 顺序 | 类型 | 字节 | 内容 | 使用者 |
|---|---|---|---|---|
| 1 | `float4x4` | 0–63 | world（列主序） | VS |
| 2 | `float4x4` | 64–127 | world 的逆转置（法线矩阵） | VS |
| 3 | `float4` | 128–143 | base_color（材质主色系数，`.rgb`） | VS |
| 4 | `float4` | 144–159 | emissive（自发光系数，`.rgb`） | PS |
| 5 | `float4` | 160–175 | tex_slices（`.x` 主色 slice，`.y` 自发光 slice） | **现代端不使用，但必须保留** |
| 6 | `float4` | 176–191 | params（自定义参数，`.rgb`；v4 F.4 收尾**验证实例**） | **VS 读取 → 经 `AsgPSInput.params` 传给 PS** |

> ⚠️ 第 5 项虽不使用，**必须保留**，否则 cbuffer 尺寸与 CPU 侧 `k_draw_item_payload_size = 192` 不一致。
> 第 6 项（`params`）是 §13.3 的验证实例：**不是已承诺的正式能力**，但其位置一旦锁定即不可插队
> （cbuffer 成员顺序=CPU 布局，见本节开头）。

槽对齐：**256 B**（`k_draw_item_slot_size`）；槽位通道容量 **16384 个 draw/录制路径**
（每块 128 KB = 256 槽 × 512 B，块数按需增长、上限 `k_draw_item_max_blocks`；v8 起迁 `StructuredBuffer`，不再受 64 KB 限制
约束，故只能靠**多块**而非更大的一块扩容，见 `troubleshooting/gl_backend.md` §8.9）。

> **超限行为**：超出容量即**截断**（只提交前 N 个 draw）并**报错一次**。该检查位于**两条录制路径
> （单线程与并行）之前、共享同一份 clamp**（`src/backend/modern_path.cpp:144-157`），故**并行档不会
> 静默少画**。（F.3 落地前该上限为 256 且并行档无上报；F.3 已修，见 `CHANGELOG.md` v4 F.3 节。）

矩阵语义：**列主序**，顶点用「矩阵 × 列向量」`mul(g_world, float4(pos, 1.0))`。

### 5.3 `LightParams`（80 B = 20 floats；来源 `src/backend/light_params.h`）

| 索引 | 内容 |
|---|---|
| 0–3 | `g_ambient.rgb` = 环境光 color × intensity |
| 4–7 | `g_directional.rgb` = 平行光 color × intensity |
| 8–11 | `g_dir.xyz` = **表面→光源**单位方向 |
| 12–15 | `g_view_pos.xyz` = 相机世界位置 |
| 16–19 | `g_spec.x` = 高光幂（shininess） |

**帧粒度**：整帧恒定，draw 之间不变（因此 GL 端可安全读取，不属于 F.2 分叉范围）。

---

## 6. 纹理与采样器

### 6.1 现代端（T2a / T2b 用户使用）

```hlsl
Texture2D    g_base_tex;
SamplerState g_base_sampler;
Texture2D    g_emissive_tex;
SamplerState g_emissive_sampler;
```

- 独立纹理（可带 mip）+ per-material 采样器；
- 采样器由 `Material.sampler` 决定（空 → 默认 linear + clamp + 三线性 mip）。

### 6.2 GL 端（用户通常不接触）

| 现代端 | GL 端 | 说明 |
|---|---|---|
| `g_base_tex` (`Texture2D`) | **`g_tex`** (`Texture2DArray`) | 名字与类型都不同 |
| `g_base_sampler` | **`g_tex_sampler`** | GL 端为 **immutable sampler**（烘焙进 PSO） |
| `g_emissive_tex` | `g_emissive_tex`（`Texture2DArray`） | 同名不同类型 |
| `g_emissive_sampler` | `g_emissive_tex_sampler` | immutable |
| `g_mr_tex` | `g_mr_tex`（`Texture2DArray`） | 同名不同类型；**格式 UNORM**（前两张是 sRGB） |
| `g_mr_sampler` | `g_mr_tex_sampler` | immutable |
| `g_occlusion_tex` | `g_occlusion_tex`（`Texture2DArray`） | 同名不同类型；**UNORM**（v6 批次 3 步 1 = `C60`；slice 折入 `ATTRIB11`，**内置材质专用、不进 T1/T2 面**） |
| `g_occlusion_sampler` | `g_occlusion_tex_sampler` | immutable |
| `g_normal_tex` | `g_normal_tex`（`Texture2DArray`） | 同名不同类型；**UNORM**（v6 批次 3 步 2 = `C62`；slice 折入 `ATTRIB12`，**内置材质专用**；现代端由 `asg_tbn.hlsli` 的 `B` 路线消费） |
| `g_normal_sampler` | `g_normal_tex_sampler` | immutable |
| `g_ibl_irradiance` | **同名同类型**（`TextureCube`） | v5 G3：**不折顶点、不进 array**——独立 cube 绑帧级 SRB |
| `g_ibl_prefiltered` | 同上（`TextureCube`） | 同上 |
| `g_ibl_brdf` | 同上（`Texture2D`） | 同上 |
| `g_ibl_*_sampler` | 同名（`g_ibl_*_sampler`） | immutable（PSO 内烘焙；DG 按 `<纹理名>_sampler` 关联） |

全场景纹理打包为**五张** `Texture2DArray`（主色 / 自发光 / MR / 遮蔽 / 法线），draw 之间零纹理切换（绕开 DG GL 的 per-draw 换纹理缺陷，见 `gl_backend.md` §8.3）。
⚠️ **新增一条阵列时必须同步两处登记**（否则 DG 把它当 static 变量、建 PSO 即报 `No resource is assigned to static shader variable`）：`modern_pipeline.cpp` 的 `ShaderResourceVariableDesc` 表 + `PsoSamplerTables` 的 `k_material_arrays` / `material_names[]` —— 见 `gl_backend.md` **§8.17**。
⚠️ 三张 array 的**像素格式不同**：前两张 `RGBA8_UNORM_SRGB`（颜色），MR 是 `RGBA8_UNORM`（数据）——
按 sRGB 采 MR 会把 roughness/metallic 解码成错误值。

---

## 7. 入口点：单文件与自动拆分

用户**不必**写两个文件。三个候选方案（按推荐度）：

| 方案 | 用户侧 | asg 侧 | 风险 | 优先级 |
|---|---|---|---|---|
| **P1 自动拆分** | 写**一个文件**，标注 `#pragma vertex <name>` / `#pragma fragment <name>` | `shader_loader` 按 pragma 切成两段（各含公共头部）分别作为两个 shader 的 Source | 低（~50 行） | ✅ **已落地（F.4b）** |
| **P2 共享头** | 写两个文件 + `#include "common.hlsli"` | 只做 include 展开 | 零 | 过渡（零风险） |
| P3 同源多入口 | 写一个文件两个入口 | 同一 Source + 不同 `EntryPoint` | **中**（另一 stage 的资源进入编译单元，各后端容忍度不同） | 不推荐 |

**落地状态**：**P1 已落地（F.4b）**——`shader_loader::load_shader_program()` 按 pragma 切分，
两侧分别过契约校验；**asg 自身的现代端 shader 已改用该形态**（`record.hlsl`，见 §11），
即用户看到的书写样板就是单文件双入口。

**切分的意义**：VS 的编译单元不含 PS 的资源声明（反之亦然），避免后端对"另一 stage 资源"的
容忍度差异；这也让"同一份源、两个入口"不必依赖 DG 的条件编译支持（后者不可用，见 §8）。

**T2a / T2b 由同一个入口自动分轨**（F.4b-3）——`Material::shader` 指向的文件按**自身形态**判定，
**无需第二个字段**：

| 文件里出现 | 轨道 | VS 来源 | 校验 |
|---|---|---|---|
| `#pragma vertex` + `#pragma fragment` | **T2b** | 用户 VS | VS 源按 `Stage::vertex` 校验、PS 源按 `Stage::pixel` 校验 |
| 仅 `#pragma fragment` | T2a | asg 内置 `vs_shader_` | 仅 PS 源校验 |
| 无任何入口 pragma（如 `user/example_ps.hlsl`） | T2a | asg 内置 `vs_shader_` | 整文件按 PS 校验 |

- 只写 `#pragma vertex`（无 fragment）视为**错误**：asg 的材质必须有像素阶段；
- 实际采用的轨道会打日志（`[modern] user shader '...' → T2b：用户 VS + 用户 PS (VS 入口 '...')`）——
  因为"轨道生效"与"契约拒绝后回退内置"在渲染结果上都只是"成功出图"，**没有该日志就无法区分**。

> 注：Unity 的 `ShaderLab` 允许在单个 `.shader` 内共存 `vert`/`frag`，**P1 落地后 asg 也可做到**，
> 因此不要向用户宣称"必须写两个文件"——那是 asg 的实现选择，不是 DG 的限制。

---

## 8. GL 端：条件编译 = 高级逃生舱

> **推荐做法：若想让 shader 在 GL 端也生效，请走 T1 契约（调用 `pls_*()`），不要自己写 `#ifdef PLS_GL`。**
> 自己写条件编译仅在"你清楚 GL 端全部约束"的前提下使用。

原因：GL 端与三端的差异有**两层**，用户自己写 `#ifdef` 必须同时处理：

| 层 | 差异 | 用户需自行处理的内容 |
|---|---|---|
| **① 数据层** | per-draw 数据在 GL 端**折进顶点属性**，不在 cbuffer | 改读 `ATTRIB4/5/6`；`pos`/`normal` 是 world 空间；`color` 已乘材质主色 |
| **② 资源层** | 纹理变量名、类型、采样器模型全部不同 | `g_base_tex` → `g_tex`；`Texture2D` → `Texture2DArray`；独立 sampler → immutable combined |

**P1（自动拆分）落地后**，条件编译在技术上更可行（asg 侧完成裁剪），但**两层差异不会消失**——
所以定位不变：**高级逃生舱，不是推荐路径**。

> **T1 的细节另见**：`docs/planning/t1_contract_abi.md`（`pls_*()` ABI **设计草案**，2026-09-11，待拍板）。
> 本文件（本文档 §1 表格中的 T1 行）只声明"存在该轨"，不定义其 ABI；草案落定后并入本文件。

---

## 9. 能力上限

### 9.1 布局上限

见 §2.4：`DILIGENT_MAX_LAYOUT_ELEMENTS = 16`，GL 端现有 8 → **余量 8**。

### 9.2 着色器模型上限

来源：`Shader.h:100-118`。

| 端 | 默认编译器 | 可指定 | SM 上限 |
|---|---|---|---|
| VK | glslang（SM6 支持有限） | `SHADER_COMPILER_DXC` | SM6（用 DXC） |
| D3D12 | FXC | `SHADER_COMPILER_DXC` | SM6（用 DXC） |
| ~~D3D11~~ | ~~FXC~~ | — | **已移除（2026-11-23）** |

→ **三端全通的有效上限 = SM 5.1**。覆盖 T2 时按此约定，不承诺 SM6 特性。

### 9.3 其他

- 不支持自定义顶点输入布局（§2.5）；
- 不支持用户自定义 SRB 布局（资源签名由 asg 固定，为后续"多 PSO 共享 SRB"预留）。

---

## 10. 命名对照表（Unity / UE → asg）

**性质说明**：`硬` = 违反即绑定失败或后端不可用；`软` = 可自取但类型/顺序锁定；`语义` = 语义相同、写法不同。

| 角色 | Unity | UE | asg | 性质 |
|---|---|---|---|---|
| 主色系数 | `_BaseColor` | `BaseColor` | `g_base_color`（`DrawItem` 成员） | **软**（成员名可自取，类型/顺序锁定） |
| 主色贴图 | `_BaseMap` | `BaseColorTexture` | `g_base_tex` | **硬**（DG 按名绑定） |
| 自发光贴图 | `_EmissionMap` | `EmissiveColorTexture` | `g_emissive_tex` | **硬** |
| 顶点位置 | `POSITION` | `ATTRIBUTE0` | **`ATTRIB0`** | **硬**（跨后端要求；写 `POSITION` → GL/VK 不可用） |
| 顶点 UV | `TEXCOORD0` | `ATTRIBUTE1` | **`ATTRIB1`** | **硬**（同上） |
| 顶点法线 | `NORMAL` | `ATTRIBUTE2` | **`ATTRIB3`** | **硬**（注意索引顺序不同） |
| 顶点色 | `COLOR` | `ATTRIBUTE7` | **`ATTRIB2`** | **硬**（同上） |
| 顶点入口 | `vert` | `MainVS` | `main`（P1 后用 `#pragma vertex` 指定） | 语义 |
| 像素入口 | `frag` | `MainPS` | `main`（P1 后用 `#pragma fragment` 指定） | 语义 |

> **从 Unity/UE 迁移的真实成本**：贴图与 cbuffer 是**改名**（一次性），
> **顶点语义是必须重写**（`POSITION` → `ATTRIB0`，且索引顺序与 Unity 不同）——这不是"查表即得"，需改代码。

---

## 11. 最小骨架

### 11.1 T2a（仅 PS）—— ✅ 已落地（F.4b-2）

**接入方式**：`material->shader = "user/example_ps.hlsl"`（文件名相对 `shaders/`，支持子目录；
子目录内的 `#include "同级文件"` 会**优先相对该子目录**解析，失败才回退 `shaders/` 搜索路径，见 §7）。
空串 = 使用 asg 内置材质。

**验证样例**：`resources/shaders/user/example_ps.hlsl`（+ 同级 `common.hlsli`）；
`scene_diff --scene custom --backends vk,d3d12,gl,webgpu`（含 GL 跑时 GL 会显式拒绝并回退内置，见 §8）。

```hlsl
#include "asg_psinput.hlsli"   // asg 提供（结构体随后端切换，成员名不变）

Texture2D    g_base_tex;
SamplerState g_base_sampler;
Texture2D    g_emissive_tex;
SamplerState g_emissive_sampler;

cbuffer LightParams
{
    float4 g_ambient;
    float4 g_directional;
    float4 g_dir;
    float4 g_view_pos;
    float4 g_spec;
};

float4 ps_main(AsgPSInput i) : SV_Target
{
    const float3 albedo   = g_base_tex.Sample(g_base_sampler, i.uv).rgb * i.color;
    const float3 emissive = g_emissive_tex.Sample(g_emissive_sampler, i.uv).rgb * i.emissive;
    const float3 n = normalize(i.normal);
    const float3 l = normalize(g_dir.xyz);
    const float  lambert = max(dot(n, l), 0.0);
    return float4(albedo * (g_ambient.xyz + g_directional.xyz * lambert) + emissive, 1.0);
}
```

**用户不声明 `DrawItem`**：所需 per-draw 数据（`color` 已含主色、`emissive` 系数）均由 asg 的固定 VS
算好后经 `AsgPSInput` 传入（见 §4）。

### 11.2 T2b（完整 VS + PS）—— ✅ 已落地（F.4b-3）

**接入方式**：与 T2a **同一个字段** —— `geometry->material->shader = "user/example_vsps.hlsl"`，
轨道由文件形态自动判定（§7）。**权威样例**：`resources/shaders/user/example_vsps.hlsl`
（VS 沿模型空间法线做**确定性**正弦形变 → 若用户 VS 未生效，几何形状即与内置不同，对拍/肉眼可辨；
PS 用半兰伯特 + 自发光偏置，与内置和 T2a 样例都不同）。
**验证**：`scene_diff --scene customvs --backends vk,d3d12,gl,webgpu`（现代三端 max=0；GL 端显式拒绝并回退内置）。

**关键约束**（校验器强制）：VS 段必须声明 `SceneAttribs` + `DrawItem`；PS 段必须声明 `LightParams` +
4 个纹理/采样器名，且**不得**声明 `DrawItem`（走甲 §4.2：per-draw 值经 PSInput 传入）。
T2b 推荐**复用契约结构体 `AsgPSInput`** 作为自己的 VS→PS 接口——这样 PS 侧写法与 T2a 完全一致；
若完全自定义 PSInput，两端自行对齐即可（校验器不管 PSInput 的形状，只管资源名）。

参考骨架（简化示意；可编译的权威版本见上述样例文件）：

```hlsl
cbuffer SceneAttribs { float4x4 g_mvp; };

cbuffer DrawItem
{
    float4x4 g_world;
    float4x4 g_normal;
    float4   g_base_color;
    float4   g_emissive;
    float4   g_tex_slices;   // 必须保留（占位，见 §5.2）
};

struct VSInput
{
    float3 pos    : ATTRIB0;
    float2 uv     : ATTRIB1;
    float3 color  : ATTRIB2;
    float3 normal : ATTRIB3;
};

struct PSInput
{
    float4 pos    : SV_Position;
    float2 uv     : TEXCOORD0;
    float3 color  : COLOR0;
    float3 normal : TEXCOORD1;
    float3 world  : TEXCOORD2;
    nointerpolation float3 emissive : TEXCOORD3;  // 走甲：per-draw 值经 PSInput 传给 PS
};

PSInput vs_main(VSInput v)
{
    PSInput o;
    const float4 wp = mul(g_world, float4(v.pos, 1.0));
    o.pos    = mul(g_mvp, wp);
    o.uv     = v.uv;
    o.color  = v.color * g_base_color.rgb;
    o.normal = mul((float3x3)g_normal, v.normal);
    o.world  = wp.xyz;
    o.emissive = g_emissive.rgb;
    return o;
}

// PS 侧**不得**声明 DrawItem（走甲 §4.2）：所需 per-draw 值已由 VS 经 PSInput 传入。
// （早期草案曾在此重复声明 DrawItem 读 g_emissive——该写法已被校验器拒绝，勿照抄。）

Texture2D    g_base_tex;
SamplerState g_base_sampler;
Texture2D    g_emissive_tex;
SamplerState g_emissive_sampler;

cbuffer LightParams { float4 g_ambient; float4 g_directional; float4 g_dir; float4 g_view_pos; float4 g_spec; };

float4 ps_main(PSInput i) : SV_Target
{
    const float3 albedo   = g_base_tex.Sample(g_base_sampler, i.uv).rgb * i.color;
    const float3 emissive = g_emissive_tex.Sample(g_emissive_sampler, i.uv).rgb * i.emissive;
    const float3 n = normalize(i.normal);
    const float3 l = normalize(g_dir.xyz);
    const float  lambert = max(dot(n, l), 0.0);
    return float4(albedo * (g_ambient.xyz + g_directional.xyz * lambert) + emissive, 1.0);
}
```

> 注：`vs_main` / `ps_main` 只是示例命名；实际入口名由 `ShaderCreateInfo::EntryPoint` 指定（P1 后由 `#pragma` 指定）。

---

## 12. 已决事项与后续步骤

### 12.1 已决（2026-09-11）

| # | 事项 | 结论 |
|---|---|---|
| 1 | T2a 的 PSInput 是否含 emissive | **走甲**：扩展 PSInput，用户不声明 `DrawItem`（§4.2） |
| 2 | PSInput 契约载体 | **成员名**（`AsgPSInput` 结构体 + include），两端语义索引各自分配（§4.3） |
| 3 | 接入语言 | HLSL 文本（四端唯一交集） |
| 4 | 强制命名（方案甲） | 硬约束名单见 §2.1，用户不自由命名资源 |

### 12.2 后续步骤（按序）

| # | 步骤 | 状态 |
|---|---|---|
| 1 | `src/backend/shader_contract.h`：硬约束名单一真源（C++ 绑定与校验器共用） | ✅ 2026-09-11（F.4a） |
| 2 | `shader_loader` include 展开 + 契约校验（缺失/越界即报错并指明符号） | ✅ 2026-09-11（F.4a） |
| 3 | `AsgPSInput` 两份实现 + §4.4 连带改动（现代端 `DrawItem` 转 VS-only） | ✅ 2026-09-11（F.4a） |
| 4 | **P1 自动拆分**（`#pragma vertex` / `#pragma fragment`，用户写单文件） | ✅ 2026-09-11（F.4b；现代端 shader 已改用 `record.hlsl` 单文件） |
| 5 | **T2a 开放**（用户只写 PS：`Material::shader` + 独立 PSO/SRB；GL 端显式拒绝） | ✅ 2026-09-11（F.4b-2） |
| 6 | **T2b 开放**（用户写完整 VS+PS：**同一** `Material::shader`，按 `#pragma vertex` 自动分轨；`create_pso` 参数化 VS） | ✅ 2026-09-11（F.4b-3） |

> F.4a 落地时的实测：三场景四端 PASS（现代三端 max=0；GL↔VK 0.0000% / 0.0000% / 0.3827%），
> GL 端渲染结果与 F.2b 归档产物**逐位相同**；ctest 3/3。数据见 `CHANGELOG.md`。

> **校验器真源的位置**：放在 C++ 头文件（`shader_contract.h`），由 C++ 绑定与校验器共同 include。
> **不要**用 YAML/JSON + 代码生成——会引入构建期生成，且与 `modern_pipeline.cpp` 的字符串字面量形成两份真源。

---

## 13. 扩展能力的正确路径（ABI 冻结 / 扩展走 T2 自声明）

> 本节回答一个必然会被问到的问题：**「我想要第二张贴图 / 一组自定义参数 / 更多 per-draw 数据，怎么办？」**
> 结论来自 2026-09-11 的一次**对抗审查 + 成本试算**（`decisions.md` **D82**；
> 试算明细见 `planning/t1_contract_abi.md` §6 T1-P4 行与 §8 **R4**）。

### 13.1 结论（查表）

| 你的需求 | 正确路径 | ❌ 不要做 |
|---|---|---|
| 只要 base/emissive 贴图 + 光照 | **T1 轨**（四端通用，推荐） | — |
| **自定义参数 / 额外 per-draw 数据** | **T2 轨自声明**（自己声明资源与 uniform，见 §1） | 不要指望 T1 ABI 扩字段 |
| **第二张 / 第 N 张贴图** | **T2 轨自声明**（自行组织纹理） | 不要提案「给 T1 加一张额外纹理」（见 13.2） |

**ABI core 冻结**：`asg_abi.hlsli` 的公开面（`AsgFragmentIn` 成员 + `asg_sample_base` / `asg_sample_emissive`
/ `asg_light`）**不再扩展**。这同时兑现了 `planning/t1_contract_abi.md` §8 **R4** 预设的退路
（「冻结 ABI 表面，扩展走"用户自声明"的后门」）。

> **冻结的准确界线（2026-09-14，`decisions.md` **D86** 澄清）**：冻结的是**既有符号的签名与语义**
> 以及「**用户自声明**额外纹理」这条路。**asg 侧为内置材质新增资源/函数**不受此限——先例 = F.2b 加
> `g_emissive_tex` / `asg_sample_emissive`，v5 G2 加 `AsgFragmentIn::mr` 与 `asg_pbr`，G2 收尾加
> `g_mr_tex` / `asg_sample_mr`（**只新增、不改既有签名**）。
> **判据**：新增的资源是否**只由 asg 声明**（用户源只在 ABI 头里间接获得）——是 → 允许；
> 需要**用户自己声明**（= T2 轨）→ 回到本节 13.2 的「不做」。

### 13.2 为什么不是「给 T1 加一张额外纹理」

扩展成本在两端**相差一个量级**，且「额外纹理」会撞上两条架构红线：

| 扩展 | 现代三端 | GL 端 | 判定 |
|---|---|---|---|
| 自定义 uniform（1 个 `vec4`） | 槽 payload 176→**192B**（当时）；v8 起为 **272 / 槽 512 B**，近乎免费 | 每值 **+16B/顶点**（stride 64→**80**，属性 7→8） | ✅ **已落地**（见 13.3）——实测：19 文件 / GL +25% 顶点带宽 |
| **额外纹理** | 需把 `TextureCache` array 化 —— **输出契约变更**（`ensure_srv` 现返回**单个** `ITextureView*`） | 需再开一条 `Texture2DArray` 通道 | ❌ **不做** |

「额外纹理」被否的两条硬理由：

1. **与现代端既定架构不相容**：F.2b 已决「独立 mip 纹理 + per-material SRB」
   （`CHANGELOG.md` F.2b 节：「贴图由 `TextureCache` 直接按材质绑定（**不再走 array + slice**）」）。
   「单 array + 槽内 slice」与「一图一独立 SRB」是**输出契约的类型差异**，**不存在"并存"形态**；
2. **整体 array 化 = 回退 F.2b**：属 `roadmap_v4.md` §3 **MD1 架构红线**级改动，且会削弱每张贴图
   独立 mip / 格式 / 采样器的自由度。

此外，**T1 的对外承诺**是「同一份用户源四端通用」（§1）；任何**只在现代端生效**的 ABI 扩展都会降级
该承诺（T1 的不变量 2，不可违反级）。**冻结 ABI 是保住这个承诺的唯一方式。**

### 13.3 「自定义 uniform」的定位：验证实例（非需求驱动）

2026-09-11 落地了一个 `vec4` 级自定义参数的**验证实例**，目的是**取得 R4 的实测数字**（改动文件数 /
GL stride 增量），**不是**因为有需求。若将来要把它作为正式能力提供，须先有真实用例，并同步更新
§4 / §5 的成员表。

### 13.4 若将来确需「很多纹理」

**唯一入口**：先实测 Diligent 的 **descriptor indexing / 资源数组**支持度
（`roadmap_v4.md` §3 **MD2**「bindless 后置（DG 支持度再评估）」）。在该事实到手之前，
任何「额外纹理」方案都只是猜测。

> ✅ **已实测（2026-09-11）**：`docs/verification/dg_resource_arrays.md`（工具 `asg_verification/dg_array_probe/`）。
> 结论：**bindless / 资源数组路线四端均不成立**——「运行时尺寸数组」四端全灭（D3D11 / GL 无能力；⚠️ D3D11 已于 2026-11-23 移除，此结论针对**当时的四端**，
> D3D12/VK 有能力但 SRB 建不出来）；**D3D12 是唯一支持 `NonUniformResourceIndex` 的后端**；
> **VK 需显式 opt-in** 且其 `NonUniformResourceIndex` 被 glslang 挡住；**GL 仅支持静态定长数组
> + 均匀索引**。故"很多纹理"的可行方向是 **`Texture2DArray` + slice** 或多 SRB，见该文件 §4。
> 在 D82 与 MD1 架构红线未变的前提下，第 13.2 节的否决理由**依然成立**。

---

## 14. 命名迁移：`pls_*` → `asg_*`（2026-09-25，C2.5）

**只改名，不改契约**：符号签名、语义、cbuffer 布局、语义索引、白名单规则一律未变
（`decisions.md` D82 的冻结面不变——冻结的是**签名与语义**，不是品牌名）。
外部用户源按下表替换即可（**旧名不再被加载器接受**，包括 include 名）。

| 旧 | 新 |
|---|---|
| `#include "pls_psinput.hlsli"` | `#include "asg_psinput.hlsli"` |
| `#include "pls_abi.hlsli"` | `#include "asg_abi.hlsli"` |
| `PlsPSInput` | `AsgPSInput` |
| `PlsFragmentIn` | `AsgFragmentIn` |
| `pls_material` | `asg_material` |
| `pls_sample_base` / `pls_sample_emissive` / `pls_sample_mr` | `asg_sample_base` / `asg_sample_emissive` / `asg_sample_mr` |
| `pls_sample_clearcoat` / `pls_sample_clearcoat_roughness` | `asg_sample_clearcoat`（R）/ `asg_sample_clearcoat_roughness`（G）|
| `pls_sample_clearcoat_normal` | 无（**T1 不暴露法线贴图**，同基材 `normalTexture` 的既定决策）|
| `pls_sample_specular` / `pls_sample_specular_color` | `asg_sample_specular`（A）/ `asg_sample_specular_color`（RGB，sRGB）|
| `pls_pbr` | `asg_pbr`（**规范默认材质**）/ **`asg_pbr_full`**（v8：完整材质，收 `specular` / `ior` / `clearcoat`）|
| `pls_pbr` | `asg_pbr` |
| `pls_light` | `asg_light` |
| `pls_slices`（**禁用项**，用户源出现即拒绝） | `asg_slices`（性质不变） |
| `PLS_IBL_PREFILTERED_MIP_LEVELS` | `ASG_IBL_PREFILTERED_MIP_LEVELS` |

asg 侧同名文件（`asg_abi_gl.hlsli` / `asg_psinput_gl.hlsli` / `asg_ibl.hlsli` /
`asg_ps_modern.hlsl` / `asg_ps_gl.hlsl` / `asg_ps_gl_cull.hlsl`）随库分发，用户不直接引用。

> **已在 C11 一并收口（2026-09-25）**：环境变量与 CMake 开关（`ASG_SHADER_PATH` / `ASG_DG_INFO` /
> `ASG_BENCH` / `ASG_API` / `ASG_BUILD_DLL` / `ASG_USE_DLL` / `ASG_GLTF_VALIDATOR` …）已统一为 `ASG_*`，
> **且不兼容旧名**（`PLS_*` 不再被读取）；迁移表见 `docs/reference/env_variables.md`。
> **已在 C13 一并收口（2026-09-25）**：glTF extras 保留键 `_pls_uuid` / `_pls_kinds` →
> **`_asg_uuid` / `_asg_kinds`** ✓。实测**无需兼容层**：全仓仅 12 个**自家**文件提到旧键、
> **资产文件（含 ToyCar）0 命中** ✓，且读侧本就处理"缺键"的第三方文件 ⇒ 旧导出文件退化为同一路径
> （丢 extras 侧身份/类型保真，**不报错** ✓）。

---

## 附录：证据来源

| 事实 | 位置 |
|---|---|
| `MAX_LAYOUT_ELEMENTS = 16` | `DiligentCore/Graphics/GraphicsEngine/interface/InputLayout.h:40` |
| `HLSLSemantic` 默认 `"ATTRIB"`，其他值仅 D3D 可用 | `InputLayout.h:71-82` |
| 编译器矩阵 / SM 上限 | `DiligentCore/.../interface/Shader.h:100-118` |
| `GLSL_VERBATIM` 语义 | `Shader.h:59-67` |
| 现代端资源变量与 SRB 逐名查找 | `src/backend/modern_pipeline.cpp:134-143`、`:282-289` |
| 现代端 4 属性布局 | `src/backend/modern_pipeline.cpp:122-127` |
| GL 端 8 属性布局 | `modern_pipeline.cpp`（`layout_elements`） |
| GL 端 immutable sampler | `modern_pipeline.cpp` |
| stride 44（现代）/ 80（GL）与偏移 | `src/backend/vertex_layout.h` |
| DrawItem **272 B** / 槽 **512 B** / 容量 16384 每路径（64 块 × 256 槽） | `src/backend/draw_item.h` |
| LightParams 20 floats 布局 | `src/backend/light_params.h` |
| GL 折入映射（world/主色/slice） | `src/backend/draw_item.h` 顶部注释、`geometry_cache_modern.cpp` |
| 现代端 shader 资源声明 | `resources/shaders/record.hlsl`（**单文件双入口**：`#pragma vertex` / `#pragma fragment`） |
| GL 端 shader 资源声明 | `resources/shaders/record.hlsl` |
| `nointerpolation` → GLSL `flat` | `HLSL2GLSLConverterImpl.cpp:2334-2338`（解析）、`:2895-2897`（输出）、`:2908-2914`（整型自动 flat） |
| 插值限定符官方测试覆盖 | `Tests/DiligentCoreAPITest/assets/shaders/HLSL2GLSLConverter/VS_PS.hlsl004-1026` |
| DG GL per-draw 缺陷背景 | `docs/troubleshooting/gl_backend.md` §8.3 / §8.5 |
