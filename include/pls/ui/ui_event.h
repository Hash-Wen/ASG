#pragma once

#include <pls/core/inherit.h>
#include <pls/core/visitor.h>

#include <chrono>
#include <list>

namespace pls
{

// 事件时间戳：单调时钟（对齐 VSG vsg::clock / vsg::time_point，VSG 源文件
// vsg/ui/UIEvent.h 中定义），用于事件排序与动画时间基准。
using clock = std::chrono::steady_clock;
using time_point = clock::time_point;

// ---------------------------------------------------------------------------
// UIEvent
//
// 所有应用层事件的基类（对齐 VSG vsg::UIEvent）。每个事件携带产生时刻的时间戳
// 与「是否已被某个处理器消费」标志：Viewer 分发时，一旦某个 handler 置位
// handled，后续 handler 不再收到该事件（短路分发）。
//
// 与 VSG 的差异：PLS 无 io 序列化（Input/Output）与 type_name 注册需求，
// 故裁剪掉 read()/write()/VSG_type_name()。
// ---------------------------------------------------------------------------
class UIEvent : public Inherit<Object, UIEvent>
{
public:
    UIEvent() = default;

    explicit UIEvent(time_point time) : time_(time) {}

    time_point time_ = {};
    bool handled_ = false;

    const char* class_name() const noexcept override { return "pls::UIEvent"; }
};

// 事件列表与事件处理器列表：VSG 同款别名（vsg::UIEvents / vsg::EventHandlers），
// Viewer 分别持有二者：poll 收集进前者，分发时遍历前者并喂给后者的每个处理器。
using UIEvents = std::list<ref_ptr<UIEvent>>;
using EventHandlers = std::list<ref_ptr<Visitor>>;

} // namespace pls
