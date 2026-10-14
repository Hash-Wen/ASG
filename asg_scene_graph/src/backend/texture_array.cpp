// TextureBank 实现：base / emissive / mr / occlusion / normal 五个 texture array + slice 映射
//（见 texture_array.h）。

#include "texture_array.h"

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <cstring>
#include <memory>

#include <asg/app/view.h>
#include <asg/core/data.h>
#include <asg/io/logger.h>
#include <asg/nodes/geometry.h>

#include "scene_collect.h"
// v5 G3 续（2026-09-15）：与现代化端**共用同一套** box filter / mip 链构建（见该文件头注释）。
#include "mipmap_util.h"
#include "prep_pool.h"
#include "upload_stats.h"
#include "Graphics/GraphicsEngine/interface/RenderDevice.h"

namespace asg
{
namespace backend
{
namespace
{

// RGBA8 双线性缩放：把源图（src_w×src_h）重采样到 dst_w×dst_h，用于把不同尺寸贴图
// 统一成 texture array 的 slice 尺寸。行主序、每像素 4 字节。同尺寸时直接 memcpy。
// 像素中心对齐（(x+0.5)*sw/dw - 0.5），边界 clamp。
void bilinear_resize_rgba8(const uint8_t* src, uint32_t src_w, uint32_t src_h, uint8_t* dst,
                           uint32_t dst_w, uint32_t dst_h)
{
    if (dst_w == 0 || dst_h == 0)
    {
        return;
    }
    if (src_w == dst_w && src_h == dst_h)
    {
        std::memcpy(dst, src, static_cast<size_t>(dst_w) * dst_h * 4);
        return;
    }
    const auto clamp = [](int v, int lo, int hi) { return v < lo ? lo : (v > hi ? hi : v); };
    for (uint32_t y = 0; y < dst_h; ++y)
    {
        float sy = (static_cast<float>(y) + 0.5f) * static_cast<float>(src_h) /
                       static_cast<float>(dst_h) -
                   0.5f;
        const int y0 = clamp(static_cast<int>(std::floor(sy)), 0, static_cast<int>(src_h) - 1);
        const int y1 = clamp(y0 + 1, 0, static_cast<int>(src_h) - 1);
        const float fy = sy - static_cast<float>(y0);
        for (uint32_t x = 0; x < dst_w; ++x)
        {
            float sx = (static_cast<float>(x) + 0.5f) * static_cast<float>(src_w) /
                           static_cast<float>(dst_w) -
                       0.5f;
            const int x0 = clamp(static_cast<int>(std::floor(sx)), 0, static_cast<int>(src_w) - 1);
            const int x1 = clamp(x0 + 1, 0, static_cast<int>(src_w) - 1);
            const float fx = sx - static_cast<float>(x0);

            const uint8_t* p00 = src + (static_cast<size_t>(y0) * src_w + static_cast<uint32_t>(x0)) * 4;
            const uint8_t* p01 = src + (static_cast<size_t>(y0) * src_w + static_cast<uint32_t>(x1)) * 4;
            const uint8_t* p10 = src + (static_cast<size_t>(y1) * src_w + static_cast<uint32_t>(x0)) * 4;
            const uint8_t* p11 = src + (static_cast<size_t>(y1) * src_w + static_cast<uint32_t>(x1)) * 4;

            uint8_t* o = dst + (static_cast<size_t>(y) * dst_w + x) * 4;
            for (int c = 0; c < 4; ++c)
            {
                const float v = (1.0f - fx) * ((1.0f - fy) * p00[c] + fy * p10[c]) +
                                fx * ((1.0f - fy) * p01[c] + fy * p11[c]);
                o[c] = static_cast<uint8_t>(v + 0.5f);
            }
        }
    }
}

} // namespace

TextureBank::TextureBank(Diligent::IRenderDevice* device, PrepPool* prep_pool)
    : device_(device), prep_pool_(prep_pool)
{
}

TextureBank::~TextureBank() = default;

bool TextureBank::rebuild_bank(const char* name, const std::vector<const void*>& keys, Bank& bank,
                               bool srgb)
{
    // v6 V6.3 M1：本函数整体即"重建纹理阵列"（CPU 打包 + 逐层 mip + GPU 创建）⇒ 整段计时。
    // 调用方按 `images_dirty_` 触发，不会每帧重建（见本文件 `rebuild_banks`）。
    const UploadScope upload_scope;

    // 目标尺寸：所有贴图最大宽高，再向上对齐到 2 的幂（仅全白层时退回 1×1）。
    uint32_t target_w = 1;
    uint32_t target_h = 1;
    for (const void* key : keys)
    {
        const auto* pixel = static_cast<const asg::Data*>(key);
        target_w = std::max(target_w, pixel->width());
        target_h = std::max(target_h, pixel->height());
    }
    const auto next_pow2 = [](uint32_t v) {
        uint32_t p = 1;
        while (p < v)
        {
            p <<= 1;
        }
        return p;
    };
    target_w = next_pow2(target_w);
    target_h = next_pow2(target_h);

    const Diligent::Uint32 num_images = static_cast<Diligent::Uint32>(keys.size());
    const Diligent::Uint32 num_layers = num_images + 1; // +1 全白兜底层
    const size_t layer_bytes = static_cast<size_t>(target_w) * target_h * 4;
    const Diligent::Uint32 mip_count = backend::mip_level_count(target_w, target_h);

    // 运行确认日志（重建很罕见 ⇒ 不是每帧日志）：打印 array 实际尺寸 / 层数 / mip 数 **与每个源图尺寸**。
    // 为什么连源图尺寸一起打：array 要求所有层同尺寸 ⇒ 小于目标尺寸的源图会被**放大**重采样，
    // 而现代化端用**原生尺寸**纹理 ⇒ 高细节小图（如 512² 的脸部贴图落在 1024² array 里）在 GL 端
    // 会被模糊掉。这是**静默**偏差（不报错、只在画面/对拍上体现），必须能从日志里核出来。
    {
        std::string sources;
        for (Diligent::Uint32 i = 0; i < num_images; ++i)
        {
            const auto* pixel = static_cast<const asg::Data*>(keys[i]);
            if (i != 0)
            {
                sources += ", ";
            }
            sources += std::to_string(pixel->width()) + "x" + std::to_string(pixel->height());
        }
        asg::info("[gl] array '{}' ({}): {} image(s) [{}] -> {}x{} x {} layers, {} mips", name,
                  srgb ? "sRGB" : "linear", num_images, sources, target_w, target_h, num_layers,
                  mip_count);
    }

    // 为每个 slice 准备初始数据（先全白填充，再对真实贴图缩放覆盖）。
    std::vector<std::vector<std::uint8_t>> slices(num_layers, std::vector<std::uint8_t>(layer_bytes, 255));
    // v6 V6.3 M3a：逐层独立（各写自己的 `slices[i]`，无共享）⇒ 可摊到 worker，**同帧汇合**。
    // 工作量口径 = 目标层字节数（重采样是 O(target_w×target_h)，源尺寸只影响采样步长）。
    if (prep_pool_ != nullptr)
    {
        const std::size_t resize_bytes = static_cast<std::size_t>(num_images) * layer_bytes;
        prep_pool_->parallel_for(num_images, resize_bytes,
                                 [&keys, &slices, target_w, target_h](std::size_t index)
                                 {
                                     const auto* pixel = static_cast<const asg::Data*>(keys[index]);
                                     bilinear_resize_rgba8(static_cast<const std::uint8_t*>(pixel->data_pointer()),
                                                           pixel->width(), pixel->height(), slices[index].data(),
                                                           target_w, target_h);
                                 });
    }
    else
    {
        for (Diligent::Uint32 i = 0; i < num_images; ++i)
        {
            const auto* pixel = static_cast<const asg::Data*>(keys[i]);
            bilinear_resize_rgba8(static_cast<const uint8_t*>(pixel->data_pointer()), pixel->width(),
                                  pixel->height(), slices[i].data(), target_w, target_h);
        }
    }

    // v5 G3 续（2026-09-15）：为每个 slice 生成**完整 mip 链** —— 修掉「GL 端贴图无 mip 链」
    //（`backlog.md` 2026-09-14：高细节贴图缩小采样时 GL 取全分辨率内容 ⇒ 与现代化端明显不同、
    //  且 GL 画面本身闪烁/噪点）。过滤算法与现代化端**同一份实现**（`mipmap_util.h`）⇒ 不会引入
    //  "两套 mip 算法不一致"的新差异。
    // 上传顺序遵 DG 约定：**slice 主序、mip 次序**（子资源下标 = `slice * MipLevels + mip`），
    // 依据 = GraphicsEngineOpenGL 的 `Texture2DArray_GL/TextureCubeArray_GL` 与 WebGPU 实现的取址方式。
    // v6 V6.3 M3a：同样逐层独立 ⇒ 并行产出 `chains[i]`，再由本线程顺序拼接进扁平的 `mips`
    //（拼接只是 move ⇒ O(层数)；让 worker 直接 `push_back` 到共享的 `mips` 才是数据竞争）。
    // 工作量口径 = 源层字节数 × 4/3（box filter 读 level 0 全量，之后逐级减半）。
    std::vector<std::vector<std::vector<std::uint8_t>>> chains(num_layers);
    if (prep_pool_ != nullptr)
    {
        const std::size_t mip_bytes = static_cast<std::size_t>(num_layers) * layer_bytes * 4 / 3;
        prep_pool_->parallel_for(num_layers, mip_bytes,
                                 [&slices, &chains, target_w, target_h](std::size_t index)
                                 {
                                     chains[index] = backend::build_mip_chain_rgba8(slices[index].data(), target_w,
                                                                                    target_h);
                                 });
    }
    else
    {
        for (Diligent::Uint32 i = 0; i < num_layers; ++i)
        {
            chains[i] = backend::build_mip_chain_rgba8(slices[i].data(), target_w, target_h);
        }
    }
    std::vector<std::vector<std::uint8_t>> mips;
    mips.reserve(static_cast<size_t>(num_layers) * mip_count);
    for (auto& chain : chains)
    {
        for (auto& level : chain)
        {
            mips.push_back(std::move(level));
        }
    }

    Diligent::TextureDesc td;
    td.Name = name;
    td.Type = Diligent::RESOURCE_DIM_TEX_2D_ARRAY;
    td.Width = target_w;
    td.Height = target_h;
    td.ArraySize = num_layers;
    td.MipLevels = mip_count;
    // 颜色贴图（base / emissive）标 sRGB → 采样自动 decode 到线性；MR 是**数据** →
    // UNORM（不 decode，否则 roughness/metallic 被提亮）。
    td.Format = srgb ? Diligent::TEX_FORMAT_RGBA8_UNORM_SRGB : Diligent::TEX_FORMAT_RGBA8_UNORM;
    td.BindFlags = Diligent::BIND_SHADER_RESOURCE;
    td.Usage = Diligent::USAGE_DEFAULT;

    std::vector<Diligent::TextureSubResData> sub_res(mips.size());
    for (Diligent::Uint32 i = 0; i < num_layers; ++i)
    {
        Diligent::Uint32 level_w = target_w;
        for (Diligent::Uint32 mip = 0; mip < mip_count; ++mip)
        {
            const size_t index = static_cast<size_t>(i) * mip_count + mip;
            sub_res[index].pData = mips[index].data();
            // row pitch = **该级**宽 × 4B（逐级减半；写死 level 0 的宽会让 mip 行错位）。
            sub_res[index].Stride = static_cast<Diligent::Uint64>(level_w) * 4;
            level_w = std::max<Diligent::Uint32>(1, level_w / 2);
        }
    }
    Diligent::TextureData tex_data;
    tex_data.NumSubresources = static_cast<Diligent::Uint32>(mips.size()); // = MipLevels × ArraySize
    tex_data.pSubResources = sub_res.data();

    Diligent::RefCntAutoPtr<Diligent::ITexture> new_array;
    device_->CreateTexture(td, &tex_data, &new_array);
    if (!new_array)
    {
        return false;
    }
    Diligent::RefCntAutoPtr<Diligent::ITextureView> new_srv(
        new_array->GetDefaultView(Diligent::TEXTURE_VIEW_SHADER_RESOURCE));
    if (!new_srv)
    {
        return false;
    }

    bank.texture.Release();
    bank.srv.Release();
    bank.texture = std::move(new_array);
    bank.srv = std::move(new_srv);
    bank.slice_of_image.clear();
    // v6 V6.3 M2 保活：层序映射（键 = 像素 `Data` 指针）与它持有的强引用**整体替换** ——
    // 这样"键有效"与"键对应的数据还在"始终同进同退，不会出现半新半旧。
    bank.held.clear();
    bank.held.reserve(num_images);
    for (Diligent::Uint32 i = 0; i < num_images; ++i)
    {
        bank.slice_of_image[keys[i]] = i;
        bank.held.emplace_back(static_cast<const asg::Data*>(keys[i]));
    }
    bank.white_slice = num_images; // 末层全白兜底
    bank.ready = true;
    return true;
}

bool TextureBank::rebuild(View& view)
{
    std::vector<const void*> base_keys = collect_base_color_keys(view);
    std::sort(base_keys.begin(), base_keys.end());
    std::vector<const void*> emissive_keys = collect_emissive_keys(view);
    std::sort(emissive_keys.begin(), emissive_keys.end());
    std::vector<const void*> mr_keys = collect_mr_keys(view);
    std::sort(mr_keys.begin(), mr_keys.end());
    std::vector<const void*> occlusion_keys = collect_occlusion_keys(view);
    std::sort(occlusion_keys.begin(), occlusion_keys.end());
    std::vector<const void*> normal_keys = collect_normal_keys(view);
    std::sort(normal_keys.begin(), normal_keys.end());

    if (!rebuild_bank("SceneTextureArray", base_keys, base_, /*srgb=*/true))
    {
        return false;
    }
    if (!rebuild_bank("SceneEmissiveTextureArray", emissive_keys, emissive_, /*srgb=*/true))
    {
        return false;
    }
    // MR array 是**线性**（UNORM）——与上面两个 sRGB array 的关键差异。
    if (!rebuild_bank("SceneMrTextureArray", mr_keys, mr_, /*srgb=*/false))
    {
        return false;
    }
    // occlusion array 同为**线性**（R 通道遮蔽因子是数据，非颜色）。
    if (!rebuild_bank("SceneOcclusionTextureArray", occlusion_keys, occlusion_, /*srgb=*/false))
    {
        return false;
    }
    // normal array 同为**线性**（切线空间扰动法线是数据，非颜色；按 sRGB 采会歪掉扰动方向）。
    // ⚠️ 兜底层是全白 `(1,1,1)`（= 切线空间 (1,1,1)）—— 与其它 bank 一致；**靠 CPU 侧
    //    `effective_normal_scale()` 在"无贴图 ⇒ 0"时把扰动 xy 归零**来保证零扰动（构造性），
    //    不依赖兜底层像素值（见 record.hlsl / record_ps_gl.hlsl 的 TBN 段）。
    if (!rebuild_bank("SceneNormalTextureArray", normal_keys, normal_, /*srgb=*/false))
    {
        return false;
    }
    images_dirty_ = false;
    return true;
}

float TextureBank::resolve_slice(Bank& bank, const Image* image)
{
    if (image == nullptr || !image->data || !image->data->data_available())
    {
        return static_cast<float>(bank.white_slice);
    }
    auto it = bank.slice_of_image.find(image->data.get());
    if (it != bank.slice_of_image.end())
    {
        return static_cast<float>(it->second);
    }
    // 运行期新出现的贴图：标记重建，本帧先采白层（不闪错贴图）。
    images_dirty_ = true;
    return static_cast<float>(bank.white_slice);
}

float TextureBank::resolve_base_slice(Geometry& geometry)
{
    return resolve_slice(base_, base_color_image(geometry));
}

float TextureBank::resolve_emissive_slice(Geometry& geometry)
{
    return resolve_slice(emissive_, emissive_image(geometry));
}

float TextureBank::resolve_mr_slice(Geometry& geometry)
{
    return resolve_slice(mr_, metallic_roughness_image(geometry));
}

float TextureBank::resolve_occlusion_slice(Geometry& geometry)
{
    return resolve_slice(occlusion_, occlusion_image(geometry));
}

float TextureBank::resolve_normal_slice(Geometry& geometry)
{
    return resolve_slice(normal_, normal_image(geometry));
}

} // namespace backend
} // namespace asg
