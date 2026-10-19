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
    Diligent::RefCntAutoPtr<Diligent::IShaderResourceBinding> srb;
    bool legacy_gl = false;
    std::uint32_t group_x = 1;
    std::uint32_t group_y = 1;
    std::uint32_t group_z = 1;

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

    // ⚠️ **GL：每次绑 UAV 重建 PSO** —— `S0` 实测：GL 对同 PSO 的 UAV/SRB 换绑**不重放**，
    // 连"重设同一 PSO"也救不回来（探针 P2）。每 dispatch 一份 PSO 是 GL 上唯一稳妥形态；
    // 现代三端复用同一 PSO（只重建 SRB，规避 DG "mutable 变量不可覆盖"）。
    if (impl_->legacy_gl && !impl_->create_pso())
    {
        return false;
    }

    Diligent::RefCntAutoPtr<Diligent::IShaderResourceBinding> srb;
    impl_->pso->CreateShaderResourceBinding(&srb, true);
    if (!srb)
    {
        return false;
    }
    auto* var = srb->GetVariableByName(Diligent::SHADER_TYPE_COMPUTE, name);
    if (var == nullptr)
    {
        error("[compute] SRB variable '{}' not found (契约要求声明 `g_out`)", name);
        return false;
    }
    var->Set(view);

    impl_->uav = uav;
    impl_->uav_view = view;
    impl_->srb = srb;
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
