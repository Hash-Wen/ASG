#pragma once

// backend 私有组件（v4 F.2b 现代端）：per-image 独立纹理 + CPU 生成的 mip 链。
//
// 与 TextureBank（GL 兼容路径：单 Texture2DArray + 顶点 slice）相对：现代端为每张贴图建一张
// 独立 ITexture（`TEX_FORMAT_RGBA8_UNORM_SRGB`，含 mip 链），由 per-material SRB 直接绑定
//（现代端支持按 draw 切换绑定；GL 不重放绑定故走 array + slice 折入）。无贴图几何统一用
// 共享的 1×1 白纹理兜底。
//
// mip 用 **CPU box filter** 生成（不用 DG GenerateMips）：四端算法一致、对拍可控，
// 且不要求纹理带 RENDER_TARGET 绑定。
//
// 解耦：本组件只产纹理与 SRV，不认识材质/SRB（绑定由 ModernPipeline/ModernPath 负责）。

#include <cstdint>
#include <map>
#include <vector>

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

class TextureCache
{
public:
    // device：DG 渲染设备观察指针（生命周期归 RenderEngine）。
    explicit TextureCache(Diligent::IRenderDevice* device);
    ~TextureCache();
    TextureCache(const TextureCache&) = delete;
    TextureCache& operator=(const TextureCache&) = delete;

    // 取 image 的 SRV（含 mip；按 Image 指针缓存）。image 为空 / 无数据 / 非 RGBA8 /
    // 创建失败 → 返回白纹理 SRV（调用方无需再判空）。
    // **sRGB 格式**：用于颜色贴图（base / emissive），采样时自动 decode 到线性。
    Diligent::ITextureView* ensure_srv(const asg::Image* image);

    // v5 G2 收尾：**线性（非 sRGB）**版本，用于 MR 贴图——roughness/metallic 是线性数据，
    // 若按 sRGB 采会被误解码（G/B 值被提亮）→ 粗糙度/金属度取值错误。缓存与白色兜底均与
    // sRGB 版**分离**（同一 Image 在两套缓存里各有一份纹理，格式不同）。
    Diligent::ITextureView* ensure_srv_linear(const asg::Image* image);

    // ---------------------------------------------------------------------
    // v6 V6.3 M3b：**只查不建**（录制期用）
    // ---------------------------------------------------------------------
    // 与 `ensure_srv(_linear)` 的**唯一**差别 = 未命中时**不创建**，直接给白纹理兜底：
    //   - `Ready`（命中，含"此前建失败"的空条目）→ 缓存里那个 SRV（可能就是 nullptr）；`Invalid`
    //     （无像素 / 非 RGBA8）→ 白兜底 —— 这两种结果与 `ensure_srv` 逐位相同；
    //   - `NeedPrep`（真未命中）→ **白兜底**（`ensure_srv` 会当场建，这里不建）。
    //
    // 为什么需要：① 分帧额度生效时，本帧被挡住的贴图**不该**在录制期被顺手建出来（那会把刚削掉的
    // 尖刺加回来；且录制期在 worker 线程上建资源直接违反 §9 的硬约束）；② 它让"**预热段是唯一创建
    // 点**"从注释变成可执行事实（与 `Pass::Record` 的语义对齐，见 `dg_context.h`）。
    // 额度 `0`（不限，默认）时预热段必然建齐 ⇒ 录制期一律命中 ⇒ 与改动前逐位相同。
    // ⚠️ 命中"此前建失败"的空条目时返回 nullptr（与 `ensure_srv` 一致，调用方自会走兜底）。
    Diligent::ITextureView* find_srv(const asg::Image* image);
    Diligent::ITextureView* find_srv_linear(const asg::Image* image);

