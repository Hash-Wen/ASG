#pragma once

#include <cstddef>
#include <cstdint>
#include <memory>
#include <string>

#include <asg/core/inherit.h>
#include <asg/core/ref_ptr.h>
#include <asg/export.h>

namespace asg
{

class Data;
class RenderEngine;

// ---------------------------------------------------------------------------
// ComputePass（v7 `V7.1` 的 `S2` 最小面）
//
// 一次 compute 派发 = **compute PSO + SRB + UAV 绑定 + `DispatchCompute`**。PIMPL 封装 DG 类型
// （公共接口不暴露 Diligent 头，同 `RenderEngine`）。
//
// 创建 = `RenderEngine::create_compute_pass(shader_file)`：shader 在 `shaders/` 下，加载走
// `load_compute_shader`（契约 = `Stage::compute`：必含 `g_out`、禁含材质面）。
//
// 用法：`bind_uav(buffer)` → `dispatch(x, y, z)`（**立即**在引擎的立即上下文上派发）。
//
// ⚠️ GL 后端：每次 `dispatch` 前**重设 PSO** —— GL 不重放同 PSO 的 UAV 换绑
//    （`planning/compute.md` §10 的 `S0` 实测结论）。本类内部已处理，调用方无需关心。
// ⚠️ DG 限制：UAV 必须绑 `IBufferView`、mutable 变量不能覆盖绑定 ⇒ 每次 `bind_uav` 重建 SRB
//    （同样已在本类内部处理）。
// ---------------------------------------------------------------------------
class ASG_API ComputePass : public Inherit<Object, ComputePass>
{
public:
    // `Inherit<Object, ComputePass>::create()` 需要能构造 ⇒ 构造函数必须 public（项目惯例，同
    // `Material`）。拷贝构造 / 赋值禁用（PIMPL）。
    ComputePass();
    ~ComputePass() override;
    ComputePass(const ComputePass&) = delete;
    ComputePass& operator=(const ComputePass&) = delete;

    // 绑定输出缓冲（默认资源名 `g_out`）。`buffer` 必须是结构化数组（元素步长 4/8/12/16 字节）。
    // 返回是否成功（未初始化 / 视图创建失败 ⇒ false）。
    bool bind_uav(const ref_ptr<Data>& buffer, const char* name = "g_out");

    // 绑定**输入**缓冲（默认资源名 `g_in`；可选 —— 契约只**必含** `g_out`）。同样是结构化数组。
    // 典型用途：GPU 剔除的 CS 读实例数据、写可见列表。
    bool bind_srv(const ref_ptr<const Data>& buffer, const char* name = "g_in");

    // **外部视图**绑定（`Diligent::IBufferView*` 转 `void*`；保持公共头不暴露 DG 类型）。
    // 用途：同一 GPU 缓冲既要被 compute 写（UAV）、又要被 graphics 读（SRV）时，避免 `bind_uav(Data)`
    // 每调用一次就新建一份缓冲（那样两边不是同一块内存）。GPU 剔除路径就靠这两个入口。
    bool bind_uav_view(void* uav_view, const char* name = "g_out");
    bool bind_srv_view(void* srv_view, const char* name = "g_in");

    // 绑定**常量缓冲**（默认资源名 `g_params`；可选）。`size` 需与实际 cbuffer 一致（建议 16 字节对齐）。
    // 每次 dispatch 前若参数变化，重新调用即可（会重建 cbuffer + SRB）。
    bool bind_uniform(const void* data, std::size_t size, const char* name = "g_params");

    // 在引擎的立即上下文上派发；返回是否成功。
    bool dispatch(std::uint32_t x, std::uint32_t y = 1, std::uint32_t z = 1);

    // 帧内派发用的 group count（`RenderEngine::set_compute_passes` 会调 `dispatch()` 重载用它）。
    void set_dispatch_size(std::uint32_t x, std::uint32_t y = 1, std::uint32_t z = 1);

    // 用 `set_dispatch_size` 设定的尺寸派发（帧内自动调用时用这个）。
    bool dispatch();

    // **内部工厂**：仅供 `RenderEngine::create_compute_pass` 调用，业务方不要直接用。
    static ref_ptr<ComputePass> create_internal(void* device, void* context, const std::string& file,
                                                bool legacy_gl);

private:
    struct Impl;
    std::unique_ptr<Impl> impl_;
};

} // namespace asg
