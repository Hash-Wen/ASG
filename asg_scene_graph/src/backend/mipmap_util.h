#pragma once

// ---------------------------------------------------------------------------
// backend 私有共享（2026-09-15）：RGBA8 的 **CPU mip 链单点实现**。
// ---------------------------------------------------------------------------
// 为什么要有这个文件（`backlog.md` 2026-09-14「GL 端贴图无 mip 链」）：
//   现代端（`TextureCache`）早就有 CPU box filter mip 链；而 GL 端（`TextureBank` 的 texture array）
//   固定 `MipLevels = 1`（DG 的 GL 后端**不提供** `GenerateMips`，自动生成走 GraphicsTools，本项目不引）。
//   ⇒ 缩小采样时 GL 取到的是**全分辨率**内容、现代端取的是正确 mip ⇒ 高细节贴图（2048² 级）在 GL 上
//   明显变样（实测 DamagedHelmet `vk vs gl` **9.2%** ≫ 2% 档），而且**不只是对拍问题**：GL 画面本身
//   就是"无 mip 的闪烁 / 噪点"（用户实看确认"GL 确实拉跨"）。
//
// 为什么抽成共享文件：GL 端补 mip 时**必须与现代化端用同一套过滤**，否则只是把"无 mip 的差异"换成
// "两套 mip 算法不一致"的新差异。单点实现让这类漂移在**结构上**不可能（同 `pls_ibl.hlsli` 的先例）。

#include <algorithm>
#include <cstdint>
#include <cstring>
#include <vector>

namespace pls
{
namespace backend
{

// RGBA8 单级 box filter 降采样（2×2 平均；奇数尺寸用 clamp 采样边界）。
inline void box_filter_rgba8(const std::uint8_t* src, std::uint32_t sw, std::uint32_t sh,
                             std::uint8_t* dst, std::uint32_t dw, std::uint32_t dh)
{
    for (std::uint32_t y = 0; y < dh; ++y)
    {
        const std::uint32_t y0 = std::min(y * 2, sh - 1);
        const std::uint32_t y1 = std::min(y * 2 + 1, sh - 1);
        for (std::uint32_t x = 0; x < dw; ++x)
        {
            const std::uint32_t x0 = std::min(x * 2, sw - 1);
            const std::uint32_t x1 = std::min(x * 2 + 1, sw - 1);
            const std::uint8_t* p00 = src + (static_cast<size_t>(y0) * sw + x0) * 4;
            const std::uint8_t* p01 = src + (static_cast<size_t>(y0) * sw + x1) * 4;
            const std::uint8_t* p10 = src + (static_cast<size_t>(y1) * sw + x0) * 4;
            const std::uint8_t* p11 = src + (static_cast<size_t>(y1) * sw + x1) * 4;
            std::uint8_t* o = dst + (static_cast<size_t>(y) * dw + x) * 4;
            for (int c = 0; c < 4; ++c)
            {
                const int sum = p00[c] + p01[c] + p10[c] + p11[c];
                o[c] = static_cast<std::uint8_t>((sum + 2) / 4);
            }
        }
    }
}

// 由 level 0（w×h RGBA8）构建**完整** mip 链（逐级 2×2 box filter 直到 1×1）。
// 返回各级像素（`levels[0]` = 原图副本、`levels.back()` = 1×1）；级数 = 本函数与
// `mip_level_count(w, h)` **同一定义** ⇒ 调用方可直接用后者算 `MipLevels`。
// ⚠️ 只处理 RGBA8（本项目贴图口径：`Array2D<ubvec4>`）。
inline std::vector<std::vector<std::uint8_t>> build_mip_chain_rgba8(const std::uint8_t* level0,
                                                                    std::uint32_t width,
                                                                    std::uint32_t height)
{
    std::vector<std::vector<std::uint8_t>> levels;
    levels.emplace_back(static_cast<size_t>(width) * height * 4);
    std::memcpy(levels[0].data(), level0, levels[0].size());
    std::uint32_t level_w = width;
    std::uint32_t level_h = height;
    while (level_w > 1 || level_h > 1)
    {
        const std::uint32_t next_w = std::max<std::uint32_t>(1, level_w / 2);
        const std::uint32_t next_h = std::max<std::uint32_t>(1, level_h / 2);
        levels.emplace_back(static_cast<size_t>(next_w) * next_h * 4);
        box_filter_rgba8(levels[levels.size() - 2].data(), level_w, level_h, levels.back().data(),
                         next_w, next_h);
        level_w = next_w;
        level_h = next_h;
    }
    return levels;
}

// `build_mip_chain_rgba8` 会产出的级数（1×1 也占一级）——供 `TextureDesc::MipLevels` 用。
inline std::uint32_t mip_level_count(std::uint32_t width, std::uint32_t height)
{
    std::uint32_t count = 1;
    while (width > 1 || height > 1)
    {
        width = std::max<std::uint32_t>(1, width / 2);
        height = std::max<std::uint32_t>(1, height / 2);
        ++count;
    }
    return count;
}

} // namespace backend
} // namespace pls
