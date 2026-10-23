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

    const char* class_name() const noexcept override { return "MorphData"; }
};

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
