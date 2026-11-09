#include <asg/nodes/morph.h>

#include <asg/io/input.h>
#include <asg/io/output.h>

#include <cstdint>

namespace asg
{

// io 域 ascii/binary 序列化（对齐 Group 的 `vector<ref_ptr<T>>` 读写范式）。
// 为什么放 .cpp：`morph.h` 是 header-only（apply_morph inline），若在此 include io 头
// 会让 nodes 域的公共头反向依赖 io 域；放 .cpp 则只有实现 TU 依赖 io（与 geometry.cpp 同）。

void MorphData::read(Input& input)
{
    Object::read(input);

    std::uint32_t count = 0;

    // position_deltas：数量 + 逐个 Vec3Array。
    input.read_value<std::uint32_t>("position_delta_count", count);
    position_deltas.resize(count);
    for (auto& delta : position_deltas)
    {
        delta = input.read_object<Vec3Array>("position_delta");
    }

    // default_weights：数量 + 逐个 float。
    input.read_value<std::uint32_t>("default_weight_count", count);
    default_weights.resize(count);
    for (auto& weight : default_weights)
    {
        input.read_value<float>("default_weight", weight);
    }

    // current_weights：数量 + 逐个 float。
    input.read_value<std::uint32_t>("current_weight_count", count);
    current_weights.resize(count);
    for (auto& weight : current_weights)
    {
        input.read_value<float>("current_weight", weight);
    }
}

void MorphData::write(Output& output) const
{
    Object::write(output);

    output.write_value<std::uint32_t>("position_delta_count",
                                      static_cast<std::uint32_t>(position_deltas.size()));
    for (const auto& delta : position_deltas)
    {
        output.write_object("position_delta", delta.get());
    }

    output.write_value<std::uint32_t>("default_weight_count",
                                      static_cast<std::uint32_t>(default_weights.size()));
    for (const float weight : default_weights)
    {
        output.write_value<float>("default_weight", weight);
    }

    output.write_value<std::uint32_t>("current_weight_count",
                                      static_cast<std::uint32_t>(current_weights.size()));
    for (const float weight : current_weights)
    {
        output.write_value<float>("current_weight", weight);
    }
}

} // namespace asg
