#include <asg/app/database_pager.h>

#include <asg/app/view.h>
#include <asg/io/gltf_reader_writer.h>
#include <asg/io/logger.h>
#include <asg/io/path.h>
#include <asg/io/read.h>
#include <asg/nodes/paged_lod.h>

#include <algorithm>
#include <filesystem>
#include <limits>
#include <string>
#include <utility>

namespace asg
{

namespace
{
std::size_t default_thread_count()
{
    const unsigned hw = std::thread::hardware_concurrency();
    return (hw > 4u) ? static_cast<std::size_t>(hw / 2u) : 2u;
}
} // namespace

DatabasePager::DatabasePager()
{
    // 默认注册 glTF 插件（瓦片先支持 .gltf/.glb）；OSGB ReaderWriter 由上层追加。
    options_ = IoOptions::create();
    options_->add(GltfReaderWriter::create());
}

DatabasePager::~DatabasePager()
{
    // 先取消（让在途任务的 merge 结果被丢弃），再请求停止并 join。
    cancel_all();
    for (auto& worker : workers_)
    {
        worker.request_stop();
    }
    // `std::jthread` 析构会自动 join；显式 clear 让异常路径也安全。
    workers_.clear();
}

void DatabasePager::collect(Node& node, std::vector<PagedLOD*>& out)
{
    if (auto* lod = node.cast<PagedLOD>())
    {
        out.push_back(lod);
        for (const auto& child : lod->children())
        {
            if (child) collect(const_cast<Node&>(*child), out);
        }
        return;
    }
    if (auto* group = node.cast<Group>())
    {
        for (const auto& child : group->children())
        {
            if (child) collect(const_cast<Node&>(*child), out);
        }
    }
}

void DatabasePager::ensure_threads()
{
    if (!workers_.empty())
    {
        return;
    }
    const std::size_t n = (num_threads_ > 0) ? num_threads_ : default_thread_count();
    workers_.reserve(n);
    for (std::size_t i = 0; i < n; ++i)
    {
        // `std::jthread`：析构自动 join；`stop_token` 由 `request_stop()` 触发。
        workers_.emplace_back([this](std::stop_token stop) { worker_loop(stop); });
    }
}

void DatabasePager::worker_loop(const std::stop_token& stop)
{
    while (true)
    {
        LoadTask task;
        {
            std::unique_lock lock(queue_mutex_);
            // C++20：`condition_variable_any` 的 `stop_token` 版 wait ——
            // `request_stop()` 会唤醒这里；pred 为假时返回 false（= 该退出了）。
            if (!queue_cv_.wait(lock, stop, [this] { return !queue_.empty(); }))
            {
                return;
            }
            task = std::move(queue_.front());
            queue_.pop_front();
        }
        running_.fetch_add(1, std::memory_order_relaxed);

        // worker 只做「读文件 + 构建独立 subgraph」，**绝不碰共享场景图**。
        ref_ptr<Node> node;
        if (task.cancelled == nullptr || !task.cancelled->load(std::memory_order_relaxed))
        {
            auto result = asg::read(Path{task.path}, options_);
            if (result.is_ok())
            {
                node = result.value().cast<Node>();
            }
            else
            {
                asg::warn("[paged] failed to load tile '{}'", task.path);
            }
        }

        running_.fetch_sub(1, std::memory_order_relaxed);
        {
            std::lock_guard lock(completed_mutex_);
            completed_.push_back(LoadResult{task.lod, task.index, std::move(node), task.cancelled});
        }
    }
}

void DatabasePager::start_load(PagedLOD& lod, std::size_t child_index)
{
    const std::string path = lod.file_path(child_index);
    if (path.empty())
    {
        return;
    }
    // 文件不存在（倾斜摄影最深层常见：最后的 filename 指向不存在的占位）⇒ 清空 filename，
    // 避免每帧「选中级为空 ⇒ 发起加载 ⇒ 失败 ⇒ 擦除 ⇒ 下一帧再发起」的无限重试。
    if (!std::filesystem::exists(std::filesystem::u8path(path)))
    {
        lod.filenames[child_index].clear();
        return;
    }

    ensure_threads();
    lod.request_status.store(1); // 在途（O(1) 去重，避免同一级重复入队）
    LoadTask task;
    task.lod = ref_ptr<PagedLOD>(&lod);
    task.index = child_index;
    task.path = path;
    task.cancelled = std::make_shared<std::atomic<bool>>(false);
    {
        std::lock_guard lock(queue_mutex_);
        queue_.push_back(std::move(task));
    }
    queue_cv_.notify_one();
}

void DatabasePager::merge_completed(std::uint64_t frame_index)
{
    std::deque<LoadResult> done;
    {
        std::lock_guard lock(completed_mutex_);
        done.swap(completed_);
    }

    for (LoadResult& result : done)
    {
        ref_ptr<PagedLOD> lod = result.lod;
        if (lod == nullptr)
        {
            continue;
        }
        lod->request_status.store(0);

        // 取消：结果直接丢弃，**不碰场景图**（取消 ≠ 卸载）。
        if (result.cancelled != nullptr && result.cancelled->load(std::memory_order_relaxed))
        {
            continue;
        }

        const std::size_t index = result.index;
        if (result.node == nullptr)
        {
            // 失败退避（指数，上限 8<<5 = 256 帧）：文件存在但解析失败时不能每帧重试，
            // 否则并发槽会被同一个坏文件长期占住，其它瓦片被饿死。
            ++lod->load_attempts;
            const std::uint32_t shift = lod->load_attempts < 5u ? lod->load_attempts : 5u;
            const std::uint64_t backoff = 8ull << shift;
            lod->frame_next_load_attempt = frame_index + backoff;
            asg::warn("[paged] load failed '{}' (attempt {}), retry after {} frames", lod->file_path(index),
                      lod->load_attempts, backoff);
            continue;
        }

        lod->load_attempts = 0;
        lod->frame_next_load_attempt = 0;
        asg::debug("[paged] loaded '{}' (child {})", lod->file_path(index), index);

        // 精确回填到「请求的那一级」。若该槽在这期间被占用（重载/替换）⇒ 丢弃结果。
        if (index < lod->children().size() && lod->children()[index] == nullptr)
        {
            lod->set_child(index, result.node);
        }
    }
}

std::size_t DatabasePager::in_flight() const
{
    std::size_t queued = 0;
    {
        std::lock_guard lock(queue_mutex_);
        queued = queue_.size();
    }
    std::size_t done = 0;
    {
        std::lock_guard lock(completed_mutex_);
        done = completed_.size();
    }
    return queued + done + running_.load(std::memory_order_relaxed);
}

void DatabasePager::cancel_request(const PagedLOD* lod, std::size_t index)
{
    if (lod == nullptr)
    {
        return;
    }
    // 1) 还在队列里：标记（worker 取到后发现已取消 ⇒ 跳过读取）。
    {
        std::lock_guard lock(queue_mutex_);
        for (LoadTask& task : queue_)
        {
            if (task.lod.get() == lod && task.index == index && task.cancelled != nullptr)
            {
                task.cancelled->store(true, std::memory_order_relaxed);
            }
        }
    }
    // 2) 已完成但还没 merge：同样标记（merge 时丢弃）。
    {
        std::lock_guard lock(completed_mutex_);
        for (LoadResult& result : completed_)
        {
            if (result.lod.get() == lod && result.index == index && result.cancelled != nullptr)
            {
                result.cancelled->store(true, std::memory_order_relaxed);
            }
        }
    }
}

void DatabasePager::cancel_requests_of(const PagedLOD* lod)
{
    if (lod == nullptr)
    {
        return;
    }
    {
        std::lock_guard lock(queue_mutex_);
        for (LoadTask& task : queue_)
        {
            if (task.lod.get() == lod && task.cancelled != nullptr)
            {
                task.cancelled->store(true, std::memory_order_relaxed);
            }
        }
    }
    {
        std::lock_guard lock(completed_mutex_);
        for (LoadResult& result : completed_)
        {
            if (result.lod.get() == lod && result.cancelled != nullptr)
            {
                result.cancelled->store(true, std::memory_order_relaxed);
            }
        }
    }
}

void DatabasePager::cancel_all()
{
    {
        std::lock_guard lock(queue_mutex_);
        for (LoadTask& task : queue_)
        {
            if (task.cancelled != nullptr)
            {
                task.cancelled->store(true, std::memory_order_relaxed);
            }
        }
        queue_.clear();
    }
    {
        std::lock_guard lock(completed_mutex_);
        for (LoadResult& result : completed_)
        {
            if (result.cancelled != nullptr)
            {
                result.cancelled->store(true, std::memory_order_relaxed);
            }
        }
        completed_.clear();
    }
}

void DatabasePager::update(View& view, const dvec3& eye, double fov_y, double screen_height,
                           std::uint64_t frame_index)
{
    std::vector<PagedLOD*> lods;
    collect(view, lods);

    // 暂停：仍然刷新「每级最近可见帧」（避免恢复后因超时被一次性卸载），
    // 仍然合并已完成的加载（在途任务照常回填），但**不发起新加载、不卸载**。
    if (paused_)
    {
        for (PagedLOD* lod : lods)
        {
            const int selected = lod->select_child(eye, screen_height, fov_y);
            if (selected < 0)
            {
                continue;
            }
            const std::size_t child_count = lod->children().size();
            if (lod->child_last_traversal.size() < child_count)
            {
                lod->child_last_traversal.resize(child_count, 0);
            }
            lod->frame_last_traversal = frame_index;
            if (static_cast<std::size_t>(selected) < lod->child_last_traversal.size())
            {
                lod->child_last_traversal[static_cast<std::size_t>(selected)] = frame_index;
            }
        }
        merge_completed(frame_index);
        return;
    }

    // 本帧的加载候选：先全部收集、按优先级排序，再按剩余在途额度提交
    // （对齐 VSG 的 priority bins —— 直接按遍历顺序提交会让「远处的瓦片」抢走槽位）。
    struct Candidate
    {
        PagedLOD* lod = nullptr;
        std::size_t index = 0;
        float priority = 0.0f;
    };
    std::vector<Candidate> candidates;

    for (PagedLOD* lod : lods)
    {
        const int selected = lod->select_child(eye, screen_height, fov_y);
        const std::size_t child_count = lod->children().size();

        // 每级计时（与 children 并行；旧数据长度不足时补齐）。
        if (lod->child_last_traversal.size() < child_count)
        {
            lod->child_last_traversal.resize(child_count, 0);
        }
        if (selected >= 0)
        {
            lod->frame_last_traversal = frame_index;
            if (static_cast<std::size_t>(selected) < lod->child_last_traversal.size())
            {
                lod->child_last_traversal[static_cast<std::size_t>(selected)] = frame_index;
            }
        }

        // 只收集候选（不做 I/O）：选中级为空 + 有 filename + 不在途 + 退避到期。
        if (selected >= 0 && static_cast<std::size_t>(selected) < child_count)
        {
            const std::size_t idx = static_cast<std::size_t>(selected);
            if (lod->children()[idx] == nullptr && idx < lod->filenames.size() && !lod->filenames[idx].empty()
                && !lod->disable_external_file_load
                && lod->request_status.load() == 0              // O(1) 去重（VSG 状态机）
                && frame_index >= lod->frame_next_load_attempt) // 失败退避到期
            {
                // 优先级（OSG 同款）：距离落在 range 内、越靠近下界越急 ⇒ 值越大越先加载。
                float priority = 1.0f;
                if (idx < lod->ranges.size())
                {
                    const float lo = lod->ranges[idx].min_range;
                    const float hi = lod->ranges[idx].max_range;
                    if (hi > lo && hi < std::numeric_limits<float>::max() && lod->bound != nullptr)
                    {
                        // 与 `LOD::select_child` 的距离口径保持一致：**球心距离**（不是表面距离）。
                        const double metric = length(eye - lod->bound->center);
                        priority = static_cast<float>((hi - metric) / (hi - lo));
                    }
                }
                candidates.push_back(Candidate{lod, idx, priority});
            }
        }

        // 按级超时卸载：只清「非选中 + 外部文件级 + 超时」，**内存几何（filename 为空）永不卸载**。
        // ⚠️ `selected < 0`（相机不在任何 range 内）时**绝不卸载**：
        // 此时 `i == selected` 恒不成立，会让「所有带 filename 的级」在宽限期后全被清空
        // ⇒ 整棵子树消失 ⇒ 相机拉回来又全部重载（实测帧率 200→10）。
        if (selected >= 0)
        {
            for (std::size_t i = 0; i < child_count; ++i)
            {
                if (static_cast<int>(i) == selected || i >= lod->filenames.size() || lod->filenames[i].empty()
                    || lod->children()[i] == nullptr)
                {
                    continue;
                }
                const std::uint64_t last = (i < lod->child_last_traversal.size()) ? lod->child_last_traversal[i] : 0;
                if (frame_index > last + 30) // 30 帧宽限：避免拉近/拉远来回时频繁加载卸载
                {
                    lod->set_child(i, nullptr);
                }
            }
        }
    }

    // 优先级降序提交，最多填满在途额度。
    if (candidates.size() > 1)
    {
        std::sort(candidates.begin(), candidates.end(),
                  [](const Candidate& a, const Candidate& b) { return a.priority > b.priority; });
    }
    for (const Candidate& candidate : candidates)
    {
        if (in_flight() >= max_in_flight_)
        {
            break;
        }
        start_load(*candidate.lod, candidate.index);
    }

    merge_completed(frame_index);
}

} // namespace asg
