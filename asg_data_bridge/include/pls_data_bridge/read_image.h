#pragma once

// ---------------------------------------------------------------------------
// HDR 环境图读入（v5 G3，IBL）：把 Radiance `.hdr`（等距柱状）解码成 `pls::Image`（float）。
//
// **为什么加在数据桥而不是 pls 库**：`stb` 的实现只能实例化一次 —— `STB_IMAGE_IMPLEMENTATION`
// 已在 `src/stb_image_impl.cpp` 定义；pls 库若也链 stb 会**重复符号**，而 pls 不可能反向依赖
// 数据桥（桥依赖 pls）。故"解码资产"留在桥（本就是它的职责），backend 只负责上传 + 烘焙。
//
// **产出形态**：`Vec4Array2D`（float RGBA，**线性 HDR**，**不 clamp** 到 [0,1] —— HDR 的全部
// 意义所在：太阳附近的亮度可以是几十上百），供 `pls::AmbientLight::environment_image` 消费，
// 由 `backend/ibl_cache` 烘焙成 irradiance / prefiltered / BRDF LUT 三张图（`decisions.md` D89）。
//
// 与 `write_image.h`（PNG 写出）对称：桥负责资产编解码，pls 只持纯数据。
// ---------------------------------------------------------------------------

#include <pls/io/path.h>
#include <pls/state/image.h>

namespace pls_data_bridge
{

// 读等距柱状 HDR 环境图（Radiance `.hdr` / `.pic`）。失败返回空 `ref_ptr`（不抛，附 warn 日志）。
//
// 约定：输入应为 **2:1 等距柱状投影**（DG 的 sphere-map 输入按 UV 线性映射方向，
// 见 `PrecomputeCubemapsAttribs::SphereMapRow0IsNegativeY`，默认 row 0 = +Y = 天顶）。
// 显式 `desired_channels = 4`：RGB 的 HDR 会补 alpha = 1，保证下游按 RGBA 取像素。
pls::ref_ptr<pls::Image> read_hdr(const pls::Path& filename);

} // namespace pls_data_bridge
