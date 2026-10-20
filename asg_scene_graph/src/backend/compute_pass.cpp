#include <asg/backend/compute_pass.h>

#include <asg/core/data.h>
#include <asg/io/logger.h>
#include <asg/io/path.h>

#include "shader_loader.h"

#include "Common/interface/RefCntAutoPtr.hpp"
#include "Graphics/GraphicsEngine/interface/Buffer.h"
#include "Graphics/GraphicsEngine/interface/BufferView.h"
#include "Graphics/GraphicsEngine/interface/DeviceContext.h"
#include "Graphics/GraphicsEngine/interface/PipelineState.h"
#include "Graphics/GraphicsEngine/interface/RenderDevice.h"
#include "Graphics/GraphicsEngine/interface/Shader.h"
#include "Graphics/GraphicsEngine/interface/ShaderResourceBinding.h"

namespace asg
{

struct ComputePass::Impl
{
    Diligent::IRenderDevice* device = nullptr;
    Diligent::IDeviceContext* context = nullptr;
    Diligent::RefCntAutoPtr<Diligent::IShader> cs;
    Diligent::RefCntAutoPtr<Diligent::IPipelineState> pso;
    Diligent::RefCntAutoPtr<Diligent::IBuffer> uav;
    Diligent::RefCntAutoPtr<Diligent::IBufferView> uav_view;
    Diligent::RefCntAutoPtr<Diligent::IBuffer> srv_buf;
    Diligent::RefCntAutoPtr<Diligent::IBufferView> srv_view;
    Diligent::RefCntAutoPtr<Diligent::IBuffer> uniform_buf;
    Diligent::RefCntAutoPtr<Diligent::IShaderResourceBinding> srb;
    std::string uav_name = "g_out";
    std::string srv_name = "g_in";
    std::string uniform_name = "g_params";
    bool legacy_gl = false;
    std::uint32_t group_x = 1;
    std::uint32_t group_y = 1;
    std::uint32_t group_z = 1;

    // 重建 SRB（DG 禁止覆盖 mutable 绑定 ⇒ 每次改绑都重建）。UAV 必需；SRV 可选（契约只必含 `g_out`）。
    //
    // ── 关于 `legacy_gl` 这里多出来的 `create_pso()`（**保留，待测后清理**）────────────────────
    // 【它做什么】GL 上每次改绑都会**重建整个 compute PSO**（不只是 SRB）。
    // 【它为什么存在】写于「GL 不重放同 PSO 的 UAV/SRB 换绑」这条旧结论之下
    //   （`gl_backend.md` §8.3/§8.5，2026-09 于 DG 2.5.6 早期实测）。
    // 【现在的证据】该结论**已被推翻**（`dg_gl_replay_probe` 的 P4：同 PSO 两次 dispatch、
    //   只换 UAV（两个 SRB + 每次重设 PSO）—— **四端全 ok**，含 GL）⇒ 这个 PSO 重建
    //   **很可能已是纯开销**。
    // 【为什么仍保留】① 下面 `srb.Release(); CreateShaderResourceBinding()` 是**另一条**真约束
    //   （DG 不允许覆盖 mutable 绑定），两者历史上捆在一起，拆开需要单独验证；
    //   ② GPU 剔除路径每帧多次 dispatch，去掉前要先确认 GL 上没有"程序对象与 SSBO 绑定
    //   生命周期"相关的隐性依赖。⇒ **保留现状**，等专门的清理轮次（注释与实现一并收口）。
    // 【要删它时的判据】去掉后跑 `gpu_dg_replay_gl` + `gpu_cull_diff`（GL 走属性档基线）+
    //   `gpu_two_textures`，全绿即说明重建无用；若只有 compute 相关门禁红 ⇒ 才是真依赖。
    bool build_srb()
    {
        if (uav_view == nullptr || pso == nullptr)
        {
            return false;
        }
        if (legacy_gl && !create_pso())
        {
            return false;
        }
        srb.Release();
        pso->CreateShaderResourceBinding(&srb, true);
        if (!srb)
        {
            return false;
        }
        auto* out_var = srb->GetVariableByName(Diligent::SHADER_TYPE_COMPUTE, uav_name.c_str());
        if (out_var == nullptr)
        {
            return false;
        }
        out_var->Set(uav_view);
        if (srv_view != nullptr)
        {
            // 可选：shader 没用 `g_in` 时不报错（契约只要求 `g_out`）。
            if (auto* in_var = srb->GetVariableByName(Diligent::SHADER_TYPE_COMPUTE, srv_name.c_str()))
            {
                in_var->Set(srv_view);
            }
        }
        if (uniform_buf != nullptr)
        {
            // 可选：`g_params`（cbuffer）。shader 未声明时不报错。
            if (auto* u_var = srb->GetVariableByName(Diligent::SHADER_TYPE_COMPUTE, uniform_name.c_str()))
            {
                u_var->Set(uniform_buf);
            }
        }
        return true;
    }

