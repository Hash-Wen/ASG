// IblCache 实现（v5 G3 的职责，v8 换实现）：自研烘焙 → 三张 IBL 图。设计说明见 ibl_cache.h。
//
// v8（2026-11-08）把烘焙从 DiligentFX `PBR_Renderer::PrecomputeCubemaps` 换成自研：
// 一个全屏三角形 VS + 三个 PS（BRDF LUT / irradiance / prefiltered），**逐面逐 mip 渲染**。
// 数学从 FX 的 `ComputeIrradianceMap.psh` / `PrefilterEnvMap.psh` 逐式移植，见
// `resources/shaders/asg_ibl_bake*.hlsli`。理由：FX 从源码构建硬依赖 DiligentTools。

#include "ibl_cache.h"

#include <algorithm>
#include <cstring>
#include <vector>

#include "Common/interface/RefCntAutoPtr.hpp"
#include "Graphics/GraphicsTools/interface/MapHelper.hpp"
#include "Graphics/GraphicsEngine/interface/Buffer.h"
#include "Graphics/GraphicsEngine/interface/DeviceContext.h"
#include "Graphics/GraphicsEngine/interface/PipelineState.h"
#include "Graphics/GraphicsEngine/interface/Sampler.h"
#include "Graphics/GraphicsEngine/interface/Shader.h"
#include "Graphics/GraphicsEngine/interface/ShaderResourceBinding.h"

#include "sampler_util.h"
#include "shader_contract.h"
#include "shader_loader.h"

#include <asg/core/array2d.h>
#include <asg/io/logger.h>
#include <asg/maths/vec4.h>
#include <asg/state/image.h>

namespace asg
{
namespace backend
{

namespace
{

// 环境图（等距柱状）尺寸：256×128 已足够承载"天空梯度"这类低频内容
// （prefiltered 最粗 mip 只有 1×1，irradiance 也只有 64²）。
constexpr Diligent::Uint32 k_env_width = 256;
constexpr Diligent::Uint32 k_env_height = 128;

// 三张图的尺寸（沿用 FX 默认量级）：irradiance 64²（漫反射极低频）、
// prefiltered 256²（镜面，mip 链 = 9 级）、BRDF LUT 256²。
constexpr Diligent::Uint32 k_irradiance_dim = 64;
constexpr Diligent::Uint32 k_prefiltered_dim = 256;
constexpr Diligent::Uint32 k_brdf_lut_dim = 256;

// 烘焙的蒙特卡洛采样数。一次性开销：
// prefiltered 最细 mip 的 256²×6 面共 393k 像素 × 512 采样 ≈ 200M 次纹理采样
//（Release 实测约 70~150 ms，Debug 约 400~900 ms）。
//
// ⚠️ **2026-11-11：256 → 512**。原因：为了让四端一致，烘焙改为**固定采源图 mip 0**
//（不再用按立体角自适应的 mip，那个在 GL 上因 float 纹理三线性过滤不可靠而采到偏亮的值）。
// 失去 mip 降噪后，噪点只能靠采样数压下去 ⇒ 翻倍到 512。
constexpr Diligent::Uint32 k_bake_num_samples = 512;

// 烘焙 cbuffer（32 字节 = 8 float，与 `asg_ibl_bake.hlsli` 的 `IblBakeParams` 逐字对应）：
//   g_ibl_bake      = face, roughness, rt_width, rt_height
//   g_ibl_env_params = env_width, env_height, env_mip_count, num_samples
constexpr Diligent::Uint32 k_bake_params_floats = 8;

// 三张烘焙产物统一用 RGBA16F：
//   - HDR 需要浮点（太阳亮度可达几十上百）；
//   - 16F 在四端都有 RTV 支持（RG16F 在个别 GL 驱动上做 RTV 会退化）；
//   - BRDF LUT 只用 .rg，多两个通道无副作用。
constexpr Diligent::TEXTURE_FORMAT k_bake_format = Diligent::TEX_FORMAT_RGBA16_FLOAT;

// 本地的小颜色结构（不引 DG 的 float4：`Platforms/interface/BasicMath.hpp` 不是本 TU 的
// 直接依赖，间接引入会随 DG 版本漂移）。
struct RgbaColor
{
    float r = 0.0f;
    float g = 0.0f;
    float b = 0.0f;
    float a = 1.0f;
};

RgbaColor lerp4(const float a[3], const float b[3], float t, float alpha)
{
    return RgbaColor{a[0] + (b[0] - a[0]) * t, a[1] + (b[1] - a[1]) * t, a[2] + (b[2] - a[2]) * t, alpha};
}

} // namespace

// ---------------------------------------------------------------------------
// 烘焙管线（懒建）
// ---------------------------------------------------------------------------
struct IblCache::Impl
{
    Diligent::RefCntAutoPtr<Diligent::IPipelineState> brdf_pso;
    Diligent::RefCntAutoPtr<Diligent::IPipelineState> irradiance_pso;
    Diligent::RefCntAutoPtr<Diligent::IPipelineState> prefilter_pso;

