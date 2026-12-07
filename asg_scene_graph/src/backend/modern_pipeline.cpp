// ModernPipeline 实现：现代端 PSO / 槽缓冲 / per-material SRB（见 modern_pipeline.h）。

#include "modern_pipeline.h"

#include "sky_params.h" // v5 G3：天空盒参数布局真源（pack_sky_params / k_sky_params_floats）

#include "Graphics/GraphicsTools/interface/MapHelper.hpp" // v5 G3：draw_sky 写 SkyParams

#include <asg/io/logger.h>
#include <asg/io/path.h>
#include <asg/state/sampler.h>

#include <algorithm>
#include <cassert>
#include <cstring>
#include <string>
#include <vector>

#include "light_array.h"
#include "sampler_util.h"
#include "shader_contract.h"
#include "shader_loader.h"
#include "Graphics/GraphicsEngine/interface/Buffer.h"
#include "Graphics/GraphicsEngine/interface/InputLayout.h"
#include "Graphics/GraphicsEngine/interface/PipelineState.h"
#include "Graphics/GraphicsEngine/interface/RenderDevice.h"
#include "Graphics/GraphicsEngine/interface/Shader.h"
#include "Graphics/GraphicsEngine/interface/ShaderResourceBinding.h"
#include "Graphics/GraphicsEngine/interface/ShaderResourceVariable.h"
#include "Graphics/GraphicsTools/interface/MapHelper.hpp"

namespace asg
{
namespace backend
{
namespace
{
// 前置声明：定义在文件后半（`create_pso` 之前），调用点更早。
void apply_gl_macros(Diligent::ShaderCreateInfo& ci, bool is_gl);
} // namespace
} // namespace backend
} // namespace asg


