#pragma once

// 动画求值器（v7 `V7.5` 步③b）。
//
// 对齐 VSG 的 `AnimationSampler::update(double time)`：把一条时间值送进来，
// 采样所有通道、重组成节点矩阵、写回场景图。**纯 CPU、无渲染依赖** ⇒ 单测可覆盖。
//
// 支持三种插值（glTF 规范全集）：
//   - STEP：取区间左端关键帧；
//   - LINEAR：分量线性插值，**旋转走 slerp**（规范要求）；
//   - CUBICSPLINE：Hermite（每关键帧三个槽：in-tangent / 值 / out-tangent）。
//
// ⚠️ 只写 **TRS 形态**的节点（`NodeRestPose::from_trs`）；`matrix` 形态无法拆分 T/R/S ⇒ 跳过。

#include <asg/animation/animation.h>
#include <asg/animation/animation_group.h> // 场景图归属：`apply_animation(Node&, time)`
#include <asg/maths/quat.h>
// 求值器要写 `MatrixTransform::matrix` ⇒ 需要完整类型（本头只被 .cpp 包含，不进 `io/gltf.h`）。
#include <asg/nodes/geometry.h> // v7 V7.5 P3b: 权重写回几何
#include <asg/nodes/matrix_transform.h>
#include <asg/nodes/mesh.h> // v8 拆分：Mesh 包裹 primitive 时下钻
#include <asg/nodes/morph.h>
#include <asg/maths/transform.h>

#include <cmath>
#include <map>
#include <string>
#include <cstddef>
#include <vector>

