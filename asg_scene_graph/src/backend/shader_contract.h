#pragma once

// backend 私有共享：外部 shader 契约的**单一真源**（权威文档：docs/reference/shader_contract.md）。
//
// 本文件是「硬约束名单」的唯一权威，三处共用，避免字符串字面量散落漂移：
//   1) C++ 侧的资源绑定（modern_pipeline / scene_pipeline 的 ResourceLayout 与 SRB 查找）；
//   2) shader 加载期的契约校验（shader_loader::load_shader）；
//   3) 文档 docs/reference/shader_contract.md §2.1（手工同步，由校验器兜底）。
//
// ⚠️ 改动本文件的名字 → 必须同步：docs/reference/shader_contract.md §2.1 与 resources/shaders/*。
//
// 约束性质（详见契约文档 §2）：
//   - 资源名：DG 按名字查找 SRB 变量，改即绑定失败（`modern_pipeline.cpp` 的 GetVariableByName）；
//   - 顶点语义：**必须是 ATTRIB<N>**——DG 的 LayoutElement::HLSLSemantic 默认 "ATTRIB"，
//     其他值只在 D3D11/D3D12 可用（InputLayout.h:71-77），GL/VK 端直接不可用；
//   - InputLayout 元素上限：DG 硬编码 16（InputLayout.h:40）。

#include <cstddef>

