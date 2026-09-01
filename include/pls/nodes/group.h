#pragma once

#include <pls/core/copy_op.h>
#include <pls/export.h>
#include <pls/nodes/node.h>

#include <cstddef>
#include <vector>

namespace pls
{

// ---------------------------------------------------------------------------
// Group
//
// 场景图组合节点，参考 vsg::Group 设计。持有一组子节点（ref_ptr<Node>），
// 覆写 traverse 递归遍历所有子节点，使 Visitor 能触达整棵子树。
//
// 与 VSG 原版差异（M1 裁剪 + io 阶段 9 回补）：
//   - 子节点容器改用 std::vector（暂缓 Allocator 亲和性分配器，普通 vector 足够）；
//   - children 改为私有成员 + children() 只读 getter（对齐 PLS 命名规范，
//     VSG 原版为 public 成员）；
//   - compare / read/write 序列化：io 阶段 9 回补（对齐 VSG readObjects/
//     writeObjects 语义，PLS 显式循环，见 08_io_mapping.md「引爆全库」）；
//   - 暂缓模板迭代器构造与 set_child/get_child/remove_child（M1 仅需 add_child）。
// ---------------------------------------------------------------------------
class PLS_API Group : public Inherit<Node, Group>
{
public:
    using Children = std::vector<ref_ptr<Node>>;

    // 构造：预分配 num_children 个子节点槽位（对齐 VSG Group(size_t)）。
    explicit Group(size_t num_children = 0);

    // 拷贝构造（配合 CopyOp 克隆体系）：深拷贝子节点容器，克隆映射经
    // copyop(rhs.children_) 逐元素登记，保证同源子节点只克隆一次。
    Group(const Group& rhs, const CopyOp& copyop = {});

    // 克隆自身（必须覆写，否则 Node::clone 会把 Group 切片成 Node）：
    // 经 Inherit::create 用拷贝构造新建。
    ref_ptr<Object> clone(const CopyOp& copyop) const override;

    // 追加子节点。参数按值传递，接受 ref_ptr<Node> 及其派生（Group/Geometry）
    // 的隐式向上转型。
    void add_child(ref_ptr<Node> child);

    // 子节点只读访问（getter，snake_case，不加 get_ 前缀）。
    const Children& children() const noexcept { return children_; }

    // 递归遍历：对每个子节点调用 accept(visitor)，驱动双重派发深入子树。
    void traverse(Visitor& visitor) override;
    void traverse(ConstVisitor& visitor) const override;

    // 类名（RTTI），用于调试输出与类型识别。
    const char* class_name() const noexcept override;

    // 序列化（io 阶段 9 回补）：子节点数量 + 逐个 child 读写。对齐 VSG
    // readObjects/writeObjects 语义，PLS 用显式循环（见 08_io_mapping.md）。
    void read(Input& input) override;
    void write(Output& output) const override;

    // 三态比较（对齐 VSG compare_pointer_container）：子节点数量 + 逐元素
    // 内容比较（ref_ptr 解引用递归 compare），支撑树级 round-trip 验收。
    int compare(const Object& rhs) const override;

protected:
    // 析构设为 protected（与 Node 一致）：生命周期经 ref_ptr 管理。
    ~Group() override;

private:
    Children children_;
};

} // namespace pls
