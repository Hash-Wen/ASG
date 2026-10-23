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

    std::size_t target_count() const noexcept { return position_deltas.size(); }

    static ref_ptr<MorphData> create() { return ref_ptr<MorphData>(new MorphData); }

    const char* class_name() const noexcept override { return "MorphData"; }
};

} // namespace asg
