#pragma once

// backend 私有组件（v4 F.2 现代端）：per-draw uniform 槽 + per-material SRB 的 PSO / 缓冲 / 绑定。
//
// 形态（与 ScenePipeline 的 GL 形态相对）：
//   - InputLayout 4 元素（pos/uv/color/normal，stride 44，无 slice 属性）；
//   - 资源变量：SceneAttribs(MVP, VS) + LightParams(PS) + DrawItem(per-draw 槽, **仅 VS**；
//     v4 F.4 走甲后 PS 不再声明，值经 AsgPSInput 传入) 三个 DYNAMIC，
//     以及 g_base_tex / g_emissive_tex / g_mr_tex / g_occlusion_tex / g_normal_tex（独立纹理，
//     PS, MUTABLE）与 g_base_sampler / g_emissive_sampler / g_mr_sampler / g_occlusion_sampler /
//     g_normal_sampler（per-material 采样器，PS, MUTABLE，**非 combined**）；
//   - DrawItem：**槽位通道**（v4 F.3）——每录制路径一组**槽块**（每块
//     `k_draw_item_slots_per_block × k_draw_item_slot_size`，当前 256 × 288 B），块数按需增长
//     （上限 `k_draw_item_max_blocks`）；写块在该块被任何 Commit 引用**之前**一次性
//     `UpdateBuffer` 完成，随后每 draw 只 `SetBufferOffset`（跨块时重绑视图）；
//   - 每材质一个 SRB（含该材质的纹理/采样器 + MVP/灯参/本路径槽缓冲），按
//     (**PSO**, base_tex, emissive_tex, mr_tex, occlusion_tex, normal_tex, sampler) 缓存、每路径各一份；
//   - v4 F.4b（T2a/T2b）：材质可指定**自定义着色程序**（`Material::shader`）→ 按 shader 名缓存独立 PSO；
//     **同一入口按文件形态自动分轨**：给了 `#pragma vertex` = T2b（用户 VS + 用户 PS），
//     否则 = T2a（复用内置 vs_shader_，只换 PS）；两侧均经契约校验，失败回退内置 PSO。
//
// v8（2026-11-24）：DrawItem 已从 **cbuffer 槽** 迁到 **`StructuredBuffer`（SSBO）**
//（`dda5d49`），原先那三条 D3D11 硬约束随之**反转/失效**（D3D11 后端已移除）：
//   ① **现在必须** `USAGE_DEFAULT` + `UpdateBuffer`（原地写）：改用 `USAGE_DYNAMIC` +
//      `Map(DISCARD)` 会在每次 Map 换新分配，而 **SRV 视图仍指向旧地址** ⇒ shader 读到全 0
//     （实测：模型位置对、但 base_color / normal 全 0 ⇒ **全黑**，见 `backlog.md` 2026-11-23 条）。
//      旧约束"不能用 UpdateBuffer"是 D3D11 的 CBV 语义，已随后端删除；
//   ② 「每路径独立槽缓冲」**不再是硬要求**（那是 D3D11 deferred context 的 Map 限制），
//      保留是因为并行录制各 worker 写自己的块仍更简单；
//   ③ **仍然成立**：槽写入必须先于引用该块的 `CommitShaderResources`（逻辑顺序，与后端无关）。
//
// ⚠️ 槽大小**不再受 64 KB 限制**（SSBO 无此上限），见 `draw_item.h` 的说明。

#include <asg/backend/render_engine.h> // UserShaderState（供下方查询方法声明使用）
#include <asg/maths/mat4.h>            // v5 G3：draw_sky 的 view_proj 形参

#include <cstddef>
#include <set>
#include <map>
#include <string>
#include <tuple>
#include <utility>
#include <vector>

#include "Common/interface/RefCntAutoPtr.hpp"
#include "dg_context.h"
#include "draw_item.h"

namespace Diligent
{
struct IBuffer;
struct ITextureView;
struct IDeviceContext;
struct IPipelineState;
struct IRenderDevice;
struct ISampler;
struct IShader;
struct IShaderResourceBinding;
struct ITextureView;
} // namespace Diligent

