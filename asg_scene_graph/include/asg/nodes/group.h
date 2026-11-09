#pragma once

#include <asg/core/copy_op.h>
#include <asg/animation/animation.h> // v7 `V7.5`：SkeletonData（骨架引用，蒙皮）
#include <asg/export.h>
#include <asg/nodes/node.h>

#include <cstddef>
#include <cstdint>
#include <limits>
#include <vector>

namespace asg
{

// ---------------------------------------------------------------------------
// Group
//
// 场景图组合节点，参考 vsg::Group 设计。持有一组子节点（ref_ptr<Node>），
// 覆写 traverse 递归遍历所有子节点，使 Visitor 能触达整棵子树。
//
// 与 VSG 原版差异（M1 裁剪 + io 阶段 9 回补）：
//   - 子节点容器改用 std::vector（暂缓 Allocator 亲和性分配器，普通 vector 足够）；
//   - children 改为私有成员 + children() 只读 getter（对齐 asg 命名规范，
//     VSG 原版为 public 成员）；
//   - compare / read/write 序列化：io 阶段 9 回补（对齐 VSG readObjects/
//     writeObjects 语义，asg 显式循环，见 08_io_mapping.md「引爆全库」）；
//   - 暂缓模板迭代器构造与 set_child/get_child/remove_child（M1 仅需 add_child）。
// ---------------------------------------------------------------------------
class ASG_API Group : public Inherit<Node, Group>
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

    // 替换第 index 个子节点（越界忽略）。PagedLOD 异步加载完成后回填用。
    void set_child(std::size_t index, ref_ptr<Node> child);

    // 子节点只读访问（getter，snake_case，不加 get_ 前缀）。
    const Children& children() const noexcept { return children_; }

    // 递归遍历：对每个子节点调用 accept(visitor)，驱动双重派发深入子树。
    void traverse(Visitor& visitor) override;
    void traverse(ConstVisitor& visitor) const override;

    // 类名（RTTI），用于调试输出与类型识别。
    const char* class_name() const noexcept override;

    // 序列化（io 阶段 9 回补）：子节点数量 + 逐个 child 读写。对齐 VSG
    // readObjects/writeObjects 语义，asg 用显式循环（见 08_io_mapping.md）。
    void read(Input& input) override;
    void write(Output& output) const override;

    // 三态比较（对齐 VSG compare_pointer_container）：子节点数量 + 逐元素
    // 内容比较（ref_ptr 解引用递归 compare），支撑树级 round-trip 验收。
    int compare(const Object& rhs) const override;

    // ---- 渲染分桶（v7 `V7.3`，对齐 VSG `Layer` / OSG `setRenderBinDetails`）----
    //
    // **作用域**：设在本 Group 上 ⇒ 其**整棵子树**继承（遍历时按路径生效，与 `Node::mask`
    // 同口径：节点被多个父引用时按路径各算一次）。
    // **继承**：未设 ⇒ 用父级；根上未设 ⇒ `(0, 0)`（= 现有行为，画面逐位不变）。
    // **覆盖**：内层**整体覆盖**外层（bin 与 value 一起，同 VSG `Layer`）。
    //
    // 排序键（**必须**是这个次序，见 `planning/layering.md` §4.5 与独立评审）：
    //   先分「不透明 / 透明」两段（混合不可交换，且透明 PSO 关深度写），
    //   段内再 `bin 升 → value 升 → 自然序`。
    // ⚠️ **不能**让 bin 比 alpha 更粗：否则后一个 bin 的不透明物会把前一 bin 的半透明
    //    颜色直接覆盖（透明档 `DepthWriteEnable=false`，见 `modern_pipeline.cpp`）。
    //
    // ⚠️ 已知边界（本版只做 Group）：裸 `Geometry` 直挂 root 时无法单独分桶 ——
    //    需要时给它套一个 `Group`。将来若确有需求，再考虑提升到 `Geometry`（**不是** `Node`）。
    void set_render_bin(std::int32_t bin, float value = 0.0f) noexcept
    {
        render_bin_ = bin;
        render_bin_value_ = value;
    }
    bool has_render_bin() const noexcept { return render_bin_ != k_no_render_bin; }
    std::int32_t render_bin() const noexcept { return render_bin_; }
    float render_bin_value() const noexcept { return render_bin_value_; }

    // ---- 蒙皮（v7 `V7.5`）----
    // glTF 的 `skin` 是**节点级**（同一 mesh 可被不同 node 用不同 skin）⇒ 与 bin 同样挂在 Group、
    // 随遍历继承（子树生效，内层覆盖外层）。
    // 持有的是**引用**而非下标（对齐 `vsg::JointSampler`）：
    // 直接消灭「skin 缺 joints 时下标前移」的错位隐患。
    void set_skeleton(ref_ptr<SkeletonData> skeleton) noexcept { skeleton_ = std::move(skeleton); }
    bool has_skeleton() const noexcept { return skeleton_ != nullptr; }
    const SkeletonData* skeleton() const noexcept { return skeleton_.get(); }

protected:
    // 析构设为 protected（与 Node 一致）：生命周期经 ref_ptr 管理。
    ~Group() override;

private:
    // "未设"哨兵：避免额外的 `has_` 标志 ⇒ `int32 + float` 恰好 +8B/Group（无 padding）。
    static constexpr std::int32_t k_no_render_bin = std::numeric_limits<std::int32_t>::min();

    Children children_;
    std::int32_t render_bin_ = k_no_render_bin;
    float render_bin_value_ = 0.0f;
    // 骨架引用（空 = 非蒙皮）。
    ref_ptr<SkeletonData> skeleton_;
};

} // namespace asg