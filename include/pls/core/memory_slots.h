#pragma once

// ---------------------------------------------------------------------------
// MemorySlots：内存块空闲槽位管理器（对齐 VSG vsg/core/MemorySlots.h）。
//
// 用途：在 CPU/GPU 连续内存块内做子分配（suballocation）——reserve 从空闲
// 槽中按 first-fit + alignment 切出预留块，release 归还并与相邻空闲槽合并。
// VSG 供 Allocator/DeviceMemory/Buffer 使用；PLS 无此消费者（backend 内存由
// Diligent 自管），按「完整 core」补齐为独立工具类。
//
// 与 VSG 原版的差异（记录于 01_core_mapping.md「MemorySlots」段）：
//   - 命名整改：MemoryTracking 枚举值按 PLS 规范改 PascalCase（NoChecks/
//     ReportActions/CheckActions，数值 0/1/2 不变）；方法改 snake_case
//     （reserve/release/check 等原版即小写，maximum_available_space/
//     total_available_size 等整改）；protected 成员加 `_` 后缀。
//   - 非 Object、非模板值类型工具（VSG 同），构造/析构与核心方法 out-of-line
//     并标 PLS_API（DLL 导出）。
//   - report(LogOutput&) 裁剪：PLS 无 LogOutput（io Logger 阶段 3 已裁，
//     见 08_io_mapping.md），ReportActions 值保留以对齐 API 但无报告输出。
//   - check() 失败静默返回 false（VSG 输出 warn + report 明细）；本实现零
//     io 依赖，可由独立 TU 编译运行验证算法。
// ---------------------------------------------------------------------------

#include <pls/export.h>

#include <cstddef>
#include <map>
#include <utility>

namespace pls
{

// 内存槽位跟踪提示（无作用域枚举，位掩码：可与 CheckActions 组合）。
// 数值对齐 VSG（NoChecks=0, ReportActions=1, CheckActions=2）。
// ReportActions 为兼容保留：PLS 无 LogOutput 报告设施，置位不产生输出。
enum MemoryTracking
{
    NoChecks = 0,
    ReportActions = 1,
    CheckActions = 2,
};

// CPU/GPU 内存块内子分配的空闲槽位管理器（见文件头注释）。核心不变量：
// 空闲槽（available_memory_/offset_sizes_）∪ 预留块（reserved_memory_）
// 恰好铺满整块内存且互不重叠（check() 自检）。
class PLS_API MemorySlots
{
public:
    // 以 available_memory_size 为整块内存建立单个空闲槽。
    explicit MemorySlots(size_t available_memory_size, int tracking = NoChecks);
    ~MemorySlots();

    // 预留结果：{是否成功, 起始偏移}（first-fit 查找 + alignment 对齐切分，
    // 失败返回 {false, 0}）。
    using OptionalOffset = std::pair<bool, size_t>;
    OptionalOffset reserve(size_t size, size_t alignment);

    // 归还预留块（offset 须为 reserve 返回的偏移；size 不符时按记录值归还）。
    bool release(size_t offset, size_t size);

    bool full() const { return available_memory_.empty(); }
    bool empty() const { return total_available_size() == total_memory_size_; }
    size_t maximum_available_space() const { return available_memory_.empty() ? 0 : available_memory_.rbegin()->first; }
    size_t total_available_size() const;
    size_t total_reserved_size() const;
    size_t total_memory_size() const { return total_memory_size_; }

    // 自检（调试）：空闲槽与预留块尺寸之和等于整块内存时返回 true。
    // 不匹配返回 false（无日志输出，供调用方在 CheckActions 下自动检查）。
    bool check() const;

    // 跟踪级别（位掩码，默认 NoChecks）。公共可变成员，运行时可直接改。
    mutable int memory_tracking = NoChecks;

protected:
    std::multimap<size_t, size_t> available_memory_; // 空闲槽：size → offset（按 size 升序，first-fit 查找）
    std::map<size_t, size_t> offset_sizes_;          // 空闲槽：offset → size（release 按地址查相邻槽合并）
    std::map<size_t, size_t> reserved_memory_;       // 预留块：offset → size

    void insert_available_slot(size_t offset, size_t size);
    void remove_available_slot(size_t offset, size_t size);

    size_t total_memory_size_ = 0;
};

} // namespace pls
