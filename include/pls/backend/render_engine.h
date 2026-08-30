#pragma once

#include <memory>

#include <pls/export.h>
#include <pls/maths/mat4.h>
#include <pls/nodes/node.h>

namespace pls
{

// ---------------------------------------------------------------------------
// RenderEngine
//
// 封装 Diligent Engine 的渲染后端：创建设备/交换链、清屏并呈现一帧、处理窗口
// 尺寸变化。支持在 D3D11 / D3D12 / OpenGL / Vulkan 后端间切换。
//
// 采用 PIMPL 封装 Diligent 类型，公共接口不暴露 Diligent 头文件，使用方只需
// 传入原生窗口句柄。窗口创建（GLFW 等）由调用方负责，本类只接收窗口句柄。
// ---------------------------------------------------------------------------
class PLS_API RenderEngine
{
public:
    // 可选渲染后端。
    enum class Backend
    {
        D3D11,
        D3D12,
        OpenGL,
        Vulkan,
    };

    // 创建指定后端的引擎实例，默认 Vulkan。
    explicit RenderEngine(Backend backend = Backend::Vulkan);
    ~RenderEngine();

    RenderEngine(const RenderEngine&) = delete;
    RenderEngine& operator=(const RenderEngine&) = delete;

    // 用原生窗口句柄（Windows 下为 HWND）初始化设备与交换链。返回是否成功。
    bool initialize(void* native_window_handle, int width, int height);

    // 渲染一帧：遍历场景图收集几何顶点，上传 MVP 并绘制呈现。scene_root 可为空
    // （仅清屏）；view_proj_matrix 为列主序 MVP（内部会做 NDC Y 方向翻转适配）。
    void render_frame(const ref_ptr<Node>& scene_root, const mat4& view_proj_matrix);

    // 处理交换链尺寸变化（窗口 resize 时调用）。
    void resize(int width, int height);

    // 是否已成功初始化。
    bool is_initialized() const noexcept;

private:
    struct Impl;
    std::unique_ptr<Impl> impl_;
};

} // namespace pls