namespace asg
{
namespace backend
{

namespace
{
using namespace Diligent;

// 槽内容打包：布局与偏移的**唯一真源**是 `draw_item.h`
//（v8 起 `k_draw_item_payload_size` = 272 B、`k_draw_item_slot_size` = 288 B；
//  shader 侧对应 `resources/shaders/asg_draw_item.hlsli` 的 `AsgDrawItem` —— 两者必须始终等大）。
// `pack_draw_item` 在 `draw_item.h`（inline，现代端与 GL 共用同一实现）；
// ⚠️ 偏移一律取 `k_draw_item_*_offset` 常量，不写偏移字面量。


} // namespace

ModernPipeline::ModernPipeline(Diligent::IRenderDevice* device, const RenderTargetDesc& target_desc,
                               size_t num_srbs) :
    device_(device),
    target_desc_(target_desc),
    num_srbs_(std::max<size_t>(num_srbs, 1))
{
}

ModernPipeline::~ModernPipeline() = default;

bool ModernPipeline::create()
{
    // 幂等保护：仅当关键资源都创建成功才直接返回；中途失败则释放全部重试（同 ScenePipeline）。
    if (pso_[0][0] && pso_[1][0] && pso_[0][1] && pso_[1][1] && pso_instanced_[0][0] && pso_instanced_[1][0] &&
        pso_instanced_[0][1] && pso_instanced_[1][1] && mvp_buffer_ && light_buffer_ && light_array_buffer_ &&
        draw_item_blocks_.size() == num_srbs_)
    {
        return true;
    }
    for (auto& cull_row : pso_)
    {
        for (auto& entry : cull_row)
        {
            entry.Release();
        }
    }
    for (auto& cull_row : pso_instanced_)
    {
        for (auto& entry : cull_row)
        {
            entry.Release();
        }
    }
    tonemap_buffer_.Release();
    vs_shader_.Release();
    vs_instanced_shader_.Release();
    user_psos_.clear();
    mvp_buffer_.Release();
    light_buffer_.Release();
    light_array_buffer_.Release();
    draw_item_blocks_.clear();
    material_srbs_.clear();

    // shader：**单文件双入口**（record.hlsl，P1 形态）——一份源用 `#pragma vertex` /
    // `#pragma fragment` 标记入口，加载器按 pragma 切分为两份源（各自过契约校验，
    // 使 VS 编译单元不含 PS 的资源声明）。见契约文档 §7 与 load_shader_program。
    const ShaderProgramResult program =
        load_shader_program(asg::Path("record.hlsl"), shader_contract::Platform::modern);
    if (!program.ok || !program.has_vertex)
    {
        asg::error("[modern] load record.hlsl failed: {}",
                   program.ok ? "内置 record.hlsl 必须提供 `#pragma vertex`" : program.error);
        return false;
    }
    Diligent::ShaderCreateInfo vs_ci;
    vs_ci.SourceLanguage = Diligent::SHADER_SOURCE_LANGUAGE_HLSL;
    vs_ci.Desc.Name = "Modern VS";
    vs_ci.Desc.ShaderType = Diligent::SHADER_TYPE_VERTEX;
    // 现代端用**独立采样器变量**（per-material 采样器由 SRB 绑定），不走 combined 约定。
    // v7 `M7`：**GL 后端强制要求 combined sampler**（否则 DG 拒绝把 HLSL 转 GLSL：
    // `Combined texture samplers are required to convert HLSL source to GLSL`）。
    vs_ci.Desc.UseCombinedTextureSamplers = device_->GetDeviceInfo().IsGLDevice() ? Diligent::True : Diligent::False;
    vs_ci.Source = program.vertex_source.c_str();
    apply_gl_macros(vs_ci, device_->GetDeviceInfo().IsGLDevice());
    vs_ci.EntryPoint = program.vertex_entry.c_str();
    Diligent::RefCntAutoPtr<Diligent::IShader> vs;
    device_->CreateShader(vs_ci, &vs);
    if (!vs)
    {
        asg::error("[modern] CreateShader(VS) failed");
        return false;
    }

    Diligent::ShaderCreateInfo ps_ci;
    ps_ci.SourceLanguage = Diligent::SHADER_SOURCE_LANGUAGE_HLSL;
    ps_ci.Desc.Name = "Modern PS";
    ps_ci.Desc.ShaderType = Diligent::SHADER_TYPE_PIXEL;
    ps_ci.Desc.UseCombinedTextureSamplers = device_->GetDeviceInfo().IsGLDevice() ? Diligent::True : Diligent::False;
    ps_ci.Source = program.pixel_source.c_str();
    apply_gl_macros(ps_ci, device_->GetDeviceInfo().IsGLDevice());
    ps_ci.EntryPoint = program.pixel_entry.c_str();
    Diligent::RefCntAutoPtr<Diligent::IShader> ps;
    device_->CreateShader(ps_ci, &ps);
    if (!ps)
    {
        asg::error("[modern] CreateShader(PS) failed");
        return false;
    }

    // 内置 VS shader 保存为成员：用户 PS（T2a）复用它创建 PSO（VS 由 asg 固定提供）。
    vs_shader_ = vs;

    // 内置 PSO：**四份**——[是否双面] × [是否透明]。
    // 剔除是 PSO 状态（`material.double_sided`），不能按 draw 改（GL 后端同 PSO 内改状态亦不重放）；
    // 透明（v6 批次 1 步骤 2）同理：`BlendDesc` 与深度写都是 PSO 状态 ⇒ 不透明/透明各一份。
    // 用户 PSO 走同一构造逻辑（见 create_pso / pso_for）。
    pso_[0][0] = create_pso(vs, ps, /*double_sided=*/false, /*transparent=*/false, "Modern PSO (cull back)");
    pso_[1][0] = create_pso(vs, ps, /*double_sided=*/true, /*transparent=*/false, "Modern PSO (double sided)");
    pso_[0][1] = create_pso(vs, ps, /*double_sided=*/false, /*transparent=*/true, "Modern PSO (cull back, blend)");
    pso_[1][1] = create_pso(vs, ps, /*double_sided=*/true, /*transparent=*/true, "Modern PSO (double sided, blend)");
    if (!pso_[0][0] || !pso_[1][0] || !pso_[0][1] || !pso_[1][1])
    {
        return false;
    }

    // 实例化版（v6 `V6.5` 步 2，路线 A）：与 `record.hlsl` **同源、只换 VS 区**（见该文件头注释）。
    // ⚠️ PS **复用同一份编译产物**（两份文件的 PS 区逐字相同）—— 只有 VS 需要另一个编译单元。
    const ShaderProgramResult instanced_program =
        load_shader_program(asg::Path("record_instanced.hlsl"), shader_contract::Platform::modern);
    if (!instanced_program.ok || !instanced_program.has_vertex)
    {
        asg::error("[modern] load record_instanced.hlsl failed: {}",
                   instanced_program.ok ? "实例化源必须提供 `#pragma vertex`" : instanced_program.error);
        return false;
    }
    Diligent::ShaderCreateInfo instanced_vs_ci = vs_ci;
    instanced_vs_ci.Desc.Name = "Modern Instanced VS";
    instanced_vs_ci.Source = instanced_program.vertex_source.c_str();
    apply_gl_macros(instanced_vs_ci, device_->GetDeviceInfo().IsGLDevice());
    instanced_vs_ci.EntryPoint = instanced_program.vertex_entry.c_str();
    Diligent::RefCntAutoPtr<Diligent::IShader> vs_instanced;
    device_->CreateShader(instanced_vs_ci, &vs_instanced);
    if (!vs_instanced)
    {
        asg::error("[modern] CreateShader(instanced VS) failed");
        return false;
    }
    vs_instanced_shader_ = vs_instanced;

    // 四份实例化 PSO（同 [双面][透明] 两维；输入布局多槽 1 的三个逐实例率元素）。
    pso_instanced_[0][0] = create_pso(vs_instanced, ps, false, false, "Modern PSO instanced (cull back)", true);
    pso_instanced_[1][0] = create_pso(vs_instanced, ps, true, false, "Modern PSO instanced (double sided)", true);
    pso_instanced_[0][1] =
        create_pso(vs_instanced, ps, false, true, "Modern PSO instanced (cull back, blend)", true);
    pso_instanced_[1][1] =
        create_pso(vs_instanced, ps, true, true, "Modern PSO instanced (double sided, blend)", true);
    if (!pso_instanced_[0][0] || !pso_instanced_[1][0] || !pso_instanced_[0][1] || !pso_instanced_[1][1])
    {
        return false;
    }

    // v7 `V7.2`：**SSBO 驱动**实例化（`record_vs_ssbo_instanced.hlsl`）—— 逐实例数据走 `g_instances`、
    // 实例索引走 `g_visible`（GPU 剔除产物）⇒ **不再需要槽 1 的逐实例顶点属性**（`instanced = false`）。
    // ⚠️ 只有现代三端走这条；GL 不重放 SRV/UAV 绑定（`gl_backend.md` §8.3 + `compute.md` §10 实测），
    //    继续用上面的属性档（无 GPU 剔除）。
    const ShaderProgramResult ssbo_program =
        load_shader_program(asg::Path("record_vs_ssbo_instanced.hlsl"), shader_contract::Platform::modern);
    if (!ssbo_program.ok || !ssbo_program.has_vertex)
    {
        asg::error("[modern] load record_vs_ssbo_instanced.hlsl failed: {}",
                   ssbo_program.ok ? "该源必须提供 `#pragma vertex`" : ssbo_program.error);
        return false;
    }
    Diligent::ShaderCreateInfo ssbo_vs_ci = vs_ci;
    ssbo_vs_ci.Desc.Name = "Modern SSBO Instanced VS";
    ssbo_vs_ci.Source = ssbo_program.vertex_source.c_str();
    apply_gl_macros(ssbo_vs_ci, device_->GetDeviceInfo().IsGLDevice());
    ssbo_vs_ci.EntryPoint = ssbo_program.vertex_entry.c_str();
    Diligent::RefCntAutoPtr<Diligent::IShader> vs_ssbo;
    device_->CreateShader(ssbo_vs_ci, &vs_ssbo);
    if (!vs_ssbo)
    {
        asg::error("[modern] CreateShader(SSBO instanced VS) failed");
        return false;
    }
    vs_instanced_ssbo_shader_ = vs_ssbo;
    pso_instanced_ssbo_[0][0] =
        create_pso(vs_ssbo, ps, false, false, "Modern PSO ssbo instanced (cull back)", false, true);
    pso_instanced_ssbo_[1][0] =
        create_pso(vs_ssbo, ps, true, false, "Modern PSO ssbo instanced (double sided)", false, true);
    pso_instanced_ssbo_[0][1] =
        create_pso(vs_ssbo, ps, false, true, "Modern PSO ssbo instanced (cull back, blend)", false, true);
    pso_instanced_ssbo_[1][1] =
        create_pso(vs_ssbo, ps, true, true, "Modern PSO ssbo instanced (double sided, blend)", false, true);
    if (!pso_instanced_ssbo_[0][0] || !pso_instanced_ssbo_[1][0] || !pso_instanced_ssbo_[0][1]
        || !pso_instanced_ssbo_[1][1])
    {
        return false;
    }

    // v7 `V7.5` 蒙皮档：单独的 VS（`record_vs_skinned.hlsl`，只提供 `#pragma vertex`）+ 关节矩阵 SSBO。
    // ⚠️ 新 VS 的加载块**必须自己调** `apply_gl_macros`（GL 的 `ASG_IS_GL` 是逐加载点注入的）。
    // ⚠️ PSO **建失败不致命**：`pso_skinned_` 为空 ⇒ 调用方回退非蒙皮档（蒙皮模型会显示为绑定姿态，但不会崩）。
    {
        const ShaderProgramResult skinned_program =
            load_shader_program(asg::Path("record_vs_skinned.hlsl"), shader_contract::Platform::modern);
        if (skinned_program.ok && skinned_program.has_vertex)
        {
            Diligent::ShaderCreateInfo skinned_vs_ci = vs_ci;
            skinned_vs_ci.Desc.Name = "Modern Skinned VS";
            skinned_vs_ci.Source = skinned_program.vertex_source.c_str();
            apply_gl_macros(skinned_vs_ci, device_->GetDeviceInfo().IsGLDevice());
            skinned_vs_ci.EntryPoint = skinned_program.vertex_entry.c_str();
            Diligent::RefCntAutoPtr<Diligent::IShader> vs_skinned;
            device_->CreateShader(skinned_vs_ci, &vs_skinned);
            if (vs_skinned)
            {
                vs_skinned_shader_ = vs_skinned;
                pso_skinned_[0][0] = create_pso(vs_skinned, ps, false, false,
                                                "Modern PSO skinned (cull back)", false, false, true);
                pso_skinned_[1][0] = create_pso(vs_skinned, ps, true, false,
                                                "Modern PSO skinned (double sided)", false, false, true);
                pso_skinned_[0][1] = create_pso(vs_skinned, ps, false, true,
                                                "Modern PSO skinned (cull back, blend)", false, false, true);
                pso_skinned_[1][1] = create_pso(vs_skinned, ps, true, true,
                                                "Modern PSO skinned (double sided, blend)", false, false,
                                                true);
                if (!pso_skinned_[0][0] || !pso_skinned_[1][0] || !pso_skinned_[0][1]
                    || !pso_skinned_[1][1])
                {
                    asg::warn("[modern] skinned PSO creation failed; falling back to non-skinned");
                }
            }
            else
            {
                asg::warn("[modern] CreateShader(skinned VS) failed; skinning disabled");
            }
        }
        else
        {
            asg::warn("[modern] load record_vs_skinned.hlsl failed: {}",
                      skinned_program.ok ? "该源必须提供 `#pragma vertex`" : skinned_program.error);
        }
    }

    // MVP uniform（16 floats，每帧 Map DISCARD）。
    Diligent::BufferDesc mvp_bd;
    mvp_bd.Name = "ModernMVP";
    mvp_bd.Size = 16 * sizeof(float);
    mvp_bd.Usage = Diligent::USAGE_DYNAMIC;
    mvp_bd.BindFlags = Diligent::BIND_UNIFORM_BUFFER;
    mvp_bd.CPUAccessFlags = Diligent::CPU_ACCESS_WRITE;
    device_->CreateBuffer(mvp_bd, nullptr, &mvp_buffer_);
    if (!mvp_buffer_)
    {
        return false;
    }

    // 灯参 uniform（20 floats，与 light_params.h 布局对齐）。
    Diligent::BufferDesc light_bd;
    light_bd.Name = "ModernLightParams";
    light_bd.Size = 20 * sizeof(float);
    light_bd.Usage = Diligent::USAGE_DYNAMIC;
    light_bd.BindFlags = Diligent::BIND_UNIFORM_BUFFER;
    light_bd.CPUAccessFlags = Diligent::CPU_ACCESS_WRITE;
    device_->CreateBuffer(light_bd, nullptr, &light_buffer_);
    if (!light_buffer_)
    {
        return false;
    }

    // 多光源数组 uniform（v5 G2 收尾；布局见 light_array.h）。与 LightParams **并列**：后者是
    // ABI 冻结面（asg_light 用），本缓冲供 asg_pbr 的多灯循环。帧粒度、同 DYNAMIC + 每帧 Map。
    Diligent::BufferDesc light_array_bd;
    light_array_bd.Name = "ModernLightArray";
    light_array_bd.Size = static_cast<Diligent::Uint64>(k_light_array_floats) * sizeof(float);
    light_array_bd.Usage = Diligent::USAGE_DYNAMIC;
    light_array_bd.BindFlags = Diligent::BIND_UNIFORM_BUFFER;
    light_array_bd.CPUAccessFlags = Diligent::CPU_ACCESS_WRITE;
    device_->CreateBuffer(light_array_bd, nullptr, &light_array_buffer_);
    if (!light_array_buffer_)
    {
        return false;
    }

    // v7 `V7.10` 色调映射参数：`float4 (op, exposure, white_point, unused)` = 16B，帧级。
    // 用 **DEFAULT + UpdateBuffer**（与阴影帧参数同理）：DYNAMIC 每帧换分配会让已提交的绑定
    // 指向旧分配；这里还要保证"指针稳定 ⇒ 建 SRB 时绑一次即可"。
    Diligent::BufferDesc tonemap_bd;
    tonemap_bd.Name = "ModernToneMap";
    tonemap_bd.Size = 16u;
    tonemap_bd.Usage = Diligent::USAGE_DEFAULT;
    tonemap_bd.BindFlags = Diligent::BIND_UNIFORM_BUFFER;
    device_->CreateBuffer(tonemap_bd, nullptr, &tonemap_buffer_);
    if (!tonemap_buffer_)
    {
        asg::error("[modern] CreateBuffer(ToneMap) failed");
        return false;
    }

    // 槽位通道：每录制路径先建**块 0**，其余块在录制前按本帧 draw 数按需补齐
    // （见 ensure_slot_blocks；worker 线程不允许创建 GPU 资源）。
    draw_item_blocks_.clear();
    draw_item_blocks_.resize(num_srbs_);
    slot_binding_memo_.clear();
    slot_binding_memo_.resize(num_srbs_);
    // 与 `draw_item_blocks_` 一一对应（内容按需填充：仅 WebGPU 用）。
    draw_item_slot_views_.clear();
    draw_item_slot_views_.resize(num_srbs_);
    // 与 `draw_item_blocks_` 一一对应（内容按需填充：四端共用）。
    draw_item_window_views_.clear();
    draw_item_window_views_.resize(num_srbs_);
    // 每实例判定（不能 static：`-q` 四端同进程多 device，见 modern_pipeline.h 的注释）。
    is_webgpu_ = device_->GetDeviceInfo().IsWebGPUDevice();
    for (size_t i = 0; i < num_srbs_; ++i)
    {
        auto block = create_slot_block("ModernDrawItemSlots");
        if (!block)
        {
            asg::error("[modern] CreateBuffer(DrawItem slot block 0) failed");
            return false;
        }
        draw_item_blocks_[i].push_back(std::move(block));
        draw_item_slot_views_[i].emplace_back();   // 与块 0 对应
        draw_item_window_views_[i].emplace_back(); // 与块 0 对应
    }
    return true;
}

namespace
{
// v7 `M7`：GL 上 `ddy` 必须整体取反（`asg_tbn.hlsli` 的 `ASG_DDY` 约定）。
// 以前靠 `Platform::gl` 的加载路径注入，现在 GL 也走现代 shader ⇒ 改用显式宏。
void apply_gl_macros(Diligent::ShaderCreateInfo& ci, bool is_gl)
{
    if (is_gl)
    {
        static const Diligent::ShaderMacro k_gl_macro{"ASG_IS_GL", "1"};
        ci.Macros = Diligent::ShaderMacroArray{&k_gl_macro, 1};
    }
}
} // namespace

Diligent::RefCntAutoPtr<Diligent::IPipelineState> ModernPipeline::create_pso(Diligent::IShader* vs,
                                                                            Diligent::IShader* ps,
                                                                            bool double_sided,
                                                                            bool transparent,
                                                                            const char* name, bool instanced,
                                                                            bool ssbo_instanced,
                                                                            bool skinned)
{
    // interleaved 输入布局：单 vertex buffer（BufferSlot=0）+ DG AUTO offset/stride。
    // 现代端只有 4 个属性（pos/uv/color/normal）→ AUTO 得 stride=44、offset=0/12/20/32，
    // 与 geometry_cache_modern 的打包一致（见 vertex_layout.h 的 k_modern_vertex_stride）。
    const Diligent::LayoutElement layout_elements[] = {
        Diligent::LayoutElement{0, 0, 3, Diligent::VT_FLOAT32, Diligent::False},
        Diligent::LayoutElement{1, 0, 2, Diligent::VT_FLOAT32, Diligent::False},
        Diligent::LayoutElement{2, 0, 3, Diligent::VT_FLOAT32, Diligent::False},
        Diligent::LayoutElement{3, 0, 3, Diligent::VT_FLOAT32, Diligent::False},
        // v7 `V7.5` 蒙皮：`JOINTS_0`（UINT8×4，**非归一化** ⇒ HLSL `uint4`）+ `WEIGHTS_0`（UNORM8×4）。
        // 语义编号**必须**是 8/9 —— 4~7 已被下面的逐实例元素占用。
        // 「非归一化 UINT8 属性四端可用」由 `instancing_probe` 的 P8 实证（`gpu_instancing_*` 门禁）。
        Diligent::LayoutElement{8, 0, 4, Diligent::VT_UINT8, Diligent::False},
        Diligent::LayoutElement{9, 0, 4, Diligent::VT_UINT8, Diligent::True},
    };
    // 实例化（v6 `V6.5` 步 2）：**槽 1** 的逐实例率元素 —— T(ATTRIB4) / R(ATTRIB5，四元数) / S(ATTRIB6)
    // + **逐实例颜色(ATTRIB7)**（v6 `V6.5` 之后补）。stride 与 offset **显式给死**（52 / 0 / 12 / 28 / 40）
    // 而不靠 AUTO：与 `pack_instances` 的交错打包一一对应；`InstanceDataStepRate = 1` = 每画一个实例
    // 前进一个元素（探针 `gpu_instancing_*` 实证）。
    const Diligent::LayoutElement instance_elements[] = {
        Diligent::LayoutElement{4, 1, 3, Diligent::VT_FLOAT32, Diligent::False, 0, 52,
                                Diligent::INPUT_ELEMENT_FREQUENCY_PER_INSTANCE, 1},
        Diligent::LayoutElement{5, 1, 4, Diligent::VT_FLOAT32, Diligent::False, 12, 52,
                                Diligent::INPUT_ELEMENT_FREQUENCY_PER_INSTANCE, 1},
        Diligent::LayoutElement{6, 1, 3, Diligent::VT_FLOAT32, Diligent::False, 28, 52,
                                Diligent::INPUT_ELEMENT_FREQUENCY_PER_INSTANCE, 1},
        Diligent::LayoutElement{7, 1, 3, Diligent::VT_FLOAT32, Diligent::False, 40, 52,
                                Diligent::INPUT_ELEMENT_FREQUENCY_PER_INSTANCE, 1},
    };

    // 资源变量（内置 PS 与用户 PS 共用同一套布局——变量名由契约保证一致，见 shader_contract.h）：
    //   - SceneAttribs（MVP，VS，DYNAMIC）/ LightParams（PS，DYNAMIC）：帧粒度；
    //   - DrawItem（per-draw 槽，**仅 VS**，DYNAMIC）：每 draw SetBufferOffset 指槽；
    //   - g_base_tex / g_emissive_tex / g_mr_tex / g_occlusion_tex / g_normal_tex（独立纹理，PS，
    //     MUTABLE）+ g_base_sampler / …（per-material 采样器，PS，MUTABLE）：由 per-material SRB 绑定。
    const Diligent::ShaderResourceVariableDesc variables[] = {
        {Diligent::SHADER_TYPE_VERTEX, shader_contract::k_scene_attribs,
         Diligent::SHADER_RESOURCE_VARIABLE_TYPE_DYNAMIC},
        // v7 阴影 `S3`：这三个必须显式声明，否则 DG 判为 **static** ⇒ 要求 PSO 级
        // `BindStaticResources`，而我们在材质 SRB 上绑（报 "No resource is assigned to
        // static shader variable ..."）。
        {Diligent::SHADER_TYPE_PIXEL, "AsgShadowMatrix", Diligent::SHADER_RESOURCE_VARIABLE_TYPE_MUTABLE},
        {Diligent::SHADER_TYPE_PIXEL, "AsgShadowParams", Diligent::SHADER_RESOURCE_VARIABLE_TYPE_MUTABLE},
        {Diligent::SHADER_TYPE_PIXEL, "g_shadow_map", Diligent::SHADER_RESOURCE_VARIABLE_TYPE_MUTABLE},
        {Diligent::SHADER_TYPE_PIXEL, "g_shadow_map_sampler", Diligent::SHADER_RESOURCE_VARIABLE_TYPE_MUTABLE},
        // v7 `V7.10` 色调映射参数（帧级常量，指针稳定 ⇒ 建 SRB 时绑一次即可）。
        {Diligent::SHADER_TYPE_PIXEL, "AsgToneMap", Diligent::SHADER_RESOURCE_VARIABLE_TYPE_MUTABLE},

        {Diligent::SHADER_TYPE_PIXEL, shader_contract::k_light_params,
         Diligent::SHADER_RESOURCE_VARIABLE_TYPE_DYNAMIC},
        // v5 G2 收尾：多光源数组（帧粒度，同 LightParams）。**容忍缺失**（用户 PS 可以不声明它）。
        {Diligent::SHADER_TYPE_PIXEL, shader_contract::k_light_array,
         Diligent::SHADER_RESOURCE_VARIABLE_TYPE_DYNAMIC},
        // v4 F.4（走甲）：DrawItem 改为**仅 VS 声明**——PS 所需的 per-draw 值
        // （color / emissive）由 VS 经 AsgPSInput 传入（契约文档 §4.2）。
        {Diligent::SHADER_TYPE_VERTEX, shader_contract::k_draw_item,
         Diligent::SHADER_RESOURCE_VARIABLE_TYPE_DYNAMIC},
        {Diligent::SHADER_TYPE_PIXEL, shader_contract::k_base_tex,
         Diligent::SHADER_RESOURCE_VARIABLE_TYPE_MUTABLE},
        {Diligent::SHADER_TYPE_PIXEL, shader_contract::k_emissive_tex,
         Diligent::SHADER_RESOURCE_VARIABLE_TYPE_MUTABLE},
        {Diligent::SHADER_TYPE_PIXEL, shader_contract::k_base_sampler,
         Diligent::SHADER_RESOURCE_VARIABLE_TYPE_MUTABLE},
        {Diligent::SHADER_TYPE_PIXEL, shader_contract::k_emissive_sampler,
         Diligent::SHADER_RESOURCE_VARIABLE_TYPE_MUTABLE},
        // v5 G2 收尾：MR 贴图（**线性**纹理 + 采样器）——同 per-material MUTABLE。
        {Diligent::SHADER_TYPE_PIXEL, shader_contract::k_mr_tex,
         Diligent::SHADER_RESOURCE_VARIABLE_TYPE_MUTABLE},
        {Diligent::SHADER_TYPE_PIXEL, shader_contract::k_mr_sampler,
         Diligent::SHADER_RESOURCE_VARIABLE_TYPE_MUTABLE},
        // v6 批次 3 步 1：遮蔽贴图（**线性**纹理 + 采样器）——同 per-material MUTABLE。
        {Diligent::SHADER_TYPE_PIXEL, shader_contract::k_occlusion_tex,
         Diligent::SHADER_RESOURCE_VARIABLE_TYPE_MUTABLE},
        {Diligent::SHADER_TYPE_PIXEL, shader_contract::k_occlusion_sampler,
         Diligent::SHADER_RESOURCE_VARIABLE_TYPE_MUTABLE},
        // v6 批次 3 步 2：法线贴图（**线性**纹理 + 采样器）——同 per-material MUTABLE。
        {Diligent::SHADER_TYPE_PIXEL, shader_contract::k_normal_tex,
         Diligent::SHADER_RESOURCE_VARIABLE_TYPE_MUTABLE},
        {Diligent::SHADER_TYPE_PIXEL, shader_contract::k_normal_sampler,
         Diligent::SHADER_RESOURCE_VARIABLE_TYPE_MUTABLE},
        // v8 ②c：清漆层强度贴图（**线性** + per-material 采样器，与 MR / 遮蔽 / 法线同款）。
        {Diligent::SHADER_TYPE_PIXEL, shader_contract::k_clearcoat_tex,
         Diligent::SHADER_RESOURCE_VARIABLE_TYPE_MUTABLE},
        {Diligent::SHADER_TYPE_PIXEL, shader_contract::k_clearcoat_sampler,
         Diligent::SHADER_RESOURCE_VARIABLE_TYPE_MUTABLE},
        // v8 ②c-2：清漆层粗糙度贴图（**线性** + per-material 采样器）。
        {Diligent::SHADER_TYPE_PIXEL, shader_contract::k_clearcoat_roughness_tex,
         Diligent::SHADER_RESOURCE_VARIABLE_TYPE_MUTABLE},
        {Diligent::SHADER_TYPE_PIXEL, shader_contract::k_clearcoat_roughness_sampler,
         Diligent::SHADER_RESOURCE_VARIABLE_TYPE_MUTABLE},
        // v8 ②c-3/②c-4：specular 强度（线性）+ 颜色（sRGB）贴图。
        {Diligent::SHADER_TYPE_PIXEL, shader_contract::k_specular_tex,
         Diligent::SHADER_RESOURCE_VARIABLE_TYPE_MUTABLE},
        {Diligent::SHADER_TYPE_PIXEL, shader_contract::k_specular_sampler,
         Diligent::SHADER_RESOURCE_VARIABLE_TYPE_MUTABLE},
        {Diligent::SHADER_TYPE_PIXEL, shader_contract::k_specular_color_tex,
         Diligent::SHADER_RESOURCE_VARIABLE_TYPE_MUTABLE},
        {Diligent::SHADER_TYPE_PIXEL, shader_contract::k_specular_color_sampler,
         Diligent::SHADER_RESOURCE_VARIABLE_TYPE_MUTABLE},
        // v8 ②c-5：清漆层独立法线贴图（**线性** + per-material 采样器）。
        {Diligent::SHADER_TYPE_PIXEL, shader_contract::k_clearcoat_normal_tex,
         Diligent::SHADER_RESOURCE_VARIABLE_TYPE_MUTABLE},
        {Diligent::SHADER_TYPE_PIXEL, shader_contract::k_clearcoat_normal_sampler,
         Diligent::SHADER_RESOURCE_VARIABLE_TYPE_MUTABLE},
        // v5 G3：IBL 三张全局图（+ 各自采样器）。语义上是帧粒度、整帧不变，但**仍走 MUTABLE**：
        // 绑定路径与其它纹理完全一致（同一个 per-material SRB、同一套 Set），差异只是
        // "每个材质 SRB 绑的是同样的指针"——代价是每材质 6 次 Set，可忽略。
        {Diligent::SHADER_TYPE_PIXEL, shader_contract::k_ibl_irradiance,
         Diligent::SHADER_RESOURCE_VARIABLE_TYPE_MUTABLE},
        {Diligent::SHADER_TYPE_PIXEL, shader_contract::k_ibl_prefiltered,
         Diligent::SHADER_RESOURCE_VARIABLE_TYPE_MUTABLE},
        {Diligent::SHADER_TYPE_PIXEL, shader_contract::k_ibl_brdf,
         Diligent::SHADER_RESOURCE_VARIABLE_TYPE_MUTABLE},
        {Diligent::SHADER_TYPE_PIXEL, shader_contract::k_ibl_irradiance_sampler,
         Diligent::SHADER_RESOURCE_VARIABLE_TYPE_MUTABLE},
        {Diligent::SHADER_TYPE_PIXEL, shader_contract::k_ibl_prefiltered_sampler,
         Diligent::SHADER_RESOURCE_VARIABLE_TYPE_MUTABLE},
        {Diligent::SHADER_TYPE_PIXEL, shader_contract::k_ibl_brdf_sampler,
         Diligent::SHADER_RESOURCE_VARIABLE_TYPE_MUTABLE},
    };

    // v7 `V7.2`：SSBO 驱动档**追加**两个 VS 变量（DYNAMIC ⇒ 每 draw 可换缓冲，不重建 SRB）。
    // 不能直接加进基础表：基础表里的变量若在 shader 中不存在，DG 会在建 PSO 时报错。
    std::vector<Diligent::ShaderResourceVariableDesc> extended_variables;
    const Diligent::ShaderResourceVariableDesc* layout_variables = variables;
    Diligent::Uint32 num_layout_variables = sizeof(variables) / sizeof(variables[0]);
    if (ssbo_instanced || skinned)
    {
        extended_variables.assign(variables, variables + num_layout_variables);
        if (ssbo_instanced)
        {
            extended_variables.push_back({Diligent::SHADER_TYPE_VERTEX, shader_contract::k_instance_data,
                                          Diligent::SHADER_RESOURCE_VARIABLE_TYPE_DYNAMIC});
            extended_variables.push_back({Diligent::SHADER_TYPE_VERTEX, shader_contract::k_visible_indices,
                                          Diligent::SHADER_RESOURCE_VARIABLE_TYPE_DYNAMIC});
        }
        if (skinned)
        {
            // v7 `V7.5`：关节矩阵 SSBO —— **只在蒙皮档追加**（基础表里多一个不存在的变量会让 DG 建 PSO 失败）。
            // DYNAMIC ⇒ 每 draw 换缓冲，**不进 `MaterialKey`** ⇒ SRB 不会因每帧数据膨胀。
            extended_variables.push_back({Diligent::SHADER_TYPE_VERTEX, shader_contract::k_joint_matrices,
                                          Diligent::SHADER_RESOURCE_VARIABLE_TYPE_DYNAMIC});
        }
        layout_variables = extended_variables.data();
        num_layout_variables = static_cast<Diligent::Uint32>(extended_variables.size());
    }

    Diligent::GraphicsPipelineStateCreateInfo pso_ci;
    pso_ci.PSODesc.Name = name;
    pso_ci.PSODesc.ResourceLayout.Variables = layout_variables;
    pso_ci.PSODesc.ResourceLayout.NumVariables = num_layout_variables;
    // 【实验】GL 上运行期绑定的采样器**不生效**（DG `PipelineResourceSignatureGLImpl.cpp:148`：
    // "in OpenGL immutable samplers should be defined for textures directly"，且
    // `FindAssignedSampler` 传的 suffix 是 nullptr ⇒ 找不到 `<tex>_sampler`）⇒ 贴图用 GL 默认过滤。
    // 这里先给材质纹理挂上默认采样器（linear/clamp/三线性），验证"画面是否终于会变"。
    Diligent::SamplerDesc immutable_desc = default_sampler_desc();
    // 【实验】glTF 默认寻址是 REPEAT，三端用的是材质采样器（repeat）；GL 之前被硬塞成 clamp。
    immutable_desc.AddressU = Diligent::TEXTURE_ADDRESS_WRAP;
    immutable_desc.AddressV = Diligent::TEXTURE_ADDRESS_WRAP;
    immutable_desc.AddressW = Diligent::TEXTURE_ADDRESS_WRAP;
    // IBL 用**默认采样器（clamp）**，与三端的 `ibl_sampler_` 严格一致；材质那份是 WRAP。
    const Diligent::SamplerDesc ibl_immutable_desc = default_sampler_desc();
    const Diligent::ImmutableSamplerDesc immutable_samplers[] = {
        {Diligent::SHADER_TYPE_PIXEL, shader_contract::k_base_tex, immutable_desc},
        {Diligent::SHADER_TYPE_PIXEL, shader_contract::k_emissive_tex, immutable_desc},
        {Diligent::SHADER_TYPE_PIXEL, shader_contract::k_mr_tex, immutable_desc},
        {Diligent::SHADER_TYPE_PIXEL, shader_contract::k_occlusion_tex, immutable_desc},
        {Diligent::SHADER_TYPE_PIXEL, shader_contract::k_normal_tex, immutable_desc},
        // v8 ②c/②c-2：清漆层强度 + 粗糙度贴图（GL 忽略运行期采样器 ⇒ 必须挂在这里）。
        {Diligent::SHADER_TYPE_PIXEL, shader_contract::k_clearcoat_tex, immutable_desc},
        {Diligent::SHADER_TYPE_PIXEL, shader_contract::k_clearcoat_roughness_tex, immutable_desc},
        // v8 ②c-3/②c-4：specular 强度 + 颜色贴图（GL 忽略运行期采样器 ⇒ 必须挂在这里）。
        {Diligent::SHADER_TYPE_PIXEL, shader_contract::k_specular_tex, immutable_desc},
        {Diligent::SHADER_TYPE_PIXEL, shader_contract::k_specular_color_tex, immutable_desc},
        // v8 ②c-5：清漆层独立法线贴图（GL 忽略运行期采样器 ⇒ 必须挂在这里）。
        {Diligent::SHADER_TYPE_PIXEL, shader_contract::k_clearcoat_normal_tex, immutable_desc},
        // IBL 三张也必须挂：GL 忽略运行期采样器 ⇒ 否则环境采样不受控（天空/反射异常）。
        // ⚠️ **寻址必须是 CLAMP**（不能用材质那份 WRAP）：三端的 IBL 采样器是
        // `pipeline_->sampler(nullptr)` = `default_sampler_desc()` = **clamp**
        // （`modern_path.cpp` 的 `ibl_sampler_`），老 GL 路径同样是 clamp。
        // 用 WRAP 会让 LUT 的 `u = n_dot_v`、cube 的面边界在**掠射角**分叉 ——
        // 正是"只在掠射视角出现、面积恰等于物体"的现象来源。
        {Diligent::SHADER_TYPE_PIXEL, shader_contract::k_ibl_irradiance, ibl_immutable_desc},
        {Diligent::SHADER_TYPE_PIXEL, shader_contract::k_ibl_prefiltered, ibl_immutable_desc},
        {Diligent::SHADER_TYPE_PIXEL, shader_contract::k_ibl_brdf, ibl_immutable_desc},
    };
    pso_ci.PSODesc.ResourceLayout.ImmutableSamplers = immutable_samplers;
    pso_ci.PSODesc.ResourceLayout.NumImmutableSamplers =
        device_->GetDeviceInfo().IsGLDevice()
            ? static_cast<Diligent::Uint32>(sizeof(immutable_samplers) / sizeof(immutable_samplers[0]))
            : 0u;
    pso_ci.GraphicsPipeline.NumRenderTargets = 1;
    pso_ci.GraphicsPipeline.RTVFormats[0] = target_desc_.color_format;
    pso_ci.GraphicsPipeline.DSVFormat = target_desc_.depth_format;
    // v6 V6.4（MSAA）：PSO 采样数必须与所绑 RTV/DSV 一致（DG 把不一致当错误，不静默）⇒
    // 取渲染目标描述里的同一份值（离屏 = 能力协商后的实际值）。默认 1 ⇒ 行为零扰动。
    pso_ci.GraphicsPipeline.SmplDesc.Count = static_cast<Diligent::Uint8>(target_desc_.sample_count);
    pso_ci.GraphicsPipeline.PrimitiveTopology = Diligent::PRIMITIVE_TOPOLOGY_TRIANGLE_LIST;
    // 剔除（v4 收官欠账）：double_sided → 不剔除；否则背面剔除（闭合实体省一半光栅化）。
    // **FrontCounterClockwise 必须显式设置**：D3D 默认 False（顺时针为正面）、GL 默认逆时针为正面
    // → 不设则两端"正面"定义相反。依据 glTF 2.0 规范「正面三角形的绕序为逆时针」取 True。
    pso_ci.GraphicsPipeline.RasterizerDesc.CullMode =
        double_sided ? Diligent::CULL_MODE_NONE : Diligent::CULL_MODE_BACK;
    pso_ci.GraphicsPipeline.RasterizerDesc.FrontCounterClockwise = Diligent::True;
    pso_ci.GraphicsPipeline.RasterizerDesc.FrontCounterClockwise = Diligent::True;
    // 反深度约定（near→1.0, far→0.0）：DepthFunc = GREATER，清深度 0.0（与 GL 路径一致）。
    pso_ci.GraphicsPipeline.DepthStencilDesc.DepthEnable = Diligent::True;
    // 深度写：**透明档关**（v6 批次 1 步骤 2）。否则先画的透明片会写深度、挡掉后面（更远）的
    // 透明片 ⇒ 排序再对也看不到重叠层次。不透明档保持写（既有行为，逐位不变）。
    pso_ci.GraphicsPipeline.DepthStencilDesc.DepthWriteEnable = transparent ? Diligent::False : Diligent::True;
    pso_ci.GraphicsPipeline.DepthStencilDesc.DepthFunc = Diligent::COMPARISON_FUNC_GREATER;
    // 混合（v6 批次 1 步骤 2，`alphaMode = BLEND`）：**仅透明档开**。
    // 系数取 glTF 规范的「straight（非预乘）alpha」：`src.rgb * src.a + dst.rgb * (1 - src.a)`；
    // alpha 通道同理合成（SrcAlphaBlend = ONE 让目标 alpha 单调累积，供后续合成/截图判读）。
    // ⚠️ 不透明档**不开**混合（保持 BlendEnable=False）⇒ 既有场景逐位不变，不受混合精度影响。
    if (transparent)
    {
        auto& rt0 = pso_ci.GraphicsPipeline.BlendDesc.RenderTargets[0];
        rt0.BlendEnable = Diligent::True;
        rt0.SrcBlend = Diligent::BLEND_FACTOR_SRC_ALPHA;
        rt0.DestBlend = Diligent::BLEND_FACTOR_INV_SRC_ALPHA;
        rt0.BlendOp = Diligent::BLEND_OPERATION_ADD;
        rt0.SrcBlendAlpha = Diligent::BLEND_FACTOR_ONE;
        rt0.DestBlendAlpha = Diligent::BLEND_FACTOR_INV_SRC_ALPHA;
        rt0.BlendOpAlpha = Diligent::BLEND_OPERATION_ADD;
        rt0.RenderTargetWriteMask = Diligent::COLOR_MASK_ALL;
    }
    // 非独立混合：单 RT，保持默认（IndependentBlendEnable = False）。
    // 实例化档：槽 0 的四个逐顶点元素 + 槽 1 的四个逐实例率元素（实例缓冲在录制期绑到槽 1）。
    // 合并表是**本函数栈上**的临时 ⇒ 只喂给下面这一次 `CreateGraphicsPipelineState` 即可
    //（DG 的 `InputLayoutDesc` 只存指针，不深拷贝 —— 不能把它存下来）。
    // v7 `V7.5`：顶点 6（含蒙皮的 ATTRIB8/9）+ 逐实例 4 = **10** ⇒ 原 `[8]` 会越界。
    // 上限按"顶点 8 + 实例 4"留余量（后续 morph 还需 +1~2）。
    Diligent::LayoutElement merged_elements[12] = {};
    const Diligent::LayoutElement* elements = layout_elements;
    Diligent::Uint32 num_elements = sizeof(layout_elements) / sizeof(layout_elements[0]);
    if (instanced)
    {
        for (Diligent::Uint32 i = 0; i < num_elements; ++i)
        {
            merged_elements[i] = layout_elements[i];
        }
        for (Diligent::Uint32 i = 0; i < sizeof(instance_elements) / sizeof(instance_elements[0]); ++i)
        {
            merged_elements[num_elements + i] = instance_elements[i];
        }
        elements = merged_elements;
        num_elements += sizeof(instance_elements) / sizeof(instance_elements[0]);
    }
    pso_ci.GraphicsPipeline.InputLayout = Diligent::InputLayoutDesc{elements, num_elements};
    pso_ci.pVS = vs;
    pso_ci.pPS = ps;

    Diligent::RefCntAutoPtr<Diligent::IPipelineState> new_pso;
    device_->CreateGraphicsPipelineState(pso_ci, &new_pso);
    if (!new_pso)
    {
        asg::error("[modern] CreateGraphicsPipelineState failed ({})", name);
        return {};
    }
    return new_pso;
}

Diligent::IPipelineState* ModernPipeline::pso_for(const std::string& shader_file, bool double_sided,
                                                  bool transparent, Pass pass)
{
    if (shader_file.empty())
    {
        return pso(double_sided, transparent); // 内置材质
    }
    const auto cache_key = std::make_tuple(shader_file, double_sided, transparent);
    if (const auto it = user_psos_.find(cache_key); it != user_psos_.end())
    {
        return it->second;
    }
    if (rejected_shaders_.count(shader_file) != 0)
    {
        return nullptr; // 已判定不合格：不再重复加载/报错（预热阶段会对每个 draw × 路径调用一次）
    }
    if (pass == Pass::Record)
    {
        // 录制期（worker 线程）只查缓存：缓存写入集中在主线程预热阶段。
        return nullptr;
    }
    // v6 V6.3 M2 α：PSO 创建只允许发生在预热阶段（走到这里必是 Prewarm）——把"录制期不得
    // 创建 GPU 资源"这条硬约束写成可执行断言。
    assert(pass == Pass::Prewarm);
    // 用户着色程序：**同一入口自动分轨**（契约文档 §1 / §7）——
    //   文件给了 `#pragma vertex` → T2b（用户 VS + 用户 PS）；
    //   否则 → T2a（复用内置 vs_shader_，只换 PS；含"无 pragma、整文件即 PS"的最简写法）。
    const ShaderProgramResult program =
        load_shader_program(asg::Path(shader_file), shader_contract::Platform::modern);
    if (!program.ok)
    {
        rejected_shaders_.insert(shader_file);
        asg::error("[modern] user shader '{}' rejected by contract check: {}", shader_file, program.error);
        return nullptr;
    }

    Diligent::RefCntAutoPtr<Diligent::IShader> user_vs;
    if (program.has_vertex)
    {
        Diligent::ShaderCreateInfo vs_ci;
        vs_ci.SourceLanguage = Diligent::SHADER_SOURCE_LANGUAGE_HLSL;
        vs_ci.Desc.Name = shader_file.c_str();
        vs_ci.Desc.ShaderType = Diligent::SHADER_TYPE_VERTEX;
        // v7 `M7`：**GL 后端强制要求 combined sampler**（否则 DG 拒绝把 HLSL 转 GLSL：
    // `Combined texture samplers are required to convert HLSL source to GLSL`）。
    vs_ci.Desc.UseCombinedTextureSamplers = device_->GetDeviceInfo().IsGLDevice() ? Diligent::True : Diligent::False;
        vs_ci.Source = program.vertex_source.c_str();
        apply_gl_macros(vs_ci, device_->GetDeviceInfo().IsGLDevice());
        vs_ci.EntryPoint = program.vertex_entry.c_str();
        device_->CreateShader(vs_ci, &user_vs);
        if (!user_vs)
        {
            asg::error("[modern] CreateShader(VS) failed for user shader '{}'", shader_file);
            return nullptr;
        }
    }

    Diligent::ShaderCreateInfo ps_ci;
    ps_ci.SourceLanguage = Diligent::SHADER_SOURCE_LANGUAGE_HLSL;
    ps_ci.Desc.Name = shader_file.c_str();
    ps_ci.Desc.ShaderType = Diligent::SHADER_TYPE_PIXEL;
    ps_ci.Desc.UseCombinedTextureSamplers = device_->GetDeviceInfo().IsGLDevice() ? Diligent::True : Diligent::False;
    ps_ci.Source = program.pixel_source.c_str();
    apply_gl_macros(ps_ci, device_->GetDeviceInfo().IsGLDevice());
    // 入口名：有 `#pragma fragment` 时取自 pragma，否则按契约约定为 "main"（§2.2）。
    ps_ci.EntryPoint = program.pixel_entry.c_str();
    Diligent::RefCntAutoPtr<Diligent::IShader> user_ps;
    device_->CreateShader(ps_ci, &user_ps);
    if (!user_ps)
    {
        asg::error("[modern] CreateShader(PS) failed for user shader '{}'", shader_file);
        return nullptr;
    }
    // PSO 内部持有 VS/PS 引用 → 局部 shader 对象在此之后可安全释放。
    auto user_pso = create_pso(program.has_vertex ? user_vs.RawPtr() : vs_shader_.RawPtr(), user_ps,
                               double_sided, transparent, shader_file.c_str());
    if (!user_pso)
    {
        return nullptr;
    }
    auto& stored = user_psos_[cache_key];
    stored = std::move(user_pso);
    // 分轨是对外可见行为（同一 `Material::shader` 字段承载 T1/T2a/T2b），故显式记录实际采用的轨道：
    // 缺此日志时「轨道生效」与「契约拒绝后回退内置」在输出上都是 PASS，无法区分。
    const char* track = program.is_t1 ? "T1：契约 ABI（内置 VS + asg 包装 PS）"
                                      : (program.has_vertex ? "T2b：用户 VS + 用户 PS"
                                                            : "T2a：内置 VS + 用户 PS");
    const std::string vs_entry =
        program.has_vertex ? program.vertex_entry : std::string("<内置 vs_shader_>");
    asg::info("[modern] user shader '{}' → {} (VS 入口 '{}', PS 入口 '{}', 剔除 '{}')", shader_file, track,
              vs_entry, program.pixel_entry, double_sided ? "双面/不剔除" : "单面/背面剔除");
    return stored;
}

Diligent::ISampler* ModernPipeline::sampler(const asg::Sampler* sampler_desc)
{
    if (sampler_desc == nullptr)
    {
        if (!default_sampler_)
        {
            const Diligent::SamplerDesc desc = default_sampler_desc();
            device_->CreateSampler(desc, &default_sampler_);
        }
        return default_sampler_;
    }
    auto it = samplers_.find(sampler_desc);
    if (it != samplers_.end())
    {
        return it->second;
    }
    Diligent::RefCntAutoPtr<Diligent::ISampler> created;
    const Diligent::SamplerDesc desc = make_sampler_desc(sampler_desc);
    device_->CreateSampler(desc, &created);
    auto& stored = samplers_[sampler_desc];
    stored = std::move(created);
    return stored;
}

void ModernPipeline::draw_sky(Diligent::IDeviceContext* ctx, const asg::mat4& view_proj,
                              Diligent::ITextureView* sky_srv)
{
    if (ctx == nullptr || sky_srv == nullptr || sky_unavailable_)
    {
        return;
    }

    // ---------- 懒建（首帧一次）----------
    if (!sky_pso_)
    {
        // shader：**一阶段一文件**（两端同形态，理由见 sky_vs.hlsl 头注释），入口固定 "main"。
        // 走契约校验：天空盒有自己的 required 名单（Stage::sky_vertex / sky_pixel）。
        const ShaderLoadResult vs_loaded = load_shader(asg::Path("sky_vs.hlsl"),
                                                       shader_contract::Platform::modern,
                                                       shader_contract::Stage::sky_vertex);
        const ShaderLoadResult ps_loaded = load_shader(asg::Path("sky_ps.hlsl"),
                                                       shader_contract::Platform::modern,
                                                       shader_contract::Stage::sky_pixel);
        if (!vs_loaded.ok || !ps_loaded.ok)
        {
            asg::error("[modern] sky shader rejected: VS={} PS={}",
                       vs_loaded.ok ? std::string{"ok"} : vs_loaded.error,
                       ps_loaded.ok ? std::string{"ok"} : ps_loaded.error);
            sky_unavailable_ = true;
            return;
        }

        Diligent::ShaderCreateInfo vs_ci;
        vs_ci.SourceLanguage = Diligent::SHADER_SOURCE_LANGUAGE_HLSL;
        vs_ci.Desc.Name = "Modern sky VS";
        vs_ci.Desc.ShaderType = Diligent::SHADER_TYPE_VERTEX;
        // v7 `M7`：**GL 后端强制要求 combined sampler**（否则 DG 拒绝把 HLSL 转 GLSL：
    // `Combined texture samplers are required to convert HLSL source to GLSL`）。
    vs_ci.Desc.UseCombinedTextureSamplers = device_->GetDeviceInfo().IsGLDevice() ? Diligent::True : Diligent::False;
        vs_ci.Source = vs_loaded.source.c_str();
        apply_gl_macros(vs_ci, device_->GetDeviceInfo().IsGLDevice());
        vs_ci.EntryPoint = "main";
        Diligent::RefCntAutoPtr<Diligent::IShader> vs;
        device_->CreateShader(vs_ci, &vs);

        Diligent::ShaderCreateInfo ps_ci;
        ps_ci.SourceLanguage = Diligent::SHADER_SOURCE_LANGUAGE_HLSL;
        ps_ci.Desc.Name = "Modern sky PS";
        ps_ci.Desc.ShaderType = Diligent::SHADER_TYPE_PIXEL;
        ps_ci.Desc.UseCombinedTextureSamplers = device_->GetDeviceInfo().IsGLDevice() ? Diligent::True : Diligent::False;
        ps_ci.Source = ps_loaded.source.c_str();
        apply_gl_macros(ps_ci, device_->GetDeviceInfo().IsGLDevice());
        ps_ci.EntryPoint = "main";
        Diligent::RefCntAutoPtr<Diligent::IShader> ps;
        device_->CreateShader(ps_ci, &ps);

        if (!vs || !ps)
        {
            asg::error("[modern] sky CreateShader failed");
            sky_unavailable_ = true;
            return;
        }

        // v7 `M7`：**布局按设备分两套**。
        //   - GL：`k_sky_sampler` 不能当运行期变量（GL 后端忽略运行期采样器，
        //     `PipelineResourceSignatureGLImpl.cpp:148`）⇒ 走 immutable sampler；
        //   - 其它端：仍是运行期变量（它们本来就工作正常）。
        // ⚠️ 早前一版把 GL 的那套布局套给了所有后端 ⇒ 三端报
        //    "No resource is assigned to static shader variable 'g_sky_sampler'"。
        const bool sky_use_immutable = device_->GetDeviceInfo().IsGLDevice();

        const Diligent::ShaderResourceVariableDesc sky_vars_immutable[] = {
            {Diligent::SHADER_TYPE_VERTEX, shader_contract::k_sky_params,
             Diligent::SHADER_RESOURCE_VARIABLE_TYPE_DYNAMIC},
            {Diligent::SHADER_TYPE_PIXEL, shader_contract::k_sky_tex,
             Diligent::SHADER_RESOURCE_VARIABLE_TYPE_MUTABLE},
        };
        const Diligent::ShaderResourceVariableDesc sky_vars_runtime[] = {
            {Diligent::SHADER_TYPE_VERTEX, shader_contract::k_sky_params,
             Diligent::SHADER_RESOURCE_VARIABLE_TYPE_DYNAMIC},
            {Diligent::SHADER_TYPE_PIXEL, shader_contract::k_sky_tex,
             Diligent::SHADER_RESOURCE_VARIABLE_TYPE_MUTABLE},
            {Diligent::SHADER_TYPE_PIXEL, shader_contract::k_sky_sampler,
             Diligent::SHADER_RESOURCE_VARIABLE_TYPE_MUTABLE},
        };

        // linear + clamp（等距柱状 U 方向接缝靠 clamp 兜）。
        const Diligent::SamplerDesc sky_sampler_desc = default_sampler_desc();
        const Diligent::ImmutableSamplerDesc sky_immutable[] = {
            {Diligent::SHADER_TYPE_PIXEL, shader_contract::k_sky_tex, sky_sampler_desc},
        };

        Diligent::GraphicsPipelineStateCreateInfo pso_ci;
        pso_ci.PSODesc.Name = "Modern sky PSO";
        pso_ci.PSODesc.ResourceLayout.Variables =
            sky_use_immutable ? sky_vars_immutable : sky_vars_runtime;
        pso_ci.PSODesc.ResourceLayout.NumVariables =
            sky_use_immutable ? static_cast<Diligent::Uint32>(sizeof(sky_vars_immutable) /
                                                             sizeof(sky_vars_immutable[0]))
                              : static_cast<Diligent::Uint32>(sizeof(sky_vars_runtime) /
                                                             sizeof(sky_vars_runtime[0]));
        pso_ci.PSODesc.ResourceLayout.ImmutableSamplers = sky_immutable;
        pso_ci.PSODesc.ResourceLayout.NumImmutableSamplers =
            device_->GetDeviceInfo().IsGLDevice()
                ? static_cast<Diligent::Uint32>(sizeof(sky_immutable) / sizeof(sky_immutable[0]))
                : 0u;
        pso_ci.GraphicsPipeline.NumRenderTargets = 1;
        pso_ci.GraphicsPipeline.RTVFormats[0] = target_desc_.color_format;
        pso_ci.GraphicsPipeline.DSVFormat = target_desc_.depth_format;
        // v6 V6.4（MSAA）：同材质 PSO——采样数必须与所绑靶一致。
        pso_ci.GraphicsPipeline.SmplDesc.Count = static_cast<Diligent::Uint8>(target_desc_.sample_count);
        pso_ci.GraphicsPipeline.PrimitiveTopology = Diligent::PRIMITIVE_TOPOLOGY_TRIANGLE_LIST;
        // **关深度测试**：本遍在清屏后、物体前画，无需深度比较 ⇒ 也不碰反深度约定（无跨端差异源）。
        pso_ci.GraphicsPipeline.DepthStencilDesc.DepthEnable = Diligent::False;
        pso_ci.GraphicsPipeline.DepthStencilDesc.DepthWriteEnable = Diligent::False;
        // **不剔除**：全屏三角形在 NDC 的绕序无所谓，关掉可避免"两端绕序定义相反把它剔没"。
        pso_ci.GraphicsPipeline.RasterizerDesc.CullMode = Diligent::CULL_MODE_NONE;
        pso_ci.GraphicsPipeline.RasterizerDesc.FrontCounterClockwise = Diligent::True;
        // **无顶点输入**：三角形由 `SV_VertexID` 生成（见 sky_vs.hlsl）。
        pso_ci.GraphicsPipeline.InputLayout = Diligent::InputLayoutDesc{nullptr, 0};
        pso_ci.pVS = vs;
        pso_ci.pPS = ps;
        device_->CreateGraphicsPipelineState(pso_ci, &sky_pso_);
        if (!sky_pso_)
        {
            asg::error("[modern] sky CreateGraphicsPipelineState failed");
            sky_unavailable_ = true;
            return;
        }

        // SkyParams：帧粒度 DYNAMIC（与 MVP 同机制，每帧 Map DISCARD 重写）。
        Diligent::BufferDesc bd;
        bd.Name = "ModernSkyParams";
        bd.Size = static_cast<Diligent::Uint64>(k_sky_params_floats) * sizeof(float);
        bd.Usage = Diligent::USAGE_DYNAMIC;
        bd.BindFlags = Diligent::BIND_UNIFORM_BUFFER;
        bd.CPUAccessFlags = Diligent::CPU_ACCESS_WRITE;
        device_->CreateBuffer(bd, nullptr, &sky_params_buffer_);
        if (!sky_params_buffer_)
        {
            asg::error("[modern] sky CreateBuffer failed");
            sky_unavailable_ = true;
            return;
        }

        sky_pso_->CreateShaderResourceBinding(&sky_srb_, true);
        if (!sky_srb_)
        {
            asg::error("[modern] sky CreateShaderResourceBinding failed");
            sky_unavailable_ = true;
            return;
        }
        if (auto* params_var =
                sky_srb_->GetVariableByName(Diligent::SHADER_TYPE_VERTEX, shader_contract::k_sky_params))
        {
            params_var->Set(sky_params_buffer_);
        }
        if (auto* sky_sampler_var = sky_srb_->GetVariableByName(Diligent::SHADER_TYPE_PIXEL,
                                                                shader_contract::k_sky_sampler))
        {
            // linear + clamp（管线默认采样器，见 sampler_util.h）——等距柱状 U 方向的接缝靠 clamp 兜。
            sky_sampler_var->Set(sampler(nullptr));
        }
    }

    // 环境图换了 ⇒ `g_sky_tex` 要绑**新** SRV；DG 禁止给"已提交过"的 MUTABLE 变量改绑
    //（实测：换环境后第一次 `CommitShaderResources` 就断言 `VerifyResourceBinding`，
    // 文案是 "Non-null texture view ... already bound to mutable shader variable 'g_sky_tex'"）。
    // ⇒ 直接**重建 SRB**（一个全屏三角形，代价可忽略）。
    if (sky_srb_ && sky_srv_key_ != static_cast<const void*>(sky_srv))
    {
        sky_srb_.Release();
    }
    sky_srv_key_ = static_cast<const void*>(sky_srv);
    if (!sky_srb_)
    {
        sky_pso_->CreateShaderResourceBinding(&sky_srb_, true);
        if (!sky_srb_)
        {
            asg::error("[modern] sky CreateShaderResourceBinding failed (env switch)");
            sky_unavailable_ = true;
            return;
        }
        if (auto* params_var = sky_srb_->GetVariableByName(Diligent::SHADER_TYPE_VERTEX,
                                                           shader_contract::k_sky_params))
        {
            params_var->Set(sky_params_buffer_);
        }
        if (auto* sky_sampler_var = sky_srb_->GetVariableByName(Diligent::SHADER_TYPE_PIXEL,
                                                                shader_contract::k_sky_sampler))
        {
            sky_sampler_var->Set(sampler(nullptr));
        }
    }

    // ---------- 每帧：写逆矩阵 + 绑源图 + Draw(3) ----------
    {
        Diligent::MapHelper<float> mapped(ctx, sky_params_buffer_, Diligent::MAP_WRITE,
                                         Diligent::MAP_FLAG_DISCARD);
        if (mapped)
        {
            pack_sky_params(view_proj, mapped);
        }
    }
    if (auto* sky_tex_var =
            sky_srb_->GetVariableByName(Diligent::SHADER_TYPE_PIXEL, shader_contract::k_sky_tex))
    {
        sky_tex_var->Set(sky_srv);
    }

    ctx->SetPipelineState(sky_pso_);
    ctx->CommitShaderResources(sky_srb_, Diligent::RESOURCE_STATE_TRANSITION_MODE_TRANSITION);
    Diligent::DrawAttribs draw;
    draw.NumVertices = 3;
    ctx->Draw(draw);
}

Diligent::IShaderResourceBinding* ModernPipeline::material_srb(size_t path_index,
                                                              Diligent::IPipelineState* pso,
                                                              Diligent::ITextureView* base_srv,
                                                              Diligent::ITextureView* emissive_srv,
                                                              Diligent::ITextureView* mr_srv,
                                                              Diligent::ITextureView* occlusion_srv,
                                                              Diligent::ITextureView* normal_srv,
                                                              Diligent::ITextureView* clearcoat_srv,
                                                              Diligent::ITextureView* clearcoat_roughness_srv,
                                                              Diligent::ITextureView* specular_srv,
                                                              Diligent::ITextureView* specular_color_srv,
                                                              Diligent::ITextureView* clearcoat_normal_srv,
                                                              Diligent::ITextureView* ibl_irradiance_srv,
                                                              Diligent::ITextureView* ibl_prefiltered_srv,
                                                              Diligent::ITextureView* ibl_brdf_srv,
                                                              Diligent::ISampler* sampler,
                                                              Diligent::ISampler* ibl_sampler, Pass pass)
{
    if (pso == nullptr || path_index >= num_srbs_ || base_srv == nullptr || emissive_srv == nullptr ||
        mr_srv == nullptr || occlusion_srv == nullptr || normal_srv == nullptr ||
        clearcoat_srv == nullptr || clearcoat_roughness_srv == nullptr || specular_srv == nullptr ||
        specular_color_srv == nullptr || clearcoat_normal_srv == nullptr || sampler == nullptr)
    {
        return nullptr;
    }
    // key 含 pso：SRB 由 PSO 创建，不同 shader 的 PSO 不得共用同一 SRB（否则跨 PSO 错绑）。
    // 换环境（IBL 三张 SRV 变指针）⇒ **清空材质 SRB 缓存**，由本帧预热按新图重建。
    // 只允许在预热期做：录制期建 SRB 会触发 DG 的 `assert(pass == Prewarm)` /
    // `VerifyResourceBinding`（实测：换环境后第一次 commit 就断言）。
    if (pass == Pass::Prewarm)
    {
        const std::array<const void*, 3> current_ibl{ibl_irradiance_srv, ibl_prefiltered_srv,
                                                     ibl_brdf_srv};
        if (current_ibl != ibl_key_)
        {
            material_srbs_.clear();
            ibl_key_ = current_ibl;
        }
    }

    // key 含三张 IBL SRV（纵深防御：即使缓存未及时清空，也不会复用旧环境的 SRB）。
    const MaterialKey key{pso,            base_srv,          emissive_srv,   mr_srv,
                          occlusion_srv,  normal_srv,        clearcoat_srv,  clearcoat_roughness_srv,
                          specular_srv,   specular_color_srv, clearcoat_normal_srv, sampler,
                          ibl_irradiance_srv, ibl_prefiltered_srv, ibl_brdf_srv};
    // 录制期（worker 线程）只查缓存，不插入 —— 缓存写入集中在主线程预热阶段（见 ModernPath）。
    auto cached = material_srbs_.find(key);
    if (cached == material_srbs_.end())
    {
        if (pass == Pass::Record)
        {
            asg::error("[modern] material SRB not prewarmed (path {}); draw skipped", path_index);
            return nullptr;
        }
        cached = material_srbs_.emplace(key, std::vector<Diligent::RefCntAutoPtr<Diligent::IShaderResourceBinding>>{}).first;
    }
    auto& srb_list = cached->second;
    if (srb_list.size() < num_srbs_)
    {
        srb_list.resize(num_srbs_);
    }
    Diligent::RefCntAutoPtr<Diligent::IShaderResourceBinding>& srb = srb_list[path_index];
    if (!srb)
    {
        // v6 V6.3 M2 α：SRB 创建只允许发生在预热阶段。录制期走到这里意味着"预热漏了某个
        // (path, 材质)"—— 正是 `mt_upload.md` §15 说的漂移（此前只能靠上面那条运行期 error
        // 在**别的**分支发现，现在直接在**发生点**断言）。
        assert(pass == Pass::Prewarm);
        pso->CreateShaderResourceBinding(&srb, true);
        if (!srb)
        {
            return nullptr;
        }
        auto* mvp_var = srb->GetVariableByName(Diligent::SHADER_TYPE_VERTEX, shader_contract::k_scene_attribs);
        // 一次性诊断：统计"创建 SRB 时阴影资源是否已就位"。
        // 若这里出现 missing>0，说明那些材质的 SRB 永远拿不到阴影绑定（读到全 0）。
        if (std::getenv("ASG_SHADOW_DEBUG") != nullptr)
        {
            static int ready = 0;
            static int missing = 0;
            if (shadow_srv_ != nullptr)
            {
                if (++ready <= 2)
                {
                    asg::info("[shadow][dbg] srb#ready {}", ready);
                }
            }
            else if (++missing <= 2)
            {
                asg::info("[shadow][dbg] srb#MISSING {}", missing);
            }
        }

        // v7 阴影 `S3`：帧级资源（同一张图 + 同一个比较采样器，与材质无关 ⇒ 无需进 MaterialKey）。
    if (shadow_srv_ != nullptr)
    {
        if (auto* var = srb->GetVariableByName(Diligent::SHADER_TYPE_PIXEL, "g_shadow_map"))
        {
            var->Set(shadow_srv_);
        }
        if (auto* var = srb->GetVariableByName(Diligent::SHADER_TYPE_PIXEL, "g_shadow_map_sampler"))
        {
            var->Set(shadow_sampler_);
        }
        // 同一块 80B 缓冲按区间绑给两个 cbuffer：矩阵 [0,64) + 参数 [64,16)。
        // 这样 shader 侧每个 cbuffer 只含一种对齐单位，避免打包歧义（实测 80B 混排读取不符）。
        if (auto* var = srb->GetVariableByName(Diligent::SHADER_TYPE_PIXEL, "AsgShadowMatrix"))
        {
            var->Set(shadow_matrix_);
        }
        if (auto* var = srb->GetVariableByName(Diligent::SHADER_TYPE_PIXEL, "AsgShadowParams"))
        {
            var->Set(shadow_params_);
        }
        // v7 `V7.10` 色调映射参数（同一块 16B 缓冲，帧级 `UpdateBuffer` 更新 ⇒ 绑一次即可）。
        if (auto* var = srb->GetVariableByName(Diligent::SHADER_TYPE_PIXEL, "AsgToneMap"))
        {
            var->Set(tonemap_buffer_);
        }

    }

    auto* light_var = srb->GetVariableByName(Diligent::SHADER_TYPE_PIXEL, shader_contract::k_light_params);
        auto* light_array_var =
            srb->GetVariableByName(Diligent::SHADER_TYPE_PIXEL, shader_contract::k_light_array);
        auto* draw_var = srb->GetVariableByName(Diligent::SHADER_TYPE_VERTEX, shader_contract::k_draw_item);
        auto* base_tex_var = srb->GetVariableByName(Diligent::SHADER_TYPE_PIXEL, shader_contract::k_base_tex);
        auto* emissive_tex_var =
            srb->GetVariableByName(Diligent::SHADER_TYPE_PIXEL, shader_contract::k_emissive_tex);
        auto* base_sampler_var =
            srb->GetVariableByName(Diligent::SHADER_TYPE_PIXEL, shader_contract::k_base_sampler);
        auto* emissive_sampler_var =
            srb->GetVariableByName(Diligent::SHADER_TYPE_PIXEL, shader_contract::k_emissive_sampler);
        auto* mr_tex_var = srb->GetVariableByName(Diligent::SHADER_TYPE_PIXEL, shader_contract::k_mr_tex);
        auto* mr_sampler_var =
            srb->GetVariableByName(Diligent::SHADER_TYPE_PIXEL, shader_contract::k_mr_sampler);
        // v6 批次 3 步 1：遮蔽贴图（同 per-material 纹理，**容忍缺失**）。
        auto* occlusion_tex_var =
            srb->GetVariableByName(Diligent::SHADER_TYPE_PIXEL, shader_contract::k_occlusion_tex);
        auto* occlusion_sampler_var =
            srb->GetVariableByName(Diligent::SHADER_TYPE_PIXEL, shader_contract::k_occlusion_sampler);
        // v6 批次 3 步 2：法线贴图（同 per-material 纹理，**容忍缺失**）。
        auto* normal_tex_var =
            srb->GetVariableByName(Diligent::SHADER_TYPE_PIXEL, shader_contract::k_normal_tex);
        auto* normal_sampler_var =
            srb->GetVariableByName(Diligent::SHADER_TYPE_PIXEL, shader_contract::k_normal_sampler);
        // v8 ②c：清漆层强度贴图（同 per-material 纹理，**容忍缺失**）。
        auto* clearcoat_tex_var =
            srb->GetVariableByName(Diligent::SHADER_TYPE_PIXEL, shader_contract::k_clearcoat_tex);
        auto* clearcoat_sampler_var =
            srb->GetVariableByName(Diligent::SHADER_TYPE_PIXEL, shader_contract::k_clearcoat_sampler);
        // v8 ②c-2：清漆层粗糙度贴图（同 per-material，**容忍缺失**）。
        auto* clearcoat_roughness_tex_var = srb->GetVariableByName(
            Diligent::SHADER_TYPE_PIXEL, shader_contract::k_clearcoat_roughness_tex);
        auto* clearcoat_roughness_sampler_var = srb->GetVariableByName(
            Diligent::SHADER_TYPE_PIXEL, shader_contract::k_clearcoat_roughness_sampler);
        // v8 ②c-3：specular 强度贴图（**容忍缺失**）。
        auto* specular_tex_var =
            srb->GetVariableByName(Diligent::SHADER_TYPE_PIXEL, shader_contract::k_specular_tex);
        auto* specular_sampler_var =
            srb->GetVariableByName(Diligent::SHADER_TYPE_PIXEL, shader_contract::k_specular_sampler);
        // v8 ②c-4：specular 颜色贴图（**容忍缺失**）。
        auto* specular_color_tex_var =
            srb->GetVariableByName(Diligent::SHADER_TYPE_PIXEL, shader_contract::k_specular_color_tex);
        auto* specular_color_sampler_var = srb->GetVariableByName(
            Diligent::SHADER_TYPE_PIXEL, shader_contract::k_specular_color_sampler);
        // v8 ②c-5：清漆层独立法线贴图（**容忍缺失**）。
        auto* clearcoat_normal_tex_var =
            srb->GetVariableByName(Diligent::SHADER_TYPE_PIXEL, shader_contract::k_clearcoat_normal_tex);
        auto* clearcoat_normal_sampler_var = srb->GetVariableByName(
            Diligent::SHADER_TYPE_PIXEL, shader_contract::k_clearcoat_normal_sampler);
        // v5 G3：IBL 三张全局图 + 各自采样器（同样**容忍缺失**：T2 用户 PS 不声明它们）。
        auto* ibl_irradiance_var =
            srb->GetVariableByName(Diligent::SHADER_TYPE_PIXEL, shader_contract::k_ibl_irradiance);
        auto* ibl_prefiltered_var =
            srb->GetVariableByName(Diligent::SHADER_TYPE_PIXEL, shader_contract::k_ibl_prefiltered);
        auto* ibl_brdf_var = srb->GetVariableByName(Diligent::SHADER_TYPE_PIXEL, shader_contract::k_ibl_brdf);
        auto* ibl_irradiance_sampler_var =
            srb->GetVariableByName(Diligent::SHADER_TYPE_PIXEL, shader_contract::k_ibl_irradiance_sampler);
        auto* ibl_prefiltered_sampler_var =
            srb->GetVariableByName(Diligent::SHADER_TYPE_PIXEL, shader_contract::k_ibl_prefiltered_sampler);
        auto* ibl_brdf_sampler_var =
            srb->GetVariableByName(Diligent::SHADER_TYPE_PIXEL, shader_contract::k_ibl_brdf_sampler);
        // 核心变量必须存在（缺任一项说明 PSO/shader 不匹配，属真错误）。
        if (mvp_var == nullptr || light_var == nullptr || draw_var == nullptr)
        {
            asg::error("[modern] material SRB core variable lookup failed ({} / {} / {})",
                       shader_contract::k_scene_attribs, shader_contract::k_light_params,
                       shader_contract::k_draw_item);
            srb.Release();
            return nullptr;
        }
        mvp_var->Set(mvp_buffer_);
        light_var->Set(light_buffer_);
        // 多灯数组：用户 PS 未声明 / 未使用它时反射中不存在 → 跳过（同纹理变量的容忍策略）。
        if (light_array_var != nullptr)
        {
            light_array_var->Set(light_array_buffer_);
        }
        // DrawItem：绑定本路径的**单槽窗口视图**（之后每 draw 只 SetBufferOffset 叠槽偏移）。
        // SRV 变量绑视图（不是 IBuffer），理由见 `set_draw_item_offset` 的同款注释。
        // ⚠️ 不能绑整块默认视图：DG Debug 的 `VerifyDynamicBufferOffset` 会因
        //    `offset + 131072 > 131072` 断言（见 `slot_window_view` 的注释）。
        auto* srv0 = slot_window_view(path_index, 0);
        if (srv0 == nullptr)
        {
            srv0 = draw_item_blocks_[path_index][0]->GetDefaultView(Diligent::BUFFER_VIEW_SHADER_RESOURCE);
        }
        if (srv0 != nullptr)
        {
            draw_var->Set(srv0);
        }
        // 纹理 / 采样器：**容忍缺失**。契约要求用户 PS 声明这 6 个名字（校验器按名检查），
        // 但 shader 里未实际使用的资源会被编译器剔除 → 反射中不存在 → GetVariableByName 返回 null。
        // 此时跳过绑定即可（shader 也没用它，不影响输出）；一律判失败会让"声明但不用"的用户 shader
        // 被静默跳过整批 draw。
        if (base_tex_var != nullptr)
        {
            base_tex_var->Set(base_srv);
        }
        if (emissive_tex_var != nullptr)
        {
            emissive_tex_var->Set(emissive_srv);
        }
        if (base_sampler_var != nullptr)
        {
            base_sampler_var->Set(sampler);
        }
        if (emissive_sampler_var != nullptr)
        {
            emissive_sampler_var->Set(sampler);
        }
        if (mr_tex_var != nullptr)
        {
            mr_tex_var->Set(mr_srv);
        }
        if (mr_sampler_var != nullptr)
        {
            mr_sampler_var->Set(sampler);
        }
        // v6 批次 3 步 1：遮蔽贴图 + 采样器（共用材质的 per-material 采样器，与 base / emissive / MR 同）。
        if (occlusion_tex_var != nullptr)
        {
            occlusion_tex_var->Set(occlusion_srv);
        }
        if (occlusion_sampler_var != nullptr)
        {
            occlusion_sampler_var->Set(sampler);
        }
        // v6 批次 3 步 2：法线贴图 + 采样器（同 per-material，与 base / emissive / MR / 遮蔽同款）。
        if (normal_tex_var != nullptr)
        {
            normal_tex_var->Set(normal_srv);
        }
        if (normal_sampler_var != nullptr)
        {
            normal_sampler_var->Set(sampler);
        }
        // v8 ②c：清漆层强度贴图 + 采样器（同 per-material，与 base / emissive / MR / 遮蔽 / 法线同款）。
        if (clearcoat_tex_var != nullptr)
        {
            clearcoat_tex_var->Set(clearcoat_srv);
        }
        if (clearcoat_sampler_var != nullptr)
        {
            clearcoat_sampler_var->Set(sampler);
        }
        // v8 ②c-2：清漆层粗糙度贴图 + 采样器。
        if (clearcoat_roughness_tex_var != nullptr)
        {
            clearcoat_roughness_tex_var->Set(clearcoat_roughness_srv);
        }
        if (clearcoat_roughness_sampler_var != nullptr)
        {
            clearcoat_roughness_sampler_var->Set(sampler);
        }
        // v8 ②c-3：specular 强度贴图 + 采样器。
        if (specular_tex_var != nullptr)
        {
            specular_tex_var->Set(specular_srv);
        }
        if (specular_sampler_var != nullptr)
        {
            specular_sampler_var->Set(sampler);
        }
        // v8 ②c-4：specular 颜色贴图 + 采样器。
        if (specular_color_tex_var != nullptr)
        {
            specular_color_tex_var->Set(specular_color_srv);
        }
        if (specular_color_sampler_var != nullptr)
        {
            specular_color_sampler_var->Set(sampler);
        }
        // v8 ②c-5：清漆层独立法线贴图 + 采样器。
        if (clearcoat_normal_tex_var != nullptr)
        {
            clearcoat_normal_tex_var->Set(clearcoat_normal_srv);
        }
        if (clearcoat_normal_sampler_var != nullptr)
        {
            clearcoat_normal_sampler_var->Set(sampler);
        }
        // v5 G3：IBL 三张全局图 + 采样器（三个采样器变量绑**同一个** ibl_sampler 对象——同一
        // clamp/linear desc，无需 3 个实例）。整帧不变，故 SRB 建好即长期有效。
        if (ibl_irradiance_var != nullptr)
        {
            ibl_irradiance_var->Set(ibl_irradiance_srv);
        }
        if (ibl_prefiltered_var != nullptr)
        {
            ibl_prefiltered_var->Set(ibl_prefiltered_srv);
        }
        if (ibl_brdf_var != nullptr)
        {
            ibl_brdf_var->Set(ibl_brdf_srv);
        }
        if (ibl_irradiance_sampler_var != nullptr)
        {
            ibl_irradiance_sampler_var->Set(ibl_sampler);
        }
        if (ibl_prefiltered_sampler_var != nullptr)
        {
            ibl_prefiltered_sampler_var->Set(ibl_sampler);
        }
        if (ibl_brdf_sampler_var != nullptr)
        {
            ibl_brdf_sampler_var->Set(ibl_sampler);
        }
    }
    return srb;
}

Diligent::RefCntAutoPtr<Diligent::IBuffer> ModernPipeline::create_slot_block(const char* name)
{
    // 块大小 = 每块槽数 × 槽大小（当前 256 × 288 B = 72 KB）—— **SSBO 无 64 KB 上限**
    //（v8 起 DrawItem 是 `StructuredBuffer`），块大小可随槽大小自由变化。
    // ⚠️ `USAGE_DEFAULT` + `UpdateBuffer`：`USAGE_DYNAMIC` + `Map(DISCARD)` 会换新分配，而 SRV
    //    视图仍指旧地址 ⇒ shader 读到全 0（实测全黑，见 `backlog.md` 2026-11-23 条）。
    Diligent::BufferDesc block_desc;
    block_desc.Name = name;
    block_desc.Size = static_cast<Diligent::Uint64>(k_draw_item_slots_per_block) * k_draw_item_slot_size;
    // ⚠️ 必须 `USAGE_DEFAULT`：`USAGE_DYNAMIC` 的 `Map(DISCARD)` 会换新分配，而 SRV 视图仍
    // 指向旧位置 ⇒ shader 读到全 0（实测：模型画出来但 base_color / normal 全 0 ⇒ 全黑）。
    block_desc.Usage = Diligent::USAGE_DEFAULT;
    block_desc.BindFlags = Diligent::BIND_SHADER_RESOURCE;
    block_desc.Mode = Diligent::BUFFER_MODE_STRUCTURED;
    block_desc.ElementByteStride = k_draw_item_slot_size;
    Diligent::RefCntAutoPtr<Diligent::IBuffer> block;
    device_->CreateBuffer(block_desc, nullptr, &block);
    return block;
}

// 单槽窗口视图：只暴露**一个槽**（512 B）的范围。
//
// 存在的唯一理由：DG 的 `VerifyDynamicBufferOffset`（Debug 构建启用）要求
// `dynamic_offset + viewRange <= bufferSize`。绑整块默认视图（131072 B）后每 draw 叠
// `SetBufferOffset(slot * 512)` ⇒ 第一次非零偏移就断言（2026-12-07 实测，四端 Debug 全崩）。
// 窗口视图把 `viewRange` 压到 512 ⇒ 最大偏移 130560 仍合法，且**保留**了"逐 draw 只改 offset"
// 的低开销写法（无需像 WebGPU 那样每槽一个视图）。
Diligent::IBufferView* ModernPipeline::slot_window_view(size_t path_index, size_t block_index)
{
    if (path_index >= draw_item_window_views_.size() ||
        block_index >= draw_item_window_views_[path_index].size())
    {
        return nullptr;
    }
    auto& cached = draw_item_window_views_[path_index][block_index];
    if (!cached)
    {
        Diligent::IBuffer* block = draw_item_blocks_[path_index][block_index];
        if (block == nullptr)
        {
            return nullptr;
        }
        Diligent::BufferViewDesc view_desc;
        view_desc.ViewType = Diligent::BUFFER_VIEW_SHADER_RESOURCE;
        view_desc.ByteOffset = 0;
        view_desc.ByteWidth = static_cast<Diligent::Uint64>(k_draw_item_slot_size);
        block->CreateView(view_desc, &cached);
    }
    return cached;
}

bool ModernPipeline::ensure_slot_blocks(size_t blocks)
{
    if (blocks < 1)
    {
        blocks = 1;
    }
    if (blocks > k_draw_item_max_blocks)
    {
        // 上限保护：调用方按 slot_capacity() 报错并截断 draw 数，这里只保证不越界。
        blocks = k_draw_item_max_blocks;
    }
    if (draw_item_blocks_.size() != num_srbs_)
    {
        asg::error("[modern] ensure_slot_blocks called before create()");
        return false;
    }
    for (size_t path = 0; path < num_srbs_; ++path)
    {
        auto& path_blocks = draw_item_blocks_[path];
        while (path_blocks.size() < blocks)
        {
            auto block = create_slot_block("ModernDrawItemSlots");
            if (!block)
            {
                asg::error("[modern] CreateBuffer(DrawItem slot block {}) failed (path {})", path_blocks.size(),
                           path);
                return false;
            }
            path_blocks.push_back(std::move(block));
            // 两个视图缓存都与块一一对应（内容按需填充）。
            draw_item_slot_views_[path].emplace_back();
            draw_item_window_views_[path].emplace_back();
        }
    }
    return true;
}

void ModernPipeline::begin_frame_slot_binding()
{
    for (auto& memo : slot_binding_memo_)
    {
        memo.clear();
    }
}

size_t ModernPipeline::write_slot_block(Diligent::IDeviceContext* ctx, size_t path_index, size_t block_index,
                                        const std::vector<DrawItemData>& items)
{
    if (ctx == nullptr || path_index >= num_srbs_ || items.empty())
    {
        return 0;
    }
    if (block_index >= draw_item_blocks_[path_index].size())
    {
        asg::error("[modern] slot block {} not prepared (path {}) — call ensure_slot_blocks first",
                   block_index, path_index);
        return 0;
    }
    const size_t count = std::min<size_t>(items.size(), k_draw_item_slots_per_block);

    // `USAGE_DEFAULT` ⇒ CPU 侧组装 + `UpdateBuffer`（原地写，SRV 视图始终有效）。
    std::vector<std::uint8_t> staging(count * k_draw_item_slot_size, 0);
    for (size_t slot = 0; slot < count; ++slot)
    {
        float payload[k_draw_item_payload_size / sizeof(float)] = {};
        pack_draw_item(items[slot], payload);
        std::memcpy(staging.data() + slot * k_draw_item_slot_size, payload, sizeof(payload));
    }
    ctx->UpdateBuffer(draw_item_blocks_[path_index][block_index], 0,
                      static_cast<Diligent::Uint64>(staging.size()), staging.data(),
                      RESOURCE_STATE_TRANSITION_MODE_TRANSITION);
    return count;
}

void ModernPipeline::set_draw_item_offset(Diligent::IShaderResourceBinding* srb, size_t path_index,
                                          size_t block_index, size_t slot)
{
    if (srb == nullptr || path_index >= num_srbs_ || slot >= k_draw_item_slots_per_block ||
        slot_binding_memo_.size() != num_srbs_)
    {
        return;
    }
    if (block_index >= draw_item_blocks_[path_index].size())
    {
        return;
    }
    auto* draw_var = srb->GetVariableByName(Diligent::SHADER_TYPE_VERTEX, shader_contract::k_draw_item);
    if (draw_var == nullptr)
    {
        return;
    }
    // 绑定备忘：避免逐 draw 重复 `Set(view)`（重复 Set 会让 DG 无法复用已提交的绑定，实测 CPU 约翻倍）
    // ⇒ 按「本帧该 SRB 是否已绑过这个块」只在首次（或换块）时刷新。
    // v8 起槽缓冲用 `UpdateBuffer` 原地写（不再 Map 换分配），因此**不需要**"每帧必须重绑"。
    auto& memo_map = slot_binding_memo_[path_index];
    auto memo = memo_map.find(srb);
    const bool already_bound = (memo != memo_map.end()) && (memo->second == block_index);
    if (!already_bound)
    {
        if (memo != memo_map.end())
        {
            memo->second = block_index;
        }
        else
        {
            memo_map.emplace(srb, block_index);
        }
        // DrawItem 是 DYNAMIC 变量 → 允许逐 draw 改绑定，不需重建 SRB（下一次 Commit 生效）。
        Diligent::IBuffer* block = draw_item_blocks_[path_index][block_index];
        // ⚠️ **SRV 变量必须绑 `IBufferView*`，不能绑 `IBuffer*`**（2026-11-24 实测踩坑）：
        //    Release 下 DG 不做类型校验，会把错误描述符静默塞入 ⇒ shader 读到全 0
        //   （现象：模型位置对、但 base_color / normal 全 0 ⇒ 全黑）。Dev 构建才会报
        //    "structured or raw buffer view is expected"。
        // ⚠️ 绑**单槽窗口视图**（512 B）而不是整块默认视图：否则 Debug 下
        //    `VerifyDynamicBufferOffset` 会因 `offset + 131072 > 131072` 断言（2026-12-07 实测）。
        Diligent::IBufferView* srv = slot_window_view(path_index, block_index);
        if (srv == nullptr && block != nullptr)
        {
            srv = block->GetDefaultView(Diligent::BUFFER_VIEW_SHADER_RESOURCE);
        }
        if (srv != nullptr)
        {
            draw_var->Set(srv);
        }
    }
    // 块内定位到本 draw 的槽。
    //
    // ⚠️ **WebGPU 不能走 `SetBufferOffset`**（2026-12-01 实测）：Dawn 硬校验
    //    `dynamicOffset + bindingSize <= bufferSize`，而当时绑的是**整块** bindingSize
    //    ⇒ 任何 offset > 0 都判越界：
    //      `Dynamic Offset[3] (512) is out of bounds of [Buffer "...Slots"] with a size of 131072`
    //    ⇒ `[Invalid CommandBuffer]` ⇒ **画面全黑**。
    //    该端因此改为**每槽一个 `k_draw_item_slot_size` 的子视图**（懒创建，缓存复用），
    //    逐 draw `Set(view)` + `SetBufferOffset(0)`。
    //    ⚠️ 2026-12-07 更正：原先这里写的「D3D12 / VK / GL 无此校验」是 **Release 下的观察**
    //    —— DG 的 `VerifyDynamicBufferOffset` 在 Debug 库中四端**都**生效；现其余三端改绑
    //    `slot_window_view`（512 B 窗口，仍走低开销偏移写法）后 Debug 亦合法。
    if (is_webgpu_)
    {
        Diligent::IBuffer* block = draw_item_blocks_[path_index][block_index];
        auto& per_block = draw_item_slot_views_[path_index][block_index];
        if (per_block.size() < k_draw_item_slots_per_block)
        {
            per_block.resize(k_draw_item_slots_per_block);
        }
        auto& view = per_block[slot];
        if (!view)
        {
            Diligent::BufferViewDesc view_desc;
            view_desc.ViewType = Diligent::BUFFER_VIEW_SHADER_RESOURCE;
            view_desc.ByteOffset = static_cast<Diligent::Uint64>(slot) * k_draw_item_slot_size;
            view_desc.ByteWidth = k_draw_item_slot_size;
            block->CreateView(view_desc, &view);
        }
        if (view)
        {
            draw_var->Set(view);
        }
        draw_var->SetBufferOffset(0);
    }
    else
    {
        // 改变 offset 不需要重新 Commit SRB（见 DG ShaderResourceVariable 文档）。
        draw_var->SetBufferOffset(static_cast<Diligent::Uint32>(slot * k_draw_item_slot_size));
    }
}

void ModernPipeline::update_tonemap(Diligent::IDeviceContext* context, std::uint32_t op,
                                    float exposure, float white_point)
{
    if (context == nullptr || tonemap_buffer_ == nullptr)
    {
        return;
    }
    const float values[4] = {static_cast<float>(op), exposure, white_point, 0.0f};
    context->UpdateBuffer(tonemap_buffer_, 0, sizeof(values), values,
                          Diligent::RESOURCE_STATE_TRANSITION_MODE_TRANSITION);
}

void ModernPipeline::set_shadow_resources(Diligent::ITextureView* srv, Diligent::ISampler* sampler,
                                          Diligent::IBuffer* matrix, Diligent::IBuffer* params)
{
    // 只记录指针：真正绑定发生在**之后新建的**材质 SRB 上（见 `material_srb`）。
    // ⇒ 必须在建任何 SRB 之前调用（`ModernPath::create()` 时机即可）。
    shadow_srv_ = srv;
    shadow_sampler_ = sampler;
    shadow_matrix_ = matrix;
    shadow_params_ = params;
}

} // namespace backend
} // namespace asg