namespace asg
{

class Sampler;

namespace backend
{

class ModernPipeline
{
public:
    // device：DG 观察指针（生命周期归 RenderEngine）。
    // target_desc：渲染目标颜色/深度格式（PSO 的 RTVFormats/DSVFormat 来源）。
    // num_srbs：需创建的 SRB 数（= 录制路径数 = 1 + worker 数；槽缓冲数与之一一对应）。
    ModernPipeline(Diligent::IRenderDevice* device, const RenderTargetDesc& target_desc,
                   size_t num_srbs = 1);
    ~ModernPipeline();
    ModernPipeline(const ModernPipeline&) = delete;
    ModernPipeline& operator=(const ModernPipeline&) = delete;

    // 惰性建 PSO + MVP/LightParams/槽缓冲（幂等；中途失败释放全部关键资源以便重试）。
    bool create();

    // 内置 PSO：按**是否双面** × **是否透明（BLEND）**取（两者都是 **PSO 状态**而非 per-draw 数据，
    // 见 material_util.h）。索引 = [双面 ? 1 : 0][透明 ? 1 : 0]。
    // v6 批次 1 步骤 2：透明档 = 开 `BlendDesc`（SrcAlpha / InvSrcAlpha）+ **关深度写**
    //（深度测试仍开）⇒ 与不透明档各一份 PSO，互不干扰。
    Diligent::IPipelineState* pso(bool double_sided, bool transparent = false) const noexcept
    {
        return pso_[double_sided ? 1u : 0u][transparent ? 1u : 0u];
    }

    // 实例化版内置 PSO（v6 `V6.5` 步 2，路线 A）：输入布局多三个**逐实例率**元素（槽 1，stride 40）
    // ⇒ 必须与顶点布局分开建档（输入布局是 PSO 维度），但**单列一张表**而**不**进 `pso_` 的
    // [双面][透明] 矩阵做乘性膨胀（键仍只有这两维，见 `planning/instancing.md` §5 待核项的定论）。
    // 只有内置 VS（`record_instanced.hlsl`）配得上它 —— 逐实例属性只喂内置 VS（`I3`）。
    Diligent::IPipelineState* pso_instanced(bool double_sided, bool transparent = false) const noexcept
    {
        return pso_instanced_[double_sided ? 1u : 0u][transparent ? 1u : 0u];
    }
    // v7 `V7.2`：**SSBO 驱动**实例化 PSO（`record_vs_ssbo_instanced.hlsl`）—— 逐实例 T/R/S 从
    // `g_instances` 读、实例索引经 `g_visible`（cull 输出），**无槽 1 顶点属性** ⇒ 可见实例数可由
    // GPU 决定（`DrawIndexedIndirect`）。仅现代三端（GL 不重放 SRV/UAV 绑定）。
    Diligent::IPipelineState* pso_instanced_ssbo(bool double_sided, bool transparent = false) const noexcept
    {
        return pso_instanced_ssbo_[double_sided ? 1u : 0u][transparent ? 1u : 0u];
    }

    // v7 `V7.5`：蒙皮档 PSO（未建或建失败 ⇒ nullptr，调用方必须回退到非蒙皮档）。
    Diligent::IPipelineState* pso_skinned(bool double_sided, bool transparent = false) const noexcept
    {
        return pso_skinned_[double_sided ? 1u : 0u][transparent ? 1u : 0u];
    }

    // SSBO 驱动档的两个 SRB 变量（SHADER_TYPE_VERTEX，DYNAMIC ⇒ 每 draw 可换缓冲）。
    Diligent::IBuffer* mvp_buffer() const noexcept { return mvp_buffer_; }
    Diligent::IBuffer* light_buffer() const noexcept { return light_buffer_; }
    // 多光源数组缓冲（v5 G2 收尾；布局见 backend/light_array.h）。
    Diligent::IBuffer* light_array_buffer() const noexcept { return light_array_buffer_; }
    size_t path_count() const noexcept { return num_srbs_; }

    // 槽位通道容量（= 每块槽数 × 最大块数，见 draw_item.h）。
    static constexpr size_t slot_capacity() noexcept { return k_draw_item_slot_capacity; }

    // **主线程**按需补齐每路径的槽位块（至少 1 块；上限 k_draw_item_max_blocks）。
    // worker 线程禁止创建 GPU 资源 → 必须在录制开始前调用（见 ModernPath::render_frame 预热阶段）。
    bool ensure_slot_blocks(size_t blocks);

