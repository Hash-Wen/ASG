#include "gltf_builder_internal.h"

// 动画写出（`animations[]`）；**往返补齐（R1 skins / R2 morph / R4 材质扩展）的新代码也放这里**
// （v7 结构治理 阶段 2：写侧按职责分文件，`gltf.cpp` 只留 `write_gltf` 入口。）

namespace asg
{
namespace io_detail
{

void Builder::write_animations(const Node& root)
{
    // 收集所有 `AnimationGroup`（对齐 `vsg::AnimationGroup`：动画是模型的一部分）。
    std::vector<const AnimationGroup*> groups;
    const auto collect = [&groups](const Node& node, const auto& self) -> void
    {
        if (const auto* group = dynamic_cast<const AnimationGroup*>(&node))
        {
            groups.push_back(group);
        }
        if (const auto* children = dynamic_cast<const Group*>(&node))
        {
            for (const auto& child : children->children())
            {
                if (child != nullptr)
                {
                    self(*child, self);
                }
            }
        }
    };
    collect(root, collect);

    if (groups.empty())
    {
        return;
    }

    const auto node_index_of = [this](const MatrixTransform* transform) -> int
    {
        for (const auto& entry : node_indices_)
        {
            if (entry.first == transform)
            {
                return entry.second;
            }
        }
        return -1;
    };

    rapidjson::Value& animations = array("animations");
    for (const AnimationGroup* group : groups)
    {
        for (const Animation& animation : group->animations)
        {
            rapidjson::Value out_animation(rapidjson::kObjectType);
            if (!animation.name.empty())
            {
                out_animation.AddMember("name", rapidjson::Value(animation.name.c_str(), alloc()), alloc());
            }

            rapidjson::Value out_samplers(rapidjson::kArrayType);
            rapidjson::Value out_channels(rapidjson::kArrayType);

            for (const AnimationChannel& channel : animation.channels)
            {
                const MatrixTransform* target =
                    (channel.node < group->nodes.size()) ? group->nodes[channel.node] : nullptr;
                const int target_index = node_index_of(target);
                if (target == nullptr || target_index < 0)
                {
                    // 关键帧可能指向本次没有写出的节点（被可见性剪枝 / 不是变换节点）⇒ 跳过该通道，
                    // 但**保留其余通道**（不因一条失败丢整条动画）。
                    warn("write_gltf: 动画 '{}' 的通道目标节点未写出，已跳过该通道", animation.name);
                    continue;
                }
                if (channel.times.empty() || channel.values.empty())
                {
                    continue;
                }

                const std::size_t components = (channel.path == AnimationPath::Rotation) ? 4u : 3u;
                const std::size_t slots = channel.value_slots();          // CUBICSPLINE ⇒ 3
                const std::size_t keys = channel.times.size();
                if (channel.values.size() != keys * slots * components)
                {
                    warn("write_gltf: 动画 '{}' 的通道数据长度与关键帧数不符，已跳过", animation.name);
                    continue;
                }

                const int input_accessor =
                    build_float_accessor(channel.times.data(), keys, 1u, "SCALAR");
                const int output_accessor = build_float_accessor(channel.values.data(), keys * slots,
                                                                 components,
                                                                 components == 4u ? "VEC4" : "VEC3");
                if (input_accessor < 0 || output_accessor < 0)
                {
                    continue;
                }

                rapidjson::Value sampler(rapidjson::kObjectType);
                sampler.AddMember("input", rapidjson::Value(input_accessor), alloc());
                sampler.AddMember("output", rapidjson::Value(output_accessor), alloc());
                const char* interpolation =
                    channel.interpolation == AnimationInterpolation::Step          ? "STEP"
                    : channel.interpolation == AnimationInterpolation::CubicSpline ? "CUBICSPLINE"
                                                                                   : "LINEAR";
                sampler.AddMember("interpolation", rapidjson::Value(interpolation, alloc()), alloc());
                const int sampler_index = static_cast<int>(out_samplers.Size());
                out_samplers.PushBack(sampler, alloc());

                rapidjson::Value target_object(rapidjson::kObjectType);
                target_object.AddMember("node", rapidjson::Value(target_index), alloc());
                const char* path = channel.path == AnimationPath::Rotation   ? "rotation"
                                   : channel.path == AnimationPath::Scale    ? "scale"
                                                                             : "translation";
                target_object.AddMember("path", rapidjson::Value(path, alloc()), alloc());

                rapidjson::Value out_channel(rapidjson::kObjectType);
                out_channel.AddMember("sampler", rapidjson::Value(sampler_index), alloc());
                out_channel.AddMember("target", target_object, alloc());
                out_channels.PushBack(out_channel, alloc());
            }

            if (out_channels.Empty())
            {
                continue; // 整条动画的通道都不可写 ⇒ 不产出空动画
            }
            out_animation.AddMember("samplers", out_samplers, alloc());
            out_animation.AddMember("channels", out_channels, alloc());
            animations.PushBack(out_animation, alloc());
        }
    }

    if (animations.Empty())
    {
        doc_.RemoveMember("animations");
    }
}

} // namespace io_detail
} // namespace asg