#pragma once

// 动画数据层（v7 `V7.5` 第一刀：**节点 TRS 动画**）。
//
// 设计参照 VSG（`vsg::Animation` / `vsg::AnimationSampler`），分层一一对应：
//   - 本文件的 `Animation` ≈ `vsg::Animation`（名字 + 时长 + 一组通道）
//   - 运行时求值 ≈ `vsg::AnimationSampler::update(double)`（见 `UpdateVisitor`）
// 有意**不做**的部分（随时可补，不影响数据格式）：
//   - 播放控制（`vsg::AnimationManager`）：第一刀用显式 `time` 驱动
//   - 循环模式（`vsg::Animation::Mode` 的 REPEAT / FORWARD_AND_BACK）：先端点 clamp（等价 ONCE）

#include <asg/core/inherit.h>
#include <asg/core/object.h> // v7 `V7.5`：SkeletonData 是可引用对象
#include <asg/export.h>
#include <asg/maths/vec3.h>
#include <asg/maths/vec4.h>


#include <cstddef>
#include <string>
#include <vector>

namespace asg
{

// 前向声明：这里只需要指针 ⇒ **不要** include `nodes/matrix_transform.h`。
// 原因：`io/gltf.h` 会 include 本头文件，而 `gltf_read.cpp` 已经很大；
// 把整条节点头链拉进来会让它在 Debug 下编译卡死（实测 CPU 停住不动）。
class MatrixTransform;

// glTF `animations[].samplers[].interpolation`（规范只有这三种，缺省 = LINEAR）。
enum class AnimationInterpolation
{
    Linear,
    Step,
    CubicSpline, // 每个关键帧有 3 个值：in-tangent / 值 / out-tangent（见 `values` 的步长）
};

// 动画作用的节点属性（glTF `channels[].target.path`）。
// ⚠️ `weights`（morph）**不在**本刀范围：它作用在几何上，不是节点 TRS。
enum class AnimationPath
{
    Translation,
    Rotation,
    Scale,
    // v7 `V7.5` P3：morph 权重动画。作用对象是**几何**（不是节点 TRS）⇒ 每个关键帧带
    // `weights_count` 个 float（= 该 mesh 的 target 数），layout 见 `stride()`。
    Weights,
};

// 一条通道 = 「作用在哪个节点 + 哪个属性 + 用哪组关键帧」。
//
// `times` / `values` 已按 glTF 语义**展开为扁平数组**（不持有 accessor）：
//   - `times.size() == key_count`
//   - `values` 的步长由 `path` + `interpolation` 决定：
//       TRANSLATION / SCALE → 每关键帧 3 分量（VEC3）
//       ROTATION            → 每关键帧 4 分量（VEC4 四元数）
//       CUBICSPLINE         → 每关键帧 **3 倍**（in-tangent, 值, out-tangent）
struct AnimationChannel
{
    std::size_t node = 0; // glTF 节点索引（解析后由读取器映射为场景图节点）
    AnimationPath path = AnimationPath::Translation;
    AnimationInterpolation interpolation = AnimationInterpolation::Linear;

    std::vector<float> times;  // 升序关键帧时间（秒）
    std::vector<float> values; // 见上面的步长说明

    // 仅 `AnimationPath::Weights` 有效：该 mesh 的 morph target 数（= 每关键帧的权重个数）。
    // 其它 path 恒为 0（分量数由 path 决定：Rotation=4、其余=3）。
    std::size_t weights_count = 0;

    std::size_t key_count() const noexcept { return times.size(); }
    std::size_t stride() const noexcept;      // 每关键帧的 float 数
    std::size_t value_slots() const noexcept; // CubicSpline ⇒ 3，否则 1
};

// 一个动画（对应 glTF `animations[i]`）。
struct Animation
{
    std::string name;
    std::vector<AnimationChannel> channels;

