#pragma once

#include <asg/core/asset.h>
#include <asg/core/mask.h>

#include <asg/export.h>

namespace asg
{

// ---------------------------------------------------------------------------
// Node
//
// 场景图节点基类，参考 vsg::Node 设计。所有场景图类型（Group / Geometry 等）
// 均继承自 Node，经 ref_ptr 管理生命周期。当前为数据基类：除**可见性掩码**
// （`mask_`，对齐 vsg::Node::mask）外不持其它数据成员，不覆写 traverse（Object
// 已提供空实现，组合节点由 Group 覆写递归遍历），只提供类型标识（class_name）
// 与生命周期约束（protected 析构）。
//
// 可见性（v5 能力线「可见性剪枝」，2026-10-08）：
//   - `mask()` / `set_mask()` 是**逐节点数据**（默认 `mask_all` = 全可见），本类
//     **只持数据、不做判定**；
//   - 判定与"沿树收窄/恢复"在 `Inherit::accept` 的**单点掩码门**里（见 inherit.h）
//     ⇒ "组不可见 ⇒ 整棵子树不访问"由**递归前剪枝**实现，无需把 bool 沿树下传；
//   - 位语义供**多视图/多趟**（主视图 / 阴影视图 / 拾取视图各一位）：同一棵树喂不同
//     `Visitor::traversal_mask` 即各判一次；⚠️ 节点被多个父引用（DAG）时按**路径**
//     判定，节点上不存在"有效可见性"这种值。
//
// 与 VSG 原版差异（M1 裁剪）：
//   - 暂缓 read/write 序列化（依赖 io 域，尚未实现）—— ⚠️ 掩码**不参与** asg 原生
//     io 往返与 `compare`（属运行时视图状态）；glTF 侧的标准落点是
//     `KHR_node_visibility.visible`（`planning/target_format_mapping.md` §2.3），
//     落盘待 glTF 写出器补该扩展；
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

    // 场景图节点标识（编译期）：Node 家族 = true ⇒ `Inherit::accept` 施加掩码门
    // （见 core/object.h 的同名标志与 core/inherit.h 的 mask_gate）。
    static constexpr bool is_scene_graph_node = true;

    // 可见性掩码（数据面）：判定在 `Inherit::accept` 的掩码门，本类不做判定。
    // 默认 `mask_all`（全可见）⇒ 不使用掩码的场景与既有一致。
    Mask mask() const noexcept { return mask_; }
    void set_mask(Mask mask) noexcept { mask_ = mask; }

    // 拷贝构造（配合 CopyOp 克隆体系）：委托 Inherit 透传给基类 Object 的
    // 双参数拷贝构造，登记克隆映射并复制基类元数据；**掩码随克隆复制**。
    // 实现见 node.cpp。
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

private:
    // 可见性掩码（逐节点数据；默认全 1 = 全可见）。判定/收窄见 Inherit::accept。
    // ⚠️ 多 8 B：Node 首次持数据成员（VSG 的 vsg::Node 同样持 mask）。
    Mask mask_ = mask_all;
};

} // namespace asg
