#pragma once

// backend 私有组件：统一纹理管线的 shader/PSO/SRB/MVP 缓冲与默认采样器。
//
// 职责（roadmap_v3 E.1.5 pipeline_state 拆分；E.2 shader 资源外置的挂载点）：
//   - 创建 PSO（单一 HLSL 源，全后端一致）+ DYNAMIC MVP 缓冲 + immutable 线性采样器；
//   - 持有多 SRB（E3-s-a）：并行录制下每 worker（含单线程路径）各持一个独立 SRB，
//     避免共享 SRB 变量被多线程改写（为 per-draw SetBufferRange/Offset 铺路）。各 SRB
//     都绑同一 array SRV 与 MVP buffer（只读共享），由 record() 在 TextureBank::rebuild
//     成功后调 bind_texture() 一并重建。
//
// 与 TextureBank 解耦：本组件不认识纹理资源本身，只接收"当前 array 的 SRV"做绑定。
// 与 GeometryCache 解耦：顶点打包在 GeometryCache（共享 vertex_layout.h 常量）。

#include <asg/backend/render_engine.h> // UserShaderState（供下方查询方法声明使用）
#include <asg/maths/mat4.h>            // v5 G3：draw_sky 的 view_proj 形参
#include <asg/state/sampler.h>         // asg::AddressMode（v5 G3 收尾：PSO 的寻址模式变体维度）

#include <map>
#include <set>
#include <string>
#include <tuple>
#include <utility>
#include <vector>

#include "Common/interface/RefCntAutoPtr.hpp"
#include "Graphics/GraphicsEngine/interface/PipelineState.h" // GraphicsPipelineStateCreateInfo（PSO 模板复用）
#include "dg_context.h" // RenderTargetDesc（渲染目标格式，与交换链解耦）

namespace Diligent
{
struct IBuffer;
struct IPipelineState;
struct IRenderDevice;
struct IShader;
struct IShaderResourceBinding;
struct ITextureView;
} // namespace Diligent

namespace asg
{
namespace backend
{

// GL 的 PSO 变体维度之二：**材质阵列采样器的寻址模式**。
// 索引顺序只在本头文件内约定（**勿与 asg 枚举值混淆**：asg 里 Repeat=0 / Mirror=1 / Clamp=2）；
// IBL 三张图不参与本维度（cube/LUT 恒 clamp，见 scene_pipeline.cpp 的采样器表）。
inline constexpr unsigned k_pso_address_variants = 3;
inline unsigned pso_address_variant(asg::AddressMode mode) noexcept
{
    switch (mode)
    {
        case asg::AddressMode::ClampToEdge: return 0;
        case asg::AddressMode::Repeat: return 1;
        case asg::AddressMode::MirrorRepeat: return 2;
    }
    return 0;
}

class ScenePipeline
{
public:
    // device：DG 观察指针（生命周期归 RenderEngine）。
    // target_desc：渲染目标颜色/深度格式（窗口 = 交换链 desc；离屏 = 离屏纹理格式），
    //   F.1 起 PSO 与交换链解耦，只依赖格式（见 dg_context.h 的 RenderTargetDesc）。
    // num_srbs：需创建的 SRB 数（1 + worker 数；单线程只用索引 0）。
    ScenePipeline(Diligent::IRenderDevice* device, const RenderTargetDesc& target_desc,
                  size_t num_srbs = 1);
    ~ScenePipeline();
    ScenePipeline(const ScenePipeline&) = delete;
    ScenePipeline& operator=(const ScenePipeline&) = delete;

    // 惰性建 PSO + MVP 缓冲（幂等；中途失败释放全部关键资源以便重试）。
    bool create();

    // texture array 就绪后为全部 SRB 重建绑定（base / emissive / mr / occlusion 四个 array SRV +
    // MVP buffer + IBL 三张全局图）。
    // v4 F.2b：emissive array 为空时用 base 兜底（无自发光几何的 slice 指向白层，不影响画面）。
    // v5 G2 收尾：mr array 同理——无 MR 贴图的几何其 slice 指向白层（采样 (1,1) → 零扰动）。
    // v6 批次 3 步 1：occlusion array 同理——无遮蔽贴图的几何其 slice 指向白层（.r = 1 → 零扰动）。
    // v6 批次 3 步 2：normal array 同理——无贴图时 CPU 侧把有效强度写 0 ⇒ 扰动 xy 归零（零扰动）。
    //
    // v5 G3（IBL）：三张图**不是 array、不折顶点**——它们是独立的 `TextureCube`/`Texture2D`，
    // 全局唯一、整帧不变。GL 端的约束是"不能 per-draw 换纹理"，而这组资源根本不需要 per-draw
    // 切换 ⇒ 挂在**帧级 SRB**（本函数）上即可，与三个 array 同一条路径、同样安全。
    // 采样器走 PSO 的 immutable 表（DG 按 `<纹理名>_sampler` 自动关联），故不在本函数绑定。
    bool bind_texture(Diligent::ITextureView* base_srv, Diligent::ITextureView* emissive_srv,
                      Diligent::ITextureView* mr_srv, Diligent::ITextureView* occlusion_srv,
                      Diligent::ITextureView* normal_srv,
                      Diligent::ITextureView* ibl_irradiance_srv,
                      Diligent::ITextureView* ibl_prefiltered_srv, Diligent::ITextureView* ibl_brdf_srv);

