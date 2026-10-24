#include "gltf_builder_internal.h"

// 动画写出（`animations[]`）；**往返补齐（R1 skins / R2 morph / R4 材质扩展）的新代码也放这里**
// （v7 结构治理 阶段 2：写侧按职责分文件，`gltf.cpp` 只留 `write_gltf` 入口。）

namespace asg
{
namespace io_detail
{

int Builder::node_index_of(const MatrixTransform* transform) const
{
    if (transform == nullptr)
    {
        return -1;
    }
    for (const auto& entry : node_indices_)
    {
        if (entry.first == transform)
        {
            return entry.second;
        }
    }
    return -1;
}

// ---- v7 往返 R1：蒙皮写出 ----

int Builder::build_skin(const SkeletonData& data)
{
    // 去重：同一个 `SkeletonData` 被多个节点引用时只写一个 `skins[]` 条目。
    for (const auto& entry : skin_indices_)
    {
        if (entry.first == &data)
        {
            return entry.second;
        }
    }

    const Skeleton& skeleton = data.skeleton;
    if (skeleton.joints.empty())
    {
        return -1;
    }

    // ⚠️ **fail-closed**：`skin.joints[i]` 与 `inverseBindMatrices[i]` 是**一一对应**的。
    // 只要有一个关节没被写出（例如它不在本场景的可见子树里），跳过会使两者错位 ⇒ 整条 skin 不写。
    rapidjson::Value joints(rapidjson::kArrayType);
    for (const MatrixTransform* joint : skeleton.joints)
    {
        const int index = node_index_of(joint);
        if (index < 0)
        {
            warn("write_gltf: 骨架的关节节点未被写出 ⇒ 该 skin 整条跳过（避免 joints 与 IBM 错位）");
            return -1;
        }
        joints.PushBack(rapidjson::Value(index), alloc());
    }

    rapidjson::Value skin(rapidjson::kObjectType);
    skin.AddMember("joints", joints, alloc());

    // 逆绑定矩阵：**原样**写出（读侧按列主序原样保存 ⇒ 往返逐值一致）。
    if (skeleton.inverse_bind.size() == skeleton.joints.size() * 16u)
    {
        const int ibm = build_mat4_accessor(skeleton.inverse_bind.data(), skeleton.joints.size());
        if (ibm >= 0)
        {
            skin.AddMember("inverseBindMatrices", rapidjson::Value(ibm), alloc());
        }
    }
    else
    {
        warn("write_gltf: 骨架的逆绑定矩阵数量与关节数不符 ⇒ 不写 inverseBindMatrices（读侧会退化为单位）");
    }

    array("skins").PushBack(skin, alloc());
    const int index = static_cast<int>(doc_["skins"].Size()) - 1;
    skin_indices_.emplace_back(&data, index);
    return index;
}

void Builder::write_skins()
{
    if (pending_skins_.empty())
    {
        return;
    }
    for (const auto& pending : pending_skins_)
    {
        const std::size_t node_index = pending.first;
        const SkeletonData* skeleton = pending.second;
        if (skeleton == nullptr || node_index >= doc_["nodes"].Size())
        {
            continue;
        }
        const int skin = build_skin(*skeleton);
        if (skin < 0)
        {
            continue;
        }
        // 回填到该节点的 JSON 对象上（`node.skin` = skins 的下标）。
        doc_["nodes"][static_cast<rapidjson::SizeType>(node_index)].AddMember(
            "skin", rapidjson::Value(skin), alloc());
    }
}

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

                // v7 往返 R2：`weights` 通道的 output 是 **SCALAR**、count = 关键帧数 × slots × target 数
                //（每个关键帧平铺 N 个权重），与 T/R/S 的 VEC3/VEC4 完全不同。
                const bool is_weights = (channel.path == AnimationPath::Weights);
                const std::size_t components =
                    is_weights ? 1u : ((channel.path == AnimationPath::Rotation) ? 4u : 3u);
                const std::size_t slots = channel.value_slots();          // CUBICSPLINE ⇒ 3
                const std::size_t keys = channel.times.size();
                const std::size_t expected =
                    is_weights ? (keys * slots * channel.weights_count) : (keys * slots * components);
                if (channel.weights_count == 0u && is_weights)
                {
                    continue; // 没有 target 数就写不出合法的 weights 通道
                }
                if (channel.values.size() != expected)
                {
                    warn("write_gltf: 动画 '{}' 的通道数据长度与关键帧数不符，已跳过", animation.name);
                    continue;
                }

                const int input_accessor =
                    build_float_accessor(channel.times.data(), keys, 1u, "SCALAR");
                const int output_accessor =
                    is_weights
                        ? build_float_accessor(channel.values.data(), keys * slots * channel.weights_count,
                                               1u, "SCALAR")
                        : build_float_accessor(channel.values.data(), keys * slots, components,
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
                const char* path = is_weights                                  ? "weights"
                                   : channel.path == AnimationPath::Rotation   ? "rotation"
                                   : channel.path == AnimationPath::Scale      ? "scale"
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