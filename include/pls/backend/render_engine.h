#pragma once

#include <cstdint>
#include <memory>

#include <pls/export.h>
#include <pls/nodes/node.h>

namespace pls
{

class View;

// ---------------------------------------------------------------------------
// RenderEngine
//
// 封装 Diligent Engine 的渲染后端：创建设备/交换链、清屏并呈现一帧、处理窗口
// 尺寸变化。支持在 D3D11 / D3D12 / OpenGL / Vulkan 后端间切换。
//
// 采用 PIMPL 封装 Diligent 类型，公共接口不暴露 Diligent 头文件，使用方只需
// 传入原生窗口句柄。窗口创建（GLFW 等）由调用方负责，本类只接收窗口句柄。
//
// 渲染链路：render_frame 接收 ref_ptr<View>（对齐 VSG vsg::View 模型，View 内含
// Camera + 场景）。MVP 由内部 RecordTraversal 从 View 的 Camera 提取，调用方无需
// 再手动计算投影×视图矩阵。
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
    // vsync 控制 Present 的 SyncInterval（true = 等垂直同步锁帧，false = 立即呈现）。
    // num_worker_threads > 0 时创建对应数量的 deferred context（E.1b，供并行录制；
    // OpenGL 后端不支持 deferred context，内部忽略该值）。
    bool initialize(void* native_window_handle, int width, int height, bool vsync = true,
                    uint32_t num_worker_threads = 0);

    // 实际可用的 deferred context 数量（== num_worker_threads，OpenGL 恒为 0）。
    [[nodiscard]] uint32_t num_deferred_contexts() const noexcept;

    // 渲染一帧：遍历 view 的场景收集几何顶点，从 view 的 Camera 提取 MVP 并绘制呈现。
    // view 为空时无操作（不初始化/清屏/Flush，见 RecordTraversal::record 注释）。
    // MVP 按 Diligent 的 NDC 约定构造（Y 向上），不做翻转。
    void render_frame(const ref_ptr<View>& view);

    // 处理交换链尺寸变化（窗口 resize 时调用）。
    void resize(int width, int height);

    // 是否已成功初始化。
    [[nodiscard]] bool is_initialized() const noexcept;

private:
    struct Impl;
    std::unique_ptr<Impl> impl_;
};

} // namespace pls
