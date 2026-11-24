// C5 验收示例：程序化棋盘格贴图盒子。
// 走通「顶点 → 纹理 → 采样」的端到端链路：程序化生成棋盘格像素（Array2D<ubvec4>，
// RGBA8，零新依赖）→ 包成 Image → 挂到 create_box 立方体 → Viewer 渲染。
// 验收：贴图盒子六面呈棋盘格，纹理方向正确（UV 无翻转/错位），随相机旋转正常。
//
// 渲染后端可选（对齐 DG 官方 -m 参数约定，与 viewer/gl_minimal 一致）：
//   checker_texture            # 默认 OpenGL
//   checker_texture -m d3d12 / gl / vk / webgpu

#include <asg/app/quickstart.h> // v7 `V7.11`：相机/灯光/Esc/轨道相机 的默认组合
#include <asg/backend/render_engine.h>
#include <asg/config/argv_utf8.h> // v8：中文路径（argv 编码转换）
#include <asg/config/command_line.h>
#include <asg/core/array2d.h>
#include <asg/nodes/geometry.h>
#include <asg/nodes/geometry_builder.h>
#include <asg/state/image.h>
#include <asg/state/sampler.h>

#include <cstdint>

namespace
{

// RGBA8 纹理格式的 VkFormat 数值（VK_FORMAT_R8G8B8A8_UNORM = 37）。
// record_traversal 的 ensure_texture 据此映射 TEX_FORMAT_RGBA8_UNORM。
constexpr uint32_t k_rgba8_unorm = 37;

// 程序化生成棋盘格像素（RGBA8）：size × size 像素，每格 cell 像素，黑白交替。
// 返回 Array2D<ubvec4>，properties.format 置为 RGBA8_UNORM，供 Image 构造继承。
asg::ref_ptr<asg::Array2D<asg::ubvec4>> make_checker_image(uint32_t size, uint32_t cell)
{
    auto pixels = asg::Array2D<asg::ubvec4>::create(size, size);
    pixels->properties.format = k_rgba8_unorm; // 格式声明（backend 据此建 RGBA8 纹理）

    // 黑白两色（ubvec4 每通道 uint8，0~255）。
    const asg::ubvec4 black{0, 0, 0, 255};
    const asg::ubvec4 white{255, 255, 255, 255};

    // 行主序填充：第 (i,j) 像素，(i/cell + j/cell) 奇偶决定黑白。
    for (uint32_t j = 0; j < size; ++j)
    {
        for (uint32_t i = 0; i < size; ++i)
        {
            const bool is_black = ((i / cell) + (j / cell)) % 2 == 0;
            pixels->at(i, j) = is_black ? black : white;
        }
    }
    return pixels;
}

// 构建场景：一个贴棋盘格纹理的单位立方体（create_box 自带 24 顶点 + UV + 36 索引）。
asg::ref_ptr<asg::Node> build_scene()
{
    auto image = asg::Image::create(make_checker_image(256, 32)); // 8×8 棋盘格
    auto sampler = asg::Sampler::create(); // 默认：mag = min = Linear，max_anisotropy = 0

    // ⚠️ **已知观感（2026-10-09 人眼抽验，`roadmap_v5` V5.3.3 ⇒ CHANGELOG C45）**：
    //    贴图是 **256²**（每格 32 px）⇒ **贴近看**时每格被拉到 100+ 屏幕像素（≈3~4× 放大），
    //    而 `Linear` 放大只对 2×2 texel 加权 ⇒ 看起来"糊"。**这是放大过滤的正常表现，不是缺陷**：
    //    改成 `Filter::Nearest` 会变成**块状**（棋盘格"本该有的"锐利边界，更利于判读 UV 方向 / 无错位）。
    //    **缩小侧不受影响** —— 普通纹理走**全 mip 链**（`backend/texture_cache.cpp` 的
    //    `build_mip_chain_rgba8`）⇒ 远看**不闪**。
    // 若将来要"贴脸也锐"：属**资产 / 采样策略**（提高分辨率 + 各向异性 + mip bias）——
    //    `Sampler` 目前裁掉了 `mipmapMode` / `mipLodBias` / `anisotropyEnable`（见 `state/sampler.h` 头部）。
    // 处置（用户拍板 2026-10-09）：**本示例不改行为**，只留本注释（`roadmap_v6.md` §B.3 的 V6.12~V6.15 类"随手项"可另行评估）。

    auto box_geom = asg::create_box();
    box_geom->image = image;
    box_geom->sampler = sampler;

    auto root = asg::Group::create();
    root->add_child(box_geom);
    return root;
}

// 命令行解析（`-m`）已收口到库内 `config::CommandLine`（v6 `V6.16` `C3` 余项）：
// 本示例不再自带 `parse_backend`，读法见 `main` 开头。

} // namespace

int main(int argc, char* argv[])
{
    // Windows 上 `argv` 是系统 ANSI（中文即 GBK）⇒ 中文路径会在此处损坏；
    // 转 UTF-8 后再交给 `CommandLine` / `Path`（见 argv_utf8.h 的说明）。
    asg::config::ArgvUtf8 utf8_args(argc, argv);
    argc = utf8_args.argc();
    argv = utf8_args.argv();
    // ⚠️ **本示例刻意用最短路径**（v7 `V7.11` 的 `quickstart`）：相机 / 默认灯光 / Esc / 轨道相机
    // 都由 `asg::show` 兜底 —— 之前这里要手写 20+ 行样板，且必须**知道**要装那两个事件处理器。
    // 想接更细的控制（自定义处理器、多视图、逐帧回调）→ 照 `quickstart.h` 头注释里的"等价手写"退回底层。
    asg::CommandLine command_line(&argc, argv);
    asg::QuickstartOptions options;
    // `-m d3d12|gl|vk|webgpu`（默认 OpenGL = 本示例的既有口径）。
    options.backend = asg::backend_from_name(command_line.value("gl", {"-m", "--mode"}),
                                             asg::RenderEngine::Backend::OpenGL);
    // 相机只给"看哪儿、站哪儿"两个点：单位立方体在原点，略侧视以同时看到两个面。
    options.eye = asg::vec3{0.5f, 0.3f, 2.5f};
    options.center = asg::vec3{0.0f, 0.0f, 0.0f};

    return asg::show(build_scene(), options);
}
