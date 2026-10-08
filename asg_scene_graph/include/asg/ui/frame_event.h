#pragma once

#include <asg/ui/ui_event.h>

#include <cstdint>

namespace asg
{

// ---------------------------------------------------------------------------
// FrameEvent
//
// 每帧事件（对齐 VSG vsg::FrameEvent）：Viewer 每帧生成一个并置于事件列表首位
// （VSG 的 Viewer::eventTraversal 同款做法），随其他事件一起分发给处理器。
//
// **为什么需要它**：鼠标 / 键盘事件是**离散**的 —— 没有事件就没有时间轴，而
// 惯性 throw（松手后继续转）与视点缓动（按键切换视角时插值）必须在**没有输入**时
// 继续推进。唯一的驱动源就是"每帧来一次"，Trackball 的 `apply(FrameEvent&)` 即靠
// 它取 dt 并积分（在此之前 Trackball 无惯性、视点硬切，见 roadmap_v2 §4.4 债①）。
//
// 与 VSG 的差异：asg 未引入 `FrameStamp` 类，帧信息直接落在这里（时间戳继承自
// UIEvent，另带单调递增帧序号）；事件列表里的位置、语义与 VSG 一致。
// ---------------------------------------------------------------------------
class FrameEvent : public Inherit<UIEvent, FrameEvent>
{
public:
    FrameEvent() = default;

    FrameEvent(time_point time, uint64_t frame_count) : Inherit(time), frame_count_(frame_count) {}

    uint64_t frame_count_ = 0;

    const char* class_name() const noexcept override { return "asg::FrameEvent"; }
};

} // namespace asg