    // 该动画覆盖的时间上界（= 所有通道 `times.back()` 的最大值；无通道 ⇒ 0）。
    float duration() const noexcept;
};

// `AnimationChannel::stride()` / `value_slots()` 的定义（头文件内联，避免多一份 .cpp）。
inline std::size_t AnimationChannel::stride() const noexcept
{
    if (path == AnimationPath::Weights)
    {
        return weights_count * value_slots();
    }
    const std::size_t components = (path == AnimationPath::Rotation) ? 4u : 3u;
    return components * value_slots();
}

inline std::size_t AnimationChannel::value_slots() const noexcept
{
    return (interpolation == AnimationInterpolation::CubicSpline) ? 3u : 1u;
}

inline float Animation::duration() const noexcept
{
    float max_time = 0.0f;
    for (const AnimationChannel& channel : channels)
    {
        if (!channel.times.empty() && channel.times.back() > max_time)
        {
            max_time = channel.times.back();
        }
    }
    return max_time;
}

// 一个 glTF 节点的**静止姿态**（= 动画的基准值）。
// 为什么需要它：动画只给"变化量"，每帧要 **基准 TRS ⊕ 采样值** 重新合成矩阵；
// 若节点是 `matrix` 形态（glTF 允许二选一），我们没有 T/R/S 可改 ⇒ `from_trs=false`，
// 对这类节点的动画通道**跳过并告警**（不静默出错）。
struct NodeRestPose
{
    vec3 translation{0.0f, 0.0f, 0.0f};
    vec4 rotation{0.0f, 0.0f, 0.0f, 1.0f}; // 四元数 xyzw
    vec3 scale{1.0f, 1.0f, 1.0f};
    bool from_trs = false;                 // 该节点用 TRS 形态声明（可被动画驱动）
};

// glTF `skins[i]` 的**可引用对象**（对应 `vsg::JointSampler` / three.js 的 `Skeleton`）。
//
// 归属（2026-10-22 定案，对齐主流）：骨架是**模型资产**，由**被蒙皮的节点**（`Group::set_skeleton`）
// 引用 —— 不是 View/App 的配置。
//   · VSG：`JointSampler` 在节点构建时按 `gltf_node->skin` 解析并挂到该网格的材质上；
//   · OSG：`osgAnimation::Skeleton` 是节点，`RigGeometry::setSkeleton()` 引用它；
//   · three.js：`SkinnedMesh.skeleton` 引用一个 `Skeleton` 数据对象。

// glTF `skins[i]`：关节链 + 逆绑定矩阵（v7 `V7.5` 蒙皮阶段）。
//
// `inverse_bind` 保持 **glTF 原样**（每个关节 16 个 float、列主序）——不在解析期转 `mat4`：
// 转换放到渲染侧做，解析层只保证"数据与文件一致"（便于与校验器逐值比对）。
struct Skeleton
{
    std::vector<MatrixTransform*> joints; // 与 glTF `joints[]` 同序；`nullptr` = 该节点不是变换节点
    std::vector<float> inverse_bind;      // 同序，每人 16 个 float（列主序）

    std::size_t joint_count() const noexcept { return joints.size(); }
};

class SkeletonData : public Inherit<Object, SkeletonData>
{
public:
    Skeleton skeleton; // 关节链 + 逆绑定矩阵（`skin_matrices` 直接消费）

    static ref_ptr<SkeletonData> create() { return ref_ptr<SkeletonData>(new SkeletonData); }

    const char* class_name() const noexcept override { return "SkeletonData"; }
};
// `read_gltf` 的可选侧通道：动画 + 绑定信息（v7 `V7.5`）。
struct AnimationSet
{
    std::vector<Animation> animations;

    // 下标 = **glTF 节点索引**；`nullptr` = 该索引不是变换节点（或不存在）。
    std::vector<MatrixTransform*> nodes;
    std::vector<NodeRestPose> rest_poses; // 与 `nodes` 同长、同序

    // glTF `skins[]`（蒙皮阶段；无蒙皮的资产为空）。每个元素同时被对应节点引用（`Group::set_skeleton`）。
    std::vector<Skeleton> skeletons;
};

} // namespace asg