#pragma once

#include <memory>
#include <string>

#include <pls/backend/render_engine.h> // UserShaderState（供下方查询方法声明使用）
#include <pls/export.h>
#include <pls/nodes/node.h>

namespace pls
{

// 内部结构前向声明：完整定义在 src/backend/dg_context.h（含 DG 类型，backend 私有）。
// 本公共头只声明不定义，使构造可接收强类型 DG 交接而不泄漏 Diligent 头文件。
struct DgContext;

// ---------------------------------------------------------------------------
// RecordTraversal（backend 域）
//
// 场景遍历 → DG 绘制命令的记录器（对齐 VSG vsg::RecordTraversal）。遍历场景图
// 收集 Geometry 的分离顶点数组，建/复用 DG 缓冲与纹理资源，提交 DrawIndexed。
//
// 与 VSG 原版差异（PLS 决策 D3 砍 Command 体系）：
//   - VSG 用 Geometry 的 DrawIndexed 命令 + DescriptorImage 描述符；PLS 由本类
//     直接消费 Geometry 的分离数组与 image/sampler 纯数据建 DG 资源。
//   - VSG RecordTraversal 记录到 commandBuffer；PLS 直接在 IDeviceContext 执行。
//
// 采用 PIMPL 封装 Diligent 类型：公共接口不暴露 DG 头文件，与 RenderEngine 一致。
// 构造接收 DgContext（RenderEngine 持有的 DG 设备/上下文/交换链），资源生命周期
// 归 RenderEngine，本类只保存观察指针不持有。
// ---------------------------------------------------------------------------
class PLS_API RecordTraversal
{
public:
    // 构造：接收 RenderEngine 持有的 DG 渲染设备/即时上下文/交换链（经 DgContext
    // 传递，见 src/backend/dg_context.h）。三者均可为空（空时不绘制）。
    explicit RecordTraversal(const DgContext& dg_context);
    ~RecordTraversal();

    RecordTraversal(const RecordTraversal&) = delete;
    RecordTraversal& operator=(const RecordTraversal&) = delete;

    // 记录并执行一帧：遍历 view 的场景收集几何，上传分离数组/MVP，绑定管线与
    // 纹理（无纹理几何用 1×1 白纹理兜底），DrawIndexed 后交换链呈现。
    // MVP 从 view->camera() 提取（projection_matrix × view_transform），按 Diligent
    // 的 NDC 约定构造（Y 向上），不做翻转。
    // **返回是否真的提交了这一帧**（false = 提前退出：无 view / 拿不到渲染目标 / 设备未就绪 /
    // 路径未建）。用途：窗口"首帧后再显示"的判据（`Window::render_frame`）—— 若这一帧什么都没画，
    // 显示出来就是**空白窗口**（"白屏一闪"的成因之一），故必须由调用方知道。
    [[nodiscard]] bool record(const ref_ptr<View>& view);

    // 交换链尺寸变化（窗口 resize 时调用，转发到内部交换链）。
    void resize(int width, int height);

    // 指定用户 shader（文件名，相对 shaders/）在当前渲染路径上的落地状态（v4 F.4 收尾）。
    // 转发给内部 RenderPath；路径尚未创建时返回 NotRequested。
    [[nodiscard]] UserShaderState user_shader_state(const std::string& shader_file) const;

private:
    struct Impl;
    std::unique_ptr<Impl> impl_;
};

} // namespace pls
