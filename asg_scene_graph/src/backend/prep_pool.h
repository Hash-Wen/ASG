#pragma once

// ---------------------------------------------------------------------------
// PrepPool —— CPU 准备的并行派发件（v6 `V6.3` `M3a`）
//
// 职责：把"**纯数据的资源准备**"（顶点交错 / 世界矩阵与材质折入顶点 / 纹理 mip 链 / 缩放打包）
// 摊到多核，**同帧汇合**（调用方阻塞到全部完成）—— GPU 创建仍留在渲染线程。
// 依据：`docs/planning/mt_upload.md` §7（`M3a`）/ §9 ①；判据 = §5.3 `4`（p99 / 峰值下降）。
//
// 为什么用 DG 自带的线程池（而不自建、也不新增第三方依赖）：
//   - §1.6「先查已有依赖」：`DiligentCore/Common/interface/ThreadPool.{h,hpp}` 已在
//     `DILIGENT_INSTALL_DIR` 里，实现 `Common/src/ThreadPool.cpp` 编进 **`DiligentCore.lib`**
//     —— 而该库 `src/CMakeLists.txt` **已 PRIVATE 链接** ⇒ 零新增依赖、零 CMake 改动；
//   - §1.5「优先成熟、有人维护」：与渲染器同上游，官方 `Tutorial06_Multithreading` 即此用法；
//   - 能力比裸线程池多：任务依赖图（prerequisites）/ 优先级 / 协作取消 / `PinThreadToCore` 绑核。
//
// 硬约束（越界即崩，别试探）：
//   1. **任务体内只允许纯数据操作** —— 绝不碰 `Diligent::IRenderDevice` / `IDeviceContext`：
//      GL 后端的 `glGen*` 需要 current context，worker 上必断言失败（§9 ② 的实测结论）；
//   2. **惰性**：没有任务时**不创建池、不起线程** ⇒ `--stream 0`（无未命中）与今天逐位相同，
//      满足 §12 的零扰动硬约束；
//   3. **生命周期**：线程必须在 `device` 之前停 —— 落点是 `RenderEngine::Impl` 的**显式析构
//      函数体第一条**（§10.2 `Q3` ②「停线程 → 等 device 空闲 → 再析构」）。本件非线程安全，
//      只在渲染线程调用。
// ---------------------------------------------------------------------------

#include <cstddef>
#include <cstdint>
#include <functional>

#include "Common/interface/RefCntAutoPtr.hpp"
#include "Common/interface/ThreadPool.h"

namespace asg::backend
{

// "小任务不并行"的成本线（v6 `V6.3` `M3a` 实测定标）。
//
// 存在的理由：派发 + 汇合（`EnqueueAsyncWork` / `WaitForCompletion`）有**固定开销**，任务太小或
// 太少时它**超过**能省下的时间 —— 那是净负收益，不是"没效果"。实测反例（`upload_stress`，
// d3d11，256² 注入贴图，各 4 次；⚠️ D3D11 后端已于 2026-11-23 移除，此数据留作历史参考）：
// `--stream 2` 每帧只有 2 个 24 顶点盒（总量 KB 级），
// 并行档 `upload_ms` p50 从 1.26~1.32 ms 稳定劣化到 1.44~1.50 ms（**+14%**），
// 而 `--stream 20`（贴图总量 ≈7 MB）才有信号。
//
// 定标：单张 256² 的 CPU mip 链 ≈ 350 KB。⇒ 取 1 MB（≈ 3 张 256²），
// 低于它的批次一律在调用线程串行跑 —— 产物与并行档**逐位相同**，只是没有并行度。
// ⚠️ 调大它 = 更保守（牺牲并行收益换确定性）；调小它 = 小批次也会摊到 worker 上（可能劣化）。
inline constexpr std::size_t k_min_parallel_work_bytes = 1024 * 1024;

class PrepPool
{
public:
    // 默认并行度 = 自动（见 `set_workers`）。构造**不**创建池、不起线程。
    PrepPool();
    ~PrepPool();

    PrepPool(const PrepPool&) = delete;
    PrepPool& operator=(const PrepPool&) = delete;

    // 设并行度（`asg::RenderSettings::prep_workers`）：
    //   `0` = 自动（硬件并发数 − 1，上限 8）—— 默认，`M3a` 的收益默认生效；
    //   `1` = **禁用并行**（`parallel_for` 在调用线程串行跑，= `M3a` 之前的旧行为，供 A/B 对照）；
    //   `N` = 强制 N 个 worker。
    // ⚠️ 只允许在首个 `parallel_for` 之前调用（池一旦建好就不再改线程数）。
    void set_workers(uint32_t requested);

    // 把 `[0, count)` 摊给 worker 并行执行 `body(i)`，**阻塞**到全部完成才返回。
    // ⚠️ `body` 只写自己那份预分配输出（调用方按 `i` 分槽 ⇒ 天然无共享 ⇒ 本件无需锁）；
    //    返回后所有 `body(i)` 的结果都可被渲染线程直接读取。
    //
    // `total_work_bytes`：本批准备工作的**估算总字节数**（顶点 = 顶点数 × 输入 stride；
    // 贴图 = w × h × 4）。它只用来守"小任务不并行"的成本线（见 `k_min_parallel_work_bytes`）。
    //
    // 退化串行的四种情形（**绝不丢工作**，只丢并行收益）：`count == 0` / `count == 1` /
    // `workers <= 1` / 池创建失败 / `total_work_bytes < k_min_parallel_work_bytes`。
    void parallel_for(std::size_t count, std::size_t total_work_bytes,
                      const std::function<void(std::size_t)>& body);

    // 停线程（幂等）。`IThreadPool` 的 Release 会 join 自己的 worker。
    void shutdown();

    // 生效并行度（>= 1）。诊断 / 日志用。
    [[nodiscard]] uint32_t worker_count() const noexcept { return workers_; }

    // 是否处于并行档（`workers_ > 1`）。判据与 A/B 对照用。
    [[nodiscard]] bool parallel_enabled() const noexcept { return workers_ > 1; }

    // 池是否已建（惰性创建后为 true；`--stream 0` 全程 false = 零线程扰动）。
    [[nodiscard]] bool created() const noexcept { return pool_.RawPtr() != nullptr; }

private:
    void ensure_pool();

    Diligent::RefCntAutoPtr<Diligent::IThreadPool> pool_;
    uint32_t workers_ = 1; // 生效并行度（解算后的值；1 = 串行）
};

} // namespace asg::backend