    // ---------------------------------------------------------------------
    // v5 G3：**天空盒背景**（全屏三角形，单独一遍）—— 与 `ModernPipeline::draw_sky` 同语义，
    // 差异只在 GL 的送达方式：combined sampler + **immutable sampler 烘焙进 PSO**
    //（挂在 `g_sky_tex` 上，DG 按 `<纹理名>_sampler` 自动关联）⇒ SRB 里只绑 `SkyParams` + 源图。
    //
    // 调用时机：**清屏之后、任何物体之前**（关深度测试，不做深度比较 ⇒ 无跨端差异源）。
    // 为什么它不碰「DG GL 不按 draw 重放状态」那条约束（gl_backend.md §8.3/§8.5）：整帧只有这
    // 一遍，且它自带完整状态集（SetPipelineState → Commit → Draw），前后不存在"同 PSO 内换状态"。
    void draw_sky(Diligent::IDeviceContext* ctx, const asg::mat4& view_proj,
                  Diligent::ITextureView* sky_srv);

    // 内置 PSO：按 **(是否双面 × 阵列寻址模式 × 是否透明)** 取——三者都是**材质级常量**且**都只能
    // 落在 PSO 状态里**（DG GL 不按 draw 重放状态）⇒ 与 `double_sided` 同一套路（见 material_util.h）。
    // 索引：剔除 [0]=单面（背面剔除）/[1]=双面（不剔除）；寻址由 pso_address_variant() 给（0..2）；
    // 透明 [0]=不透明（关混合、写深度）/[1]=BLEND（开混合、不写深度，v6 批次 1 步骤 2）。
    Diligent::IPipelineState* pso(bool double_sided, asg::AddressMode address,
                                  bool transparent = false) const noexcept
    {
        return pso_[double_sided ? 1u : 0u][pso_address_variant(address)][transparent ? 1u : 0u];
    }

    // ===== 实例化 PSO（v6 `V6.5` 步 3，GL 端）=====
    // 与 `pso()` 同一套变体维度（剔除 × 阵列寻址 × 透明 = 12），但**独立一支**：多三个**逐实例率**
    // 输入元素（槽 1，stride 48）与一个**不同的 VS**（`record_vs_gl_instanced.hlsl`：局部坐标 +
    // 矩阵整槽）⇒ 是另一个 PSO（实测：逐实例元素属 PSO 维度，`verification/instancing.md` P4）。
    //
    // ⚠️ **惰性创建**（首次用到才建）：GL 端一份 PSO 就是一个 GLSL program + VAO，12 份实例化变体若在
    // `create()` 里一次建齐，会让**每个**场景的首帧成本与驻留翻倍 —— 而多数场景没有实例化几何。
    // 这正是"旁路面越小越好"（`planning/instancing.md` §14.4 `d`）的落地形态。
    // ⚠️ 必须**渲染线程**调用（创建 GPU 资源）。
    // 资源签名与主 PSO **相同**（顶点属性不进 SRB 签名，VS 的 cbuffer 同为 `SceneAttribs`）⇒ 直接
    // 复用主 `srbs_`（同寻址变体）—— 因此本档**不**建独立的 SRB 集合（与 T1 的情形不同）。
    Diligent::IPipelineState* pso_instanced(bool double_sided, asg::AddressMode address, bool transparent);

