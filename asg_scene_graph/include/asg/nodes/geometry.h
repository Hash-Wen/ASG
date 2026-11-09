#pragma once

#include <asg/core/copy_op.h>
#include <asg/core/data.h>
#include <asg/nodes/morph.h>
#include <asg/nodes/node.h>
#include <asg/state/image.h>
#include <asg/state/material.h>
#include <asg/state/sampler.h>

namespace asg
{

class Shape; // 前向声明：Geometry::shape 挂形状参数（shape.h），避免头文件循环依赖。

// ---------------------------------------------------------------------------
// Geometry
//
// 场景图叶子节点，参考 vsg::Geometry 设计，但按 asg 决策 D4 改继承 Node
// （VSG 原版继承 Command，走 state 域 Command 体系，配合 VertexDraw/BufferInfo
// 命令缓冲渲染；asg 砍掉 Command 体系，Geometry 作为纯数据叶子、自持顶点数组）。
//
// 顶点采用分离数组（roadmap_v2.md C1 架构纠正）：vertex_array / tex_coord_array /
// color_array / indices 直接持 ref_ptr<Data>，对齐 VSG 公有成员直接读写风格。
// color_array 保留以兼容现有彩色示例；indices 先就位（D4 DrawIndexed 起用）；
// normal_array 暂不引入（D3 模型加载再补）。
//
// 与 VSG 原版差异（C1 裁剪）：
//   - 继承 Command -> 继承 Node（D4 决策）；
//   - BufferInfoList arrays / BufferInfo indices -> 直接 ref_ptr<Data> 四成员
//     （砍 Command/BufferInfo 体系）；
//   - read/write/compare：io 阶段 9 曾做交错版，C1 改为分离数组版
//     （数组内容比较经 Array<T>::compare，见 core/array.h）。
// ---------------------------------------------------------------------------
class ASG_API Geometry : public Inherit<Node, Geometry>
{
public:
    // 分离顶点数组（对齐 VSG 公有成员直接读写风格）：
    ref_ptr<Data> vertex_array;      // 顶点位置（vec3）
    ref_ptr<Data> tex_coord_array;   // 纹理坐标（vec2，C4 纹理管线起用）
    ref_ptr<Data> color_array;       // 顶点颜色（vec3，兼容现有彩色示例）
    // E.4 法线（vec3，roadmap D5 回补）：bridge 自 obj `vn`/assimp 法线导入。
    // 空 = 几何无法线，backend 打包兜底为 (0,1,0)（有光照后不会全黑）。
    ref_ptr<Data> normal_array;
    ref_ptr<Data> indices;           // 索引数据（D4 DrawIndexed 起用）

    // v7 `V7.5` 蒙皮（glTF `JOINTS_0` / `WEIGHTS_0`）：
    //   - `joints_array`：**Vec4Array**，每元素 4 个关节索引（0~255，整数以 float 承载 ⇒
    //     打包时再转回 `UINT8`；值域小，float 可精确表示）；
    //   - `weights_array`：**Vec4Array**，4 个权重（0~1；glTF 允许 `normalized UNSIGNED_BYTE`，
    //     读侧已按 `/255` 反量化）。
    // 两者**必须同时存在**才走蒙皮路径（缺一视为无蒙皮，保持既有行为）。
    ref_ptr<Data> joints_array;
    ref_ptr<Data> weights_array;

    // v7 `V7.5` P1：morph targets（每个 target 一个 POSITION 增量 + 缺省权重）。
    // 空 = 非 morph ⇒ 既有路径逐位不变。见 `asg/nodes/morph.h`。
    ref_ptr<MorphData> morph;

    // 是否接收阴影（v7 阴影 `S1`）：**默认 true**（符合直觉：有阴影就落在所有表面上）。
    // 关闭阴影档（`RenderSettings::shadow_map_size == 0`，默认）时该字段**完全不被消费**
    // ⇒ 既有场景零扰动。消费点在 PS 的阴影采样分支（`S3`）。
    bool receive_shadow = true;

    // C4 纹理挂载：纹理随几何走（asg 砍掉 StateGroup/DescriptorImage 体系后最贴近的
    // 等价物）。image 为空时 backend 兜底 1×1 白纹理（统一纹理管线）；sampler 为空时
    // 用默认线性采样。
    ref_ptr<Image> image;
    ref_ptr<Sampler> sampler;

    // E.3 材质挂载（决策 D3：材质显式挂 Geometry，不引入 StateGroup/状态栈）。
    // material 为空 → 回退到上面 image/sampler 字段构成的隐式材质（旧几何兼容）；
    // material 非空 → backend 以其 base_color_image/sampler/参数为准。
    ref_ptr<Material> material;

    // 形状参数（glTF 2.1 `boundingVolume` 引用 `shapes[]`；2026-10-31 `mesh_design.md` 拆分）。
    // 可选：nullptr = 无形状声明 ⇒ 包围体走顶点 AABB 兜底；非空 ⇒ 写器落精确 `boundingVolume`。
    ref_ptr<Shape> shape;

    Geometry(); // out-of-line：`ref_ptr<Shape>` 析构在默认构造异常清理路径需完整类型

    // 拷贝构造（配合 CopyOp 克隆体系）：数据成员按值复制（纯数据，非对象图
    // 节点，无需逐元素登记克隆映射）。
    Geometry(const Geometry& rhs, const CopyOp& copyop = {});

    // 拷贝赋值（out-of-line：`ref_ptr<Shape>` 的 operator= 需要 Shape 完整类型，
    // 前向声明不足以在头内实例化隐式 operator= —— 只用前向声明的 TU 会踩
    // C2338/C2027；实现见 geometry.cpp，那里有 shape.h 完整类型）。
    Geometry& operator=(const Geometry& rhs);

    // 克隆自身（必须覆写，否则 Node::clone 会把 Geometry 切片成 Node）：
    // 经 Inherit::create 用拷贝构造新建。
    ref_ptr<Object> clone(const CopyOp& copyop = {}) const override;

    // 便捷：仅设置顶点位置数组（示例/测试常用）。
    void assign(ref_ptr<Data> vertices);

    // 类名（RTTI），用于调试输出与类型识别。
    const char* class_name() const noexcept override;

    // 序列化（C1 重写）：四个分离数组成员逐个经对象引用读写（nullptr 经
    // 预置 id=0 引用处理，与 Group 子节点一致）。
    void read(Input& input) override;
    void write(Output& output) const override;

    // 三态比较：基类元数据 + 四个成员逐个 ref_ptr 解引用递归内容比较
    // （数组内容经 Array<T>::compare 逐元素比较）。
    int compare(const Object& rhs) const override;

protected:
    // 析构设为 protected（与 Node 一致）：生命周期经 ref_ptr 管理。
    ~Geometry() override;
};

} // namespace asg
