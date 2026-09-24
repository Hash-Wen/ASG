#pragma once

#include <asg/core/asset.h>

#include <asg/export.h>

namespace asg
{

// ---------------------------------------------------------------------------
// Node
//
// 场景图节点基类，参考 vsg::Node 设计。所有场景图类型（Group / Geometry 等）
// 均继承自 Node，经 ref_ptr 管理生命周期。当前为纯数据基类：不持数据成员，
// 不覆写 traverse（Object 已提供空实现，组合节点由 Group 覆写递归遍历），
// 只提供类型标识（class_name）与生命周期约束（protected 析构）。
//
// 与 VSG 原版差异（M1 裁剪）：
//   - 暂缓 read/write 序列化（依赖 io 域，尚未实现）；
//   - 暂缓 compare 覆写（依赖容器比较工具，尚未实现）。
//
// 基类为 `Asset`（D93，2026-09-18）：节点是**会被写出到 glTF 的资产对象** ⇒ 需要
// 携带元数据（glTF `extras`）⇒ 由 `Asset` 提供 `metadata()` / `get_or_create_metadata()`。
// 覆盖范围：`Group` / `Geometry` / `MatrixTransform` / `Camera` / **`Light`（及 4 派生）**
// 全部经本类自动获得（`View` 亦获得，但它不进 glTF，多 8B 无妨）。
// ---------------------------------------------------------------------------
class ASG_API Node : public Inherit<Asset, Node>
{
public:
    Node() = default;

    // 拷贝构造（配合 CopyOp 克隆体系）：委托 Inherit 透传给基类 Object 的
    // 双参数拷贝构造，登记克隆映射并复制基类元数据。实现见 node.cpp。
    Node(const Node& rhs, const CopyOp& copyop);

    // 克隆自身：经 Inherit::create 用拷贝构造新建并返回基类引用。
    ref_ptr<Object> clone(const CopyOp& copyop) const override;

    // 自定义内存分配：按节点亲和性（Nodes）从分配器池分配，提升场景图
    // 遍历的缓存命中率（对齐 VSG ALLOCATOR_AFFINITY_NODES）。
    void* operator new(std::size_t count);
    void operator delete(void* ptr);

    // 类名（RTTI），用于调试输出与类型识别。
    const char* class_name() const noexcept override;

protected:
    // 析构设为 protected（与 Object 一致）：禁止栈上声明与裸 delete，生命周期
    // 只能经 ref_ptr 引用计数归零后的 _attempt_delete 协商删除。
    ~Node() override;
};

} // namespace asg