    Diligent::RefCntAutoPtr<Diligent::IShaderResourceBinding> brdf_srb;
    Diligent::RefCntAutoPtr<Diligent::IShaderResourceBinding> irradiance_srb;
    Diligent::RefCntAutoPtr<Diligent::IShaderResourceBinding> prefilter_srb;

    // 8 个 float 的 DYNAMIC cbuffer（每遍 Map DISCARD 重写）。
    Diligent::RefCntAutoPtr<Diligent::IBuffer> params;
    // 非 GL 端的运行期采样器（GL 走 immutable sampler，见 ensure_bake_pipelines）。
    Diligent::RefCntAutoPtr<Diligent::ISampler> env_sampler;
};

IblCache::IblCache(Diligent::IRenderDevice* device, Diligent::IDeviceContext* context) :
    device_(device),
    context_(context),
    impl_(std::make_unique<Impl>())
{
}

IblCache::~IblCache() = default;

bool IblCache::ensure_bake_pipelines()
{
    if (impl_->brdf_pso != nullptr)
    {
        return true;
    }
    if (device_ == nullptr || context_ == nullptr)
    {
        last_error_ = "no device/context";
        return false;
    }

    const bool is_gl = device_->GetDeviceInfo().IsGLDevice();

    // 三条 PSO 的公共部分：格式固定（与 bake_* 建的纹理一致）、无 DSV、无顶点输入、
    // 不剔除、不测深度 —— 全屏三角形不参与任何几何状态。
    auto create_pso = [&](const char* name, const asg::Path& ps_file, bool needs_env,
                          Diligent::RefCntAutoPtr<Diligent::IPipelineState>& pso) -> bool {
        const ShaderLoadResult vs_loaded =
            load_shader(asg::Path("asg_ibl_bake_vs.hlsl"), shader_contract::Platform::modern,
                        shader_contract::Stage::ibl_bake_vertex);
        const ShaderLoadResult ps_loaded =
            load_shader(ps_file, shader_contract::Platform::modern, shader_contract::Stage::ibl_bake_pixel);
        if (!vs_loaded.ok || !ps_loaded.ok)
        {
            asg::error("[ibl] bake shader rejected ({}): VS={} PS={}", name,
                       vs_loaded.ok ? std::string{"ok"} : vs_loaded.error,
                       ps_loaded.ok ? std::string{"ok"} : ps_loaded.error);
            return false;
        }

        Diligent::ShaderCreateInfo vs_ci;
        vs_ci.SourceLanguage = Diligent::SHADER_SOURCE_LANGUAGE_HLSL;
        vs_ci.Desc.Name = "IBL bake VS";
        vs_ci.Desc.ShaderType = Diligent::SHADER_TYPE_VERTEX;
        vs_ci.Desc.UseCombinedTextureSamplers = is_gl ? Diligent::True : Diligent::False;
        vs_ci.Source = vs_loaded.source.c_str();
        vs_ci.EntryPoint = "main";
        Diligent::RefCntAutoPtr<Diligent::IShader> vs;
        device_->CreateShader(vs_ci, &vs);

        Diligent::ShaderCreateInfo ps_ci;
        ps_ci.SourceLanguage = Diligent::SHADER_SOURCE_LANGUAGE_HLSL;
        ps_ci.Desc.Name = "IBL bake PS";
        ps_ci.Desc.ShaderType = Diligent::SHADER_TYPE_PIXEL;
        ps_ci.Desc.UseCombinedTextureSamplers = is_gl ? Diligent::True : Diligent::False;
        ps_ci.Source = ps_loaded.source.c_str();
        ps_ci.EntryPoint = "main";
        Diligent::RefCntAutoPtr<Diligent::IShader> ps;
        device_->CreateShader(ps_ci, &ps);

        if (!vs || !ps)
        {
            asg::error("[ibl] bake CreateShader failed ({})", name);
            return false;
        }

        // 资源布局：cbuffer 恒有；环境图/采样器只在 irradiance/prefilter 的 PSO 里声明
        //（BRDF LUT 的 shader 里没有这两个资源 —— 见 asg_ibl_bake.hlsli 的说明）。
        //
        // GL 端：运行期采样器**不可用**（DG GL 后端忽略它）⇒ 走 immutable sampler；
        // 其它端保持运行期变量（与 sky / 材质同策略）。
        const Diligent::ShaderResourceVariableDesc vars_with_env_runtime[] = {
            {Diligent::SHADER_TYPE_PIXEL, shader_contract::k_ibl_bake_params,
             Diligent::SHADER_RESOURCE_VARIABLE_TYPE_DYNAMIC},
            {Diligent::SHADER_TYPE_PIXEL, shader_contract::k_ibl_env_tex,
             Diligent::SHADER_RESOURCE_VARIABLE_TYPE_MUTABLE},
            {Diligent::SHADER_TYPE_PIXEL, shader_contract::k_ibl_env_sampler,
             Diligent::SHADER_RESOURCE_VARIABLE_TYPE_MUTABLE},
        };
        const Diligent::ShaderResourceVariableDesc vars_with_env_gl[] = {
            {Diligent::SHADER_TYPE_PIXEL, shader_contract::k_ibl_bake_params,
             Diligent::SHADER_RESOURCE_VARIABLE_TYPE_DYNAMIC},
            {Diligent::SHADER_TYPE_PIXEL, shader_contract::k_ibl_env_tex,
             Diligent::SHADER_RESOURCE_VARIABLE_TYPE_MUTABLE},
        };
        const Diligent::ShaderResourceVariableDesc vars_no_env[] = {
            {Diligent::SHADER_TYPE_PIXEL, shader_contract::k_ibl_bake_params,
             Diligent::SHADER_RESOURCE_VARIABLE_TYPE_DYNAMIC},
        };

        const Diligent::ImmutableSamplerDesc immutable[] = {
            {Diligent::SHADER_TYPE_PIXEL, shader_contract::k_ibl_env_tex, default_sampler_desc()},
        };

        Diligent::GraphicsPipelineStateCreateInfo pso_ci;
        pso_ci.PSODesc.Name = name;
        if (!needs_env)
        {
            pso_ci.PSODesc.ResourceLayout.Variables = vars_no_env;
            pso_ci.PSODesc.ResourceLayout.NumVariables =
                static_cast<Diligent::Uint32>(sizeof(vars_no_env) / sizeof(vars_no_env[0]));
        }
        else if (is_gl)
        {
            pso_ci.PSODesc.ResourceLayout.Variables = vars_with_env_gl;
            pso_ci.PSODesc.ResourceLayout.NumVariables =
                static_cast<Diligent::Uint32>(sizeof(vars_with_env_gl) / sizeof(vars_with_env_gl[0]));
            pso_ci.PSODesc.ResourceLayout.ImmutableSamplers = immutable;
            pso_ci.PSODesc.ResourceLayout.NumImmutableSamplers =
                static_cast<Diligent::Uint32>(sizeof(immutable) / sizeof(immutable[0]));
        }
        else
        {
            pso_ci.PSODesc.ResourceLayout.Variables = vars_with_env_runtime;
            pso_ci.PSODesc.ResourceLayout.NumVariables =
                static_cast<Diligent::Uint32>(sizeof(vars_with_env_runtime) / sizeof(vars_with_env_runtime[0]));
        }

        pso_ci.GraphicsPipeline.NumRenderTargets = 1;
        pso_ci.GraphicsPipeline.RTVFormats[0] = k_bake_format;
        pso_ci.GraphicsPipeline.DSVFormat = Diligent::TEX_FORMAT_UNKNOWN;
        pso_ci.GraphicsPipeline.PrimitiveTopology = Diligent::PRIMITIVE_TOPOLOGY_TRIANGLE_LIST;
        pso_ci.GraphicsPipeline.DepthStencilDesc.DepthEnable = Diligent::False;
        pso_ci.GraphicsPipeline.DepthStencilDesc.DepthWriteEnable = Diligent::False;
        pso_ci.GraphicsPipeline.RasterizerDesc.CullMode = Diligent::CULL_MODE_NONE;
        pso_ci.GraphicsPipeline.RasterizerDesc.FrontCounterClockwise = Diligent::True;
        pso_ci.GraphicsPipeline.InputLayout = Diligent::InputLayoutDesc{nullptr, 0};
        pso_ci.pVS = vs;
        pso_ci.pPS = ps;

        device_->CreateGraphicsPipelineState(pso_ci, &pso);
        if (!pso)
        {
            asg::error("[ibl] bake CreateGraphicsPipelineState failed ({})", name);
            return false;
        }
        return true;
    };

    if (!create_pso("IBL BRDF LUT PSO", asg::Path("asg_ibl_brdf_ps.hlsl"), /*needs_env=*/false,
                    impl_->brdf_pso) ||
        !create_pso("IBL irradiance PSO", asg::Path("asg_ibl_irradiance_ps.hlsl"), /*needs_env=*/true,
                    impl_->irradiance_pso) ||
        !create_pso("IBL prefilter PSO", asg::Path("asg_ibl_prefilter_ps.hlsl"), /*needs_env=*/true,
                    impl_->prefilter_pso))
    {
        bake_unavailable_ = true;
        return false;
    }

    // 烘焙参数 cbuffer：DYNAMIC（每遍 Map DISCARD 重写）。
    Diligent::BufferDesc bd;
    bd.Name = "IBL bake params";
    bd.Size = static_cast<Diligent::Uint64>(k_bake_params_floats) * sizeof(float);
    bd.Usage = Diligent::USAGE_DYNAMIC;
    bd.BindFlags = Diligent::BIND_UNIFORM_BUFFER;
    bd.CPUAccessFlags = Diligent::CPU_ACCESS_WRITE;
    device_->CreateBuffer(bd, nullptr, &impl_->params);
    if (!impl_->params)
    {
        last_error_ = "bake params buffer creation failed";
        bake_unavailable_ = true;
        return false;
    }

    if (!is_gl)
    {
        Diligent::SamplerDesc sd = default_sampler_desc();
        device_->CreateSampler(sd, &impl_->env_sampler);
        if (!impl_->env_sampler)
        {
            last_error_ = "env sampler creation failed";
            bake_unavailable_ = true;
            return false;
        }
    }

    return true;
}

bool IblCache::draw_bake_pass(Diligent::ITextureView* rtv, Diligent::IPipelineState* pso,
                              Diligent::IShaderResourceBinding* srb, bool bind_env, float face,
                              float roughness, Diligent::Uint32 width, Diligent::Uint32 height)
{
    if (rtv == nullptr || pso == nullptr || srb == nullptr || impl_->params == nullptr)
    {
        return false;
    }

    // 1) 写参数（face / roughness / RT 尺寸 / 环境尺寸 / 采样数）
    {
        Diligent::MapHelper<float> mapped(context_, impl_->params, Diligent::MAP_WRITE,
                                          Diligent::MAP_FLAG_DISCARD);
        if (!mapped)
        {
            last_error_ = "bake params map failed";
            return false;
        }
        mapped[0] = face;
        mapped[1] = roughness;
        mapped[2] = static_cast<float>(width);
        mapped[3] = static_cast<float>(height);
        mapped[4] = static_cast<float>(env_width_);
        mapped[5] = static_cast<float>(env_height_);
        mapped[6] = static_cast<float>(env_mip_count_);
        mapped[7] = static_cast<float>(k_bake_num_samples);
    }

    // 2) 渲染目标 + 视口
    context_->SetRenderTargets(1, &rtv, nullptr, Diligent::RESOURCE_STATE_TRANSITION_MODE_TRANSITION);
    Diligent::Viewport vp;
    vp.TopLeftX = 0.0f;
    vp.TopLeftY = 0.0f;
    vp.Width = static_cast<float>(width);
    vp.Height = static_cast<float>(height);
    vp.MinDepth = 0.0f;
    vp.MaxDepth = 1.0f;
    context_->SetViewports(1, &vp, width, height);

    // 3) 绑定
    context_->SetPipelineState(pso);

    if (auto* var = srb->GetVariableByName(Diligent::SHADER_TYPE_PIXEL, shader_contract::k_ibl_bake_params))
    {
        var->Set(impl_->params);
    }
    if (bind_env)
    {
        if (auto* tex_var =
                srb->GetVariableByName(Diligent::SHADER_TYPE_PIXEL, shader_contract::k_ibl_env_tex))
        {
            tex_var->Set(environment_.srv);
        }
        if (auto* sampler_var =
                srb->GetVariableByName(Diligent::SHADER_TYPE_PIXEL, shader_contract::k_ibl_env_sampler))
        {
            sampler_var->Set(impl_->env_sampler);
        }
    }

    context_->CommitShaderResources(srb, Diligent::RESOURCE_STATE_TRANSITION_MODE_TRANSITION);
    Diligent::DrawAttribs draw;
    draw.NumVertices = 3;
    context_->Draw(draw);
    return true;
}

bool IblCache::bake_brdf(Cached& out)
{
    Diligent::TextureDesc desc;
    desc.Name = "IBL BRDF LUT";
    desc.Type = Diligent::RESOURCE_DIM_TEX_2D;
    desc.Width = k_brdf_lut_dim;
    desc.Height = k_brdf_lut_dim;
    desc.MipLevels = 1;
    desc.Format = k_bake_format;
    desc.BindFlags = Diligent::BIND_RENDER_TARGET | Diligent::BIND_SHADER_RESOURCE;
    desc.Usage = Diligent::USAGE_DEFAULT;
    device_->CreateTexture(desc, nullptr, &out.texture);
    if (!out.texture)
    {
        last_error_ = "BRDF LUT texture creation failed";
        return false;
    }

    Diligent::TextureViewDesc rtv_desc;
    rtv_desc.Name = "IBL BRDF LUT RTV";
    rtv_desc.ViewType = Diligent::TEXTURE_VIEW_RENDER_TARGET;
    rtv_desc.TextureDim = Diligent::RESOURCE_DIM_TEX_2D;
    rtv_desc.Format = k_bake_format;
    Diligent::RefCntAutoPtr<Diligent::ITextureView> rtv;
    out.texture->CreateView(rtv_desc, &rtv);
    if (!rtv)
    {
        last_error_ = "BRDF LUT RTV creation failed";
        return false;
    }

    // ⚠️ **必须先 `Release()`**（2026-12-07 实测）：换环境图会再烘焙一次，若把已在的 SRB 指针
    //    直接传给 `CreateShaderResourceBinding`，DG 在 Debug 库中断言
    //    「Overwriting existing shader resource binding pointer may cause a memory leak.
    //     」（`PipelineStateBase.hpp`）⇒ `gpu_env_switch` 在 Debug 下必红。Release 里该断言是
    //    空操作，所以此前只有 Release 跑过的时候没暴露。与下面 prefilter/irradiance 的处置一致。
    impl_->brdf_srb.Release();
    impl_->brdf_pso->CreateShaderResourceBinding(&impl_->brdf_srb, true);
    if (!impl_->brdf_srb)
    {
        last_error_ = "BRDF LUT SRB creation failed";
        return false;
    }

    // face / roughness 对 BRDF LUT 无意义（它按像素的 NDC 取参数），传 0。
    if (!draw_bake_pass(rtv, impl_->brdf_pso, impl_->brdf_srb, /*bind_env=*/false, 0.0f, 0.0f,
                        k_brdf_lut_dim, k_brdf_lut_dim))
    {
        return false;
    }

    out.srv = out.texture->GetDefaultView(Diligent::TEXTURE_VIEW_SHADER_RESOURCE);
    if (!out.srv)
    {
        last_error_ = "BRDF LUT SRV is null";
        return false;
    }
    return true;
}

bool IblCache::bake_cube(Cached& out, const char* name, Diligent::Uint32 dim, Diligent::Uint32 mip_levels,
                         bool prefilter)
{
    Diligent::TextureDesc desc;
    desc.Name = name;
    desc.Type = Diligent::RESOURCE_DIM_TEX_CUBE;
    desc.Width = dim;
    desc.Height = dim;
    desc.ArraySize = 6;
    desc.MipLevels = mip_levels;
    desc.Format = k_bake_format;
    desc.BindFlags = Diligent::BIND_RENDER_TARGET | Diligent::BIND_SHADER_RESOURCE;
    desc.Usage = Diligent::USAGE_DEFAULT;
    device_->CreateTexture(desc, nullptr, &out.texture);
    if (!out.texture)
    {
        last_error_ = std::string{name} + " creation failed";
        return false;
    }

    Diligent::IPipelineState* pso = prefilter ? impl_->prefilter_pso : impl_->irradiance_pso;
    // SRB 每次烘焙重建：MUTABLE 变量绑定环境 SRV 后不允许改绑（DG 的硬约束，
    // 与 sky 换环境时的处理一致）；一个全屏三角形的 SRB 代价可忽略。
    Diligent::RefCntAutoPtr<Diligent::IShaderResourceBinding>& srb =
        prefilter ? impl_->prefilter_srb : impl_->irradiance_srb;
    srb.Release();
    pso->CreateShaderResourceBinding(&srb, true);
    if (!srb)
    {
        last_error_ = std::string{name} + " SRB creation failed";
        return false;
    }

    const Diligent::Uint32 mip_count = std::max<Diligent::Uint32>(1, mip_levels);
    for (Diligent::Uint32 mip = 0; mip < mip_count; ++mip)
    {
        const Diligent::Uint32 mip_dim = std::max<Diligent::Uint32>(1, dim >> mip);
        const float roughness =
            (prefilter && mip_count > 1) ? static_cast<float>(mip) / static_cast<float>(mip_count - 1) : 0.0f;

        for (Diligent::Uint32 face = 0; face < 6; ++face)
        {
            // cube 的 RTV：按「面 + mip」切片。
            //
            // ⚠️ **必须照抄 DiligentFX 的 `ProcessCubemapFaces`**
            //    （`DiligentFX/PBR/src/PBR_Renderer.cpp:275-297`）—— 那是四端实测可用的写法。
            //    三个关键点（2026-11-11 实测：偏离任一点，GL 的 cube 内容就与三端不同）：
            //      ① `TextureDim = RESOURCE_DIM_TEX_2D_ARRAY`（**不是** cube、也不留 UNDEFINED）；
            //      ② **不设** `NumMipLevels`（显式设 1 会改变 DG 各后端的视图路径）；
            //      ③ **不设** `Format`（跟随纹理格式）。
            //    症状（偏离时）：GL 与三端的 prefiltered 内容不同，
            //    `scene_diff` vk↔gl `max=85`、`over(8)=5.35%`；irradiance 只有 1 个 mip ⇒ 查不出来。
            Diligent::TextureViewDesc rtv_desc{name, Diligent::TEXTURE_VIEW_RENDER_TARGET,
                                               Diligent::RESOURCE_DIM_TEX_2D_ARRAY};
            rtv_desc.MostDetailedMip = mip;
            rtv_desc.FirstArraySlice = face;
            rtv_desc.NumArraySlices = 1;

            Diligent::RefCntAutoPtr<Diligent::ITextureView> rtv;
            out.texture->CreateView(rtv_desc, &rtv);
            if (!rtv)
            {
                last_error_ = std::string{name} + " RTV creation failed";
                return false;
            }

            if (!draw_bake_pass(rtv, pso, srb, /*bind_env=*/true, static_cast<float>(face), roughness,
                                mip_dim, mip_dim))
            {
                return false;
            }
        }
    }

    out.srv = out.texture->GetDefaultView(Diligent::TEXTURE_VIEW_SHADER_RESOURCE);
    if (!out.srv)
    {
        last_error_ = std::string{name} + " SRV is null";
        return false;
    }
    return true;
}

// ---------------------------------------------------------------------------
// 环境源图 / 兜底（与换实现前一致）
// ---------------------------------------------------------------------------
bool IblCache::ensure_fallbacks()
{
    if (fallback_irradiance_.srv != nullptr)
    {
        return true; // 已建
    }
    if (device_ == nullptr)
    {
        return false;
    }

    const float black[4] = {0.0f, 0.0f, 0.0f, 1.0f};

    Diligent::TextureSubResData cube_sub[6];
    for (int i = 0; i < 6; ++i)
    {
        cube_sub[i].pData = black;
        cube_sub[i].Stride = sizeof(black);
    }
    Diligent::TextureData cube_data;
    cube_data.NumSubresources = 6;
    cube_data.pSubResources = cube_sub;

    Diligent::TextureDesc cube_desc;
    cube_desc.Name = "IBL fallback cube (1x1 black)";
    cube_desc.Type = Diligent::RESOURCE_DIM_TEX_CUBE;
    cube_desc.Width = 1;
    cube_desc.Height = 1;
    cube_desc.ArraySize = 6;
    cube_desc.Format = Diligent::TEX_FORMAT_RGBA32_FLOAT;
    cube_desc.BindFlags = Diligent::BIND_SHADER_RESOURCE;
    cube_desc.Usage = Diligent::USAGE_IMMUTABLE;

    device_->CreateTexture(cube_desc, &cube_data, &fallback_irradiance_.texture);
    device_->CreateTexture(cube_desc, &cube_data, &fallback_prefiltered_.texture);

    Diligent::TextureSubResData sub;
    sub.pData = black;
    sub.Stride = sizeof(black);
    Diligent::TextureData data;
    data.NumSubresources = 1;
    data.pSubResources = &sub;

    Diligent::TextureDesc brdf_desc = cube_desc;
    brdf_desc.Name = "IBL fallback BRDF (1x1 black)";
    brdf_desc.Type = Diligent::RESOURCE_DIM_TEX_2D;
    brdf_desc.ArraySize = 1;
    device_->CreateTexture(brdf_desc, &data, &fallback_brdf_.texture);

    if (fallback_irradiance_.texture != nullptr)
    {
        fallback_irradiance_.srv =
            fallback_irradiance_.texture->GetDefaultView(Diligent::TEXTURE_VIEW_SHADER_RESOURCE);
    }
    if (fallback_prefiltered_.texture != nullptr)
    {
        fallback_prefiltered_.srv =
            fallback_prefiltered_.texture->GetDefaultView(Diligent::TEXTURE_VIEW_SHADER_RESOURCE);
    }
    if (fallback_brdf_.texture != nullptr)
    {
        fallback_brdf_.srv = fallback_brdf_.texture->GetDefaultView(Diligent::TEXTURE_VIEW_SHADER_RESOURCE);
    }
    return fallback_irradiance_.srv != nullptr && fallback_prefiltered_.srv != nullptr &&
           fallback_brdf_.srv != nullptr;
}

bool IblCache::create_environment(const Sky& sky, Cached& out)
{
    if (device_ == nullptr)
    {
        last_error_ = "no device";
        return false;
    }

    // CPU 生成等距柱状天空：v=0 天顶 → v=0.5 地平线 → v=1 地面（RGBA32F，线性浮点）。
    // 只做**垂直梯度**（方位向各向同性）是刻意的：这样"上半亮 / 下半暗"可用来验证
    // 烘焙后的方向没搞反，且不会给四端引入任何新的差异源。
    std::vector<float> pixels(static_cast<size_t>(k_env_width) * k_env_height * 4);
    for (Diligent::Uint32 y = 0; y < k_env_height; ++y)
    {
        const float v = (static_cast<float>(y) + 0.5f) / static_cast<float>(k_env_height);
        const float t = v * 2.0f - 1.0f; // -1 天顶 → 0 地平线 → +1 地面
        const RgbaColor c = (t <= 0.0f) ? lerp4(sky.zenith, sky.horizon, -t, 1.0f)
                                         : lerp4(sky.horizon, sky.ground, t, 1.0f);
        for (Diligent::Uint32 x = 0; x < k_env_width; ++x)
        {
            float* px = pixels.data() + (static_cast<size_t>(y) * k_env_width + x) * 4;
            px[0] = c.r;
            px[1] = c.g;
            px[2] = c.b;
            px[3] = c.a;
        }
    }

    // 源纹理 + **完整 mip 链**（必需，见 create_environment_texture 的说明）。
    return create_environment_texture(pixels.data(), k_env_width, k_env_height,
                                      "IBL environment (procedural sky)", out);
}

bool IblCache::create_environment_from_image(const asg::Image& image, Cached& out)
{
    if (device_ == nullptr)
    {
        last_error_ = "no device";
        return false;
    }

    // float 像素识别用 dynamic_cast（**不看 `Image::format` 数值**，与 TextureCache 的做法一致：
    // 那个 VkFormat 数值只是描述性元数据，本机也无 Vulkan 头可逐字校验）。
    const auto* pixels = dynamic_cast<const asg::Vec4Array2D*>(image.data.get());
    if (pixels == nullptr)
    {
        last_error_ = "environment image is not float (Array2D<vec4>) pixels";
        return false;
    }
    const Diligent::Uint32 width = pixels->width();
    const Diligent::Uint32 height = pixels->height();
    if (width == 0 || height == 0)
    {
        last_error_ = "environment image is empty";
        return false;
    }

    // 源纹理 + **完整 mip 链**（必需，见 create_environment_texture 的说明）。
    // `Vec4<float>` 是 union{value[4]} 且内存连续 ⇒ 可安全按 float* 取（同 Array2D 的 data() 约定）。
    return create_environment_texture(reinterpret_cast<const float*>(pixels->data()), width, height,
                                      "IBL environment (HDR equirect)", out);
}

bool IblCache::create_environment_texture(const float* pixels, Diligent::Uint32 width,
                                          Diligent::Uint32 height, const char* name, Cached& out)
{
    if (device_ == nullptr || pixels == nullptr || width == 0 || height == 0)
    {
        last_error_ = "create_environment_texture: bad args";
        return false;
    }

    // 完整 mip 链（2×2 box，算法与 texture_cache 的 box_filter_rgba8 同构，只是 float 通道）——
    // 烘焙 shader 会按采样立体角做 `SampleLevel`，源纹理只有 1 级时那些级别是未定义行为。
    std::vector<std::vector<float>> levels;
    levels.emplace_back(pixels, pixels + static_cast<size_t>(width) * height * 4);
    Diligent::Uint32 level_w = width;
    Diligent::Uint32 level_h = height;
    while (level_w > 1 || level_h > 1)
    {
        const Diligent::Uint32 next_w = std::max<Diligent::Uint32>(1, level_w / 2);
        const Diligent::Uint32 next_h = std::max<Diligent::Uint32>(1, level_h / 2);
        std::vector<float> next(static_cast<size_t>(next_w) * next_h * 4);
        const std::vector<float>& src = levels.back();
        for (Diligent::Uint32 y = 0; y < next_h; ++y)
        {
            const Diligent::Uint32 y0 = std::min(y * 2, level_h - 1);
            const Diligent::Uint32 y1 = std::min(y * 2 + 1, level_h - 1);
            for (Diligent::Uint32 x = 0; x < next_w; ++x)
            {
                const Diligent::Uint32 x0 = std::min(x * 2, level_w - 1);
                const Diligent::Uint32 x1 = std::min(x * 2 + 1, level_w - 1);
                const float* p00 = src.data() + (static_cast<size_t>(y0) * level_w + x0) * 4;
                const float* p01 = src.data() + (static_cast<size_t>(y0) * level_w + x1) * 4;
                const float* p10 = src.data() + (static_cast<size_t>(y1) * level_w + x0) * 4;
                const float* p11 = src.data() + (static_cast<size_t>(y1) * level_w + x1) * 4;
                float* dst = next.data() + (static_cast<size_t>(y) * next_w + x) * 4;
                for (int c = 0; c < 4; ++c)
                {
                    dst[c] = 0.25f * (p00[c] + p01[c] + p10[c] + p11[c]);
                }
            }
        }
        levels.push_back(std::move(next));
        level_w = next_w;
        level_h = next_h;
    }

    Diligent::TextureDesc desc;
    desc.Name = name;
    desc.Type = Diligent::RESOURCE_DIM_TEX_2D;
    desc.Width = width;
    desc.Height = height;
    desc.MipLevels = static_cast<Diligent::Uint32>(levels.size());
    // RGBA32F：HDR 亮度**不 clamp**（太阳附近可达几十上百 —— 这正是 HDR 的意义）。
    desc.Format = Diligent::TEX_FORMAT_RGBA32_FLOAT;
    desc.BindFlags = Diligent::BIND_SHADER_RESOURCE;
    desc.Usage = Diligent::USAGE_IMMUTABLE;

    std::vector<Diligent::TextureSubResData> sub(levels.size());
    Diligent::Uint32 sub_w = width;
    for (size_t i = 0; i < levels.size(); ++i)
    {
        sub[i].pData = levels[i].data();
        // Stride 是**行距**（row pitch）而非元素步长 —— 历史上踩过 Vulkan 断言
        // "stride is too small"（roadmap_v2 §5.7），务必 width × 每像素字节数。
        sub[i].Stride = static_cast<Diligent::Uint64>(sub_w) * 4 * sizeof(float);
        sub_w = std::max<Diligent::Uint32>(1, sub_w / 2);
    }
    Diligent::TextureData data;
    data.NumSubresources = static_cast<Diligent::Uint32>(sub.size());
    data.pSubResources = sub.data();

    device_->CreateTexture(desc, &data, &out.texture);
    if (out.texture == nullptr)
    {
        last_error_ = std::string{"CreateTexture("} + name + ") failed";
        return false;
    }
    out.srv = out.texture->GetDefaultView(Diligent::TEXTURE_VIEW_SHADER_RESOURCE);
    if (out.srv == nullptr)
    {
        last_error_ = std::string{"environment SRV is null ("} + name + ")";
        return false;
    }

    // 供烘焙 cbuffer 使用（`g_ibl_env_params`）。
    env_width_ = width;
    env_height_ = height;
    env_mip_count_ = static_cast<Diligent::Uint32>(levels.size());
    return true;
}

// ---------------------------------------------------------------------------
// 烘焙入口
// ---------------------------------------------------------------------------
IblCache::BakeResult IblCache::bake_if_changed(const asg::Image* environment_image)
{
    // 变更检测：同一张环境图（含"两次都为空 = 程序天空"）→ 不重烘（每帧调用 = 一次指针比较）。
    if (ever_baked_ && baked_from_.get() == environment_image)
    {
        return BakeResult::Unchanged;
    }

    if (device_ == nullptr || context_ == nullptr)
    {
        last_error_ = "no device/context";
        return BakeResult::Failed;
    }
    if (bake_unavailable_)
    {
        return BakeResult::Failed;
    }

    // 先备好兜底：任何早退路径下 accessor 都应返回**可绑定**的 SRV（理由见头文件）。
    ensure_fallbacks();

    ever_baked_ = true;
    // v6 V6.3 M2 保活：持强引用（见 ibl_cache.h 注释）——下次变更检测比较的是**有效指针**。
    baked_from_ = environment_image;

    // 幂等：重烘时先释放旧产物（三张图整体替换）。
    irradiance_ = Cached{};
    prefiltered_ = Cached{};
    brdf_ = Cached{};
    prefiltered_mip_count_ = 0;

    // 输入选择：① 显式环境图（HDR 等距柱状）；② 无图 / 像素类型不符 → 程序生成的渐变天空。
    environment_ = Cached{};
    bool env_ready = false;
    if (environment_image != nullptr)
    {
        env_ready = create_environment_from_image(*environment_image, environment_);
        if (!env_ready)
        {
            // "给了图但用不了"（像素不是 float）→ 警告后回退程序天空（**不中断渲染**）。
            asg::warn("[ibl] environment image unusable ({}); falling back to procedural sky",
                      last_error_);
        }
    }
    if (!env_ready && !create_environment(sky_, environment_))
    {
        return BakeResult::Failed;
    }

    // 烘焙管线（懒建；失败后不再重试）。
    if (!ensure_bake_pipelines())
    {
        return BakeResult::Failed;
    }

    // 两张 cube + 一张 LUT。BRDF LUT 与环境无关，但每轮一并重烘（256² 一次 draw，
    // 代价可忽略；换来"三张图同代"的简单不变量）。
    if (!bake_brdf(brdf_))
    {
        return BakeResult::Failed;
    }
    if (!bake_cube(irradiance_, "IBL irradiance", k_irradiance_dim, /*mip_levels=*/1, /*prefilter=*/false))
    {
        return BakeResult::Failed;
    }
    if (!bake_cube(prefiltered_, "IBL prefiltered env", k_prefiltered_dim, k_ibl_prefiltered_mip_levels,
                   /*prefilter=*/true))
    {
        return BakeResult::Failed;
    }

    context_->WaitForIdle(); // 烘焙是一次性启动开销，这里求确定性，不求吞吐

    prefiltered_mip_count_ = prefiltered_.texture->GetDesc().MipLevels;

    // 契约常量漂移检查：shader 侧用**编译期常量**（`ASG_IBL_PREFILTERED_MIP_LEVELS`）做
    // "粗糙度 → mip"映射，两边必须相等。不等时**四端会一致地错**（画面整体偏镜面或偏糊），
    // 对拍发现不了 ⇒ 只能靠这里报警。
    if (prefiltered_mip_count_ != k_ibl_prefiltered_mip_levels)
    {
        asg::warn("[ibl] prefiltered mip count {} != shader constant {} — sync "
                  "ASG_IBL_PREFILTERED_MIP_LEVELS (asg_ibl.hlsli) with ibl_cache.h",
                  prefiltered_mip_count_, k_ibl_prefiltered_mip_levels);
    }
    return BakeResult::Baked;
}

} // namespace backend
} // namespace asg