    // ---------------------------------------------------------------------
    // v6 V6.3 M3a：贴图 CPU 准备的**三段式**（对齐 `GeometryCacheModern` 的 begin/prepare/commit）
    // ---------------------------------------------------------------------
    // 为什么拆：mip 链 box filter 是 CPU 准备的**主体**（`verification/upload_probe.md` 实测：
    // CPU 准备占串行成本 40~91%），而它此前整段挂在 `ensure_srv` 里同步做 ⇒ 新贴图首次出现时
    // 是主线程上的可见卡顿。拆开后只有阶段 B（纯数据降采样）能上 worker：
    // 阶段 A（查缓存）与阶段 C（建纹理、插表、保活）仍是渲染线程的活。
    //
    // ⚠️ 阶段 B 只读 `level0` 指向的源像素、只写自己的 `job.levels`：不碰 `device_`、不碰缓存表、
    //    不记账（`upload_ms` 是进程级非原子累加器，worker 上写即数据竞争 ⇒ 并行批次的那段墙钟
    //    由编排器在 `parallel_for` 外面记，同 `GeometryCacheModern::prepare_interleaved`）。
    enum class TextureStage
    {
        Ready,    // 命中（含"此前建失败"的空条目）：不需要 B/C
        NeedPrep, // 未命中：`job` 已填，走 B → C
        Invalid,  // 无像素 / 非 RGBA8：调用方走白纹理兜底
    };

    // 一次贴图预热的**流转件**：`begin` 在渲染线程填，`prepare` 在 worker 上跑，`commit` 回渲染线程。
    struct TextureJob
    {
        const asg::Image* image = nullptr;    // 阶段 A：缓存键 + 保活对象
        bool srgb = true;                     // 阶段 A：颜色（sRGB）还是数据（UNORM）
        const std::uint8_t* level0 = nullptr; // 阶段 A：**只读**观察指针（源 Image 生命周期由调用方保证）
        std::uint32_t width = 0;
        std::uint32_t height = 0;
        std::vector<std::vector<std::uint8_t>> levels; // 阶段 B：完整 mip 链（各级像素）
    };

    // 阶段 A —— **渲染线程**：查缓存 + 填 `job`。`linear` 语义同 `ensure_srv_linear`。
    // ⚠️ 同一帧内同一 `(image, linear)` 只允许取到一个 `NeedPrep`：未命中的 job 还**没进**缓存表，
    //    重复调用会重复打包 ⇒ 调用方自行去重（见 `ModernPath` 的收集段）。
    TextureStage begin_texture(const asg::Image* image, bool linear, TextureJob& out_job);

    // 阶段 B —— **任意线程**：纯数据 box filter。
    void prepare_texture(TextureJob& job) const;

    // 阶段 C —— **渲染线程**：建纹理 + 插表 + 保活。返回该 image 的 SRV（失败 → 白纹理兜底）。
    Diligent::ITextureView* commit_texture(TextureJob& job);

    // 共享 1×1 白纹理 SRV（无贴图几何兜底；sRGB 白 = 采样返回 1.0）。
    Diligent::ITextureView* white_srv();    // 线性白色兜底（语义同上，格式 UNORM；无 MR 贴图时乘 1.0f 浮点精确 → 零扰动）。
    Diligent::ITextureView* white_srv_linear();

private:
    struct Cached
    {
        Diligent::RefCntAutoPtr<Diligent::ITexture> texture;
        Diligent::RefCntAutoPtr<Diligent::ITextureView> srv;
        // v6 V6.3 M2 保活（`mt_upload.md` §4.2）：条目持**源 `Image`** 的强引用 ——
        // 缓存键 = `Image` 指针 ⇒ 上游 release 后键不会指向已释放内存。
        // ⚠️ 单向引用：`Image` 是纯数据，绝不反向持本缓存。白纹理条目 source 为空。
        asg::ref_ptr<const asg::Image> source;
    };

    // 建含 mip 链的独立纹理 —— **只做 GPU 创建**（CPU mip 链已由阶段 B 算好，见 `levels`）。
    // `levels[0]` = level 0；级数即 `MipLevels`。失败返回 false。srgb 决定像素格式。
    bool create_texture(const asg::Image& image, bool srgb,
                        const std::vector<std::vector<std::uint8_t>>& levels, Cached& out);

    // ensure_srv(_linear) / white_srv(_linear) 的共用实现（linear 表示不按 sRGB 采）。
    Diligent::ITextureView* ensure_srv_impl(const asg::Image* image, bool linear);

    // find_srv(_linear) 的共用实现（**只查不建**，见上方说明）。
    Diligent::ITextureView* find_srv_impl(const asg::Image* image, bool linear);
    Diligent::ITextureView* white_srv_impl(bool linear);

    Diligent::IRenderDevice* device_ = nullptr;
    // key = Image 对象指针（贴图数据生命周期由场景持有）。两套缓存按格式分离。
    std::map<const void*, Cached> cache_;
    std::map<const void*, Cached> cache_linear_;
    Cached white_;
    Cached white_linear_;
};

} // namespace backend
} // namespace asg