    // 每帧开始清空「SRB → 已绑定槽块」备忘（主线程，早于任何录制）。
    // 作用：避免逐 draw 重复 `Set(view)` —— 重复 Set 会让 DG 无法复用已提交的绑定（实测 CPU 约翻倍）；
    // 每帧清空是因为 SRB 可能被别处重建（v8 起槽缓冲用 `UpdateBuffer` 原地写，不再每帧换分配）。
    void begin_frame_slot_binding();

    // 采样器缓存（按 asg::Sampler 指针；空 → 默认 linear+clamp+三线性 mip）。
    Diligent::ISampler* sampler(const asg::Sampler* sampler_desc);

    // 取（或创建）指定自定义着色程序对应的 PSO（v4 F.4b-2，T2a）。
    //   - shader_file 为空 → 返回内置 PSO（pso(double_sided)）；
    //   - 用户 PS 经 load_shader(Platform::modern, Stage::pixel) 加载并过契约校验，
    //     **VS 复用内置 vs_shader_**（用户只写 PS，见 contract §1 T2a）；
    //   - double_sided：**PSO 状态**维度（剔除模式），故同一 shader 的单面/双面各一份 PSO；
    //   - transparent：**PSO 状态**维度（v6 批次 1 步骤 2：混合开关 + 深度写），同理各一份；
    //   - pass：两态（v6 V6.3 M2 α，语义见 `dg_context.h` 的 `Pass`）。`Pass::Prewarm` 仅
    //     **主线程预热阶段**用；`Pass::Record`（录制期）只查缓存，未命中返回 nullptr
    //     （调用方应回退内置 PSO 或跳过该 draw）。取代原先的 `bool create_if_missing`。
    Diligent::IPipelineState* pso_for(const std::string& shader_file, bool double_sided,
                                      bool transparent, Pass pass);

    // ---------------------------------------------------------------------
    // v5 G3：**天空盒背景**（全屏三角形，单独一遍）
    // ---------------------------------------------------------------------
    // 调用时机：**清屏之后、任何物体 draw 之前**（本 PSO **关深度测试**，不做深度比较 ⇒
    // 不需要任何特殊深度约定、也不参与反深度规则，两端口径天然一致）。
    //
    // sky_srv：环境**源图** SRV（`IblCache::environment_srv()`；等距柱状 HDR，整帧不变）。
    // view_proj：帧的 projection × view（各 Path 手里的 `FrameInput::view_proj`）——内部求逆后
    //            写进 `SkyParams`（布局真源 `backend/sky_params.h`）。**背景必须跟随相机**，
    //            所以每帧都要重写这个逆矩阵（64 字节，与 MVP 同级的开销）。
    //
    // 幂等：shader / PSO / SRB / SkyParams buffer 懒建一次；失败只报错并**静默跳过**（不阻断渲染）。
    void draw_sky(Diligent::IDeviceContext* ctx, const asg::mat4& view_proj,
                  Diligent::ITextureView* sky_srv);

    // 取得某材质组合的 SRB（path_index 决定绑哪块槽缓冲）。
    // **pso 决定 SRB 归属**：DG 的 SRB 由 PSO 创建，缓存键含 pso——否则不同 shader 会复用
    // 同一 SRB（跨 PSO 错绑，见 F.4b-2 审查结论）。
    // 创建时绑定：SceneAttribs/LightParams/DrawItem(本路径槽 buffer) + base/emissive/mr/occlusion/normal
    // 纹理 + 采样器 + IBL 三张全局图（v5 G3）。
    // pass 语义同 pso_for（+ 录制期走到 SRB 创建分支会断言失败：那是"预热漏了该 (path, 材质)"）。
    //
    // IBL 说明：三张图**不进 SRB 缓存键**——它们全局唯一、整帧不变（不随材质变化），加进键只会
    // 平白放大缓存。绑定时机：首帧烘焙后、任何材质 SRB 创建之前，故不存在"缓存命中但绑定过期"。
    // ibl_sampler 与 sampler 分开：材质采样器可能是 repeat，而 cube/LUT 必须 clamp（否则环境
    // 边缘出现接缝）。
    Diligent::IShaderResourceBinding* material_srb(size_t path_index, Diligent::IPipelineState* pso,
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
                                                   Diligent::ISampler* ibl_sampler,
                                                   Pass pass);

