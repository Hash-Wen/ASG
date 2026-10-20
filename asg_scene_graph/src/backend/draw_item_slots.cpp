// 槽位通道实现（见 draw_item_slots.h）。语义与 `ModernPipeline` 的既有实现逐条一致。

#include "draw_item_slots.h"

#include <algorithm>
#include <cstring>

#include <asg/io/logger.h>

#include "shader_contract.h"

namespace asg::backend
{

Diligent::RefCntAutoPtr<Diligent::IBuffer> DrawItemSlots::create_block(const char* name)
{
    // 单块 64KB = 每块槽数 × 槽大小 —— **D3D11 constant buffer 的硬上限**（不能更大，
    // 所以槽位通道靠"多块"而非"更大的一块"扩容）。
    // `USAGE_DYNAMIC` + `CPU_ACCESS_WRITE`：D3D11 下 `UpdateSubresource` 对已绑定为 CBV 的
    // 缓冲**不生效**，必须走 `Map`（`gl_backend.md` §8.7 约束 ①）。
    Diligent::BufferDesc desc;
    desc.Name = name;
    desc.Size = static_cast<Diligent::Uint64>(k_draw_item_slots_per_block) * k_draw_item_slot_size;
    desc.Usage = Diligent::USAGE_DYNAMIC;
    desc.BindFlags = Diligent::BIND_UNIFORM_BUFFER;
    desc.CPUAccessFlags = Diligent::CPU_ACCESS_WRITE;
    Diligent::RefCntAutoPtr<Diligent::IBuffer> block;
    if (device_ == nullptr)
    {
        return block;
    }
    device_->CreateBuffer(desc, nullptr, &block);
    if (!block)
    {
        error("[slots] 创建槽缓冲 '{}' 失败", name);
    }
    return block;
}

bool DrawItemSlots::ensure_blocks(std::size_t paths, std::size_t blocks)
{
    if (device_ == nullptr)
    {
        return false;
    }
    blocks = std::clamp<std::size_t>(blocks, 1, k_draw_item_max_blocks);
    if (blocks_.size() < paths)
    {
        blocks_.resize(paths);
        binding_memo_.resize(paths);
    }
    for (std::size_t path = 0; path < paths; ++path)
    {
        while (blocks_[path].size() < blocks)
        {
            const std::string name = "asg.draw_item_slots[" + std::to_string(path) + "]["
                                     + std::to_string(blocks_[path].size()) + "]";
            auto block = create_block(name.c_str());
            if (!block)
            {
                return false;
            }
            blocks_[path].push_back(std::move(block));
        }
    }
    return true;
}

std::size_t DrawItemSlots::write_block(Diligent::IDeviceContext* ctx, std::size_t path,
                                       std::size_t block, const DrawItemData* items,
                                       std::size_t count)
{
    if (ctx == nullptr || items == nullptr || path >= blocks_.size()
        || block >= blocks_[path].size())
    {
        return 0;
    }
    count = std::min<std::size_t>(count, k_draw_item_slots_per_block);
    if (count == 0)
    {
        return 0;
    }
    void* mapped = nullptr;
    ctx->MapBuffer(blocks_[path][block], Diligent::MAP_WRITE, Diligent::MAP_FLAG_DISCARD, mapped);
    if (mapped == nullptr)
    {
        error("[slots] Map(DISCARD) 失败（path={} block={}）", path, block);
        return 0;
    }
    // ⚠️ **逐项落位**，不能 `memcpy(DrawItemData)` —— 结构体布局 ≠ cbuffer 的 float4 槽位。
    // （v7 `M6-b` 踩过：直接拷结构体 ⇒ shader 读到全 0/错位。）
    auto* dst = static_cast<std::uint8_t*>(mapped);
    for (std::size_t i = 0; i < count; ++i)
    {
        float payload[k_draw_item_payload_size / sizeof(float)];
        pack_draw_item(items[i], payload);
        std::memcpy(dst + i * k_draw_item_slot_size, payload, sizeof(payload));
    }
    ctx->UnmapBuffer(blocks_[path][block], Diligent::MAP_WRITE);
    // 本帧该块换了新分配 ⇒ 绑定备忘失效（否则 DG 会断言 "dynamic allocation ... out-of-date"）。
    binding_memo_[path].clear();
    return count;
}

void DrawItemSlots::bind(Diligent::IShaderResourceBinding* srb, std::size_t path,
                         std::size_t block, std::size_t slot)
{
    if (srb == nullptr || path >= blocks_.size() || slot >= k_draw_item_slots_per_block
        || block >= blocks_[path].size())
    {
        return;
    }
    auto* variable =
        srb->GetVariableByName(Diligent::SHADER_TYPE_VERTEX, shader_contract::k_draw_item);
    if (variable == nullptr)
    {
        return;
    }
    auto& memo = binding_memo_[path];
    Diligent::IBuffer* buffer = blocks_[path][block].RawPtr();
    const auto found = memo.find(srb);
    if (found == memo.end() || found->second != block)
    {
        // 换块（或本帧首次）：重绑缓冲。块内只改动态偏移 ⇒ 不逐 draw 重绑（实测 CPU 可省一半）。
        variable->Set(buffer);
        memo[srb] = block;
    }
    variable->SetBufferRange(buffer, static_cast<Diligent::Uint32>(slot) * k_draw_item_slot_size,
                             k_draw_item_slot_size);
}

void DrawItemSlots::begin_frame()
{
    for (auto& memo : binding_memo_)
    {
        memo.clear();
    }
}

std::size_t DrawItemSlots::block_count(std::size_t path) const
{
    return path < blocks_.size() ? blocks_[path].size() : 0;
}

} // namespace asg::backend
