#pragma once

// backend 私有组件（v5 G3）：IBL 环境光照的**三张预计算图**（`decisions.md` **D89**）。
//
// ---------------------------------------------------------------------------
// 为什么需要"烘焙"（这是理解本组件的唯一入口）
// ---------------------------------------------------------------------------
// 环境光不是一个常量，而是**半球积分**：L_o = ∫ L_env(l)·f(l,v)·(n·l) dl —— 每个方向的亮度
// 都不同（左边窗户亮、头顶灯亮）。逐像素对半球采样上千次 → 帧率归零。
//
// Karis 的 **split-sum 近似**把积分拆成两项**相乘**，两项各自解耦 ⇒ 可提前算成图：
//
//   等距柱状 env ── PrecomputeCubemaps ──┬→ irradiance cube   （项1 漫反射：半球余弦积分 → 极低频）
//                                        ├→ prefiltered cube  （项1 镜面：**每个 mip 一个 roughness**）
//                                        └→ BRDF LUT          （项2：(N·V, roughness) → (a,b)，与环境无关）
//
// 于是"每像素上千次卷积"变成"每像素 3 次纹理查找"。**预计算不产生任何逐像素着色。**
//
// ---------------------------------------------------------------------------
// 烘焙实现：**自研**（v8，2026-11-08；替代原 DiligentFX `PBR_Renderer::PrecomputeCubemaps`）
// ---------------------------------------------------------------------------
// 为什么自研：`DiligentFX/CMakeLists.txt` 从源码构建时**硬性依赖 DiligentTools**
//（`if(NOT DILIGENT_TOOLS_FOUND) FATAL_ERROR` + `PUBLIC Diligent-AssetLoader/TextureLoader/Imgui`），
// 而 asg 只需要它的 3 个烘焙函数。自研后 DG 依赖面收缩到 **DiligentCore 一个仓库**（可整体
// FetchContent），见 `docs/decisions/backlog.md` 2026-11-08 条。
//
// 三个烘焙 PS（`resources/shaders/asg_ibl_*.hlsl`，数学从 FX 逐式移植：
// `ComputeIrradianceMap.psh` / `PrefilterEnvMap.psh` / Karis split-sum）+ 一个全屏三角形 VS。
// **逐面逐 mip 渲染**（不建 compute / 不用 GS / 不用 `SV_RenderTargetArrayIndex`）—— 与 FX
// 同一手法，也是四端（含 GL）都能跑的原因：cube 的 RTV 按「面 + mip」切片。
//
// **运行时逐像素采样由自研 shader 完成**（`asg_pbr` / `record.hlsl` / `record_ps_gl.hlsl` /
// `asg_abi*.hlsli`）——三张图对本组件而言只是**数据**，就像 texconv 烘出来的三张 dds。
// §13.2 判据（`shader_contract.md`，D86 澄清）：新增资源**只由 asg 声明** ⇒ 不踩"用户自声明
// 第 N 张贴图"那条红线。
//
// ---------------------------------------------------------------------------
// 解耦
// ---------------------------------------------------------------------------
// 只产纹理与 SRV，**不认识材质/SRB**（绑定由各 Path 负责，且是**帧级一次**——三张图全局唯一，
// 不随材质/draw 变化 ⇒ GL 端不需要折进顶点 attribute，见 `gl_compat_path.cpp` 的
// `ScenePipeline::bind_texture` 先例）。
//
// 实跑证据（四端 6/6）：`docs/verification/diligentfx_ibl.md`。

#include <memory>
#include <string>

#include <asg/core/ref_ptr.h>

#include "Common/interface/RefCntAutoPtr.hpp"
#include "Graphics/GraphicsEngine/interface/RenderDevice.h"
#include "Graphics/GraphicsEngine/interface/Texture.h"
#include "Graphics/GraphicsEngine/interface/TextureView.h"

namespace asg
{
class Image;

namespace backend
{

// 契约常量：prefiltered cube 的 **mip 级数**。
// ⚠️ **必须与 `resources/shaders/asg_ibl.hlsli` 的 `ASG_IBL_PREFILTERED_MIP_LEVELS` 相等** ——
// shader 侧用编译期常量做"粗糙度 → mip"映射（**不依赖 `GetDimensions`**：DG 的 GL 后端对它的
// 支持不可靠，曾导致 GL 永远采 mip 0 ⇒ 反射过亮，v5 G3 跨端分歧的根因）。
// 烘焙后 `bake_if_changed` 会**断言**两者相等（不等即 warn），故漂移不会静默。
inline constexpr Diligent::Uint32 k_ibl_prefiltered_mip_levels = 9;

class IblCache
{
public:
    // 程序生成的环境图（等距柱状 2D）参数。
    //
    // 为什么程序生成而不是加载 `.hdr`：项目当前**没有任何 HDR 资产**，而 IBL 链路的第一环
    // 必须有输入。程序生成 ⇒ 零资产依赖、四端不会引入新的差异源、且**方向可自检**
    // （上半天空亮、下半地面暗 ⇒ 烘焙后 +Y 面必然亮于 -Y 面，可用来验证反射方向没搞反）。
    // 将来接 `.hdr` 时只需替换本组件的"输入"这一段。
    struct Sky
    {
        // 天顶色（等距柱状 v=0）/ 地平线色（v=0.5）/ 地面色（v=1）。
        // 约定：DG 的 sphere-map 默认 row 0 = **+Y**（`SphereMapRow0IsNegativeY=false`）。
        float zenith[3] = {0.25f, 0.45f, 0.85f};
        float horizon[3] = {0.80f, 0.85f, 0.92f};
        float ground[3] = {0.15f, 0.15f, 0.17f};
    };

