#pragma once

#include <pls/core/copy_op.h>
#include <pls/maths/vec3.h>
#include <pls/nodes/node.h>

#include <vector>

namespace pls
{

// ---------------------------------------------------------------------------
// Geometry
//
// 场景图叶子节点，参考 vsg::Geometry 设计，但按 PLS 决策 D4 改继承 Node
// （VSG 原版继承 Command，走 state 域 Command 体系，配合 VertexDraw/BufferInfo
// 命令缓冲渲染；PLS 砍掉 Command 体系，Geometry 作为纯数据叶子、自持顶点数组）。
//
// 顶点采用方案 A（交错顶点）：struct Vertex { vec3 position; vec3 color; }，
// 贴近 GPU 交错顶点缓冲，M4 的 RecordTraversal 直接 memcpy 进 Diligent 缓冲，
// 无需二次组装。长远可把「顶点布局」参数化（交错/分离只是布局参数），
// 但 M1 阶段保持最简实现。
//
// 与 VSG 原版差异（M1 裁剪）：
//   - 继承 Command -> 继承 Node（D4 决策）；
//   - BufferInfoList arrays / indices / DrawCommands -> 单个交错顶点数组；
//   - 暂缓 compare / read/write 序列化（依赖容器比较工具与 io 域）。
// ---------------------------------------------------------------------------
class PLS_API Geometry : public Inherit<Node, Geometry>
{
public:
    // 交错顶点：位置 + 颜色（方案 A）。24 字节连续内存，直接对应 DG 交错布局。
    struct Vertex
    {
        vec3 position;
        vec3 color;
    };

    using Vertices = std::vector<Vertex>;

    // 构造：可选传入交错顶点数组（默认空，move 进成员）。
    explicit Geometry(Vertices vertices = {});

    // 拷贝构造（配合 CopyOp 克隆体系）：顶点数组按值复制（纯数据，非对象图
    // 节点，无需逐元素登记克隆映射）。
    Geometry(const Geometry& rhs, const CopyOp& copyop = {});

    // 克隆自身（必须覆写，否则 Node::clone 会把 Geometry 切片成 Node）：
    // 经 Inherit::create 用拷贝构造新建。
    ref_ptr<Object> clone(const CopyOp& copyop) const override;

    // 替换顶点数组（move 进成员）。
    void assign(Vertices vertices);

    // 顶点数组只读访问（getter，snake_case，不加 get_ 前缀）。
    const Vertices& vertices() const noexcept { return vertices_; }

    // 类名（RTTI），用于调试输出与类型识别。
    const char* class_name() const noexcept override;

protected:
    // 析构设为 protected（与 Node 一致）：生命周期经 ref_ptr 管理。
    ~Geometry() override;

private:
    Vertices vertices_;
};

} // namespace pls
