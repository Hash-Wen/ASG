#pragma once

// morph targets 的**数据面**（v7 `V7.5` P1，2026-10-23）。
//
// 归属：morph 是"每个 primitive 的数据"（glTF `primitive.targets`）⇒ 挂在 `Geometry` 上，
// 与 `joints_array` / `weights_array` 同层（不单独做共享资源：共享场景极少，引用管理反而更复杂）。
//
// 语义（glTF 规范）：
//   - 每个 target 的 accessor 是**增量（delta）**，不是完整顶点集：
//       p = base + Σ wᵢ · Δᵢ
//   - `count` / `type` / `componentType` 必须与基础 `POSITION` 一致（我们读成 `Vec3Array`）；
//   - 权重优先级：**`node.weights` > `mesh.weights` > 全 0**；
//   - `weights` 动画通道的 output 是 **SCALAR、count = 关键帧数 × target 数**（平铺）。
//
// 本阶段（P1）只做**读入 + 校验**：渲染侧尚未消费（`W1` 的告警会说明"已读入但渲染未支持"）。

#include <asg/core/array.h>
#include <asg/core/copy_op.h>
#include <asg/core/inherit.h>
#include <asg/core/object.h>
#include <asg/export.h>

#include <cstddef>
#include <utility>
#include <vector>

namespace asg
{

class ASG_API MorphData : public Inherit<Object, MorphData>
{
public:
    // 每个 target 的 **POSITION 增量**（与基础顶点数同长）。
    // 只做 POSITION：`NORMAL` / `TANGENT` 的 delta 我方目前没有消费者（见 planning/morph.md §7）。
    std::vector<ref_ptr<Vec3Array>> position_deltas;

    // `mesh.weights`（缺省权重）。长度应 == `position_deltas.size()`；
    // 读侧失配时按本仓惯例 **warn + 安全兜底**（不硬拒）。
    std::vector<float> default_weights;

    // v7 `V7.5` P3b：**动画权重**（`weights` 通道的当前值）。
    // 空 ⇒ 用 `default_weights`（静态）；非空 ⇒ 每帧由求值器覆写。
    std::vector<float> current_weights;

    // 当前生效的权重（静态档回落到 `default_weights`）。
    const float* effective_weights() const noexcept
    {
        return current_weights.empty() ? default_weights.data() : current_weights.data();
    }
    std::size_t effective_weight_count() const noexcept
    {
        return current_weights.empty() ? default_weights.size() : current_weights.size();
    }

    std::size_t target_count() const noexcept { return position_deltas.size(); }

    static ref_ptr<MorphData> create() { return ref_ptr<MorphData>(new MorphData); }

    MorphData() = default;

    // 拷贝构造（配合 CopyOp 克隆）：position_deltas 深拷贝（各 Vec3Array 经 clone），
    // 两个权重表按值复制。
    MorphData(const MorphData& rhs, const CopyOp& copyop = {})
        : Inherit<Object, MorphData>(rhs, copyop),
          position_deltas(copyop(rhs.position_deltas)),
          default_weights(rhs.default_weights),
          current_weights(rhs.current_weights)
    {
    }

    // 克隆自身（深拷贝，保证 `Geometry::morph` 的 clone 语义完整 —— Object 默认 clone 是浅拷贝）。
    ref_ptr<Object> clone(const CopyOp& copyop) const override
    {
        return ref_ptr<MorphData>(new MorphData(*this, copyop));
    }

    // 三态内容比较（定义见类外 inline，配合 `Geometry::compare` 对 morph 做内容比较）。
    int compare(const Object& rhs) const override;

    // io 域 ascii/binary 序列化（`Geometry::read/write` 的 `morph` 成员依赖它；
    // 实现见 `src/nodes/morph.cpp`，避免 header 反向依赖 io 域）。
    void read(Input& input) override;
    void write(Output& output) const override;

