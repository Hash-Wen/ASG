// ScenePipeline 实现：统一纹理管线 PSO/SRB/MVP（见 scene_pipeline.h）。

#include "scene_pipeline.h"

#include "sky_params.h" // v5 G3：天空盒参数布局真源（pack_sky_params / k_sky_params_floats）

#include "Graphics/GraphicsTools/interface/MapHelper.hpp" // v5 G3：draw_sky 写 SkyParams

#include <asg/io/logger.h>
#include <asg/io/path.h>

#include "shader_contract.h"
#include "shader_loader.h"

#include <algorithm>
#include <cassert>
#include <cstdio>
#include <string>

#include "light_array.h"
#include "sampler_util.h" // to_dg_address：材质阵列的寻址模式映射（v5 G3 收尾）
#include "Graphics/GraphicsEngine/interface/Buffer.h"
#include "Graphics/GraphicsEngine/interface/InputLayout.h"
#include "Graphics/GraphicsEngine/interface/PipelineState.h"
#include "Graphics/GraphicsEngine/interface/RenderDevice.h"
#include "Graphics/GraphicsEngine/interface/Shader.h"
#include "Graphics/GraphicsEngine/interface/ShaderResourceBinding.h"
#include "Graphics/GraphicsEngine/interface/SwapChain.h"
#include "Graphics/GraphicsEngine/interface/TextureView.h"

namespace asg
{
namespace backend
{

namespace
{

// GL 材质阵列（base / emissive / mr / occlusion / normal）的 immutable sampler 表 —— **按寻址模式各一套**
// + IBL 三张（恒 clamp）。
//
// 为什么寻址模式必须成为 PSO 维度（2026-09-15 定位，完整推导见 material_util.h::address_mode）：
//   材质携带 `asg::Sampler`（assimp 桥"只要材质有 base color 贴图"就挂一个**默认** Sampler，
//   而默认寻址 = Repeat，见 state/sampler.h）；现代端按 draw 绑材质采样器，而 **DG GL 的 combined
//   模式只能把采样器烤进 PSO、不按 draw 重放** ⇒ 拿 CLAMP 顶替 Repeat 会把 UV 超出 [0,1] 的材质
//   采成"边沿那一个纹素"：**female02 头发（UV 达 110）整片发黑的实证根因**，而门禁用例的 UV 全在
//   [0,1] 内（CLAMP ≡ REPEAT）⇒ 该不一致在门禁里结构性不可见。
//
// IBL 三张**不参与本维度**：cube/LUT 必须 clamp —— 材质可能是 repeat，复用材质采样器会让环境
//   边缘出现接缝（同 modern_path.h 的 ibl_sampler_ 注释）。
//
// **static 生命周期**：PSO 模板持有指向本表某一行的指针（见 create()），故整表须活到管线销毁。
class PsoSamplerTables
{
public:
    static constexpr unsigned k_material_arrays = 5; // base / emissive / mr / occlusion / normal
    static constexpr unsigned k_ibl_images = 3;      // irradiance / prefiltered / brdf
    static constexpr unsigned k_per_row = k_material_arrays + k_ibl_images;

    // rows[寻址模式下标][每行 k_per_row 条]；下标顺序见 pso_address_variant()。
    Diligent::ImmutableSamplerDesc rows[k_pso_address_variants][k_per_row];