    // T1 契约轨（`asg_*()` ABI，docs/planning/t1_contract_abi.md）：按 shader 文件名为材质取独立 PSO
    // ——**VS 复用内置 GL VS**（record_vs_gl.hlsl），PS 为 asg 的 T1 包装入口（同上拼装）。
    // 非 T1 文件（T2 a/b）返回 nullptr（GL 不支持，调用方告警并回退内置）。
    // ⚠️ 创建 GPU 资源 → 必须**主线程**调用。`pass` 取代原先的 `bool create_if_missing`
    //（v6 V6.3 M2 `α`，两态语义见 `dg_context.h` 的 `Pass`）：`Pass::Record`（worker 录制期）
    // 只查缓存、绝不创建；未命中返回 nullptr 由调用方回退内置。
    // `transparent`：v6 批次 1 步骤 2（BLEND 档）——混合开关与深度写同为 PSO 状态 ⇒ 各一份 PSO。
    Diligent::IPipelineState* t1_pso_for(const std::string& shader_file, bool double_sided,
                                         asg::AddressMode address, bool transparent, Pass pass);
    // 指定用户 shader（文件名，相对 shaders/）在本管线的落地状态（v4 F.4 收尾）。
    // T1 轨：成功建 PSO → t1_psos_；被契约校验拒绝（含非 T1 的 T2 文件）→ rejected_shaders_。
    [[nodiscard]] UserShaderState user_shader_state(const std::string& shader_file) const
    {
        for (const auto& entry : t1_psos_)
        {
            if (std::get<0>(entry.first) == shader_file)
            {
                return UserShaderState::Active;
            }
        }
        if (rejected_shaders_.count(shader_file) != 0)
        {
            return UserShaderState::Rejected;
        }
        return UserShaderState::NotRequested;
    }

    // 取本次 draw 所用 PSO 对应的 SRB（越界/未建返回 nullptr；index 0 = 单线程路径）。
    // ⚠️ 必须与本次 draw 所用 PSO **同寻址变体**：immutable sampler 的描述是 DG **资源签名**的
    // 组成部分，变体之间签名不同 ⇒ 拿别的变体的 SRB 去 draw 会触发 DG 的 SRB 兼容性断言
    //（2026-09-15 实测）。展平规则：path_index * k_pso_address_variants + pso_address_variant(address)。
    // v6 批次 3 步 1：**加 PSO 维度**。SRB 由 PSO 签名创建，而 T1 的 GL 包装 PS 只引用 ABI 里的
    // 资源（base/emissive/MR/IBL）—— 遮蔽**不进 T1 ABI**（D82）⇒ DG 把 `g_occlusion_tex` 从
    // T1 PSO 里剔除 ⇒ 用主 PSO 建的 SRB 去 draw T1 会触发 DG 的 `DvpVerifySRBCompatibility`
    // 断言（2026-10-12 实测：`gpu_t1`/`gpu_t1_mt`/`gpu_t1_params_set` 全红）。故 T1 的每个 PSO
    // 各持**自己的一套 SRB**（`t1_srbs_`），与现代端 `material_srb(pso, ...)` 的 PSO-keyed 设计对齐。
    Diligent::IShaderResourceBinding* srb(size_t path_index, asg::AddressMode address,
                                          Diligent::IPipelineState* pso) const noexcept;
    Diligent::IBuffer* mvp_buffer() const noexcept { return mvp_buffer_; }
    // E.4 灯光参数 uniform（DYNAMIC，每帧每录制 ctx Map 一次；帧粒度，GL 安全）。
    Diligent::IBuffer* light_buffer() const noexcept { return light_buffer_; }
    // v5 G2 收尾：多光源数组（布局见 light_array.h；同 DYNAMIC + 每帧 Map）。
    Diligent::IBuffer* light_array_buffer() const noexcept { return light_array_buffer_; }
    size_t srb_count() const noexcept { return srbs_.size(); }

private:
    Diligent::IRenderDevice* device_ = nullptr;
    RenderTargetDesc target_desc_{};
    size_t num_srbs_ = 1;