    const char* class_name() const noexcept override { return "MorphData"; }
};

// float 向量三态比较（`MorphData::compare` 用）。
inline int compare_float_vector(const std::vector<float>& lhs, const std::vector<float>& rhs)
{
    if (lhs.size() != rhs.size())
    {
        return lhs.size() < rhs.size() ? -1 : 1;
    }
    for (std::size_t i = 0; i < lhs.size(); ++i)
    {
        if (lhs[i] != rhs[i])
        {
            return lhs[i] < rhs[i] ? -1 : 1;
        }
    }
    return 0;
}

inline int MorphData::compare(const Object& rhs) const
{
    if (int r = Object::compare(rhs); r != 0)
    {
        return r;
    }
    const auto& other = static_cast<const MorphData&>(rhs);

    if (position_deltas.size() != other.position_deltas.size())
    {
        return position_deltas.size() < other.position_deltas.size() ? -1 : 1;
    }
    for (std::size_t i = 0; i < position_deltas.size(); ++i)
    {
        const auto& a = position_deltas[i];
        const auto& b = other.position_deltas[i];
        if (a == b)
        {
            continue;
        }
        if (!a)
        {
            return -1;
        }
        if (!b)
        {
            return 1;
        }
        if (int r = a->compare(*b); r != 0)
        {
            return r;
        }
    }

    if (int r = compare_float_vector(default_weights, other.default_weights); r != 0)
    {
        return r;
    }
    return compare_float_vector(current_weights, other.current_weights);
}

// 静态权重下的 CPU 展开（v7 `V7.5` P2）：`p = base + Σ wᵢ·Δᵢ`，`wᵢ == 0` 的 target 直接跳过。
//
// 三条设计约束（都对上了 `planning/morph.md` §"CPU 展开"）：
//   1. **返回新数组**，绝不原地改 `base` —— 顶点缓冲缓存以数据指针为键、
//      且命中即"永久复用"（`geometry_cache_modern.cpp` 的 `begin_interleaved`），
//      原地改 = 改了看不见。
//   2. 全部权重为 0（或没有可用 target）⇒ 返回 **nullptr**：调用方据此沿用基础数组，
//      这样"无 morph / 权重全 0"的路径**逐位不变**（构造性保证，不依赖浮点）。
//   3. 增量长度与基础顶点数不一致的 target **跳过**（作者数据坏了，不越界）。
inline ref_ptr<Vec3Array> apply_morph(const Vec3Array& base, const MorphData& morph,
                                      const float* weights, std::size_t weight_count)
{
    const std::size_t vertex_count = base.size();
    const std::size_t target_count = morph.position_deltas.size();
    if (vertex_count == 0u || target_count == 0u || weights == nullptr)
    {
        return nullptr;
    }

    bool any_active = false;
    for (std::size_t t = 0; t < target_count && t < weight_count; ++t)
    {
        const Vec3Array* delta = morph.position_deltas[t].get();
        if (weights[t] != 0.0f && delta != nullptr && delta->size() == vertex_count)
        {
            any_active = true;
            break;
        }
    }
    if (!any_active)
    {
        return nullptr; // 全 0 ⇒ 沿用基础数组（逐位不变）
    }

    auto out = Vec3Array::create(static_cast<std::uint32_t>(vertex_count));
    for (std::size_t v = 0; v < vertex_count; ++v)
    {
        out->set(v, base[v]);
    }
    for (std::size_t t = 0; t < target_count && t < weight_count; ++t)
    {
        const float w = weights[t];
        const Vec3Array* delta = morph.position_deltas[t].get();
        if (w == 0.0f || delta == nullptr || delta->size() != vertex_count)
        {
            continue;
        }
        for (std::size_t v = 0; v < vertex_count; ++v)
        {
            const vec3 d = (*delta)[v];
            const vec3 p = out->operator[](v);
            out->set(v, vec3{p.x + w * d.x, p.y + w * d.y, p.z + w * d.z});
        }
    }
    return out;
}

} // namespace asg