    PsoSamplerTables()
    {
        const char* const material_names[k_material_arrays] = {shader_contract::k_gl_base_tex_array,
                                                               shader_contract::k_emissive_tex,
                                                               shader_contract::k_mr_tex,
                                                               shader_contract::k_occlusion_tex,
                                                               shader_contract::k_normal_tex};
        const char* const ibl_names[k_ibl_images] = {shader_contract::k_ibl_irradiance,
                                                     shader_contract::k_ibl_prefiltered,
                                                     shader_contract::k_ibl_brdf};
        const auto make_desc = [](asg::AddressMode mode) {
            Diligent::SamplerDesc desc;
            desc.MinFilter = Diligent::FILTER_TYPE_LINEAR;
            desc.MagFilter = Diligent::FILTER_TYPE_LINEAR;
            desc.MipFilter = Diligent::FILTER_TYPE_LINEAR;
            desc.AddressU = to_dg_address(mode);
            desc.AddressV = to_dg_address(mode);
            desc.AddressW = to_dg_address(mode);
            return desc;
        };
        const asg::AddressMode modes[k_pso_address_variants] = {asg::AddressMode::ClampToEdge,
                                                                asg::AddressMode::Repeat,
                                                                asg::AddressMode::MirrorRepeat};
        for (unsigned m = 0; m < k_pso_address_variants; ++m)
        {
            const Diligent::SamplerDesc material_desc = make_desc(modes[m]);
            const Diligent::SamplerDesc ibl_desc = make_desc(asg::AddressMode::ClampToEdge);
            unsigned slot = 0;
            for (const char* name : material_names)
            {
                rows[m][slot++] =
                    Diligent::ImmutableSamplerDesc{Diligent::SHADER_TYPE_PIXEL, name, material_desc};
            }
            for (const char* name : ibl_names)
            {
                rows[m][slot++] =
                    Diligent::ImmutableSamplerDesc{Diligent::SHADER_TYPE_PIXEL, name, ibl_desc};
            }
        }
    }
};

} // namespace

ScenePipeline::ScenePipeline(Diligent::IRenderDevice* device, const RenderTargetDesc& target_desc,
                             size_t num_srbs) :
    device_(device),
    target_desc_(target_desc),
    num_srbs_(std::max<size_t>(num_srbs, 1))
{
    srbs_.reserve(num_srbs_);
}

ScenePipeline::~ScenePipeline() = default;

Diligent::IShaderResourceBinding* ScenePipeline::srb(size_t path_index, asg::AddressMode address,
                                                    Diligent::IPipelineState* pso) const noexcept
{
    // T1 的 PSO 各持一套自己的 SRB（签名与主 PSO 不同，见头文件说明）；命中即用它。
    if (pso != nullptr)
    {
        // v7 `M2`：实例化 PSO 也有专属 SRB（签名多 `g_instances`）⇒ 优先命中。
        if (const auto instanced = instanced_srbs_.find(pso); instanced != instanced_srbs_.end())
        {
            return path_index < instanced->second.size() ? instanced->second[path_index] : nullptr;
        }
        const auto it = t1_srbs_.find(pso);
        if (it != t1_srbs_.end())
        {
            return (path_index < it->second.size()) ? it->second[path_index] : nullptr;
        }
    }
    const size_t index = path_index * k_pso_address_variants + pso_address_variant(address);
    return (index < srbs_.size()) ? srbs_[index] : nullptr;
}

bool ScenePipeline::create()
{
    // 幂等保护：仅当所有关键资源都创建成功才直接返回。若中途失败（pso 已建但
    // mvp_buffer 缺失），必须释放全部资源重试，否则幂等保护会因 pso 非空直接
    // return，导致 draw 用空指针崩溃或无法绘制。
    if (pso_[0][0][0] && pso_[1][0][0] && mvp_buffer_)
    {
        return true;
    }
    for (auto& cull_row : pso_)
    {
        for (auto& address_row : cull_row)
        {
            for (auto& entry : address_row)
            {
                entry.Release();
            }
        }
    }
    mvp_buffer_.Release();
    srbs_.clear();
    // 实例化档（v6 V6.5 步 3）的资源：与上面同款"中途失败必须全释放重试"的理由
    //（惰性创建的 PSO 依赖本函数装配的模板 ⇒ 模板重建时旧 PSO 必须丢）。
    instanced_psos_.clear();

    // GL 兼容变体：从 shaders/record_vs_gl.hlsl 读入（与现代变体分文件——现代端为
    // record.hlsl **单文件双入口**；DG 的 HLSL→GLSL 转换对条件编译的双 main 源不稳定，
    // 故 GL 端保持两文件，切分职责在 asg 一侧）。
    // v4 F.4：经 load_shader 加载——GL 平台会把 `asg_psinput.hlsli` 重定向为 GL 实现
    // （成员名相同、语义索引保持现状），并做契约校验。
    const ShaderLoadResult vs_loaded = load_shader(asg::Path("record_vs_gl.hlsl"),
                                                   shader_contract::Platform::gl,
                                                   shader_contract::Stage::vertex);
    if (!vs_loaded.ok)
    {
        asg::error("[record] load record_vs_gl.hlsl failed: {}", vs_loaded.error);
        return false;
    }
    const std::string& vs_source = vs_loaded.source;
    Diligent::ShaderCreateInfo vs_ci;
    vs_ci.SourceLanguage = Diligent::SHADER_SOURCE_LANGUAGE_HLSL;
    vs_ci.Desc.Name = "RecordTraversal VS";
    vs_ci.Desc.ShaderType = Diligent::SHADER_TYPE_VERTEX;
    vs_ci.Desc.UseCombinedTextureSamplers = Diligent::True; // combined sampler（GL 后端要求）
    vs_ci.Source = vs_source.c_str();
    vs_ci.EntryPoint = "main";
    Diligent::RefCntAutoPtr<Diligent::IShader> vs;
    device_->CreateShader(vs_ci, &vs);
    if (!vs)
    {
        asg::error("[record] CreateShader(VS) failed");
        return false;
    }

    // 像素着色器：**两份变体**（2026-09-15；GL 端没有可用的 PSO 级剔除，剔除必须做在 shader 层）——
    //   `record_ps_gl.hlsl`      = 双面（不剔除）；
    //   （曾另有 `record_ps_gl_cull.hlsl` = 单面"`discard` 背面"变体，已于 v7 `C30` **删除**：
//     剔除由 `RasterizerDesc.CullMode` 承担，GL 后端会应用它。）
    // 变体选择复用**已有的** PSO 变体维度（`pso_[剔除][阵列寻址]`）⇒ **不新增数据通道/缓存键**。
    // 用同一份 desc 建两个 shader（一处改、两处同步，避免"改了不报错"的复制粘贴型偏差）。
    auto create_ps = [this](const char* file, Diligent::RefCntAutoPtr<Diligent::IShader>& out) -> bool {
        const ShaderLoadResult loaded =
            load_shader(asg::Path(file), shader_contract::Platform::gl, shader_contract::Stage::pixel);
        if (!loaded.ok)
        {
            asg::error("[record] load {} failed: {}", file, loaded.error);
            return false;
        }
        Diligent::ShaderCreateInfo ci;
        ci.SourceLanguage = Diligent::SHADER_SOURCE_LANGUAGE_HLSL;
        ci.Desc.Name = file;
        ci.Desc.ShaderType = Diligent::SHADER_TYPE_PIXEL;
        ci.Desc.UseCombinedTextureSamplers = Diligent::True;
        ci.Source = loaded.source.c_str();
        ci.EntryPoint = "main";
        device_->CreateShader(ci, &out);
        if (!out)
        {
            asg::error("[record] CreateShader(PS) failed: {}", file);
            return false;
        }
        return true;
    };
    // 实例化变体 VS（v6 `V6.5` 步 3）：同一加载路径与契约档（GL VS 只要求 `SceneAttribs`、
    // 禁 `DrawItem` —— 本文件同样满足）。顶点为**局部**坐标 + 三个逐实例率矩阵槽，为什么
    // 只能走"整槽矩阵"见该文件头注释。
    // v7 `M2`：实例化 VS 换成 **SSBO 版**（逐实例矩阵从 `StructuredBuffer g_instances` 读）。
    const ShaderLoadResult vs_instanced_loaded = load_shader(asg::Path("record_vs_gl_instanced_ssbo.hlsl"),
                                                             shader_contract::Platform::gl,
                                                             shader_contract::Stage::vertex);
    if (!vs_instanced_loaded.ok)
    {
        asg::error("[record] load record_vs_gl_instanced.hlsl failed: {}", vs_instanced_loaded.error);
        return false;
    }
    Diligent::ShaderCreateInfo vs_instanced_ci;
    vs_instanced_ci.SourceLanguage = Diligent::SHADER_SOURCE_LANGUAGE_HLSL;
    vs_instanced_ci.Desc.Name = "RecordTraversal VS (instanced)";
    vs_instanced_ci.Desc.ShaderType = Diligent::SHADER_TYPE_VERTEX;
    vs_instanced_ci.Desc.UseCombinedTextureSamplers = Diligent::True; // GL 后端要求（同上）
    vs_instanced_ci.Source = vs_instanced_loaded.source.c_str();
    vs_instanced_ci.EntryPoint = "main";
    Diligent::RefCntAutoPtr<Diligent::IShader> vs_instanced;
    device_->CreateShader(vs_instanced_ci, &vs_instanced);
    if (!vs_instanced)
    {
        asg::error("[record] CreateShader(VS instanced) failed");
        return false;
    }

    Diligent::RefCntAutoPtr<Diligent::IShader> ps;
    // v7 `C28`/`C30`：**不再加载 `record_ps_gl_cull.hlsl`**（那份"首行 discard 背面"的变体已删除）。
    // 剔除一律由 PSO 的 `RasterizerDesc.CullMode` 承担 —— GL 后端**本来就会应用它**
    //（`scene_pipeline.cpp` 的 `CullMode = two_sided ? NONE : BACK`），删掉后四端逐像素不变。
    if (!create_ps("record_ps_gl.hlsl", ps))
    {
        return false;
    }

    // interleaved 输入布局：单 vertex buffer（BufferSlot=0）+ DG AUTO offset/stride。
    // 完全对齐 DG 官方 Tutorial03 写法（LayoutElement 只给前 5 参，offset/stride 用
    // LAYOUT_ELEMENT_AUTO_*，由 DG 按紧凑交错布局自动计算）。打包数据严格紧凑
    // （pos+uv+color+normal+slice，无 padding，见 vertex_layout.h），AUTO 自动得
    // stride=48、offset=0/12/20/32/44，与 GeometryCache 打包一致。
    // ATTRIB3 = world normal（E.4）；ATTRIB4 = 主色 array slice；ATTRIB5 = 自发光 array slice；
    // ATTRIB6 = 自发光系数（v4 F.2b）；ATTRIB7 = 自定义参数（v4 F.4 收尾验证实例）；
    // ATTRIB8 = PBR metallic/roughness（float2；v5 G2）；ATTRIB9 = MR array slice（v5 G2 收尾）；
    // ATTRIB10 = 半透明参数（float3；v6 批次 1：x = 有效 alpha cutoff，y = 主色系数 alpha，
    // z = BLEND 开关）；ATTRIB11 = 遮蔽（float2；v6 批次 3 步 1：x = occlusion array slice，
    // y = 遮蔽强度）；ATTRIB12 = 法线（float2；v6 批次 3 步 2：x = normal array slice，
    // y = 有效法线强度——同样两值合并为一个属性，见 vertex_layout.h）。
    // AUTO offset 依序得 stride=120、offset=0/12/20/32/44/48/52/64/80/88/92/104/112，
    // 与 GeometryCache 的打包（vertex_layout.h 的 k_vertex_stride=120）严格一致。
    // **static**：PSO 模板（pso_template_）会持有指向本数组的指针，出栈后仍须有效。
    static const Diligent::LayoutElement layout_elements[] = {
        Diligent::LayoutElement{0, 0, 3, Diligent::VT_FLOAT32, Diligent::False},
        Diligent::LayoutElement{1, 0, 2, Diligent::VT_FLOAT32, Diligent::False},
        Diligent::LayoutElement{2, 0, 3, Diligent::VT_FLOAT32, Diligent::False},
        Diligent::LayoutElement{3, 0, 3, Diligent::VT_FLOAT32, Diligent::False},
        Diligent::LayoutElement{4, 0, 1, Diligent::VT_FLOAT32, Diligent::False},
        Diligent::LayoutElement{5, 0, 1, Diligent::VT_FLOAT32, Diligent::False},
        Diligent::LayoutElement{6, 0, 3, Diligent::VT_FLOAT32, Diligent::False},
        Diligent::LayoutElement{7, 0, 4, Diligent::VT_FLOAT32, Diligent::False},
        Diligent::LayoutElement{8, 0, 2, Diligent::VT_FLOAT32, Diligent::False},
        Diligent::LayoutElement{9, 0, 1, Diligent::VT_FLOAT32, Diligent::False},
        Diligent::LayoutElement{10, 0, 3, Diligent::VT_FLOAT32, Diligent::False},
        // v6 批次 3 步 1：遮蔽（slice + 强度合并为 float2，stride 104 → 112）。
        Diligent::LayoutElement{11, 0, 2, Diligent::VT_FLOAT32, Diligent::False},
        // v6 批次 3 步 2：法线（slice + 有效强度合并为 float2，stride 112 → 120）。
        Diligent::LayoutElement{12, 0, 2, Diligent::VT_FLOAT32, Diligent::False},
    };

    // 实例化档输入布局（v6 `V6.5` 步 3）：在上述 13 个**逐顶点**元素之上追加 3 个**逐实例率**
    // 元素（槽 1，stride 48 = 3 × float4 = `W_i = parent · T · R · S` 的 4×3 整槽）⇒ 共 **16** 个
    // 元素，**正好等于** `GL_MAX_VERTEX_ATTRIBS` 的下限。实测依据 = `verification/instancing.md`
    // **P7**（16 元素顶格 + 矩阵整槽，四端 ok）。⚠️ 正因顶格：将来任何新顶点通道都必须先解决这里
    // 的预算（或给出比"整槽矩阵"更省的逐实例形态）。
    // ⚠️ 用**拼装**而非手抄 13 项：手抄就多一份会与 `layout_elements` 漂移的副本，而这种漂移
    //    不报错、只画错。**static**：PSO 模板持有指向它的指针（同 `layout_elements`）。
    static const std::vector<Diligent::LayoutElement> layout_elements_instanced = [] {
        std::vector<Diligent::LayoutElement> elements;
        elements.reserve(16);
        for (const Diligent::LayoutElement& element : layout_elements)
        {
            elements.push_back(element);
        }
        // v7 `M2`：**不再有逐实例属性**（原 ATTRIB13/14/15 的"矩阵整槽"已删除）——
        // 逐实例矩阵改从 `StructuredBuffer g_instances` 读 ⇒ 属性占用 16 → 13。
        return elements;
    }();

    // 资源变量：
    //   - SceneAttribs（MVP，DYNAMIC）：每帧 Map DISCARD 更新 buffer 内容后即可，指针
    //     绑定一次（单 SRB）。此前 STATIC 在 VK 与每帧 Map 配合读不到最新内容。
    //   - LightParams（DYNAMIC，E.4）：环境/平行光 + 相机位置 + spec 参数，整帧恒定，
    //     与 MVP 同机制每帧每录制 ctx Map——帧粒度 uniform，GL 安全。
    //   - g_tex（MUTABLE）：单 SRB 内一次性绑 texture array SRV，draw 间零纹理切换
    //     （绕开 DG GL 后端 per-draw 换纹理缺陷，docs/troubleshooting/gl_backend.md §8.3）。
    // **static**：同 layout_elements——被 PSO 模板引用，须在整个 ScenePipeline 生命周期内有效。
    static const Diligent::ShaderResourceVariableDesc variables[] = {
        {Diligent::SHADER_TYPE_VERTEX, shader_contract::k_scene_attribs,
         Diligent::SHADER_RESOURCE_VARIABLE_TYPE_DYNAMIC},
        {Diligent::SHADER_TYPE_PIXEL, shader_contract::k_light_params,
         Diligent::SHADER_RESOURCE_VARIABLE_TYPE_DYNAMIC},
        // v5 G2 收尾：多光源数组（帧粒度，同 LightParams；GL 下同样安全——帧粒度 uniform）。
        {Diligent::SHADER_TYPE_PIXEL, shader_contract::k_light_array,
         Diligent::SHADER_RESOURCE_VARIABLE_TYPE_DYNAMIC},
        {Diligent::SHADER_TYPE_PIXEL, shader_contract::k_gl_base_tex_array,
         Diligent::SHADER_RESOURCE_VARIABLE_TYPE_MUTABLE},
        // v4 F.2b：自发光贴图 array（单 SRB 内一次性绑定，draw 间零切换）。
        {Diligent::SHADER_TYPE_PIXEL, shader_contract::k_emissive_tex,
         Diligent::SHADER_RESOURCE_VARIABLE_TYPE_MUTABLE},
        // v5 G2 收尾：MR 贴图 array（**线性 UNORM** array；同样单 SRB 一次性绑定）。
        {Diligent::SHADER_TYPE_PIXEL, shader_contract::k_mr_tex,
         Diligent::SHADER_RESOURCE_VARIABLE_TYPE_MUTABLE},
        // v6 批次 3 步 1：遮蔽贴图 array（**线性 UNORM**；同 MR，单 SRB 一次性绑定）。
        {Diligent::SHADER_TYPE_PIXEL, shader_contract::k_occlusion_tex,
         Diligent::SHADER_RESOURCE_VARIABLE_TYPE_MUTABLE},
        // v6 批次 3 步 2：法线贴图 array（**线性 UNORM**；同 MR / 遮蔽，单 SRB 一次性绑定）。
        // ⚠️ 这里**必须**声明 MUTABLE，否则 DG 把它当 **static** 变量 ⇒ 建 PSO 时直接报
        //    `No resource is assigned to static shader variable 'g_normal_tex'`（实测踩坑）。
        {Diligent::SHADER_TYPE_PIXEL, shader_contract::k_normal_tex,
         Diligent::SHADER_RESOURCE_VARIABLE_TYPE_MUTABLE},
        // v5 G3：IBL 三张全局图。**不是 array、不折顶点**——独立 TextureCube/Texture2D，
        // 整帧不变 ⇒ 单 SRB 一次性绑定即可（GL 的"不按 draw 重放"约束对它无影响）。
        {Diligent::SHADER_TYPE_PIXEL, shader_contract::k_ibl_irradiance,
         Diligent::SHADER_RESOURCE_VARIABLE_TYPE_MUTABLE},
        {Diligent::SHADER_TYPE_PIXEL, shader_contract::k_ibl_prefiltered,
         Diligent::SHADER_RESOURCE_VARIABLE_TYPE_MUTABLE},
        {Diligent::SHADER_TYPE_PIXEL, shader_contract::k_ibl_brdf,
         Diligent::SHADER_RESOURCE_VARIABLE_TYPE_MUTABLE},
        // v7 `M2`：逐实例矩阵（`StructuredBuffer g_instances`，VS 阶段）。
        // **DYNAMIC**：每个实例组 draw 前重设一次（GL 已证逐 draw 重绑可重放，探针 P1/P3）。
        // 非实例化 shader 不声明它 ⇒ 对它们无影响。
        {Diligent::SHADER_TYPE_VERTEX, "g_instances",
         Diligent::SHADER_RESOURCE_VARIABLE_TYPE_DYNAMIC},
        // v7 `M3`：可见实例索引表（`StructuredBuffer<uint> g_visible`，VS）。
        // 现阶段绑**恒等表**；接入 cull 后由 compute 写。同样 DYNAMIC。
        {Diligent::SHADER_TYPE_VERTEX, "g_visible", Diligent::SHADER_RESOURCE_VARIABLE_TYPE_DYNAMIC},
    };

    // 材质阵列的 immutable sampler 表：**按寻址模式各一套**（IBL 三张恒 clamp）。
    // combined sampler 模式下 SamplerOrTextureName 填纹理变量名，DG 自动关联 `<名>_sampler`。
    // **static**：下面的 PSO 创建与模板都持有指向某一行（`rows[m]`）的指针，须活到管线销毁。
    static const PsoSamplerTables sampler_tables;

    Diligent::GraphicsPipelineStateCreateInfo pso_ci;
    pso_ci.PSODesc.Name = "RecordTraversal PSO";
    pso_ci.PSODesc.ResourceLayout.Variables = variables;
    pso_ci.PSODesc.ResourceLayout.NumVariables =
        sizeof(variables) / sizeof(variables[0]); // 3 帧粒度 + 4 材质 array + 3 IBL（v6 批次 3 步 1）
    // ImmutableSamplers / NumImmutableSamplers **随寻址模式**逐份装配（见下方创建循环）：
    // 计数取 PsoSamplerTables::k_per_row（= 3 材质阵列 + 3 IBL），与表结构同源、不会漂移
    // （v5 G3 起从硬编码 3 改为结构性推导：加一条忘改计数 = "采样器悄悄没生效"的典型）。
    pso_ci.GraphicsPipeline.NumRenderTargets = 1;
    // RTV/DSV 格式来自渲染目标描述（F.1 起与交换链解耦）：窗口模式 = 交换链 desc 的
    // 颜色/深度格式，离屏模式 = 离屏纹理格式（见 RenderEngine::initialize_offscreen）。
    pso_ci.GraphicsPipeline.RTVFormats[0] = target_desc_.color_format;
    pso_ci.GraphicsPipeline.DSVFormat = target_desc_.depth_format;
    // v6 V6.4（MSAA）：PSO 的采样数**必须与所绑 RTV/DSV 一致**（DG 会把不一致当错误，不静默）
    // ⇒ 取渲染目标描述里的同一份值（离屏 = 能力协商后的实际值，见 RenderEngine::Impl）。
    // 1（默认）时与原来完全一致 ⇒ 变体行为零扰动。T1 复用本模板 ⇒ 自动同采样数。
    pso_ci.GraphicsPipeline.SmplDesc.Count = static_cast<Diligent::Uint8>(target_desc_.sample_count);
    pso_ci.GraphicsPipeline.PrimitiveTopology = Diligent::PRIMITIVE_TOPOLOGY_TRIANGLE_LIST;
    // 剔除与绕序见下方"两份内置 PSO"处统一设置（FrontCounterClockwise 显式设 True）。
    pso_ci.GraphicsPipeline.RasterizerDesc.FrontCounterClockwise = Diligent::True;
    // asg 用反深度投影（near→1.0, far→0.0，见 transform.h perspective）：DepthFunc 用
    // GREATER（片段深度 > 缓冲深度通过），清除深度用 0.0（最远，见 record()）。
    pso_ci.GraphicsPipeline.DepthStencilDesc.DepthEnable = Diligent::True;
    pso_ci.GraphicsPipeline.DepthStencilDesc.DepthWriteEnable = Diligent::True;
    pso_ci.GraphicsPipeline.DepthStencilDesc.DepthFunc = Diligent::COMPARISON_FUNC_GREATER;
    pso_ci.GraphicsPipeline.InputLayout =
        Diligent::InputLayoutDesc{layout_elements, sizeof(layout_elements) / sizeof(layout_elements[0])};
    pso_ci.pVS = vs;
    pso_ci.pPS = ps;

    // 名字按「寻址变体 × 是否透明」区分：**多份 PSO 同名会让 DG 的签名/兼容性断言无法定位是哪一份**
    //（断言原文只报 PSO 名）。**static**：PSO 描述会引用该字符串，须长期有效。
    static const char* const k_pso_names[k_pso_address_variants][2] = {
        {"RecordTraversal PSO [addr=clamp]", "RecordTraversal PSO [addr=clamp, blend]"},
        {"RecordTraversal PSO [addr=repeat]", "RecordTraversal PSO [addr=repeat, blend]"},
        {"RecordTraversal PSO [addr=mirror]", "RecordTraversal PSO [addr=mirror, blend]"}};
    // 内置 PSO：**2 × 3 × 2 = 12 份** = [剔除：i=0 单面 / i=1 双面] ×
    // [材质阵列寻址：clamp/repeat/mirror] × [透明：t=0 不透明 / t=1 BLEND（v6 批次 1 步骤 2）]。
    // 两个维度都是**材质级常量、且都只能落在 PSO 状态里**（GL 后端对同一 PSO 内的 per-draw 变化
    // 不重放）⇒ 与 `double_sided` 同一套路（见 material_util.h 的 double_sided / address_mode）。
    // **FrontCounterClockwise 显式设 True**：D3D 默认 False（顺时针为正面）、GL 默认逆时针
    // → 不设则两端"正面"定义相反；依据 glTF 2.0 规范「正面三角形的绕序为逆时针」。
    for (unsigned m = 0; m < k_pso_address_variants; ++m)
    {
        // 材质阵列的 immutable sampler 换成该寻址模式那一行（IBL 三行恒 clamp）。
        pso_ci.PSODesc.ResourceLayout.ImmutableSamplers = sampler_tables.rows[m];
        pso_ci.PSODesc.ResourceLayout.NumImmutableSamplers = PsoSamplerTables::k_per_row;
        for (unsigned t = 0; t < 2; ++t)
        {
            const bool transparent = (t == 1);
            // 名字带变体（否则多份 PSO 同名，DG 的签名/兼容性断言只报同名 PSO，无法定位是哪一份）。
            pso_ci.PSODesc.Name = k_pso_names[m][t];
            // 透明档（v6 批次 1 步骤 2，glTF `alphaMode = BLEND`）：开混合（straight alpha）
            // + **关深度写**（深度测试仍开）——否则先画的透明片写深度会挡掉更远的透明片。
            // 不透明档：BlendDesc 保持默认（关）+ 写深度 ⇒ 既有场景逐位不变。
            pso_ci.GraphicsPipeline.DepthStencilDesc.DepthWriteEnable =
                transparent ? Diligent::False : Diligent::True;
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
            else
            {
                pso_ci.GraphicsPipeline.BlendDesc.RenderTargets[0] = Diligent::RenderTargetBlendDesc{};
            }
            for (unsigned i = 0; i < 2; ++i)
            {
                const bool two_sided = (i == 1);
                pso_ci.GraphicsPipeline.RasterizerDesc.CullMode =
                    two_sided ? Diligent::CULL_MODE_NONE : Diligent::CULL_MODE_BACK;
                // v7 `C30`：剔除**只**靠上面的 `CullMode` —— GL 后端会应用它（旧「§8.10 GL 不认
                // CullMode」的结论已于 2026-10-20 实测推翻）。曾在此处按单面切到"`discard` 背面"
                // 的 PS 变体（`record_ps_gl_cull.hlsl`），是那次误判叠的保险，已删除（四端逐像素不变）。
                pso_ci.pPS = ps;
                Diligent::RefCntAutoPtr<Diligent::IPipelineState> new_pso;
                device_->CreateGraphicsPipelineState(pso_ci, &new_pso);
                if (!new_pso)
                {
                    asg::error("[record] CreateGraphicsPipelineState failed (address variant {}, blend {})",
                               m, t);
                    return false;
                }
                pso_[i][m][t] = std::move(new_pso);
            }
            // 实例化档模板（v6 `V6.5` 步 3）：拷上面这一份 desc（**透明维度已按本 t 设好**），只换
            // **InputLayout**（+3 个逐实例元素）与 **VS**（局部坐标 + 矩阵整槽）⇒ 存成模板，等真正
            // 用到时再惰性创建 PSO（见 `pso_instanced`：GL 端一份 PSO = 一个 GLSL program + VAO，
            // 12 份变体不该全压到首帧）。此处 `pPS` / `CullMode` 是 i 循环末次的双面值，
            // 惰性创建时按剔除维度覆盖 —— 两个维度都在下面 `pso_instanced()` 里设。
            {
                Diligent::GraphicsPipelineStateCreateInfo instanced_ci = pso_ci;
                instanced_ci.PSODesc.Name = "RecordTraversal PSO (instanced)";
                instanced_ci.GraphicsPipeline.InputLayout =
                    Diligent::InputLayoutDesc{layout_elements_instanced.data(),
                                              static_cast<Diligent::Uint32>(layout_elements_instanced.size())};
                instanced_ci.pVS = vs_instanced;
                pso_template_instanced_[m][t] = instanced_ci;
            }
        }
        // PSO 模板（每寻址模式一份）：T1 材质复用同一套布局/资源变量/immutable sampler，
        // **只替换 PS 与剔除模式**（见 t1_pso_for）。模板内的指针均指向本函数内的 static 数组
        // 与静态字符串 → 出栈后仍有效。
        pso_ci.pPS = ps; // 固定取"双面"PS：T1 会替换 pPS，此处只为确定性（不残留循环末次状态）
        pso_template_[m] = pso_ci;
    }
    vs_shader_ = vs;
    // 实例化档（v6 V6.5 步 3）：另一支 VS + 一份 PS（剔除维度走 `CullMode`，v7 `C30` 起不再换 PS）；
    // 它的 PSO 模板已在上面的循环里按 [寻址][透明] 装配好，等首次用到时惰性创建。
    vs_instanced_shader_ = vs_instanced;
    ps_shader_ = ps;
    has_pso_template_ = true;

    // MVP uniform 缓冲（16 个 float = 64 字节，每帧 Map DISCARD 更新）。
    Diligent::BufferDesc mvp_bd;
    mvp_bd.Name = "MVP";
    mvp_bd.Size = 16 * sizeof(float);
    mvp_bd.Usage = Diligent::USAGE_DYNAMIC;
    mvp_bd.BindFlags = Diligent::BIND_UNIFORM_BUFFER;
    mvp_bd.CPUAccessFlags = Diligent::CPU_ACCESS_WRITE;
    device_->CreateBuffer(mvp_bd, nullptr, &mvp_buffer_);
    if (!mvp_buffer_)
    {
        return false;
    }

    // E.4 灯光参数 uniform（cbuffer LightParams，20 floats = 80B；对齐 record_ps.hlsl
    // 的 LightParams 声明，不得漂移）。与 MVP 同 DYNAMIC + 每帧 Map DISCARD。
    Diligent::BufferDesc light_bd;
    light_bd.Name = "LightParams";
    light_bd.Size = 20 * sizeof(float);
    light_bd.Usage = Diligent::USAGE_DYNAMIC;
    light_bd.BindFlags = Diligent::BIND_UNIFORM_BUFFER;
    light_bd.CPUAccessFlags = Diligent::CPU_ACCESS_WRITE;
    device_->CreateBuffer(light_bd, nullptr, &light_buffer_);
    if (!light_buffer_)
    {
        return false;
    }

    // v5 G2 收尾：多光源数组 uniform（布局见 backend/light_array.h）。与 LightParams **并列**
    // ——后者是 ABI 冻结面（asg_light），本缓冲供 asg_pbr 的多灯循环。帧粒度，GL 安全。
    Diligent::BufferDesc light_array_bd;
    light_array_bd.Name = "LightArray";
    light_array_bd.Size = static_cast<Diligent::Uint64>(k_light_array_floats) * sizeof(float);
    light_array_bd.Usage = Diligent::USAGE_DYNAMIC;
    light_array_bd.BindFlags = Diligent::BIND_UNIFORM_BUFFER;
    light_array_bd.CPUAccessFlags = Diligent::CPU_ACCESS_WRITE;
    device_->CreateBuffer(light_array_bd, nullptr, &light_array_buffer_);
    if (!light_array_buffer_)
    {
        return false;
    }
    return true;
}

Diligent::IPipelineState* ScenePipeline::pso_instanced(bool double_sided, asg::AddressMode address,
                                                       bool transparent)
{
    const unsigned i = double_sided ? 1u : 0u;
    const unsigned m = pso_address_variant(address);
    const unsigned t = transparent ? 1u : 0u;
    const auto key = std::make_tuple(i, m, t);
    if (const auto it = instanced_psos_.find(key); it != instanced_psos_.end())
    {
        return it->second.RawPtr();
    }
    if (!has_pso_template_)
    {
        return nullptr; // create() 还没跑（调用方会跳过该 draw；不该发生）
    }

    // 惰性创建（首次用到该变体）。模板已含：实例化 InputLayout / 实例化 VS / 资源变量 /
    // 该寻址模式的 immutable sampler（按 m）/ 透明档的 Blend 与深度写（按 t）。
    // 这里按**剔除**维度只补一项 —— `CullMode`（v7 `C30` 起不再换 PS：GL 后端会应用 CullMode）。
    // 名字按变体区分：多份 PSO 同名会让 DG 的签名/兼容性断言无法定位是哪一份。**static**：
    // PSO 描述会引用该字符串，须长期有效。
    static const char* const k_names[k_pso_address_variants][2][2] = {
        {{"RecordTraversal PSO [inst, addr=clamp]",
          "RecordTraversal PSO [inst, addr=clamp, two-sided]"},
         {"RecordTraversal PSO [inst, addr=clamp, blend]",
          "RecordTraversal PSO [inst, addr=clamp, blend, two-sided]"}},
        {{"RecordTraversal PSO [inst, addr=repeat]",
          "RecordTraversal PSO [inst, addr=repeat, two-sided]"},
         {"RecordTraversal PSO [inst, addr=repeat, blend]",
          "RecordTraversal PSO [inst, addr=repeat, blend, two-sided]"}},
        {{"RecordTraversal PSO [inst, addr=mirror]",
          "RecordTraversal PSO [inst, addr=mirror, two-sided]"},
         {"RecordTraversal PSO [inst, addr=mirror, blend]",
          "RecordTraversal PSO [inst, addr=mirror, blend, two-sided]"}}};

    Diligent::GraphicsPipelineStateCreateInfo ci = pso_template_instanced_[m][t];
    ci.PSODesc.Name = k_names[m][t][i];
    ci.GraphicsPipeline.RasterizerDesc.CullMode =
        double_sided ? Diligent::CULL_MODE_NONE : Diligent::CULL_MODE_BACK;
    ci.pPS = ps_shader_.RawPtr(); // v7 `C28`：剔除交给 `CullMode`，不再用 discard 版 PS

    Diligent::RefCntAutoPtr<Diligent::IPipelineState> new_pso;
    device_->CreateGraphicsPipelineState(ci, &new_pso);
    if (!new_pso)
    {
        asg::error("[record] CreateGraphicsPipelineState (instanced) failed (address variant {}, blend {}, "
                   "two-sided {})",
                   m, t, double_sided ? 1 : 0);
        return nullptr;
    }
    const auto inserted = instanced_psos_.emplace(key, std::move(new_pso));
    // v7 `M2`：为实例化 PSO **单独建一套 SRB**（其签名含 `g_instances`，与 `srbs_` 不兼容）。
    if (inserted.second)
    {
        std::vector<Diligent::RefCntAutoPtr<Diligent::IShaderResourceBinding>> srbs;
        if (build_srbs_for_pso(inserted.first->second.RawPtr(), num_srbs_, srbs))
        {
            instanced_srbs_[inserted.first->second.RawPtr()] = std::move(srbs);
        }
    }
    return inserted.first->second.RawPtr();
}

Diligent::IPipelineState* ScenePipeline::t1_pso_for(const std::string& shader_file, bool double_sided,
                                                    asg::AddressMode address, bool transparent, Pass pass)
{
    if (shader_file.empty())
    {
        return nullptr;
    }
    const auto cache_key = std::make_tuple(shader_file, double_sided, address, transparent);
    if (const auto it = t1_psos_.find(cache_key); it != t1_psos_.end())
    {
        return it->second;
    }
    if (rejected_shaders_.count(shader_file) != 0)
    {
        return nullptr; // 已判定不合格：不再重复加载/报错
    }
    if (pass == Pass::Record)
    {
        return nullptr; // 录制期（worker）只查缓存：缓存写入集中在主线程预热
    }
    // v6 V6.3 M2 α：把「录制期不得创建 GPU 资源」从注释变成**可执行断言**（GL 上 worker 建
    // 资源必崩，见 mt_upload.md §9）。走到这里只可能是预热阶段。
    assert(pass == Pass::Prewarm);
    if (!has_pso_template_ || !vs_shader_)
    {
        asg::error("[gl] t1_pso_for called before create()");
        return nullptr;
    }

    // T1 轨判据在加载器内（**用户源原文**是否 include ABI 头）。非 T1（T2 a/b）→ 返回 nullptr 并记入
    // rejected（供 user_shader_state 判定），由调用方统一告警"GL 不支持 + 回退内置"。
    // 单面材质取**剔除变体**包装源（`asg_ps_gl_cull.hlsl`）。
    // ⚠️ **遗留 shim（待清）**：它当年存在的理由是"GL 无 PSO 级剔除"，该理由已被推翻（v7 `C30`）。
    // 但这条路是 **T1 契约轨**（用户 shader 包装源，`shader_contract.h::k_abi_wrapper_gl_cull`），
    // 换掉要同时改包装源选择 + 契约测试 ⇒ 归入 T1 收口，不在本次 GL 合并里动。
    const ShaderProgramResult program =
        load_shader_program(asg::Path(shader_file), shader_contract::Platform::gl, !double_sided);
    if (!program.is_t1)
    {
        // GL **显式拒绝** T2 轨（T2 只覆盖现代三端）——必须记入 rejected，否则"被拒"与
        // "从未请求"无法区分（v4 F.4 收尾的 user_shader_state 三态）。告警仍由调用方统一发出。
        rejected_shaders_.insert(shader_file);
        return nullptr;
    }
    if (!program.ok)
    {
        rejected_shaders_.insert(shader_file);
        asg::error("[gl] T1 shader '{}' rejected by contract check: {}", shader_file, program.error);
        return nullptr;
    }

    // PS 源 = 用户源 + asg 包装入口（GL 变体：把 slice 折进 AsgFragmentIn.asg_slices）。
    Diligent::ShaderCreateInfo ps_ci;
    ps_ci.SourceLanguage = Diligent::SHADER_SOURCE_LANGUAGE_HLSL;
    ps_ci.Desc.Name = shader_file.c_str();
    ps_ci.Desc.ShaderType = Diligent::SHADER_TYPE_PIXEL;
    ps_ci.Desc.UseCombinedTextureSamplers = Diligent::True; // GL 后端要求（与现代端相反）
    ps_ci.Source = program.pixel_source.c_str();
    ps_ci.EntryPoint = program.pixel_entry.c_str();
    Diligent::RefCntAutoPtr<Diligent::IShader> user_ps;
    device_->CreateShader(ps_ci, &user_ps);
    if (!user_ps)
    {
        asg::error("[gl] CreateShader(PS) failed for T1 shader '{}'", shader_file);
        return nullptr;
    }

    // 复用内置 PSO 模板（布局/资源变量/immutable sampler 完全相同）——**按寻址模式取对应那一份**，
    // 只换 PS 与**剔除模式**。
    Diligent::GraphicsPipelineStateCreateInfo ci = pso_template_[pso_address_variant(address)];
    ci.pPS = user_ps;
    ci.GraphicsPipeline.RasterizerDesc.CullMode =
        double_sided ? Diligent::CULL_MODE_NONE : Diligent::CULL_MODE_BACK;
    // 透明档（v6 批次 1 步骤 2）：模板是"不透明"那一份，这里按 flag 覆写混合与深度写
    //（与内置 PSO 的 transparent 变体同参，见上方创建循环）。
    ci.GraphicsPipeline.DepthStencilDesc.DepthWriteEnable =
        transparent ? Diligent::False : Diligent::True;
    if (transparent)
    {
        auto& rt0 = ci.GraphicsPipeline.BlendDesc.RenderTargets[0];
        rt0.BlendEnable = Diligent::True;
        rt0.SrcBlend = Diligent::BLEND_FACTOR_SRC_ALPHA;
        rt0.DestBlend = Diligent::BLEND_FACTOR_INV_SRC_ALPHA;
        rt0.BlendOp = Diligent::BLEND_OPERATION_ADD;
        rt0.SrcBlendAlpha = Diligent::BLEND_FACTOR_ONE;
        rt0.DestBlendAlpha = Diligent::BLEND_FACTOR_INV_SRC_ALPHA;
        rt0.BlendOpAlpha = Diligent::BLEND_OPERATION_ADD;
        rt0.RenderTargetWriteMask = Diligent::COLOR_MASK_ALL;
    }
    Diligent::RefCntAutoPtr<Diligent::IPipelineState> new_pso;
    device_->CreateGraphicsPipelineState(ci, &new_pso);
    if (!new_pso)
    {
        asg::error("[gl] CreateGraphicsPipelineState failed (T1 shader '{}')", shader_file);
        return nullptr;
    }
    auto& stored = t1_psos_[cache_key];
    stored = std::move(new_pso);
    // v6 批次 3 步 1：为该 T1 PSO **立即建一套属于自己的 SRB**（签名与主 PSO 不同，不能复用
    // `srbs_`）。SRV 可能尚未绑定（T1 PSO 在预热期创建）—— 那时跳过，等 `bind_texture` 统一建。
    if (base_srv_ != nullptr)
    {
        std::vector<Diligent::RefCntAutoPtr<Diligent::IShaderResourceBinding>> one;
        if (build_srbs_for_pso(stored, num_srbs_, one))
        {
            t1_srbs_[stored] = std::move(one);
        }
    }
    asg::info("[gl] user shader '{}' → T1：契约 ABI（内置 GL VS + asg 包装 PS）", shader_file);
    return stored;
}

bool ScenePipeline::bind_texture(Diligent::ITextureView* base_srv, Diligent::ITextureView* emissive_srv,
                                 Diligent::ITextureView* mr_srv, Diligent::ITextureView* occlusion_srv,
                                 Diligent::ITextureView* normal_srv,
                                 Diligent::ITextureView* ibl_irradiance_srv,
                                 Diligent::ITextureView* ibl_prefiltered_srv,
                                 Diligent::ITextureView* ibl_brdf_srv)
{
    if (base_srv == nullptr || emissive_srv == nullptr || mr_srv == nullptr || occlusion_srv == nullptr ||
        normal_srv == nullptr || !pso_ || !mvp_buffer_)
    {
        return false;
    }

    // 存下本批 SRV：T1 的 PSO 可能在绑贴图**之前**创建（预热期），其 SRB 需要在创建时或本函数
    // 里拿到同一批视图（`t1_pso_for` 也读这些成员）。
    base_srv_ = base_srv;
    emissive_srv_ = emissive_srv;
    mr_srv_ = mr_srv;
    occlusion_srv_ = occlusion_srv;
    normal_srv_ = normal_srv;
    ibl_irradiance_srv_ = ibl_irradiance_srv;
    ibl_prefiltered_srv_ = ibl_prefiltered_srv;
    ibl_brdf_srv_ = ibl_brdf_srv;

    // 重建主 SRB（texture array 层序/资源可能已变）。每路径（单线程 + 各 worker）×
    // 每**阵列寻址变体**一套：变量状态互不共享，worker 并行录制安全。
    srbs_.clear();
    srbs_.reserve(num_srbs_ * k_pso_address_variants);
    for (unsigned variant = 0; variant < k_pso_address_variants; ++variant)
    {
        // **逐变体建 SRB**：immutable sampler 的描述是 DG 资源签名的组成部分，变体间签名不同
        // ⇒ SRB 必须与 draw 时所用 PSO 同变体（否则 DG 断言 SRB 不兼容，2026-09-15 实测）。
        // 剔除维度不进签名，故 PSO 取 `pso_[0][variant]`（单面那份）即可覆盖两档剔除。
        std::vector<Diligent::RefCntAutoPtr<Diligent::IShaderResourceBinding>> one;
        if (!build_srbs_for_pso(pso_[0][variant][0], num_srbs_, one))
        {
            return false;
        }
        for (auto& binding : one)
        {
            srbs_.push_back(std::move(binding));
        }
    }

    // T1：**每个已建的 T1 PSO 各一套 SRB**（其签名不含遮蔽等 ABI 外资源，不能复用主 `srbs_`）。
    t1_srbs_.clear();
    for (const auto& entry : t1_psos_)
    {
        if (entry.second == nullptr)
        {
            continue;
        }
        std::vector<Diligent::RefCntAutoPtr<Diligent::IShaderResourceBinding>> one;
        if (!build_srbs_for_pso(entry.second.RawPtr(), num_srbs_, one))
        {
            return false;
        }
        t1_srbs_[entry.second.RawPtr()] = std::move(one);
    }
    return true;
}

bool ScenePipeline::build_srbs_for_pso(
    Diligent::IPipelineState* pso, size_t path_count,
    std::vector<Diligent::RefCntAutoPtr<Diligent::IShaderResourceBinding>>& out)
{
    out.clear();
    out.reserve(path_count);
    for (size_t p = 0; p < path_count; ++p)
    {
        Diligent::RefCntAutoPtr<Diligent::IShaderResourceBinding> new_srb;
        pso->CreateShaderResourceBinding(&new_srb, true);
        if (!new_srb)
        {
            return false;
        }
        // 变量按 **PSO 签名**取：主 PSO 变量齐全；T1 PSO 的遮蔽变量不存在（D82：AO 不进 ABI）
        // ⇒ **跳过而非失败**（这一条正是 2026-10-12 `gpu_t1*` 全红的根因）。
        const auto get = [&new_srb](Diligent::SHADER_TYPE stage, const char* name) {
            return new_srb->GetVariableByName(stage, name);
        };
        Diligent::IShaderResourceVariable* mvp_var =
            get(Diligent::SHADER_TYPE_VERTEX, shader_contract::k_scene_attribs);
        Diligent::IShaderResourceVariable* light_var =
            get(Diligent::SHADER_TYPE_PIXEL, shader_contract::k_light_params);
        Diligent::IShaderResourceVariable* tex_v =
            get(Diligent::SHADER_TYPE_PIXEL, shader_contract::k_gl_base_tex_array);
        // 三个**必需**变量：MVP / 灯光参数（帧粒度共性）+ 基色数组（任何材质的 PS 都要）。
        if (mvp_var == nullptr || light_var == nullptr || tex_v == nullptr)
        {
            return false;
        }
        mvp_var->Set(mvp_buffer_);
        light_var->Set(light_buffer_);
        tex_v->Set(base_srv_);
        // 其余**存在才绑**：T1 的 ABI 包装可能不引用其中几项（遮蔽；亦含被编译器剔除的 IBL）。
        if (auto* v = get(Diligent::SHADER_TYPE_PIXEL, shader_contract::k_light_array); v != nullptr)
        {
            v->Set(light_array_buffer_);
        }
        if (auto* v = get(Diligent::SHADER_TYPE_PIXEL, shader_contract::k_emissive_tex); v != nullptr)
        {
            v->Set(emissive_srv_);
        }
        if (auto* v = get(Diligent::SHADER_TYPE_PIXEL, shader_contract::k_mr_tex); v != nullptr)
        {
            v->Set(mr_srv_);
        }
        if (auto* v = get(Diligent::SHADER_TYPE_PIXEL, shader_contract::k_occlusion_tex); v != nullptr)
        {
            v->Set(occlusion_srv_);
        }
        // v6 批次 3 步 2：法线 array（同遮蔽——T1 的 ABI 不引用它 ⇒ 存在才绑）。
        if (auto* v = get(Diligent::SHADER_TYPE_PIXEL, shader_contract::k_normal_tex); v != nullptr)
        {
            v->Set(normal_srv_);
        }
        // IBL：三张图整帧不变，绑一次即长期有效（采样器在 PSO 的 immutable 表里，不在此绑定）。
        if (auto* v = get(Diligent::SHADER_TYPE_PIXEL, shader_contract::k_ibl_irradiance); v != nullptr)
        {
            v->Set(ibl_irradiance_srv_);
        }
        if (auto* v = get(Diligent::SHADER_TYPE_PIXEL, shader_contract::k_ibl_prefiltered); v != nullptr)
        {
            v->Set(ibl_prefiltered_srv_);
        }
        if (auto* v = get(Diligent::SHADER_TYPE_PIXEL, shader_contract::k_ibl_brdf); v != nullptr)
        {
            v->Set(ibl_brdf_srv_);
        }
        out.push_back(std::move(new_srb));
    }
    return true;
}

void ScenePipeline::draw_sky(Diligent::IDeviceContext* ctx, const asg::mat4& view_proj,
                             Diligent::ITextureView* sky_srv)
{
    if (ctx == nullptr || sky_srv == nullptr || sky_unavailable_)
    {
        return;
    }

    // ---------- 懒建（首帧一次）----------
    if (!sky_pso_)
    {
        // 与 GL 内置同形态：**一阶段一文件**，入口 "main"，走天空盒自己的契约档位
        //（Stage::sky_vertex / sky_pixel，见 shader_loader 的 validate_contract）。
        const ShaderLoadResult vs_loaded = load_shader(asg::Path("sky_vs.hlsl"),
                                                       shader_contract::Platform::gl,
                                                       shader_contract::Stage::sky_vertex);
        const ShaderLoadResult ps_loaded = load_shader(asg::Path("sky_ps.hlsl"),
                                                       shader_contract::Platform::gl,
                                                       shader_contract::Stage::sky_pixel);
        if (!vs_loaded.ok || !ps_loaded.ok)
        {
            asg::error("[gl] sky shader rejected: VS={} PS={}",
                       vs_loaded.ok ? std::string{"ok"} : vs_loaded.error,
                       ps_loaded.ok ? std::string{"ok"} : ps_loaded.error);
            sky_unavailable_ = true;
            return;
        }

        Diligent::ShaderCreateInfo vs_ci;
        vs_ci.SourceLanguage = Diligent::SHADER_SOURCE_LANGUAGE_HLSL;
        vs_ci.Desc.Name = "GL sky VS";
        vs_ci.Desc.ShaderType = Diligent::SHADER_TYPE_VERTEX;
        vs_ci.Desc.UseCombinedTextureSamplers = Diligent::True; // GL 后端要求（同内置）
        vs_ci.Source = vs_loaded.source.c_str();
        vs_ci.EntryPoint = "main";
        Diligent::RefCntAutoPtr<Diligent::IShader> vs;
        device_->CreateShader(vs_ci, &vs);

        Diligent::ShaderCreateInfo ps_ci;
        ps_ci.SourceLanguage = Diligent::SHADER_SOURCE_LANGUAGE_HLSL;
        ps_ci.Desc.Name = "GL sky PS";
        ps_ci.Desc.ShaderType = Diligent::SHADER_TYPE_PIXEL;
        ps_ci.Desc.UseCombinedTextureSamplers = Diligent::True;
        ps_ci.Source = ps_loaded.source.c_str();
        ps_ci.EntryPoint = "main";
        Diligent::RefCntAutoPtr<Diligent::IShader> ps;
        device_->CreateShader(ps_ci, &ps);

        if (!vs || !ps)
        {
            asg::error("[gl] sky CreateShader failed");
            sky_unavailable_ = true;
            return;
        }

        // GL 的采样器来自 **PSO 内烘焙的 immutable sampler**（combined 模式，DG 按
        // `<纹理名>_sampler` 自动关联）⇒ SRB 里**没有**采样器变量，只绑 SkyParams + 源图。
        Diligent::SamplerDesc linear_sampler_desc;
        linear_sampler_desc.MinFilter = Diligent::FILTER_TYPE_LINEAR;
        linear_sampler_desc.MagFilter = Diligent::FILTER_TYPE_LINEAR;
        linear_sampler_desc.MipFilter = Diligent::FILTER_TYPE_LINEAR;
        linear_sampler_desc.AddressU = Diligent::TEXTURE_ADDRESS_CLAMP;
        linear_sampler_desc.AddressV = Diligent::TEXTURE_ADDRESS_CLAMP;
        linear_sampler_desc.AddressW = Diligent::TEXTURE_ADDRESS_CLAMP;

        const Diligent::ShaderResourceVariableDesc variables[] = {
            {Diligent::SHADER_TYPE_VERTEX, shader_contract::k_sky_params,
             Diligent::SHADER_RESOURCE_VARIABLE_TYPE_DYNAMIC},
            {Diligent::SHADER_TYPE_PIXEL, shader_contract::k_sky_tex,
             Diligent::SHADER_RESOURCE_VARIABLE_TYPE_MUTABLE},
        };
        const Diligent::ImmutableSamplerDesc immutable_samplers[] = {
            {Diligent::SHADER_TYPE_PIXEL, shader_contract::k_sky_tex, linear_sampler_desc},
        };

        Diligent::GraphicsPipelineStateCreateInfo pso_ci;
        pso_ci.PSODesc.Name = "GL sky PSO";
        pso_ci.PSODesc.ResourceLayout.Variables = variables;
        pso_ci.PSODesc.ResourceLayout.NumVariables = sizeof(variables) / sizeof(variables[0]);
        pso_ci.PSODesc.ResourceLayout.ImmutableSamplers = immutable_samplers;
        pso_ci.PSODesc.ResourceLayout.NumImmutableSamplers =
            sizeof(immutable_samplers) / sizeof(immutable_samplers[0]);
        pso_ci.GraphicsPipeline.NumRenderTargets = 1;
        pso_ci.GraphicsPipeline.RTVFormats[0] = target_desc_.color_format;
        pso_ci.GraphicsPipeline.DSVFormat = target_desc_.depth_format;
        // v6 V6.4（MSAA）：同主 PSO——采样数必须与所绑靶一致。
        pso_ci.GraphicsPipeline.SmplDesc.Count = static_cast<Diligent::Uint8>(target_desc_.sample_count);
        pso_ci.GraphicsPipeline.PrimitiveTopology = Diligent::PRIMITIVE_TOPOLOGY_TRIANGLE_LIST;
        // 关深度测试：本遍在清屏后、物体前画，无需深度比较（也不碰反深度约定）。
        pso_ci.GraphicsPipeline.DepthStencilDesc.DepthEnable = Diligent::False;
        pso_ci.GraphicsPipeline.DepthStencilDesc.DepthWriteEnable = Diligent::False;
        // 不剔除：全屏三角形绕序无所谓，关掉可避免两端绕序定义相反被剔没（同现代端）。
        pso_ci.GraphicsPipeline.RasterizerDesc.CullMode = Diligent::CULL_MODE_NONE;
        pso_ci.GraphicsPipeline.RasterizerDesc.FrontCounterClockwise = Diligent::True;
        // 无顶点输入：三角形由 SV_VertexID 生成。
        pso_ci.GraphicsPipeline.InputLayout = Diligent::InputLayoutDesc{nullptr, 0};
        pso_ci.pVS = vs;
        pso_ci.pPS = ps;
        device_->CreateGraphicsPipelineState(pso_ci, &sky_pso_);
        if (!sky_pso_)
        {
            asg::error("[gl] sky CreateGraphicsPipelineState failed");
            sky_unavailable_ = true;
            return;
        }

        Diligent::BufferDesc bd;
        bd.Name = "GLSkyParams";
        bd.Size = static_cast<Diligent::Uint64>(k_sky_params_floats) * sizeof(float);
        bd.Usage = Diligent::USAGE_DYNAMIC;
        bd.BindFlags = Diligent::BIND_UNIFORM_BUFFER;
        bd.CPUAccessFlags = Diligent::CPU_ACCESS_WRITE;
        device_->CreateBuffer(bd, nullptr, &sky_params_buffer_);
        if (!sky_params_buffer_)
        {
            asg::error("[gl] sky CreateBuffer failed");
            sky_unavailable_ = true;
            return;
        }

        sky_pso_->CreateShaderResourceBinding(&sky_srb_, true);
        if (!sky_srb_)
        {
            asg::error("[gl] sky CreateShaderResourceBinding failed");
            sky_unavailable_ = true;
            return;
        }
        if (auto* params_var =
                sky_srb_->GetVariableByName(Diligent::SHADER_TYPE_VERTEX, shader_contract::k_sky_params))
        {
            params_var->Set(sky_params_buffer_);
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

} // namespace backend
} // namespace asg
