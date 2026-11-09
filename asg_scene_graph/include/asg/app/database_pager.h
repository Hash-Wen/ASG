#pragma once

// ---------------------------------------------------------------------------
// DatabasePager —— 分页调度器（roadmap_v8 B.3，对齐 osgDB::DatabasePager）。
//
// 每帧（`Viewer::run` 里、`render_frame` 之前）调用 `update()`：
//   收集场景里的 `PagedLOD` → 按相机选级（`select_child`）→ 选中级未加载则**入队**读文件
//   → 超时且非不可卸载级 ⇒ 卸载。
//
// 线程模型（对齐 OSG：`DatabaseThreadList` + `_fileRequestQueue` + `_dataToMergeList`）：
//   · **固定 worker 线程池**（`std::jthread`，数量 `set_num_threads()` 可配），worker 只做
//     「读文件 + 构建独立 subgraph」，**绝不碰共享场景图**；
//   · 主线程（`update`）把任务放进 `queue_`，从 `completed_` 取结果并 `set_child`；
//   · 线程在第一次有任务时惰性创建（没有分页需求就不起线程）。
//
// 取消 vs 卸载（**两者解耦**）：
//   · **取消**：只标记「在途任务」作废（结果回来后直接丢弃），不碰场景图；
//   · **卸载**：只把「已加载的级」从场景图摘下（`set_child(nullptr)`），不碰任务队列。
// ---------------------------------------------------------------------------

#include <asg/core/ref_ptr.h>
#include <asg/export.h>
#include <asg/io/io_options.h>
#include <asg/maths/vec3.h>
#include <asg/nodes/node.h>
#include <asg/nodes/paged_lod.h> // 任务/结果持有 ref_ptr<PagedLOD>（析构需完整类型）

#include <atomic>
#include <condition_variable>
#include <cstddef>
#include <cstdint>
#include <deque>
#include <memory>
#include <mutex>
#include <string>
#include <thread>
#include <vector>

namespace asg
{

class View;
class PagedLOD;

class ASG_API DatabasePager
{
public:
    DatabasePager(); // 初始化 options_（默认含 GltfReaderWriter）
    ~DatabasePager();

    DatabasePager(const DatabasePager&) = delete;
    DatabasePager& operator=(const DatabasePager&) = delete;

    // 每帧调度。eye 世界坐标；screen_height 视口高（像素）；fov_y 垂直视场角（弧度）。
    void update(View& view, const dvec3& eye, double fov_y, double screen_height, std::uint64_t frame_index);

    // 加载用选项（含已注册的读写插件）。上层可往里追加插件（如 OSGB ReaderWriter）。
    ref_ptr<IoOptions> options() noexcept { return options_; }
    ref_ptr<const IoOptions> options() const noexcept { return options_; }

    // ---- 线程池配置 --------------------------------------------------------
    // worker 线程数。`0` ⇒ 默认 `max(2, hardware_concurrency/2)`。
    // 线程惰性创建：在第一次真正有任务入队时按当时的值起线程。
    void set_num_threads(std::size_t n) noexcept { num_threads_ = n; }
    [[nodiscard]] std::size_t num_threads() const noexcept { return num_threads_; }

    // 在途任务上限（`queue_` + worker 手里 + `completed_` 未 merge 的总数）。
    // 默认 8 —— 防止拉近时一次入队几百个任务把内存打爆。
    void set_max_in_flight(std::size_t n) noexcept { max_in_flight_ = (n == 0) ? 8 : n; }
    [[nodiscard]] std::size_t max_in_flight() const noexcept { return max_in_flight_; }

    // 在途任务总数（队列 + 已提交未完成 + 已完成未 merge）。
    [[nodiscard]] std::size_t in_flight() const;

    // ---- 暂停 / 恢复 ------------------------------------------------------
    // 暂停后：**不再发起新加载、不再卸载**（维持当前场景），但
    //   · 已加载的节点保持不动；
    //   · 已经在途的请求会继续完成并正常回填（I/O 无法中断，也不该白费）。
    // 用途：临时冻结 LOD 变化（调试、截图、录屏），恢复后继续按距离细化。
    void set_paused(bool paused) noexcept { paused_ = paused; }
    [[nodiscard]] bool is_paused() const noexcept { return paused_; }

    // ---- 取消（只影响「在途任务」，不动场景图）------------------------------
    // 把某个节点上「指定级」的在途任务标记为取消：worker 读完发现已取消 ⇒ 丢弃结果。
    // 不中断正在进行的文件 I/O（没有中断点），只是「结果不用了」。
    void cancel_request(const PagedLOD* lod, std::size_t index);
    void cancel_requests_of(const PagedLOD* lod);
    void cancel_all();

private:
    void collect(Node& node, std::vector<PagedLOD*>& out);
    void start_load(PagedLOD& lod, std::size_t child_index);
    void merge_completed(std::uint64_t frame_index);

    void ensure_threads();                       // 惰性启动 worker
    void worker_loop(const std::stop_token& stop); // worker 主循环

    // 一个加载任务（入队时创建）。
    struct LoadTask
    {
        ref_ptr<PagedLOD> lod;
        std::size_t index = 0;
        std::string path;
        // 取消标志：任务在队列 / worker / 结果队列之间被拷贝，必须共享同一份。
        std::shared_ptr<std::atomic<bool>> cancelled;
    };

    // worker 产出的结果（主线程 merge 时消费）。
    struct LoadResult
    {
        ref_ptr<PagedLOD> lod;
        std::size_t index = 0;
        ref_ptr<Node> node; // 失败为 null
        // 取消标志（与任务共享同一份）：merge 时若已取消 ⇒ 丢弃结果，不碰场景图。
        std::shared_ptr<std::atomic<bool>> cancelled;
    };

    // 加载用选项（默认注册 GltfReaderWriter；OSGB ReaderWriter 由上层追加）。
    ref_ptr<IoOptions> options_;

    std::size_t num_threads_ = 0;   // 0 = 用默认
    std::size_t max_in_flight_ = 8;
    bool paused_ = false;           // 暂停：不发起新加载、不卸载

    // ---- worker 线程池 ----------------------------------------------------
    std::vector<std::jthread> workers_;
    mutable std::mutex queue_mutex_; // mutable：`in_flight() const` 也要加锁
    // ⚠️ 必须是 `condition_variable_any`：C++20 才有 `wait(lock, stop_token, pred)` 版本，
    //    这样 `jthread::request_stop()` 能唤醒正在等待的 worker（`condition_variable` 不行）。
    std::condition_variable_any queue_cv_;
    std::deque<LoadTask> queue_;      // 待加载
    std::atomic<std::size_t> running_{0}; // 正在 worker 手里的任务数

    // ---- 已完成（等主线程 merge）------------------------------------------
    mutable std::mutex completed_mutex_; // mutable：`in_flight() const` 也要加锁
    std::deque<LoadResult> completed_;
};

} // namespace asg