    bool create_pso()
    {
        pso.Release();
        Diligent::ComputePipelineStateCreateInfo ci;
        ci.PSODesc.Name = "asg.ComputePass";
        ci.PSODesc.ResourceLayout.DefaultVariableType = Diligent::SHADER_RESOURCE_VARIABLE_TYPE_MUTABLE;
        ci.pCS = cs;
        device->CreateComputePipelineState(ci, &pso);
        return pso != nullptr;
    }
};

ComputePass::ComputePass() : impl_(std::make_unique<Impl>()) {}

ComputePass::~ComputePass() = default;

ref_ptr<ComputePass> ComputePass::create_internal(void* device_ptr, void* context_ptr, const std::string& file,
                                                  bool legacy_gl)
{
    if (device_ptr == nullptr || context_ptr == nullptr)
    {
        return nullptr;
    }
    const backend::ShaderLoadResult loaded = backend::load_compute_shader(
        Path(file), legacy_gl ? backend::shader_contract::Platform::gl : backend::shader_contract::Platform::modern);
    if (!loaded.ok)
    {
        error("[compute] load '{}' failed: {}", file, loaded.error);
        return nullptr;
    }

    auto pass = ComputePass::create();
    pass->impl_->device = static_cast<Diligent::IRenderDevice*>(device_ptr);
    pass->impl_->context = static_cast<Diligent::IDeviceContext*>(context_ptr);
    pass->impl_->legacy_gl = legacy_gl;

    Diligent::ShaderCreateInfo shader_ci;
    shader_ci.SourceLanguage = Diligent::SHADER_SOURCE_LANGUAGE_HLSL;
    shader_ci.Desc.Name = file.c_str();
    shader_ci.Desc.ShaderType = Diligent::SHADER_TYPE_COMPUTE;
    // GL 后端把 HLSL 翻成 GLSL 时**强制**要求 combined sampler（S0 实测），与现代端无关。
    shader_ci.Desc.UseCombinedTextureSamplers = Diligent::True;
    shader_ci.Source = loaded.source.c_str();
    shader_ci.EntryPoint = "main";
    pass->impl_->device->CreateShader(shader_ci, &pass->impl_->cs);
    if (!pass->impl_->cs)
    {
        error("[compute] CreateShader(CS) failed: {}", file);
        return nullptr;
    }
    if (!pass->impl_->create_pso())
    {
        error("[compute] CreateComputePipelineState failed: {}", file);
        return nullptr;
    }
    return pass;
}

bool ComputePass::bind_uav(const ref_ptr<Data>& buffer, const char* name)
{
    if (impl_ == nullptr || impl_->pso == nullptr || buffer == nullptr)
    {
        return false;
    }
    const std::uint64_t size = buffer->data_size();
    const std::uint32_t stride = buffer->stride();
    if (size == 0u || stride == 0u || buffer->data_pointer() == nullptr)
    {
        return false;
    }

    Diligent::BufferDesc desc;
    desc.Name = name;
    desc.Size = size;
    desc.Usage = Diligent::USAGE_DEFAULT;
    desc.BindFlags = Diligent::BIND_UNORDERED_ACCESS;
    desc.Mode = Diligent::BUFFER_MODE_STRUCTURED;
    desc.ElementByteStride = stride;
    Diligent::BufferData init;
    init.pData = buffer->data_pointer(); // 以当前内容为初值（compute 可直接增量更新）
    init.DataSize = size;
    Diligent::RefCntAutoPtr<Diligent::IBuffer> uav;
    impl_->device->CreateBuffer(desc, &init, &uav);
    if (!uav)
    {
        error("[compute] CreateBuffer(UAV '{}') failed", name);
        return false;
    }

    // DG（2024+）：绑 UAV **必须给 `IBufferView`**（S0 实测）。
    Diligent::BufferViewDesc view_desc;
    view_desc.Name = name;
    view_desc.ViewType = Diligent::BUFFER_VIEW_UNORDERED_ACCESS;
    Diligent::RefCntAutoPtr<Diligent::IBufferView> view;
    uav->CreateView(view_desc, &view);
    if (!view)
    {
        error("[compute] CreateView(UAV '{}') failed", name);
        return false;
    }

    impl_->uav = uav;
    impl_->uav_view = view;
    impl_->uav_name = name;
    // GL 的"每次绑 UAV 重建 PSO"在 `build_srb()` 里统一处理。
    // ⚠️ 它最初的理由（"GL 不重放 UAV/SRB 换绑"）**已被 P4 推翻**（四端换 UAV 均正常）；
    //    之所以仍保留，见 `build_srb()` 上方的完整说明（与"mutable 绑定不可覆盖"捆在一起，待单独验证）。
    if (!impl_->build_srb())
    {
        error("[compute] SRB variable '{}' not found (契约要求声明 `g_out`)", name);
        return false;
    }
    return true;
}

bool ComputePass::bind_srv(const ref_ptr<const Data>& buffer, const char* name)
{
    if (impl_ == nullptr || impl_->pso == nullptr || buffer == nullptr)
    {
        return false;
    }
    const std::uint64_t size = buffer->data_size();
    const std::uint32_t stride = buffer->stride();
    if (size == 0u || stride == 0u || buffer->data_pointer() == nullptr)
    {
        return false;
    }

    Diligent::BufferDesc desc;
    desc.Name = name;
    desc.Size = size;
    desc.Usage = Diligent::USAGE_IMMUTABLE; // 输入缓冲：创建时一次上传
    desc.BindFlags = Diligent::BIND_SHADER_RESOURCE;
    desc.Mode = Diligent::BUFFER_MODE_STRUCTURED;
    desc.ElementByteStride = stride;
    Diligent::BufferData init;
    init.pData = const_cast<void*>(buffer->data_pointer());
    init.DataSize = size;
    Diligent::RefCntAutoPtr<Diligent::IBuffer> srv_buffer;
    impl_->device->CreateBuffer(desc, &init, &srv_buffer);
    if (!srv_buffer)
    {
        error("[compute] CreateBuffer(SRV '{}') failed", name);
        return false;
    }

    Diligent::BufferViewDesc view_desc;
    view_desc.Name = name;
    view_desc.ViewType = Diligent::BUFFER_VIEW_SHADER_RESOURCE;
    Diligent::RefCntAutoPtr<Diligent::IBufferView> view;
    srv_buffer->CreateView(view_desc, &view);
    if (!view)
    {
        error("[compute] CreateView(SRV '{}') failed", name);
        return false;
    }

    impl_->srv_buf = srv_buffer;
    impl_->srv_view = view;
    impl_->srv_name = name;
    // 若 UAV 已绑则立即重建 SRB；否则等 `bind_uav` 时一并绑（顺序无关）。
    if (impl_->uav_view != nullptr)
    {
        return impl_->build_srb();
    }
    return true;
}

bool ComputePass::bind_uav_view(void* uav_view, const char* name)
{
    if (impl_ == nullptr || impl_->pso == nullptr || uav_view == nullptr)
    {
        return false;
    }
    impl_->uav_view = static_cast<Diligent::IBufferView*>(uav_view);
    impl_->uav_name = name;
    return impl_->build_srb();
}

bool ComputePass::bind_srv_view(void* srv_view, const char* name)
{
    if (impl_ == nullptr || impl_->pso == nullptr || srv_view == nullptr)
    {
        return false;
    }
    impl_->srv_view = static_cast<Diligent::IBufferView*>(srv_view);
    impl_->srv_name = name;
    // UAV 还没绑 ⇒ 先把 SRV 存下，等 `bind_uav*` 时一并绑（顺序无关）。
    return impl_->uav_view != nullptr ? impl_->build_srb() : true;
}

bool ComputePass::bind_uniform(const void* data, std::size_t size, const char* name)
{
    if (impl_ == nullptr || impl_->pso == nullptr || data == nullptr || size == 0u)
    {
        return false;
    }

    Diligent::BufferDesc desc;
    desc.Name = name;
    desc.Size = size;
    desc.Usage = Diligent::USAGE_DEFAULT;
    desc.BindFlags = Diligent::BIND_UNIFORM_BUFFER; // DG 的 cbuffer 绑定标志名（不是 BIND_CONSTANT_BUFFER）
    Diligent::BufferData init;
    init.pData = const_cast<void*>(data);
    init.DataSize = size;
    Diligent::RefCntAutoPtr<Diligent::IBuffer> buffer;
    impl_->device->CreateBuffer(desc, &init, &buffer);
    if (!buffer)
    {
        error("[compute] CreateBuffer(CB '{}') failed", name);
        return false;
    }

    impl_->uniform_buf = buffer;
    impl_->uniform_name = name;
    if (impl_->uav_view != nullptr)
    {
        return impl_->build_srb();
    }
    return true;
}

void ComputePass::set_dispatch_size(std::uint32_t x, std::uint32_t y, std::uint32_t z)
{
    if (impl_ != nullptr)
    {
        impl_->group_x = x;
        impl_->group_y = y;
        impl_->group_z = z;
    }
}

bool ComputePass::dispatch()
{
    return impl_ != nullptr ? dispatch(impl_->group_x, impl_->group_y, impl_->group_z) : false;
}

bool ComputePass::dispatch(std::uint32_t x, std::uint32_t y, std::uint32_t z)
{
    if (impl_ == nullptr || impl_->pso == nullptr || impl_->srb == nullptr)
    {
        return false;
    }
    // 每 dispatch 重设 PSO：DG 在 `WaitForIdle` 后会清掉"当前 PSO"，且 GL 需要它（S0 实测）。
    impl_->context->SetPipelineState(impl_->pso);
    impl_->context->CommitShaderResources(impl_->srb, Diligent::RESOURCE_STATE_TRANSITION_MODE_TRANSITION);
    impl_->context->DispatchCompute(Diligent::DispatchComputeAttribs{x, y, z});
    return true;
}

} // namespace asg