    // 写入**一块**槽（≤ k_draw_item_slots_per_block 项）：CPU 侧组装 → 一次 `UpdateBuffer`。
    // 每块每帧只写一次；**写块必须先于引用该块的任何 CommitShaderResources**。
    // 返回写入的槽数（0 = 失败或空输入）。
    size_t write_slot_block(Diligent::IDeviceContext* ctx, size_t path_index, size_t block_index,
                            const std::vector<DrawItemData>& items);

    // v7 阴影 `S3`：主 pass 的帧级资源（阴影图 SRV / 比较采样器 / ShadowFrame cbuffer）。
    // 传 nullptr ⇒ 不绑（关闭档；shader 里 `enabled=0` 也保证恒等）。
    void set_shadow_resources(Diligent::ITextureView* srv, Diligent::ISampler* sampler,
                              Diligent::IBuffer* matrix, Diligent::IBuffer* params);

    // v7 `V7.10` 色调映射：把 `(算子, 曝光, 白点)` 写进帧级常量缓冲（16B，指针稳定 ⇒ 无需重绑）。
    // 算子取值与 `asg/render/tonemap.h` 的 `ToneMapOperator` 一致；`0` = 关闭 ⇒ PS 里逐位原样返回。
    void update_tonemap(Diligent::IDeviceContext* context, std::uint32_t op, float exposure,
                        float white_point);

    // 把 SRB 的 DrawItem 变量指向 (path, block, slot)。跨块时重绑缓冲 + 重设范围，块内只改动态偏移
    //（DrawItem 是 DYNAMIC 变量，允许逐 draw 改绑定，不需重建 SRB）。
    void set_draw_item_offset(Diligent::IShaderResourceBinding* srb, size_t path_index, size_t block_index,
                              size_t slot);

