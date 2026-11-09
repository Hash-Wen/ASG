#pragma once

// ---------------------------------------------------------------------------
// PagedLOD —— 分页 LOD 节点（roadmap_v8 B.3，对齐 osg::PagedLOD 的多级语义）。
//
// 在 `LOD`（多级 range）之上加三件事（对齐 `osg::PagedLOD`）：
//   1. **每级文件名**（`filenames`，与 `children()`/`ranges` 并行）：该级 `node` 为 null 时，
//      从 `database_path + filename` 加载；
//   2. **`database_path`**：prepend 到文件名（瓦片目录）；
//   3. **帧号超时卸载**（`frame_last_traversal` + `children_that_cannot_expire`）。
//
// 运行时由 `DatabasePager`（app 域）维护：按相机距离选级 → 未加载则异步读文件 → 超时卸载。
// 本节点只存"数据 + 状态"，不做 I/O（职责分离，对齐 OSG 的 DatabasePager）。
// ---------------------------------------------------------------------------

#include <asg/core/copy_op.h>
#include <asg/export.h>
#include <asg/nodes/lod.h>

#include <atomic>
#include <cstddef>
#include <cstdint>
#include <string>
#include <vector>

namespace asg
{

class ASG_API PagedLOD : public Inherit<LOD, PagedLOD>
{
public:
    PagedLOD() = default;
    PagedLOD(const PagedLOD& rhs, const CopyOp& copyop = {});
    ref_ptr<Object> clone(const CopyOp& copyop = {}) const override;
    const char* class_name() const noexcept override;

    // 瓦片目录（prepend 到 filename，对齐 osg::PagedLOD::setDatabasePath）。
    std::string database_path;
    // 不能超时卸载的子节点数（通常高分辨率级；对齐 osg::PagedLOD 同名字段）。
    std::uint32_t children_that_cannot_expire = 1;
    bool disable_external_file_load = false;
    // 与 children()/ranges 并行的每级文件名（空 = 该级不走外部文件）。
    std::vector<std::string> filenames;

    // 追加子节点 + [min,max] range + 文件名（保持 ranges/filenames 与 children 同步）。
    void add_child(ref_ptr<Node> node, float min_range, float max_range, const std::string& filename = {});

    // `database_path + filename`（空 filename ⇒ 空串）。
    [[nodiscard]] std::string file_path(std::size_t child_index) const;

    // ---- 运行时状态（mutable，由 DatabasePager 维护）-------------------------
    // 最近一次被收集器访问的帧号（用于超时卸载）。
    mutable std::uint64_t frame_last_traversal = 0;
    // 失败退避（对齐 VSG 的 `loadAttempts` / `frameNextLoadAttempt`）：
    // 文件存在但解析失败（损坏 / 不支持的类 / 内存不足）时按指数退避重试，
    // 否则每帧都会新建线程重读同一个坏文件，8 个并发槽被长期占住、其它瓦片被饿死。
    mutable std::uint32_t load_attempts = 0;
    mutable std::uint64_t frame_next_load_attempt = 0;
    // 每级「最近一次被选中」的帧号（与 children()/filenames 并行）。按级超时卸载：
    // 只有「非选中 + 外部文件级 + 超过 inactive_age」才卸载，内存几何（filename 为空）永不卸载。
    // 空 vector 时退化为整节点超时（旧行为）。
    mutable std::vector<std::uint64_t> child_last_traversal;
    // 0 = Idle，1 = Loading（PagedLOD 当前是否在异步加载中）。
    mutable std::atomic<int> request_status{0};
    // 加载中的占位节点（合并到 children 前暂存）。
    mutable ref_ptr<Node> pending;

    // 是否超时未用（`DatabasePager` 再叠加"是否为不可卸载级"的判断）。
    [[nodiscard]] bool should_unload(std::uint64_t current_frame, std::uint64_t inactive_age = 3) const
    {
        return (current_frame - frame_last_traversal) > inactive_age;
    }

    void read(Input& input) override;
    void write(Output& output) const override;
    int compare(const Object& rhs) const override;

protected:
    ~PagedLOD() override;
};

} // namespace asg
