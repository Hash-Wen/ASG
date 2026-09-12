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

#include <pls/backend/render_engine.h> // UserShaderState（供下方查询方法声明使用）

#include <map>
#include <set>
#include <string>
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

namespace pls
{
namespace backend
{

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

    // texture array 就绪后为全部 SRB 重建绑定（base / emissive 两个 array SRV + MVP buffer）。
    // v4 F.2b：emissive array 为空时用 base 兜底（无自发光几何的 slice 指向白层，不影响画面）。
    bool bind_texture(Diligent::ITextureView* base_srv, Diligent::ITextureView* emissive_srv);

    // 内置 PSO：按**是否双面**取（`double_sided` 是 **PSO 状态**而非顶点/槽数据，见 material_util.h）。
    // 索引 0 = 单面（背面剔除）/ 1 = 双面（不剔除）。
    Diligent::IPipelineState* pso(bool double_sided) const noexcept
    {
        return pso_[double_sided ? 1u : 0u];
    }

    // T1 契约轨（`pls_*()` ABI，docs/planning/t1_contract_abi.md）：按 shader 文件名为材质取独立 PSO
    // ——**VS 复用内置 GL VS**（record_vs_gl.hlsl），PS 为 PLS 的 T1 包装入口（同上拼装）。
    // 非 T1 文件（T2 a/b）返回 nullptr（GL 不支持，调用方告警并回退内置）。
    // ⚠️ 创建 GPU 资源 → 必须**主线程**调用（worker 录制期传 create_if_missing=false 只查缓存）。
    Diligent::IPipelineState* t1_pso_for(const std::string& shader_file, bool double_sided,
                                         bool create_if_missing);
    // 指定用户 shader（文件名，相对 shaders/）在本管线的落地状态（v4 F.4 收尾）。
    // T1 轨：成功建 PSO → t1_psos_；被契约校验拒绝（含非 T1 的 T2 文件）→ rejected_shaders_。
    [[nodiscard]] UserShaderState user_shader_state(const std::string& shader_file) const
    {
        for (const auto& entry : t1_psos_)
        {
            if (entry.first.first == shader_file)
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

    // 指定索引的 SRB（越界返回 nullptr；no-arg 重载取索引 0 = 单线程路径）。
    Diligent::IShaderResourceBinding* srb(size_t index) const noexcept;
    Diligent::IShaderResourceBinding* srb() const noexcept { return srb(0); }
    Diligent::IBuffer* mvp_buffer() const noexcept { return mvp_buffer_; }
    // E.4 灯光参数 uniform（DYNAMIC，每帧每录制 ctx Map 一次；帧粒度，GL 安全）。
    Diligent::IBuffer* light_buffer() const noexcept { return light_buffer_; }
    size_t srb_count() const noexcept { return srbs_.size(); }

private:
    Diligent::IRenderDevice* device_ = nullptr;
    RenderTargetDesc target_desc_{};
    size_t num_srbs_ = 1;

    // 内置 PSO：索引 0 = 单面（背面剔除），1 = 双面（不剔除）。
    Diligent::RefCntAutoPtr<Diligent::IPipelineState> pso_[2];
    // 内置 VS：T1 材质的 PSO 复用它（VS 由 PLS 固定提供）。
    Diligent::RefCntAutoPtr<Diligent::IShader> vs_shader_;
    // PSO 创建模板：create() 装配一次（布局/资源变量/immutable sampler 都是契约常量，
    // 指向 create() 内的 **static** 数组 → 生命周期安全），T1 只替换 pPS。
    Diligent::GraphicsPipelineStateCreateInfo pso_template_{};
    bool has_pso_template_ = false;
    // T1 材质 PSO 缓存（key = (**shader 文件名**, 是否双面)）与"已拒绝"备忘（避免重复报错刷屏）。
    std::map<std::pair<std::string, bool>, Diligent::RefCntAutoPtr<Diligent::IPipelineState>> t1_psos_;
    std::set<std::string> rejected_shaders_;
    // 每录制路径一个 SRB（索引 0 = 单线程/immediate；其余对应 worker deferred）。
    std::vector<Diligent::RefCntAutoPtr<Diligent::IShaderResourceBinding>> srbs_;
    Diligent::RefCntAutoPtr<Diligent::IBuffer> mvp_buffer_;
    // E.4 灯光参数 uniform（cbuffer LightParams，20 floats = 80B）。
    Diligent::RefCntAutoPtr<Diligent::IBuffer> light_buffer_;
};

} // namespace backend
} // namespace pls