    // 指定用户 shader（文件名，相对 shaders/）在本管线的落地状态（v4 F.4 收尾）。
    // T2 轨（a/b 均同）：成功建 PSO → user_psos_；被契约校验拒绝 → rejected_shaders_。
    [[nodiscard]] UserShaderState user_shader_state(const std::string& shader_file) const
    {
        for (const auto& entry : user_psos_)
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

private:
    // 创建 PSO（显式指定 VS 与 PS 与**剔除模式**）：内置 PSO 传内置两者；T2a 传内置 VS + 用户 PS；
    // T2b 传用户 VS + 用户 PS。`double_sided` 决定 CullMode（见 material_util.h）。失败返回空。
    // `instanced`：输入布局额外带三个逐实例率元素（槽 1）⇒ 只给内置实例化 PSO 用。
    // `ssbo_instanced`（v7 `V7.2`）：资源布局额外含 `g_instances` / `g_visible` 两个 VS 变量（DYNAMIC）。
    Diligent::RefCntAutoPtr<Diligent::IPipelineState> create_pso(Diligent::IShader* vs, Diligent::IShader* ps,
                                                                 bool double_sided, bool transparent,
                                                                 const char* name, bool instanced = false,
                                                                 bool ssbo_instanced = false,
                                                                 bool skinned = false);

    // 创建一块槽缓冲：`BIND_SHADER_RESOURCE` + `BUFFER_MODE_STRUCTURED` +
    // `ElementByteStride = k_draw_item_slot_size`，`USAGE_DEFAULT`（见本文件顶部的约束说明）。
    // 失败返回空。
    Diligent::RefCntAutoPtr<Diligent::IBuffer> create_slot_block(const char* name);

    // 取（懒建）某块的单槽窗口视图：`ByteOffset = 0` / `ByteWidth = k_draw_item_slot_size`。
    // 绑它 + `SetBufferOffset(slot * k_draw_item_slot_size)` 才能同时满足 DG 的
    // `VerifyDynamicBufferOffset`（Debug 断言）与 Vulkan samplerless 对齐要求。
    // 失败返回 nullptr（调用方退回默认视图）。
    Diligent::IBufferView* slot_window_view(size_t path_index, size_t block_index);

    // 每路径一块 per-draw 槽缓冲。
    Diligent::ITextureView* shadow_srv_ = nullptr;      // v7 阴影 S3（非所有权）
    Diligent::ISampler* shadow_sampler_ = nullptr;
    Diligent::IBuffer* shadow_matrix_ = nullptr;
    Diligent::IBuffer* shadow_params_ = nullptr;

    // v7 `V7.10` 色调映射参数（`float4: op, exposure, white_point, unused`，16B，帧级）。
    Diligent::RefCntAutoPtr<Diligent::IBuffer> tonemap_buffer_;

    Diligent::IRenderDevice* device_ = nullptr;
    RenderTargetDesc target_desc_{};
    size_t num_srbs_ = 1;

    // 内置 PSO：[是否双面][是否透明]（透明档 = BLEND，见 pso() 注释）。
    Diligent::RefCntAutoPtr<Diligent::IPipelineState> pso_[2][2];
    // 内置**实例化** PSO：同两维键，但输入布局多三个逐实例率元素（见 pso_instanced() 注释）。
    Diligent::RefCntAutoPtr<Diligent::IPipelineState> pso_instanced_[2][2];
    // v7 `V7.2`：**SSBO 驱动**实例化 PSO（无槽 1 元素；逐实例数据走 `g_instances`）。
    Diligent::RefCntAutoPtr<Diligent::IPipelineState> pso_instanced_ssbo_[2][2];
    // v7 `V7.5` 蒙皮（`record_vs_skinned.hlsl` + 关节矩阵 SSBO）。
    Diligent::RefCntAutoPtr<Diligent::IPipelineState> pso_skinned_[2][2];
    Diligent::RefCntAutoPtr<Diligent::IShader> vs_instanced_ssbo_shader_;
    // v7 `V7.5`：蒙皮 VS（`record_vs_skinned.hlsl`）；为空 = 该端不支持蒙皮 ⇒ 回退非蒙皮档。
    Diligent::RefCntAutoPtr<Diligent::IShader> vs_skinned_shader_;
    // 内置 VS shader（用户 PS 复用它建 PSO；T2a：用户只写 PS，VS 由 asg 固定提供）。
    Diligent::RefCntAutoPtr<Diligent::IShader> vs_shader_;
    // 内置**实例化** VS（`record_instanced.hlsl` 的 VS 区；PS 与普通档共用同一编译产物）。
    Diligent::RefCntAutoPtr<Diligent::IShader> vs_instanced_shader_;
    // 用户着色程序 PSO 缓存：key = (**shader 文件名**, 是否双面, 是否透明)——两者都是 PSO 状态，
    // 同一 shader 的各组合各需一份 PSO。
    std::map<std::tuple<std::string, bool, bool>, Diligent::RefCntAutoPtr<Diligent::IPipelineState>> user_psos_;
    // 已被契约校验拒绝过的 shader 文件名：避免逐 draw / 逐录制路径重复报同一条错误（日志刷屏）。
    std::set<std::string> rejected_shaders_;
    Diligent::RefCntAutoPtr<Diligent::IBuffer> mvp_buffer_;
    Diligent::RefCntAutoPtr<Diligent::IBuffer> light_buffer_;
    // 多光源数组（v5 G2 收尾；与 light_buffer_ 并列，见 light_array.h）。
    Diligent::RefCntAutoPtr<Diligent::IBuffer> light_array_buffer_;

    // v5 G3：天空盒背景的独立一套（懒建于 draw_sky 首帧）——它**不参与**材质 SRB 的缓存键，
    // 因为整帧只有这一遍、且与材质无关。见 draw_sky 的注释。
    Diligent::RefCntAutoPtr<Diligent::IPipelineState> sky_pso_;
    Diligent::RefCntAutoPtr<Diligent::IShaderResourceBinding> sky_srb_;
    // 天空 SRB 当前绑的环境图（换环境后 DG 不允许给已提交的 MUTABLE 变量改绑 ⇒ 必须重建 SRB）。
    const void* sky_srv_key_ = nullptr;
    Diligent::RefCntAutoPtr<Diligent::IBuffer> sky_params_buffer_;
    bool sky_unavailable_ = false; // 建失败 → 只报一次，之后静默跳过（不每帧刷屏）
    // 槽位通道：per 录制路径 → per 块（块 0 在 create 时建，其余按需补）。
    std::vector<std::vector<Diligent::RefCntAutoPtr<Diligent::IBuffer>>> draw_item_blocks_;
    // v8（2026-12-01，**WebGPU 专用**）：DG 给 structured buffer 的 SRV 绑的是**整块**
    // bindingSize，而 Dawn 校验 `dynamicOffset + bindingSize <= bufferSize`
    // ⇒ 任何 offset > 0 都被判越界（`Dynamic Offset[3] (512) is out of bounds ...`）⇒ 全黑。
    // 该端改为**每槽一个 `k_draw_item_slot_size` 的子视图**（懒创建），逐 draw `Set(view)` + offset 0；
    // 其余三端仍走 `SetBufferOffset`（零额外开销）。见 `backlog.md` 2026-12-01 条。
    std::vector<std::vector<std::vector<Diligent::RefCntAutoPtr<Diligent::IBufferView>>>>
        draw_item_slot_views_;
    // 每块一个「单槽窗口」SRV 视图（`ByteOffset = 0` / `ByteWidth = k_draw_item_slot_size`）。
    // 为什么必须有（2026-12-07 实测）：DG 的 `VerifyDynamicBufferOffset` 要求
    // `dynamic_offset + viewRange <= bufferSize`，而绑**整块**默认视图（131072 B）后再叠
    // `SetBufferOffset(slot * 512)` 必然越界 ⇒ **Debug 构建下四端全部断言**
    //（`Dynamic offset 512 ... range [512, 131584) ... size 131072`）。
    // 之前注释写「D3D12/VK/GL 无此校验」是**在 Release 下的观察**（Release 里该断言是空操作），
    // 并非这些后端真的允许。绑 512 B 窗口后 offset 最大 130560 仍合法 ⇒ 四端统一。
    // WebGPU 仍走 `draw_item_slot_views_`（每槽一个子视图 + offset 0，行为已实测稳定）。
    std::vector<std::vector<Diligent::RefCntAutoPtr<Diligent::IBufferView>>>
        draw_item_window_views_;
    // ⚠️ **必须是成员，不能用 `static`**：`-q` 四端在**同一进程**里跑四个 engine，
    //    `static` 只初始化一次 ⇒ 会拿到第一个 device 的判定，WebGPU 那一端就又会走偏移路径而崩。
    bool is_webgpu_ = false;

    // 采样器缓存（key = asg::Sampler 指针；空采样器用 default_sampler_）。
    std::map<const asg::Sampler*, Diligent::RefCntAutoPtr<Diligent::ISampler>> samplers_;

    // 「本帧某 SRB 已绑定哪个槽块」备忘：**每录制路径一份**（并行录制时各 worker 只碰自己那份，
    // 避免 map 并发写；每帧清空，见 begin_frame_slot_binding）。
    std::vector<std::map<const void*, size_t>> slot_binding_memo_;
    Diligent::RefCntAutoPtr<Diligent::ISampler> default_sampler_;

    // per-material SRB 缓存：key = (**PSO**, base SRV, emissive SRV, mr SRV, occlusion SRV,
    // normal SRV, sampler, **ibl irradiance/prefiltered/brdf SRV**)，值是**每路径一个** SRB。
    // PSO 进键是必须的：SRB 由 PSO 创建，缺该维度会让不同 shader 复用同一 SRB（跨 PSO 错绑）。
    // ⚠️ **三张 IBL SRV 必须进键**（`backlog.md` 2026-10-22）：它们是**每帧传入**的指针，
    // 而 SRB 只在新建时 `Set` 一次 ⇒ 换环境图（`bake_if_changed` 重新烘焙出**新** SRV）之后，
    // 所有已建 SRB 仍绑**旧纹理** ⇒ 画面还是旧环境、且"替换 LUT 再对拍"这类实验默认失真。
    // v8 ②c：末位新增 clearcoat SRV（per-material 纹理，必须进键，否则换贴图的材质会复用旧 SRB）。
    using MaterialKey = std::tuple<const void*, const void*, const void*, const void*, const void*,
                                   const void*, const void*, const void*, const void*, const void*,
                                   const void*, const void*, const void*, const void*, const void*>;
    std::map<MaterialKey, std::vector<Diligent::RefCntAutoPtr<Diligent::IShaderResourceBinding>>> material_srbs_;

    // 上一次用的三张 IBL SRV（换环境 ⇒ `IblCache` 重新烘焙出**新**指针）。
    // 变化时**清空 `material_srbs_`**：SRB 的创建只允许发生在预热期（`assert(pass==Prewarm)`），
    // 若靠"新 key 在录制期发现未命中"就会在录制期建 SRB ⇒ DG 断言（实测 `VerifyResourceBinding`）。
    // 清空后本帧预热会按新 IBL 重建；同时避免环境反复切换导致缓存无限增长。
    std::array<const void*, 3> ibl_key_{nullptr, nullptr, nullptr};
};

} // namespace backend
} // namespace asg
