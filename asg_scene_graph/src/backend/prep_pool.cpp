#include "prep_pool.h"

#include <algorithm>
#include <thread>
#include <vector>

#include <asg/io/logger.h>

#include "Common/interface/ThreadPool.hpp"

namespace asg::backend
{

namespace
{
// 自动档的上限。准备任务是**内存带宽型**（memcpy / box filter / 双线性重采样），核开太多只会
// 互相抢带宽，收益很快转平（`upload_probe` 的加速比曲线同理）。
constexpr uint32_t k_max_prep_workers = 8;

uint32_t resolve_workers(uint32_t requested)
{
    if (requested == 1)
    {
        return 1; // 显式串行（A/B 基线）
    }
    if (requested > 1)
    {
        return requested; // 显式 N
    }
    // `0` = 自动：渲染线程自己也要干活，故取硬件并发数 − 1。
    const unsigned hw = std::thread::hardware_concurrency();
    if (hw <= 1)
    {
        return 1;
    }
    return std::min<uint32_t>(hw - 1, k_max_prep_workers);
}
} // namespace

PrepPool::PrepPool() : workers_(resolve_workers(0)) {}

PrepPool::~PrepPool()
{
    // ⚠️ 本析构**必须**先于任何 GPU 资源 / `device` 释放发生。它不是靠调用方记性，而是
    // `RenderEngine::Impl` 的显式析构函数体第一条显式调 `shutdown()`（§10.2 `Q3` ②）。
    shutdown();
}

void PrepPool::set_workers(uint32_t requested)
{
    workers_ = resolve_workers(requested);
}

void PrepPool::ensure_pool()
{
    if (pool_)
    {
        return;
    }
    Diligent::ThreadPoolCreateInfo ci;
    ci.NumThreads = workers_;
    pool_ = Diligent::CreateThreadPool(ci);
    if (pool_)
    {
        // 有价值的运行确认日志（同 `render_engine` 的 deferred context 那条）：证明确实起了线程、
        // 起了几个 —— A/B 对照跑时一眼能看出"这次到底并行没并行"。
        asg::info("[prep_pool] created {} CPU-prep worker thread(s)", workers_);
    }
    else
    {
        asg::error("[prep_pool] CreateThreadPool({}) failed; CPU prep falls back to the render thread",
                   workers_);
    }
}

void PrepPool::parallel_for(std::size_t count, std::size_t total_work_bytes,
                            const std::function<void(std::size_t)>& body)
{
    if (count == 0)
    {
        return;
    }
    // 串行档（`--prep-workers 1` 或退回）：不建池、不起线程，行为 = `M3a` 之前。
    // 小任务同档处理：`count == 1` 时"并行"只剩"主线程等 worker"这半边（必负收益），
    // 总量低于成本线时派发开销也吃回收益 —— 两者都直接串行（见 `k_min_parallel_work_bytes`）。
    if (workers_ <= 1 || count < 2 || total_work_bytes < k_min_parallel_work_bytes)
    {
        for (std::size_t i = 0; i < count; ++i)
        {
            body(i);
        }
        return;
    }

    ensure_pool();
    if (!pool_)
    {
        for (std::size_t i = 0; i < count; ++i)
        {
            body(i); // 池建不起来 ⇒ 只丢并行收益，绝不丢工作
        }
        return;
    }

    // 分块：块数 = min(workers, count)，按 `count * c / chunks` 均分（余数摊到前面几块）。
    const std::size_t chunks = std::min<std::size_t>(workers_, count);
    std::vector<Diligent::RefCntAutoPtr<Diligent::IAsyncTask>> tasks;
    tasks.reserve(chunks);
    for (std::size_t c = 0; c < chunks; ++c)
    {
        const std::size_t begin = count * c / chunks;
        const std::size_t end = count * (c + 1) / chunks;
        if (begin == end)
        {
            continue;
        }
        // `body` 与各任务槽位都活到下面 join 完（`body` 是调用方的引用，本函数阻塞到全部完成）。
        tasks.emplace_back(Diligent::EnqueueAsyncWork(
            pool_.RawPtr(), //
            [&body, begin, end](Diligent::Uint32 /*thread_id*/) -> Diligent::ASYNC_TASK_STATUS
            {
                for (std::size_t i = begin; i < end; ++i)
                {
                    body(i);
                }
                return Diligent::ASYNC_TASK_STATUS_COMPLETE;
            }));
    }

    // 同帧汇合：额度恒 `0 = 不限`（§12 候选 ⓵）⇒ 本帧等全部准备完成，**不做跨帧摊开**
    // （跨帧摊开 = `M3b`）。画面可见性因此与今天一致。
    for (auto& task : tasks)
    {
        if (task)
        {
            task->WaitForCompletion();
        }
    }
}

void PrepPool::shutdown()
{
    pool_.Release();
}

} // namespace asg::backend
