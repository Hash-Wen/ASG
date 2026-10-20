#pragma once

// ---------------------------------------------------------------------------
// 槽位通道（v7 `S1`，自 `ModernPipeline` 抽出，供**所有**渲染路径共用）
//
// 背景：per-draw 数据（`DrawItem`）过去只有现代三端用 —— 因为"GL 不重放 per-draw 状态"
// 这条**已被证伪**的结论（见 `gl_backend.md` §8.3/§8.5 顶部注记）。现在 GL 也要用同一套，
// 所以把"一块 64KB 槽缓冲 + 按 draw 改动态偏移"的机制抽出来，**一份实现、多处复用**。
//
// 语义（沿用 `ModernPipeline` 的既有口径，勿改）：
//   - **单块 = 64KB**（D3D11 constant buffer 硬上限 ⇒ 容量只能靠"多块"扩容）；
//   - `USAGE_DYNAMIC` + `CPU_ACCESS_WRITE` + `MAP_FLAG_DISCARD`（D3D11 下 `UpdateSubresource`
//     对已绑定为 CBV 的缓冲**不生效**）；
//   - **每绘制路径一份块数组**（deferred context 各自 Map，互不踩踏）；
//   - 帧内第 i 个 draw（**路径局部**序号）落在 块 `i / slots_per_block`、槽 `i % slots_per_block`。
// ---------------------------------------------------------------------------

#include <cstddef>
#include <map>
#include <vector>

#include "draw_item.h"

#include "Common/interface/RefCntAutoPtr.hpp"
#include "Graphics/GraphicsEngine/interface/Buffer.h"
#include "Graphics/GraphicsEngine/interface/DeviceContext.h"
#include "Graphics/GraphicsEngine/interface/RenderDevice.h"
#include "Graphics/GraphicsEngine/interface/ShaderResourceBinding.h"

namespace asg::backend
{

class DrawItemSlots
{
public:
    explicit DrawItemSlots(Diligent::IRenderDevice* device) : device_(device) {}

    // 主线程按需补齐**每路径**的块数（至少 1 块，上限 `k_draw_item_max_blocks`）。
    bool ensure_blocks(std::size_t paths, std::size_t blocks);

    // 写入**一块**槽（≤ `k_draw_item_slots_per_block` 项）：Map(DISCARD) → 写 [0,count) → Unmap。
    std::size_t write_block(Diligent::IDeviceContext* ctx, std::size_t path, std::size_t block,
                            const DrawItemData* items, std::size_t count);

    // 把 SRB 的 `DrawItem` 变量指向 (path, block, slot)。跨块时重绑缓冲；块内只改动态偏移。
    void bind(Diligent::IShaderResourceBinding* srb, std::size_t path, std::size_t block,
              std::size_t slot);

    // 帧边界：清空"缓冲→路径"的记忆表（逐帧重建，避免 Map 并发写）。
    void begin_frame();

    [[nodiscard]] std::size_t block_count(std::size_t path) const;

private:
    Diligent::RefCntAutoPtr<Diligent::IBuffer> create_block(const char* name);

    Diligent::IRenderDevice* device_ = nullptr;
    std::vector<std::vector<Diligent::RefCntAutoPtr<Diligent::IBuffer>>> blocks_; // [path][block]
    std::vector<std::map<const void*, std::size_t>> binding_memo_;               // [path]
};

} // namespace asg::backend
