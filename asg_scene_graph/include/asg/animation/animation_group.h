#pragma once

// 动画的**场景图归属**（v7 `V7.5`，对齐 `vsg::AnimationGroup`）。
//
// 为什么必须是节点，而不是 `read_gltf` 的侧通道：
//   · **可克隆**：场景图深拷贝时动画随子树一起走（侧通道只有 App 手里那一份）；
//   · **多模型 / 多视图**：每个模型自带自己的动画，不需要 App 记账"哪份动画属于哪个根"；
//   · **可扩展**：以后要加"动画组节点挂载点 / 层级编辑"时，节点比 out-param 好扩展。
// 这与 `SkeletonData` 的归属决策同源（骨架也是模型资产）。
//
// 参考实现（已读源码）：
//   · VSG `include/vsg/animation/AnimationGroup.h`：`class AnimationGroup : public Inherit<Group, ...>`，
//     成员 `Animations animations;`，`traverse` 时 `animation->accept(visitor)`；
//   · vsgXchange glTF 加载器 `Builder.cpp:2362`：把模型的 children 包进一个 `AnimationGroup` 再放回根。
//
// ⚠️ 本头文件**单独存在**（不并进 `animation.h`）：`animation.h` 是纯数据、被 `io/gltf.h` 包含，
//    若把节点头拉进去会让 `gltf_read.cpp`（3300 行）在 Debug 下编译卡死（实测）。

#include <asg/animation/animation.h>
#include <asg/nodes/group.h>

#include <cstddef>
#include <utility>
#include <vector>

namespace asg
{

// 携带一组动画的节点：`animations` 表示"这条子树里有哪些动画"，
// `nodes` / `rest_poses` 是动画通道落到场景图所需的绑定表（与 `AnimationSet` 同构）。
class ASG_API AnimationGroup : public Inherit<Group, AnimationGroup>
{
public:
    // 组名（便于多模型场景里定位/打日志）：读器默认取**模型文件名**（不含扩展名）。
    std::string name;

    std::vector<Animation> animations;

    // 下标 = **glTF 节点索引**；`nullptr` = 该索引不是可驱动的变换节点。
    std::vector<MatrixTransform*> nodes;
    std::vector<NodeRestPose> rest_poses;

    static ref_ptr<AnimationGroup> create() { return ref_ptr<AnimationGroup>(new AnimationGroup); }

    // 本组的最长时长（秒）= 所有通道的最后一个关键帧时间的最大值。
    // 播放控制（`AnimationMode`）需要一个时长来做循环/往返，口径与 VSG 的 `Animation::maxTime()` 一致。
    float duration() const noexcept
    {
        float longest = 0.0f;
        for (const Animation& animation : animations)
        {
            for (const AnimationChannel& channel : animation.channels)
            {
                if (!channel.times.empty() && channel.times.back() > longest)
                {
                    longest = channel.times.back();
                }
            }
        }
        return longest;
    }

    // ⚠️ 与 VSG 的一处**有意差异**：VSG 的加载器把模型 children **包进** AnimationGroup
    //（`children.swap`），我们改成把它作为一个**子节点**挂在根上。
    // 原因：`Group::children()` 目前是只读 getter（无 `take_children`/`remove_child`），
    // 为了这一处需求给核心节点头加可变 API 不划算；作为子节点同样满足
    // 「动画属于模型、随克隆走、遍历可见」三条要求。
    // 将来若需要真正的"包裹语义"，再加 `Group::take_children()` 即可切换。

    const char* class_name() const noexcept override { return "AnimationGroup"; }
};

} // namespace asg