    // device / context：DG 的观察指针（生命周期归 RenderEngine）。**烘焙在主线程做**，
    // context 用于建纹理、逐 mip 逐面提交、以及 BRDF LUT 的初始化。
    IblCache(Diligent::IRenderDevice* device, Diligent::IDeviceContext* context);
    ~IblCache();
    IblCache(const IblCache&) = delete;
    IblCache& operator=(const IblCache&) = delete;

    // （重）烘焙三张图。**环境来源的变更检测内建**：与上次烘焙相同的环境图 → 不重烘，直接返回。
    //
    // environment_image：环境图（等距柱状 **HDR**，`Array2D<vec4>` float 像素）。
    //   - **空** → 用程序生成的渐变天空（`Sky`，默认值即"室外白天"）⇒ 零资产也能跑；
    //   - 非空但像素不是 float（`dynamic_cast` 失败）→ 记 last_error_ 并回退程序天空（不失败）。
    //
    // 返回三态：`Baked` = 本次真的烘了（含**重烘**，即环境来源变了）；`Unchanged` = 与上次同一来源，
    // 指针比较即返回（每帧调用零成本）；`Failed` = 失败（已退化为 1×1 黑，环境项贡献 0、只剩直接光）。
    // 调用方**不必据返回值中止渲染**，只需按 `Baked`/`Failed` 打日志（`Unchanged` 静默，避免刷屏）。
    enum class BakeResult
    {
        Baked,
        Unchanged,
        Failed,
    };
    BakeResult bake_if_changed(const asg::Image* environment_image);

    bool ready() const { return irradiance_.srv != nullptr && prefiltered_.srv != nullptr; }

    // 三张图的 SRV。**恒非空**：烘焙失败时返回 1×1 黑色兜底（见 ensure_fallbacks）——
    // 理由：shader 一定会采它们，而"未绑定的 MUTABLE 资源"在各后端是未定义行为
    //（D3D/VK 空描述符、GL 落到纹理 0）。兜底为黑 = 环境项贡献 0（只剩直接光），
    // 画面明显变暗 → **失败是可见的**（配合 warn 日志），而不是悄悄崩溃或悄悄正确。
    Diligent::ITextureView* irradiance_srv() const
    {
        return irradiance_.srv ? irradiance_.srv : fallback_irradiance_.srv;
    }
    Diligent::ITextureView* prefiltered_srv() const
    {
        return prefiltered_.srv ? prefiltered_.srv : fallback_prefiltered_.srv;
    }
    Diligent::ITextureView* brdf_lut_srv() const
    {
        return brdf_.srv ? brdf_.srv : fallback_brdf_.srv;
    }

    // 环境**源图**（等距柱状 HDR）的 SRV —— 供**天空盒背景**采样（`sky_ps.hlsl`）。
    //
    // 与上面三张是**同一件事的两个用途**：那三张给**物体着色**（烘焙产物），这一张给**背景**。
    // 两者同源 ⇒ "背景看到的"与"物体反射到的"必然一致（这正是天空盒作为**验证手段**的价值）。
    //
    // **恒非空**：烘焙失败时退到 1×1 黑（背景变黑，不崩）。无 `--env` 时它是**程序生成的天空**
    // ⇒ 不带环境图也有天空盒可看（背景不再是一块纯色清屏）。
    Diligent::ITextureView* environment_srv() const
    {
        return environment_.srv ? environment_.srv : fallback_brdf_.srv;
    }

    // prefiltered cube 的 mip 级数：shader 侧算 `roughness → mip` 需要
    // （`SampleLevel(prefiltered, R, roughness * (mip_count - 1))`）。
    // 亦可由 shader 内 `GetDimensions` 自取；两条路都留，便于两端对齐。
    Diligent::Uint32 prefiltered_mip_count() const { return prefiltered_mip_count_; }

    const std::string& last_error() const { return last_error_; }

private:
    struct Cached
    {
        Diligent::RefCntAutoPtr<Diligent::ITexture> texture;
        Diligent::RefCntAutoPtr<Diligent::ITextureView> srv;
    };

    // 隐藏 FX 依赖：`DiligentFX/PBR/interface/PBR_Renderer.hpp` **只在 .cpp 里 include**
    // （头文件前向声明即可），避免 FX 头扩散到所有 backend 翻译单元。
    struct Impl;

