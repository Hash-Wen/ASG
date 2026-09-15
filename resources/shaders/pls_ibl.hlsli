// pls_ibl.hlsli —— IBL（split-sum 环境项）的**单点实现**：资源声明 + 采样公式。
//
// 为什么单独成文件：同一段公式要在 **4 处**生效 —— 内置现代 PS（record.hlsl）、内置 GL PS
// （record_ps_gl.hlsl）、两端 T1 ABI（pls_abi.hlsli / pls_abi_gl.hlsli）。复制 4 份会出现
// "改了不报错、只是某端画面悄悄不同"的漂移（shader_contract.md 反复强调的失效形态）。
//
// **资源声明也放这里**，理由：两端类型**完全一致** —— cube 无法进 `Texture2DArray`，故 GL 端
// 这三张也是独立 `TextureCube` / `Texture2D`。GL 的约束是"不能 per-draw 换纹理"，而 IBL 三张图
// **整帧不变**（全局唯一）⇒ 合规，且**不需要折进顶点 attribute**（见 gl_compat_path.h）。
//
// 命名：采样器取 `<纹理名>_sampler` —— 现代端由 SRB 显式绑定，GL 端由 DG 按纹理名自动关联进
// combined sampler，一份名字两端通用。
//
// 数据来源：启动时烘焙（backend/ibl_cache，D89）。四端实跑证据见
// docs/verification/diligentfx_ibl.md。
TextureCube  g_ibl_irradiance;
SamplerState g_ibl_irradiance_sampler;
TextureCube  g_ibl_prefiltered;
SamplerState g_ibl_prefiltered_sampler;
Texture2D    g_ibl_brdf;
SamplerState g_ibl_brdf_sampler;

// prefiltered cube 的 **mip 级数**：**编译期常量**，与 CPU 侧 `backend/ibl_cache.h` 的
// `k_ibl_prefiltered_mip_levels` 必须一致（烘焙后 CPU 侧会**断言**两者相等，漂移即报警）。
//
// ⚠️ 为什么**不用** `GetDimensions` 取（曾经这么写 —— 那是 v5 G3 跨端分歧的根因）：
//    DG 的 **GL 后端对 `GetDimensions` 支持不可靠**：一旦拿不到真实级数（退化成 1），`max_mip`
//    就成了 0 ⇒ `SampleLevel(..., roughness × 0 = 0)` **永远采 mip 0**（最清晰、最亮的原始环境）
//    ⇒ GL 端的"环境反射又亮又锐"，与 VK/D3D 明显不同（实测 `vk↔gl over=4.21%`，限 2%）。
//    平滑的程序天空会**掩盖**它（mip 0 与最粗 mip 差别小，对拍只有 0.2%）—— 一换高频 HDR
//    （实拍天空盒）立刻暴露。这正是"程序生成的测试输入掩盖真实资产缺陷"的典型例子。
// 改常量后四端**逐位一致**，且不依赖任何后端特性。
#ifndef PLS_IBL_PREFILTERED_MIP_LEVELS
#define PLS_IBL_PREFILTERED_MIP_LEVELS 9
#endif

// split-sum 环境项（Karis 2013）：
//
//     环境积分 ≈ [预过滤环境图(方向, 粗糙度)] × [BRDF LUT(N·V, 粗糙度)]
//
// 两个因子各自**与环境/材质解耦** ⇒ 可在启动时烘焙成图，运行时只需 3 次纹理查找。
//
// 参数约定：
//   - `n_dot_v` 由**调用方传入**而不在此重算 —— 调用方那句 `max(dot(nrm, view_dir), 1e-4)` 的
//     表达式与顺序必须保持逐位一致（各调用点有注释）。
//   - `env_scale` = 环境**强度 × 色调**，由调用方传 `g_ambient.xyz`。**不在此直接引用 `g_ambient`**：
//     本文件被 4 处 include，各自的 `cbuffer LightParams` 声明位置不同（尤其 T1 拼装源里
//     用户源与 ABI 头的展开顺序），在文件内引用会**依赖包含顺序**（踩过：报
//     `'g_ambient' : unknown variable`）。改成参数后，本文件可在任意位置 include ✓
float3 pls_ibl_ambient(float3 nrm, float3 view_dir, float3 f0, float3 diffuse_color, float roughness,
                       float n_dot_v, float3 env_scale)
{
    // 漫反射项：irradiance cube 存的是**已按 π 归一化**的半球余弦积分
    //（白环境实测返回 1.0 ⇒ 乘 albedo 即得正确漫反射，见 verification/diligentfx_ibl.md）。
    const float3 irradiance = g_ibl_irradiance.Sample(g_ibl_irradiance_sampler, nrm).rgb;

    // 镜面项：prefiltered cube 的**每个 mip 对应一个粗糙度**（mip 0 = 镜面、最粗 mip = 全糊）
    // → 用 roughness 选 mip 级，mip 之间的过渡交给硬件三线性插值（这是"1 次查找代替上千次卷积"
    // 的关键）。
    // mip 级数取**编译期常量**（理由见文件头 —— 不依赖 `GetDimensions`，GL 后端不可靠）。
    const float3 refl = reflect(-view_dir, nrm);
    const float max_mip = max(float(PLS_IBL_PREFILTERED_MIP_LEVELS) - 1.0, 0.0);
    const float3 prefiltered =
        g_ibl_prefiltered.SampleLevel(g_ibl_prefiltered_sampler, refl, roughness * max_mip).rgb;

    // BRDF LUT（split-sum 项2）：x = N·V，y = roughness → (a, b)。它**与环境无关**，
    // 故一张表跨场景复用。菲涅尔项按 F0 线性组合：a·F0 + b。
    const float2 brdf = g_ibl_brdf.Sample(g_ibl_brdf_sampler, float2(n_dot_v, roughness)).rg;

    // **环境强度 / 色调旋钮 = `env_scale`**（调用方传 `g_ambient.xyz` —— 冻结面里的既有字段，
    // 语义本就写作"环境光的颜色×强度"）。
    // 为什么不另开一个 uniform：`LightParams.g_ambient` 一直由 `AmbientLight::color × intensity`
    // 打包而来（`backend/light_params.h`），语义完全一致 ⇒ 用户"调环境光"就是"调环境"，零新增契约面。
    // 为什么需要这个乘子：**不同 HDR 的绝对亮度差几个数量级**（室内 ~1 / 阴天 ~10² / 带太阳 ~10³），
    // 换一张图就可能过曝或全黑；且美术调参不该被迫重烘三张图（~200ms）。
    return (diffuse_color * irradiance + prefiltered * (f0 * brdf.x + brdf.y)) * env_scale;
}