namespace asg
{

namespace animation_detail
{

inline float lerp_scalar(float a, float b, float t) noexcept { return a + (b - a) * t; }

// 三次 Hermite（glTF CUBICSPLINE 的标准式）。
inline float hermite_scalar(float p0, float m0, float p1, float m1, float t) noexcept
{
    const float t2 = t * t;
    const float t3 = t2 * t;
    return (2.0f * t3 - 3.0f * t2 + 1.0f) * p0 + (t3 - 2.0f * t2 + t) * m0 +
           (-2.0f * t3 + 3.0f * t2) * p1 + (t3 - t2) * m1;
}

// 四元数球面插值（分量版）。点积为负时翻转，避免绕远路（与 VSG/glTF 约定一致）。
inline void slerp_quat(const float* a, const float* b, float t, float* out) noexcept
{
    float d = a[0] * b[0] + a[1] * b[1] + a[2] * b[2] + a[3] * b[3];
    float bb[4] = {b[0], b[1], b[2], b[3]};
    if (d < 0.0f)
    {
        d = -d;
        bb[0] = -bb[0];
        bb[1] = -bb[1];
        bb[2] = -bb[2];
        bb[3] = -bb[3];
    }
    if (d > 0.9995f)
    {
        // 几乎同向 ⇒ 退化成归一化线性插值（数值更稳）。
        for (int i = 0; i < 4; ++i)
        {
            out[i] = a[i] + (bb[i] - a[i]) * t;
        }
    }
    else
    {
        const float theta = std::acos(d);
        const float sin_theta = std::sin(theta);
        const float wa = std::sin((1.0f - t) * theta) / sin_theta;
        const float wb = std::sin(t * theta) / sin_theta;
        for (int i = 0; i < 4; ++i)
        {
            out[i] = a[i] * wa + bb[i] * wb;
        }
    }
    const float len = std::sqrt(out[0] * out[0] + out[1] * out[1] + out[2] * out[2] + out[3] * out[3]);
    if (len > 1e-8f)
    {
        for (int i = 0; i < 4; ++i)
        {
            out[i] /= len;
        }
    }
}

} // namespace animation_detail

// 把 `set` 里**所有**动画在 `time` 时刻的状态写进场景图。
//
// 返回被写入的通道数（0 = 没有任何节点被动过，便于上层判"这个模型到底有没有动画在生效"）。
// 采样一条 `weights` 通道 → N 个权重（v7 `V7.5` P3b）。
//
// layout：`values` 按 **关键帧 × slots × N** 平铺（`slots` 见 `value_slots()`：CUBICSPLINE ⇒ 3），
// 与 T/R/S 的区别只在"每关键帧是 N 个标量"而不是 3/4 个分量。
inline std::vector<float> sample_morph_weights(const AnimationChannel& channel, float time)
{
    const std::size_t count = channel.weights_count;
    const std::size_t slots = channel.value_slots();
    const std::size_t keys = channel.times.size();
    if (count == 0u || keys == 0u || channel.values.size() != keys * slots * count)
    {
        return {};
    }

    const float t = (time <= channel.times.front())
                        ? channel.times.front()
                        : (time >= channel.times.back() ? channel.times.back() : time);
    std::size_t k = 0;
    while (k + 2u < keys && t >= channel.times[k + 1u])
    {
        ++k;
    }
    const std::size_t k1 = (k + 1u < keys) ? (k + 1u) : k;
    const float t0 = channel.times[k];
    const float t1 = channel.times[k1];
    const float span = t1 - t0;
    const float u = (span > 0.0f) ? ((t - t0) / span) : 0.0f;

    const auto at = [&channel, slots, count](std::size_t key, std::size_t slot, std::size_t c) {
        return channel.values[((key * slots + slot) * count) + c];
    };

    std::vector<float> out(count, 0.0f);
    for (std::size_t c = 0; c < count; ++c)
    {
        switch (channel.interpolation)
        {
        case AnimationInterpolation::Step:
            out[c] = at(k, 0u, c);
            break;
        case AnimationInterpolation::CubicSpline:
        {
            const float p0 = at(k, 1u, c);
            const float m0 = at(k, 2u, c); // 出切线
            const float p1 = at(k1, 1u, c);
            const float m1 = at(k1, 0u, c); // 进切线
            const float u2 = u * u;
            const float u3 = u2 * u;
            out[c] = (2.0f * u3 - 3.0f * u2 + 1.0f) * p0 + (u3 - 2.0f * u2 + u) * span * m0
                   + (-2.0f * u3 + 3.0f * u2) * p1 + (u3 - u2) * span * m1;
            break;
        }
        case AnimationInterpolation::Linear:
        default:
            out[c] = at(k, 0u, c) * (1.0f - u) + at(k1, 0u, c) * u;
            break;
        }
    }
    return out;
}

// 把权重写进**目标节点子树**里的所有 morph 几何（返回写入的几何数）。
// 写进 `MorphData::current_weights`，**不碰节点 TRS** —— 那是 T/R/S 通道的地盘。
inline std::size_t apply_morph_weights(Node& node, const std::vector<float>& weights)
{
    std::size_t written = 0u;
    if (auto* geometry = node.cast<Geometry>())
    {
        if (geometry->morph != nullptr)
        {
            geometry->morph->current_weights = weights;
            ++written;
        }
    }
    if (auto* mesh = node.cast<Mesh>())
    {
        // v8 拆分：Mesh 包裹 primitive，下钻每个 primitive。
        for (const auto& primitive : mesh->primitives())
        {
            if (primitive != nullptr)
            {
                written += apply_morph_weights(*primitive, weights);
            }
        }
    }
    if (auto* group = node.cast<Group>())
    {
        for (const auto& child : group->children())
        {
            if (child != nullptr)
            {
                written += apply_morph_weights(*child, weights);
            }
        }
    }
    return written;
}

inline std::size_t apply_animation(const std::vector<Animation>& animations,
                                       const std::vector<MatrixTransform*>& nodes,
                                       const std::vector<NodeRestPose>& rest_poses, float time)
{
    if (animations.empty())
    {
        return 0u;
    }

    // 每帧从**静止姿态**重新起算（不累积）⇒ 同一节点被多条通道（T/R/S）驱动时能正确合并。
    std::vector<NodeRestPose> poses = rest_poses;
    std::vector<char> touched(poses.size(), 0);
    std::size_t applied = 0u;

    for (const Animation& animation : animations)
    {
        for (const AnimationChannel& channel : animation.channels)
        {
            if (channel.node >= nodes.size() || nodes[channel.node] == nullptr)
            {
                continue;
            }
            if (channel.times.empty() || channel.values.empty())
            {
                continue;
            }

            // v7 `V7.5` P3b：morph 权重**先于** `from_trs` 判定 —— 它作用在**几何**上，
            // 与节点是不是 `matrix` 形态无关（放后面会被那条 `continue` 静默吞掉）。
            if (channel.path == AnimationPath::Weights)
            {
                if (channel.weights_count > 0u)
                {
                    const std::vector<float> sampled = sample_morph_weights(channel, time);
                    if (!sampled.empty() && apply_morph_weights(*nodes[channel.node], sampled) > 0u)
                    {
                        ++applied;
                    }
                }
                continue;
            }

            if (channel.node >= poses.size() || !poses[channel.node].from_trs)
            {
                continue; // `matrix` 形态：没有 T/R/S 可改
            }

            const std::size_t components = (channel.path == AnimationPath::Rotation) ? 4u : 3u;
            const std::size_t slots = channel.value_slots();
            const std::size_t keys = channel.times.size();

            // 端点 clamp（= VSG 的 `ONCE` 一次；循环模式留待后续）。
            const float t_clamped = (time <= channel.times.front())
                                        ? channel.times.front()
                                        : (time >= channel.times.back() ? channel.times.back() : time);

            // 找区间：`times[i] <= t < times[i+1]`；落在末帧时取 i = keys-2（t=1）。
            std::size_t i = 0u;
            while (i + 2u < keys && channel.times[i + 1u] <= t_clamped)
            {
                ++i;
            }
            const std::size_t i1 = (keys > 1u) ? (i + 1u) : i;
            const float t0 = channel.times[i];
            const float t1 = channel.times[i1];
            const float u = (t1 > t0) ? (t_clamped - t0) / (t1 - t0) : 0.0f;

            float value[4] = {0.0f, 0.0f, 0.0f, 1.0f};
            const auto key_ptr = [&](std::size_t key, std::size_t slot) -> const float* {
                const std::size_t offset = (key * slots + slot) * components;
                return channel.values.data() + offset;
            };

            if (channel.interpolation == AnimationInterpolation::Step)
            {
                const float* v = key_ptr(i, 0u);
                for (std::size_t c = 0; c < components; ++c)
                {
                    value[c] = v[c];
                }
            }
            else if (channel.interpolation == AnimationInterpolation::Linear)
            {
                const float* v0 = key_ptr(i, 0u);
                const float* v1 = key_ptr(i1, 0u);
                if (channel.path == AnimationPath::Rotation)
                {
                    animation_detail::slerp_quat(v0, v1, u, value);
                }
                else
                {
                    for (std::size_t c = 0; c < components; ++c)
                    {
                        value[c] = animation_detail::lerp_scalar(v0[c], v1[c], u);
                    }
                }
            }
            else // CUBICSPLINE：每关键帧三槽（in-tangent / 值 / out-tangent）
            {
                const float* p0 = key_ptr(i, 1u);
                const float* p1 = key_ptr(i1, 1u);
                const float* m0 = key_ptr(i, 2u); // 左关键帧的 out-tangent
                const float* m1 = key_ptr(i1, 0u); // 右关键帧的 in-tangent
                // 切线按区间时长缩放（glTF 规范：tangent 要乘 (t1 - t0)）。
                const float dt = t1 - t0;
                for (std::size_t c = 0; c < components; ++c)
                {
                    value[c] = animation_detail::hermite_scalar(p0[c], m0[c] * dt, p1[c], m1[c] * dt, u);
                }
                if (channel.path == AnimationPath::Rotation)
                {
                    const float len = std::sqrt(value[0] * value[0] + value[1] * value[1] +
                                                value[2] * value[2] + value[3] * value[3]);
                    if (len > 1e-8f)
                    {
                        for (int c = 0; c < 4; ++c)
                        {
                            value[c] /= len;
                        }
                    }
                }
            }

            NodeRestPose& pose = poses[channel.node];
            switch (channel.path)
            {
            case AnimationPath::Translation:
                pose.translation = vec3{value[0], value[1], value[2]};
                break;
            case AnimationPath::Scale:
                pose.scale = vec3{value[0], value[1], value[2]};
                break;
            case AnimationPath::Rotation:
                pose.rotation = vec4{value[0], value[1], value[2], value[3]};
                break;
            }
            touched[channel.node] = 1;
            ++applied;
        }
    }

    // 统一重组矩阵：`T · R · S`（glTF 的节点变换顺序）。
    for (std::size_t node = 0; node < touched.size(); ++node)
    {
        if (touched[node] == 0 || nodes[node] == nullptr)
        {
            continue;
        }
        const NodeRestPose& pose = poses[node];
        const quat rotation = normalize(quat{pose.rotation.x, pose.rotation.y, pose.rotation.z, pose.rotation.w});
        nodes[node]->matrix = translate(pose.translation) * rotate(rotation) * scale(pose.scale);
    }

    return applied;
}

// ---- 便捷重载 ----

// 1) 直接给一份 `AnimationSet`（数据侧 / 单测用）。
inline std::size_t apply_animation(const AnimationSet& set, float time)
{
    return apply_animation(set.animations, set.nodes, set.rest_poses, time);
}

// 2) 从**场景图**求值：递归找出所有 `AnimationGroup`，各自用自己的绑定表求值
//（多个模型 / 多个动画组互不串）。这是"动画属于模型"的落地形态 —— 见 `animation_group.h`。
inline void collect_animation_groups(const Node& node, std::vector<const AnimationGroup*>& out)
{
    if (const auto* group = node.cast<const AnimationGroup>())
    {
        out.push_back(group);
    }
    if (const auto* children = node.cast<const Group>())
    {
        for (const auto& child : children->children())
        {
            if (child != nullptr)
            {
                collect_animation_groups(*child, out);
            }
        }
    }
}

inline std::size_t apply_animation(const Node& root, float time)
{
    std::vector<const AnimationGroup*> groups;
    collect_animation_groups(root, groups);
    std::size_t applied = 0u;
    for (const AnimationGroup* group : groups)
    {
        applied += apply_animation(group->animations, group->nodes, group->rest_poses, time);
    }
    return applied;
}

// ---- 播放控制（v7 `V7.5`，简化版 `AnimationManager`）----
//
// 对齐 VSG 的 `vsg::Animation::Mode`（`include/vsg/animation/Animation.h`）：
//   `ONCE` / `REPEAT` / `FORWARD_AND_BACK`。
// 这里只做"时间怎么走"，**不含线程、不含队列**（VSG 的 Manager 还管多动画调度；
// 我们没有那个需求，等有了再加）。
enum class AnimationMode
{
    Once,          // 到末尾停住（= 端点 clamp）
    Repeat,        // 取模循环
    ForwardAndBack // 往返（乒乓）
};

// 播放状态：`time` 是**已推进到的时刻**，`duration` 由场景给出（0 = 无动画）。
struct AnimationPlayback
{
    AnimationMode mode = AnimationMode::Repeat;
    float speed = 1.0f;
    float time = 0.0f;
    float duration = 0.0f;