    // CPU 生成等距柱状天空（RGBA32F，v=0 天顶）。返回 false = 分配/建纹理失败。
    bool create_environment(const Sky& sky, Cached& out);

    // 由环境图（float 像素）建等距柱状源纹理（RGBA32F）。返回 false = 像素类型不符 / 建纹理失败。
    bool create_environment_from_image(const asg::Image& image, Cached& out);

    // 环境**源纹理**的公共落地：float RGBA 像素 → RGBA32F 2D 纹理 + **完整 CPU mip 链**。
    //
    // ⚠️ mip 链是**必需**的，不是优化：FX 的 `PrefilterEnvMap.psh` 用
    //    `SampleLevel(env, L, 按采样立体角算出的 mip)` 采源图（抗噪点）。源纹理只有 1 级时
    //    那些级别是**未定义行为**，且后果**与资产相关**：程序生成的渐变天空够光滑、看不出差别；
    //    一换高频 HDR（如 3200×1600 的实拍天空盒）就暴露 —— 实测 `vk↔gl` 超限 **4.24%**（限 2%）。
    bool create_environment_texture(const float* pixels, Diligent::Uint32 width, Diligent::Uint32 height,
                                    const char* name, Cached& out);

    // 建 1×1 黑色兜底（cube ×2 + 2D ×1），懒建一次。失败只记 last_error_（不再递归兜底）。
    bool ensure_fallbacks();

    // ---------------------------------------------------------------------
    // 自研烘焙（v8）：三条 PSO（BRDF / irradiance / prefilter）+ 一个 DYNAMIC cbuffer
    // ---------------------------------------------------------------------
    // 懒建一次；失败置 `bake_unavailable_`（后续 bake 直接返回 Failed，不再反复重试刷日志）。
    bool ensure_bake_pipelines();

    // 跑一遍全屏三角形（w×h 的渲染目标）。`face` / `roughness` 写进 cbuffer 的
    // `g_ibl_bake`；`env_params` 取自成员 `env_*`。
    bool draw_bake_pass(Diligent::ITextureView* rtv, Diligent::IPipelineState* pso,
                        Diligent::IShaderResourceBinding* srb, bool bind_env, float face, float roughness,
                        Diligent::Uint32 width, Diligent::Uint32 height);

    // BRDF LUT（与环境无关，2D RGBA16F）。
    bool bake_brdf(Cached& out);
    // cube（irradiance 或 prefiltered）：逐面（prefiltered 再逐 mip）渲染。
    bool bake_cube(Cached& out, const char* name, Diligent::Uint32 dim, Diligent::Uint32 mip_levels,
                   bool prefilter);

    Diligent::IRenderDevice* device_ = nullptr;
    Diligent::IDeviceContext* context_ = nullptr;
    std::unique_ptr<Impl> impl_;

    Cached irradiance_;
    Cached prefiltered_;
    Cached brdf_;
    // 环境**源图**（等距柱状 HDR；程序生成的天空也是同一形态）—— 保留下来供天空盒背景采样。
    // 之前它只作烘焙输入、建在局部变量里随用随弃 ⇒ 背景没得可用（v5 G3 补）。
    Cached environment_;
    // 烘焙失败时的 1×1 黑色兜底（懒建一次；使上述 accessor 恒非空，理由见 accessor 注释）。
    Cached fallback_irradiance_;
    Cached fallback_prefiltered_;
    Cached fallback_brdf_;
    Diligent::Uint32 prefiltered_mip_count_ = 0;

    // 自研烘焙（v8）：当前环境源图的尺寸/mip 数 → 烘焙 cbuffer 的 `g_ibl_env_params`。
    Diligent::Uint32 env_width_ = 0;
    Diligent::Uint32 env_height_ = 0;
    Diligent::Uint32 env_mip_count_ = 1;
    // 烘焙管线懒建失败后置真：后续 bake 直接返回 Failed（不反复重试刷日志）。
    bool bake_unavailable_ = false;

    std::string last_error_;

    // 环境来源与变更检测（v5 G3：环境图可在运行期更换 —— 换了就自动重烘一次）。
    Sky sky_{};               // 无环境图时的程序天空参数（默认 = 室外白天）
    bool ever_baked_ = false; // 是否烘过（首次必烘，含"空来源"）
    // v6 V6.3 M2 保活（`mt_upload.md` §4.2）：持**上次烘焙所用的环境图**的强引用 ——
    // 变更检测靠指针比较，持它就保证被比较的指针永不悬垂（`ever_baked_` 仍必要：区分
    // "从未烘过"与"以空来源烘过"）。上游 release 后新 `Image` 无法复用同一地址 ⇒ 不会把
    // 新图误判成"同一张、跳过重烘"。
    asg::ref_ptr<const asg::Image> baked_from_;

};

} // namespace backend
} // namespace asg