    // 内置 PSO：[剔除 2] × [阵列寻址 k_pso_address_variants] × [透明 2]（见 pso()）。
    Diligent::RefCntAutoPtr<Diligent::IPipelineState> pso_[2][k_pso_address_variants][2];
    // 内置 VS：T1 材质的 PSO 复用它（VS 由 asg 固定提供）。
    Diligent::RefCntAutoPtr<Diligent::IShader> vs_shader_;
    // 实例化档（v6 `V6.5` 步 3）：另一支 VS + 惰性 PSO 表 + 它的装配模板 + 两份 PS
    //（剔除维度走 `RasterizerDesc.CullMode` —— v7 `C30` 起不再换 PS，`ps_cull_shader_` 已删除）。
    Diligent::RefCntAutoPtr<Diligent::IShader> vs_instanced_shader_;
    Diligent::RefCntAutoPtr<Diligent::IShader> ps_shader_;
    std::map<std::tuple<unsigned, unsigned, unsigned>, Diligent::RefCntAutoPtr<Diligent::IPipelineState>>
        instanced_psos_;
    // **按 [寻址变体][透明] 各一份**：immutable sampler 与透明档的 Blend/深度写都在 desc 里
    //（与 `pso_template_` 不同，后者只按寻址分，因为它只为 T1 复用、透明维度由 T1 自己设）。
    Diligent::GraphicsPipelineStateCreateInfo pso_template_instanced_[k_pso_address_variants][2]{};
    // PSO 创建模板：create() 装配一次（布局/资源变量/immutable sampler 都是契约常量，
    // 指向 create() 内的 **static** 数组 → 生命周期安全），T1 只替换 pPS。
    // **按寻址模式各一份**：immutable sampler 表随寻址模式变（其余字段相同）。
    Diligent::GraphicsPipelineStateCreateInfo pso_template_[k_pso_address_variants]{};
    bool has_pso_template_ = false;
    // T1 材质 PSO 缓存（key = (**shader 文件名**, 是否双面, 阵列寻址模式, 是否透明)）与"已拒绝"备忘
    //（避免重复报错刷屏）。四个维度都是 PSO 状态 ⇒ 任一变化都必须另建 PSO。
    std::map<std::tuple<std::string, bool, asg::AddressMode, bool>,
             Diligent::RefCntAutoPtr<Diligent::IPipelineState>>
        t1_psos_;
    std::set<std::string> rejected_shaders_;
    // 为一个 PSO 建该签名下的一套 SRB（每录制路径一套）。**容忍变量缺失**：主 PSO 变量齐全，
    // 而 T1 的 GL 包装 PS 只引用 ABI 内资源（D82：遮蔽不进 ABI）⇒ 其 PSO 签名不含
    // `g_occlusion_tex`，强行绑定会建出与 PSO 不符的 SRB（DG 断言，2026-10-12 实测）。
    bool build_srbs_for_pso(
        Diligent::IPipelineState* pso, size_t path_count,
        std::vector<Diligent::RefCntAutoPtr<Diligent::IShaderResourceBinding>>& out);

    // `bind_texture` 绑过的 SRV（T1 的 PSO 可能在绑贴图**之前**（预热期）或之后创建，建其 SRB
    // 时需复用同一批视图）。
    Diligent::ITextureView* base_srv_ = nullptr;
    Diligent::ITextureView* emissive_srv_ = nullptr;
    Diligent::ITextureView* mr_srv_ = nullptr;
    Diligent::ITextureView* occlusion_srv_ = nullptr;
    Diligent::ITextureView* normal_srv_ = nullptr;
    Diligent::ITextureView* ibl_irradiance_srv_ = nullptr;
    Diligent::ITextureView* ibl_prefiltered_srv_ = nullptr;
    Diligent::ITextureView* ibl_brdf_srv_ = nullptr;

    // T1 PSO 的 SRB：key = PSO（其 cache key 已含寻址变体 ⇒ 这里只需每录制路径一套，不再乘变体）。
    std::map<Diligent::IPipelineState*,
             std::vector<Diligent::RefCntAutoPtr<Diligent::IShaderResourceBinding>>>
        t1_srbs_;

    // 每录制路径一个 SRB（索引 0 = 单线程/immediate；其余对应 worker deferred）。
    std::vector<Diligent::RefCntAutoPtr<Diligent::IShaderResourceBinding>> srbs_;

    // v7 `M2`：**实例化 PSO 的专属 SRB**（按 PSO 指针索引）。
    // 为什么不能复用 `srbs_`：实例化 PSO 的签名多一个 `g_instances`（SSBO，VS）⇒ 与主 PSO 签名
    // 不同，GL 后端会在 `CommitShaderResources` 里断言 `DvpVerifySRBCompatibility`（实测）。
    // 与 `t1_srbs_` 同一套做法（按 PSO 各持一份）。
    std::map<const Diligent::IPipelineState*,
             std::vector<Diligent::RefCntAutoPtr<Diligent::IShaderResourceBinding>>>
        instanced_srbs_;
    Diligent::RefCntAutoPtr<Diligent::IBuffer> mvp_buffer_;
    // E.4 灯光参数 uniform（cbuffer LightParams，20 floats = 80B）。
    Diligent::RefCntAutoPtr<Diligent::IBuffer> light_buffer_;
    // v5 G2 收尾：多光源数组（cbuffer LightArray，见 backend/light_array.h）。
    Diligent::RefCntAutoPtr<Diligent::IBuffer> light_array_buffer_;

    // v5 G3：天空盒背景（懒建于 draw_sky 首帧；与材质 SRB 无关 —— 整帧只有这一遍）。
    Diligent::RefCntAutoPtr<Diligent::IPipelineState> sky_pso_;
    Diligent::RefCntAutoPtr<Diligent::IShaderResourceBinding> sky_srb_;
    Diligent::RefCntAutoPtr<Diligent::IBuffer> sky_params_buffer_;
    bool sky_unavailable_ = false; // 建失败 → 只报一次，之后静默跳过（不每帧刷屏）
};

} // namespace backend
} // namespace asg