    // 直接跳到某个时刻（按当前 mode 归一化到合法区间）。
    void seek(float new_time) noexcept
    {
        time = new_time;
        if (duration <= 0.0f)
        {
            time = 0.0f;
            return;
        }
        time = wrap_time(time, duration, mode);
    }

    // 推进 `dt` 秒（`dt` 已乘速度由调用方决定，这里也支持 speed）。
    void advance(float dt) noexcept
    {
        if (duration <= 0.0f)
        {
            time = 0.0f;
            return;
        }
        time = wrap_time(time + dt * speed, duration, mode);
    }

    // 把任意时刻按 mode 折回 `[0, duration]`（纯函数，便于单测）。
    static float wrap_time(float t, float duration, AnimationMode mode) noexcept
    {
        if (duration <= 0.0f)
        {
            return 0.0f;
        }
        switch (mode)
        {
        case AnimationMode::Once:
            return t <= 0.0f ? 0.0f : (t >= duration ? duration : t);
        case AnimationMode::Repeat:
        {
            const float wrapped = std::fmod(t, duration);
            return wrapped < 0.0f ? wrapped + duration : wrapped;
        }
        case AnimationMode::ForwardAndBack:
        default:
        {
            const float period = duration * 2.0f;
            float phase = std::fmod(t, period);
            if (phase < 0.0f)
            {
                phase += period;
            }
            return phase <= duration ? phase : (period - phase);
        }
        }
    }
};

// 场景里所有 `AnimationGroup` 的最长时长（0 = 没有动画）。
inline float animation_duration(const Node& root)
{
    std::vector<const AnimationGroup*> groups;
    collect_animation_groups(root, groups);
    float longest = 0.0f;
    for (const AnimationGroup* group : groups)
    {
        const float group_duration = group->duration();
        if (group_duration > longest)
        {
            longest = group_duration;
        }
    }
    return longest;
}

// 一帧的完整动作：`dt` 秒后把场景更新到该时刻。返回被写入的通道数。
inline std::size_t tick_animation(const Node& root, AnimationPlayback& playback, float dt)
{
    if (playback.duration <= 0.0f)
    {
        playback.duration = animation_duration(root); // 首次自动探测
    }
    playback.advance(dt);
    return apply_animation(root, playback.time);
}

// 3) 只求值**一个组**（可只用其中一条 clip）：多模型时"各播各的"靠它。
//    `clip == nullptr` ⇒ 该组全部动画（等价于 `apply_animation(group)`）。
inline std::size_t apply_animation(const AnimationGroup& group, float time, const char* clip)
{
    if (clip == nullptr || *clip == '\0')
    {
        return apply_animation(group.animations, group.nodes, group.rest_poses, time);
    }
    std::vector<Animation> filtered;
    filtered.reserve(group.animations.size());
    for (const Animation& animation : group.animations)
    {
        if (animation.name == clip)
        {
            filtered.push_back(animation);
        }
    }
    return apply_animation(filtered, group.nodes, group.rest_poses, time);
}

// ---- 多模型播放管理（v7 `V7.5`，对齐 `vsg::AnimationManager`）----
//
// 分层（三层各一个名字，都能对上 VSG）：
//   `AnimationGroup`    —— **节点**：某个模型带哪些动画（+ 绑定表）
//   `AnimationPlayback` —— **单轨状态**：一条轨的 time / duration / mode / speed
//   `AnimationManager`  —— **管理器**：把"组 → 轨"绑起来，play/stop/选择/推进
//
// 为什么需要 Manager：`apply_animation(root, time)` 是"**绝对时刻**全场景求值"，
// 多模型时会让所有模型**同相位**播放、且时长取全局最大 ⇒ 短动画节奏错。
// Manager 让**每组一条轨**，各自推进、各自时长、可单独选 clip。
class AnimationManager
{
public:
    // 扫描场景里的 `AnimationGroup` 并建轨（已有的轨**保留**其状态，不清零）。
    void bind(const Node& root)
    {
        std::vector<const AnimationGroup*> groups;
        collect_animation_groups(root, groups);
        for (const AnimationGroup* group : groups)
        {
            Track& track = tracks_[group];
            if (track.playback.duration <= 0.0f)
            {
                track.playback.duration = group->duration(); // 逐组时长（不是全局最大）
            }
        }
    }