namespace asg
{
namespace backend
{
namespace shader_contract
{

// ---------------------------------------------------------------------------
// 资源名（硬约束）
// ---------------------------------------------------------------------------

// 帧粒度 uniform
inline constexpr const char* k_scene_attribs = "SceneAttribs"; // VS：MVP
inline constexpr const char* k_light_params = "LightParams";   // PS：灯参（20 floats；**ABI 冻结面**）
// PS：**多光源数组**（v5 G2 收尾；布局见 backend/light_array.h）。与 LightParams **并列**，不替代
// 它——LightParams 是 ABI 冻结面（`asg_light()` / T1 源按名读），多灯数组是新面（`asg_pbr` 消费）。
inline constexpr const char* k_light_array = "LightArray";

// per-draw 数据源（走甲后**仅 VS 声明**：PS 所需的 per-draw 值经 AsgPSInput 传入）
inline constexpr const char* k_draw_item = "DrawItem";

// 现代端（D3D12 / Vulkan / OpenGL / WebGPU）：独立纹理 + per-material 采样器
inline constexpr const char* k_base_tex = "g_base_tex";
inline constexpr const char* k_emissive_tex = "g_emissive_tex";
// v5 G2 收尾：金属度-粗糙度贴图（glTF `metallicRoughnessTexture`；**G = roughness，B = metallic**）。
// ⚠️ 该贴图是**线性数据**（非颜色），两端都不能按 sRGB 采：
//    现代端用 `RGBA8_UNORM`（TextureCache::ensure_srv_linear），GL 端用独立 UNORM array
//    （TextureBank 的第三个 bank）——故不能与 base/emissive 的 sRGB array 合并。
inline constexpr const char* k_mr_tex = "g_mr_tex";
inline constexpr const char* k_base_sampler = "g_base_sampler";
inline constexpr const char* k_emissive_sampler = "g_emissive_sampler";
inline constexpr const char* k_mr_sampler = "g_mr_sampler";
// v6 批次 3 步 1：遮蔽贴图（glTF `occlusionTexture`，**R 通道**；**线性**数据，与 MR 同款）。
// 现代端：独立纹理 + per-material 采样器（同 MR 的通道形态）；GL 端：独立 UNORM array + slice。
// ⚠️ **不进 `validate_contract` 的 `required` 名单**（同 `k_mr_tex` 的处理）：T2 用户 PS 可以不用它，
//    强制要求会拒绝既有 T2 源；内置 PS 自行声明 ⇒ 反射里存在 ⇒ 绑定生效。
inline constexpr const char* k_occlusion_tex = "g_occlusion_tex";
inline constexpr const char* k_occlusion_sampler = "g_occlusion_sampler";
// v6 批次 3 步 2：法线贴图（glTF `normalTexture`，**切线空间**扰动法线；**线性**数据，与 MR 同款）。
// 现代端：独立纹理 + per-material 采样器；GL 端：独立 UNORM array + slice（ATTRIB12）。
// ⚠️ 同 `k_occlusion_tex`：**不进 `validate_contract` 的 `required` 名单**（T2 用户 PS 可以不用它）。
inline constexpr const char* k_normal_tex = "g_normal_tex";
inline constexpr const char* k_normal_sampler = "g_normal_sampler";
// v8 ②c（2026-11-24）：清漆层强度贴图（glTF `KHR_materials_clearcoat.clearcoatTexture`）。
// 规范语义：取 **R 通道**；最终强度 = `clearcoatFactor × texture.r`（缺贴图 ⇒ 白纹理 ⇒ = factor）。
// **线性数据**（非颜色）⇒ 与 MR / 遮蔽 / 法线同款：`ensure_srv_linear` / `find_srv_linear`。
// ⚠️ 同 `k_occlusion_tex`：**不进 `validate_contract` 的 required 名单**（T2 源可以不用它）。
inline constexpr const char* k_clearcoat_tex = "g_clearcoat_tex";
inline constexpr const char* k_clearcoat_sampler = "g_clearcoat_sampler";
// v8 ②c-2：清漆层**粗糙度**贴图（glTF `clearcoatRoughnessTexture`，取 **G 通道**；线性数据）。
// 最终粗糙度 = `clearcoatRoughnessFactor × texture.g`（缺贴图 ⇒ 白纹理 ⇒ = factor）。
inline constexpr const char* k_clearcoat_roughness_tex = "g_clearcoat_roughness_tex";
inline constexpr const char* k_clearcoat_roughness_sampler = "g_clearcoat_roughness_sampler";
// v8 ②c-3：specular **强度**贴图（glTF `KHR_materials_specular.specularTexture`，取 **A 通道**；
// 线性数据）。最终 specularFactor = factor × texture.a（缺贴图 ⇒ 白纹理 ⇒ = factor）。
inline constexpr const char* k_specular_tex = "g_specular_tex";
inline constexpr const char* k_specular_sampler = "g_specular_sampler";
// v8 ②c-4：specular **颜色**贴图（`specularColorTexture`，取 **RGB**；**sRGB 颜色**数据）。
// 最终 specularColor = factor × texture.rgb（缺贴图 ⇒ 白纹理 ⇒ = factor）。
// ⚠️ 与上面几张**线性**贴图不同：这张走 `ensure_srv` / `find_srv`（sRGB 解码）。
inline constexpr const char* k_specular_color_tex = "g_specular_color_tex";
inline constexpr const char* k_specular_color_sampler = "g_specular_color_sampler";
// v8 ②c-5：清漆层**独立法线**贴图（glTF `clearcoatNormalTexture`，RGB，线性）。
// ⚠️ **不进 T1 ABI**（同基材 `normalTexture` 的处理：T1 不暴露法线贴图，见 record.hlsl 的注释）
//    ⇒ 不加白名单、不改 `asg_pbr_full`；`t1mr` 的判据天然不受影响。
inline constexpr const char* k_clearcoat_normal_tex = "g_clearcoat_normal_tex";
inline constexpr const char* k_clearcoat_normal_sampler = "g_clearcoat_normal_sampler";

// GL 端：Texture2DArray + immutable sampler（主色 array 名为 g_tex；自发光 array 复用
// k_emissive_tex 同名，但类型为 Texture2DArray；MR / 遮蔽 / 法线 array 复用 k_mr_tex /
// k_occlusion_tex / k_normal_tex 同名，类型 Texture2DArray）。
inline constexpr const char* k_gl_base_tex_array = "g_tex";

// ---------------------------------------------------------------------------
// v5 G3：IBL 三张全局预计算图（环境光照；D89）
//
// 它们是**全局唯一**的资源（整帧不随材质/draw 变化）：
//   - 现代端：塞进 per-material SRB（同 LightParams 的做法），只是"每个 SRB 多绑同样的指针"；
//   - GL 端：挂在**帧级 SRB** 上（与 g_tex/g_emissive_tex/g_mr_tex 同一条
//     `ScenePipeline::bind_texture` 路径）→ 避开「DG GL 后端不按 draw 重放状态」
//     （troubleshooting/gl_backend.md §8.3/§8.5），也**不需要折进顶点 attribute**。
//
// **类型两端一致**：cube 无法进 Texture2DArray，故 GL 端这三张也用独立 `TextureCube`/
// `Texture2D`（GL 支持独立绑纹理，只是**不能 per-draw 换**；本组资源整帧不变，正好满足）。
//
// §13.2 判据（D86 澄清）：**只由 asg 声明**（用户源经 ABI 头间接获得）⇒ 允许，不踩
// 「用户自声明第 N 张贴图」红线。
//
// 采样器名遵循 DG 的 `<纹理名>_sampler` 约定（GL 端 DG 按纹理名自动关联进 combined sampler）。
inline constexpr const char* k_ibl_irradiance = "g_ibl_irradiance";       // TextureCube：漫反射辐照度
inline constexpr const char* k_ibl_prefiltered = "g_ibl_prefiltered";     // TextureCube：镜面预过滤（mip=roughness）
inline constexpr const char* k_ibl_brdf = "g_ibl_brdf";                   // Texture2D：split-sum 的 DFG 项
inline constexpr const char* k_ibl_irradiance_sampler = "g_ibl_irradiance_sampler";
inline constexpr const char* k_ibl_prefiltered_sampler = "g_ibl_prefiltered_sampler";
inline constexpr const char* k_ibl_brdf_sampler = "g_ibl_brdf_sampler";

// ---------------------------------------------------------------------------
// v5 G3：**天空盒背景**（`resources/shaders/sky.hlsl`，全屏三角形单独一遍）
//
// 与上面 IBL 三张图的区别（**别混**）：
//   - `g_ibl_*` = 烘焙**产物**，给**物体着色**用（irradiance/prefiltered/BRDF LUT）；
//   - `g_sky_tex` = 环境**源图**（等距柱状 HDR），给**背景**用。
// 两者同源于 `IblCache`（一个组件、两处用途）⇒ 语义上"背景看到的"与"物体反射到的"必然一致。
//
// `SkyParams`：逆(视图×投影)，**只给背景 PSO 用**。为什么另开 cbuffer 而不扩 `SceneAttribs`：
// 同 `LightArray` 的先例——冻结面不扩，需要新数据就另开（扩既有面会波及 T2 用户 VS 的声明）。
// 布局真源待建：`backend/sky_params.h`（与 light_params.h / light_array.h 同构）。
//
// ⚠️ 绘制约定（**两端必须一致**）：清屏后、物体前，**关闭深度测试**（不需要任何特殊深度约定，
//    也不参与反深度比较）⇒ 这是最不容易产生跨端差异的画法。验证判据不是"看起来对"，而是
//    **背景里的方位与金属上反射的方位一致**（`sky.hlsl` 头注释里记了两个"能借结构不能借约定"的坑）。
inline constexpr const char* k_sky_params = "SkyParams";
inline constexpr const char* k_sky_tex = "g_sky_tex";
inline constexpr const char* k_sky_sampler = "g_sky_sampler";

// ---------------------------------------------------------------------------
// 顶点输入（硬约束）
// ---------------------------------------------------------------------------

// 语义名前缀：实际语义为 "ATTRIB0" / "ATTRIB1" / ...（跨后端硬要求）。
inline constexpr const char* k_attrib_semantic_prefix = "ATTRIB";

inline constexpr std::size_t k_modern_attribute_count = 4; // pos/uv/color/normal
inline constexpr std::size_t k_gl_attribute_count = 13;    // ATTRIB0..12：pos/uv/color/normal + slice/emissive_slice/emissive/params/pbr/mr_slice/alpha_params/occlusion/normal（v6 批次 3 步 2）
inline constexpr std::size_t k_max_layout_elements = 16;   // DG 硬编码上限（InputLayout.h:40）

// ---------------------------------------------------------------------------
// VS → PS 接口结构体（走甲：成员名为契约，语义索引各端自定）
// ---------------------------------------------------------------------------

inline constexpr const char* k_psinput_include = "asg_psinput.hlsli";       // 现代端实现
inline constexpr const char* k_psinput_gl_include = "asg_psinput_gl.hlsli"; // GL 端实现
inline constexpr const char* k_psinput_struct = "AsgPSInput";

// ---------------------------------------------------------------------------
// T1 契约轨（`asg_*()` ABI）：设计见 docs/planning/t1_contract_abi.md
// ---------------------------------------------------------------------------
// T1 与 T2 的区别：用户**不声明**资源、**不写入口**，只实现一个材质函数并调用 ABI 函数；
// 入口与资源声明由 asg 的**包装源**（下面的 wrapper）提供，两端各一份实现头吸收差异。

// 用户源唯一 include（轨道判据）：GL 平台重定向到 GL 实现（同 k_psinput_include 的做法）。
inline constexpr const char* k_abi_include = "asg_abi.hlsli";
inline constexpr const char* k_abi_gl_include = "asg_abi_gl.hlsli";

// asg 提供的 PS 入口（包装源）文件名，按平台分列；与内置程序（record*.hlsl）**并存但互斥使用**。
inline constexpr const char* k_abi_wrapper_modern = "asg_ps_modern.hlsl";
inline constexpr const char* k_abi_wrapper_gl = "asg_ps_gl.hlsl";
// GL 的**单面材质**变体（多收 `SV_IsFrontFace` + 首行 `discard` 背面）：
// 为什么需要 —— DG 的 GL 后端**不应用 PSO 的 `CullMode`**（`troubleshooting/gl_backend.md` §8.10 实测）
// ⇒ 单面材质的**薄壳几何**（人物头发）背面暴露且法线朝外 ⇒ `N·L` 全负 ⇒ **发黑**（用户可见），
// 只能在**着色器层**剔除。变体由**已有的** `double_sided` PSO 维度选择（不新增数据通道/缓存键）。
// ⚠️ 用户源对此**不可见**（T1 承诺"同一份用户源四端通用"不因此降级）。
inline constexpr const char* k_abi_wrapper_gl_cull = "asg_ps_gl_cull.hlsl";

// 用户必须实现的材质函数（包装入口调用它）。T1 下这是**唯一**要求用户提供的东西。
inline constexpr const char* k_material_entry = "asg_material";

// ABI 内部成员名——**禁用项**（不是可调用符号，故不在下面的白名单里）：用户源出现即拒绝。
inline constexpr const char* k_abi_internal_slices = "asg_slices";

// T1 允许出现在用户源里的 `asg_*` 符号白名单（**只列可调用/可实现的符号**）。
// 作用：拼错一个字符（如 asg_sample_bass）在此被拦下，而不是等到编译期才发现。
inline constexpr const char* k_t1_symbols[] = {
    "asg_material",        // 用户实现（包装入口调用）
    "asg_sample_base",     // ABI 函数：主色贴图采样
    "asg_sample_emissive", // ABI 函数：自发光贴图采样
    "asg_sample_mr",       // ABI 函数：MR 贴图采样（v5 G2 收尾；G=roughness / B=metallic）
    "asg_sample_clearcoat", // ABI 函数：清漆层强度贴图采样（v8 ②c；取 R 通道）
    "asg_sample_clearcoat_roughness", // ABI 函数：清漆层粗糙度贴图采样（v8 ②c-2；取 G 通道）
    "asg_sample_specular",  // ABI 函数：specular 强度贴图采样（v8 ②c-3；取 A 通道）
    "asg_sample_specular_color", // ABI 函数：specular 颜色贴图采样（v8 ②c-4；取 RGB，sRGB）
    "asg_pbr",             // ABI 函数：PBR 着色（v5 G2；与内置 PS 逐式一致）
    "asg_pbr_full",        // ABI 函数：**完整材质** PBR（v8：含 specular / ior / clearcoat；
                           //   与内置 PS 逐式一致。参数须传 `f.specular` / `f.ior` / `f.clearcoat`
                           //   —— 它们是运行时值，传常量会引入 FMA 差异）
    "asg_light",           // ABI 函数：**旧 Blinn-Phong 光照**（v5 G2 起内置已改 PBR，
                           //   本函数保留仅为不破 ABI core 冻结 D82，画面不再与内置一致）
};
inline constexpr std::size_t k_t1_symbol_count = sizeof(k_t1_symbols) / sizeof(k_t1_symbols[0]);

// ---------------------------------------------------------------------------
// 加载期契约校验：按 stage 的必含 / 禁含名单
// ---------------------------------------------------------------------------

// 校验用的平台（决定 PS 侧纹理名与 DrawItem 归属）。
enum class Platform
{
    modern,
    gl,
};

// v7 `V7.1`：compute 阶段的**固定资源名**（见 `planning/compute.md` §9.3）。
inline constexpr const char* k_compute_out = "g_out"; // RWStructuredBuffer（必含）
inline constexpr const char* k_compute_in = "g_in";   // StructuredBuffer（可选）
// v7 `V7.2`：SSBO 驱动实例化的 VS 资源名（`record_vs_ssbo_instanced.hlsl`）——
//   `g_instances` = 实例数据（每实例 3×vec4）· `g_visible` = cull 输出的可见索引。
inline constexpr const char* k_instance_data = "g_instances";
inline constexpr const char* k_visible_indices = "g_visible";
// v7 `V7.5`：蒙皮 VS 的关节矩阵 SSBO（矩阵自由布局：每关节 4 个 float4 = 4 行）。
inline constexpr const char* k_joint_matrices = "g_joints";

// v8（2026-11-08）：**IBL 烘焙**（自研，替代 DiligentFX 的 3 个预计算 PS）。
// 烘焙是"离线一次性"的一遍，不是材质着色 —— 单独一档契约，理由同 sky：
// 否则会拿材质的 required 名单去要求它，必然校验失败。
inline constexpr const char* k_ibl_bake_params = "IblBakeParams";   // cbuffer（面索引/粗糙度/尺寸/采样数）
inline constexpr const char* k_ibl_env_tex = "g_ibl_env";           // 环境源图（等距柱状 HDR）
inline constexpr const char* k_ibl_env_sampler = "g_ibl_env_sampler";

enum class Stage
{
    vertex,
    pixel,
    // v5 G3：**天空盒背景**的两个阶段。它不是材质着色，有**自己那套资源契约**
    //（`SkyParams` / `g_sky_tex` / `g_sky_sampler`），故单列两档让校验器按它自己那套去查 ——
    // 否则会拿材质那套 required 名单（LightParams / g_base_tex / …）去要求天空盒 PS，必然失败。
    sky_vertex,
    sky_pixel,
    // v7 `V7.1`：compute 阶段（`[numthreads]` + `SV_DispatchThreadID`；无 VS/PS、无材质面）。
    compute,
    // v8（2026-11-08）：**IBL 烘焙**两档（自研烘焙 shader）。
    //   VS：全屏三角形，**零资源**（方向由 PS 按面索引重建）；
    //   PS：`IblBakeParams` 必含；环境源图**仅 irradiance/prefilter 声明**
    //       （BRDF LUT 不需要环境 ⇒ 不能进 required，否则它会被误判失败）。
    ibl_bake_vertex,
    ibl_bake_pixel,
};

} // namespace shader_contract
} // namespace backend
} // namespace asg
