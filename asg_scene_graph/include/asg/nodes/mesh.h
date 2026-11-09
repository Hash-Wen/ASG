#pragma once

// ---------------------------------------------------------------------------
// Mesh —— 物体节点（含多个 primitive，对齐 glTF 2.1 的 `mesh` 多 primitive）
//
// 定位（2026-10-31 `planning/mesh_design.md`）：现代引擎（Unity/UE/Godot/glTF/assimp）
// 都有"物体 = 多个材质部分"这一层，OSG/VSG 的"无 Mesh、多材质物体被拆散"是历史包袱。
// asg 引入 `Mesh` 把多个 `Geometry`（= glTF primitive）聚合为一个物体：
//   - `Mesh` 是场景树**叶子节点**（继承 Node，挂在 Group 下），不是组合容器；
//   - 内部 `primitives_` 是多个 `Geometry`（每个 = 一个 primitive，自带 material）；
//   - `traverse` 遍历 primitives，让收集器/Visitor 触达每个 Geometry。
//
// 与 `Group` 的区别：`Group` 是通用组合（子节点任意 Node），`Mesh` 是"一个物体"
// （子节点只应是 Geometry，语义更具体）。多材质 OBJ/glTF 读入后不再"拆散成 Group"。
// ---------------------------------------------------------------------------

#include <asg/core/copy_op.h>
#include <asg/export.h>
#include <asg/nodes/geometry.h>
#include <asg/nodes/node.h>

#include <cstddef>
#include <vector>

namespace asg
{

class ASG_API Mesh : public Inherit<Node, Mesh>
{
public:
    using Primitives = std::vector<ref_ptr<Geometry>>;

    // 构造：预分配 num_primitives 个 primitive 槽位（对齐 Group(size_t)）。
    explicit Mesh(std::size_t num_primitives = 0);

    // 拷贝构造（配合 CopyOp 克隆体系）：深拷贝 primitive 容器，克隆映射经
    // copyop(rhs.primitives_) 逐元素登记，保证同源 primitive 只克隆一次。
    Mesh(const Mesh& rhs, const CopyOp& copyop = {});

    // 克隆自身（必须覆写，否则 Node::clone 会把 Mesh 切片成 Node）。
    ref_ptr<Object> clone(const CopyOp& copyop = {}) const override;

    // 追加一个 primitive（Geometry）。参数按值传递，接受 ref_ptr<Geometry> 的移动。
    void add_primitive(ref_ptr<Geometry> primitive);

    // primitive 只读访问。
    const Primitives& primitives() const noexcept { return primitives_; }

    // 递归遍历：对每个 primitive 调用 accept(visitor)，驱动双重派发触达每个 Geometry。
    void traverse(Visitor& visitor) override;
    void traverse(ConstVisitor& visitor) const override;

    const char* class_name() const noexcept override;

    // 序列化：primitive 数量 + 逐个 primitive 读写（对齐 Group::read/write 的循环语义）。
    void read(Input& input) override;
    void write(Output& output) const override;
    int compare(const Object& rhs) const override;

protected:
    ~Mesh() override;

private:
    Primitives primitives_;
};

} // namespace asg