    std::size_t track_count() const noexcept { return tracks_.size(); }

    // 查询（测试/调试用）：没绑定的组返回 nullptr。
    const AnimationPlayback* track_of(const AnimationGroup& group) const noexcept
    {
        const auto found = tracks_.find(&group);
        return (found != tracks_.end()) ? &found->second.playback : nullptr;
    }

    // 播放某组：`clip == nullptr` ⇒ 该组**全部**动画一起播（InterpolationTest 那种"各打各的节点"要这个）；
    // 给了名字 ⇒ 只播匹配的那一条（真实角色资产：走路/跑步互斥）。
    void play(const AnimationGroup& group, const char* clip = nullptr)
    {
        Track& track = tracks_[&group];
        track.playing = true;
        track.clip = (clip != nullptr) ? clip : std::string{};
        if (track.playback.duration <= 0.0f)
        {
            track.playback.duration = group.duration();
        }
    }

    void stop(const AnimationGroup& group)
    {
        Track& track = tracks_[&group];
        track.playing = false;
    }

    void set_mode(const AnimationGroup& group, AnimationMode mode) noexcept
    {
        tracks_[&group].playback.mode = mode;
    }

    void set_speed(const AnimationGroup& group, float speed) noexcept
    {
        tracks_[&group].playback.speed = speed;
    }

    // 推进所有轨（**各自**按自己的 dt、时长、模式），并把结果写回各自组的节点。
    // 返回被写入的通道总数（0 = 没有任何轨在播）。
    std::size_t tick(float dt)
    {
        std::size_t applied = 0u;
        for (auto& entry : tracks_)
        {
            Track& track = entry.second;
            if (!track.playing)
            {
                continue;
            }
            const AnimationGroup& group = *entry.first;
            track.playback.advance(dt);
            applied += apply_animation(group, track.playback.time,
                                       track.clip.empty() ? nullptr : track.clip.c_str());
        }
        return applied;
    }

    // 便捷：bind + tick（单模型场景一行搞定）。
    std::size_t tick(const Node& root, float dt)
    {
        bind(root);
        return tick(dt);
    }

private:
    struct Track
    {
        AnimationPlayback playback;
        std::string clip; // 空 = 该组全部
        bool playing = true;
    };

    std::map<const AnimationGroup*, Track> tracks_;
};

} // namespace asg
