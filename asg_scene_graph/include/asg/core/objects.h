#pragma once

// ---------------------------------------------------------------------------
// Objects：Object 集合容器（对齐 VSG vsg/core/Objects.h）。
//
// 用途：无类型约束的 `ref_ptr<Object>` 子对象列表容器（比 Group 的 Node
// 列表更通用，可承载任意 Object 派生对象，如把一组命令/状态/数据挂到场景）。
// traverse 逐一 accept 子对象，read/write 按 Object 引用序列化（与 Group 的
// children 列表同构）。asg 暂无直接消费者，按「完整 core」补齐。
//
// 与 VSG 原版的差异（记录于 01_core_mapping.md「Objects」段）：
//   - 不提供 traverse(RecordTraversal&)：asg backend RecordTraversal 非
//     Visitor 体系（同 External 决策）。
//   - read/write 用显式循环而非 readObjects/writeObjects 容器模板（asg io
//     阶段 6 已裁该模板，08_io_mapping.md；属性名 child_count/child 与
//     Group::read/write 一致）。
//   - addChild 改 snake_case add_child；class_name() 返回完整名 "asg::Objects"
//     （同 Group/IoOptions）。
// ---------------------------------------------------------------------------

#include <asg/core/inherit.h>

#include <cstddef>
#include <vector>

namespace asg
{

// Object 集合容器（见文件头注释）。
class ASG_API Objects : public Inherit<Object, Objects>
{
public:
    explicit Objects(size_t num_children = 0);

    // 子对象容器（公共数据成员，VSG 生态风格直接读写）。
    using Children = std::vector<ref_ptr<Object>>;
    Children children;

    // 便利追加子对象。
    void add_child(ref_ptr<Object> child) { children.push_back(child); }

    // 遍历子对象（Object::traverse 为空，Objects 覆写逐一 accept）。
    void traverse(Visitor& visitor) override;
    void traverse(ConstVisitor& visitor) const override;

    // 序列化（与 Group::read/write 同构）：读写子对象数量与逐个 Object 引用。
    void read(Input& input) override;
    void write(Output& output) const override;

    // 类名（对齐 Group/IoOptions 完整名）。
    const char* class_name() const noexcept override;

protected:
    ~Objects() override;
};

} // namespace asg
