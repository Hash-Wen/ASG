#pragma once

// ---------------------------------------------------------------------------
// 上行耗时累计（v6 `V6.3` 的 `M1`：**只计时，不改变渲染行为**）
//
// 口径（`docs/planning/mt_upload.md` §5.1）：`upload_ms` = 本帧花在
// **CPU 准备**（交错打包 / mip 链 box filter）+ **GPU 创建**（`CreateBuffer` /
// `CreateTexture`）上的墙钟。因此只在**缓存未命中、确实发生上行**的分支里计时
// —— 命中分支不产生上行，计 0 才对（这不是优化，是口径本身）。
//
// 为什么是"进程级累加器"而不是每个类各加一个成员：上行发生在 6 处
// （几何交错打包 ×2 路径 / 索引 + 顶点缓冲创建 ×2 路径 / 纹理创建 + mip / GL 纹理阵列重建），
// 分属 4 个类、且部分是**被别处间接调用**的。若走"per 对象成员"，就得在这 6 处各自开一个
// 出口、再由路径逐层汇总（改动面大、易漏，还要给 3 个类加 setter）。
// 累加器只被"每帧读一次 / 清一次"（`RenderEngine` 的帧边界），故**不需要锁**。
//
// ⚠️ 已知边界（已认下）：**多引擎实例会混在一起**（`--quad` 四宫格）。当前消费者只有
//    单引擎的 `asg_verification/upload_stress`；`model_viewer` 的 `--quad` 与 `--stream`
//    已被显式拒绝（`docs/planning/mt_upload.md` §13）。将来若要多引擎分账：把它改成挂在
//    `RenderPath` 上的成员即可（6 个调用点不用动）。
//
// 为什么不设"默认关"的开关：`upload_stress` 的**逐帧时间线**必须无条件可读
//    （`ASG_BENCH` 只额外管"统计汇总"），而单帧开销 = 每处 2 次 `steady_clock::now()`；
//    上行本身是"每帧新增几个资产"的低频操作，这点开销远低于本工具的测量精度。
// ---------------------------------------------------------------------------

#include <chrono>
#include <cstdint>

namespace asg
{
namespace backend
{

// 上行耗时累加值（毫秒）。`inline` 变量 = 全程序唯一实例（本库内单一定义）。
inline double upload_ms_accumulator = 0.0;

// 取走并清零 —— 每帧边界由 `RenderEngine` 调一次（见 `last_upload_ms()`）。
inline double take_upload_ms() noexcept
{
    const double value = upload_ms_accumulator;
    upload_ms_accumulator = 0.0;
    return value;
}

// ---------------------------------------------------------------------------
// v6 `V6.3` `M3b`：分帧额度的两个**本帧窗口**计数
// ---------------------------------------------------------------------------
// 为什么要**逐帧**可读（而不是只给"整轮合计"）：额度的效果全在**帧的时间形状**上 ——
// "额度到底有没有咬住""被跳过的就是那几帧"必须能逐帧看，否则判据只剩"肉眼盯帧时间"，
// 而同 `upload_ms` 的理由（`ASG_BENCH` 只给均值）。
//
// ⚠️ 与 `upload_ms` 同一个已知边界：**多引擎实例会混在一起**（`--quad` 四宫格）。
// ⚠️ 都是**非原子**全局 ⇒ 只允许**渲染线程**写（`M3b` 的教训：并行录制各 worker 的跳过数
//    先在本地累加、join 后由渲染线程并入，见 `ModernPath::record_parallel`）。

// 本帧因分帧额度**未建**（留到后续帧）的未命中资源数：贴图 + 顶点缓冲（索引缓冲不计数）。
inline std::uint64_t deferred_uploads = 0;

// 本帧**被跳过**的 draw 数（资源未就绪 / 无顶点数据；见 `ModernPath::draw_item` 的返回语义）。
inline std::uint64_t skipped_draws = 0;

// 本帧**提交**的 draw 调用数（每条路径的每个绘制项一次 `DrawIndexed` / `Draw`；v6 `V6.5` 步 2）。
// 为什么需要它：实例化的**收益**（N 个实例 = **一次**提交）是**结构性**的 —— 画面正确性判据
//（四端对拍 / 与"展开成 N 个节点"逐位相同）**证明不了**它：把逐实例 TRS 折进顶点、再由 CPU 提交
// N 次，画面同样正确。⇒ "这一个数字"是"实例化真的存在"唯一可机器判定的形式（`§7-1`）。
inline std::uint64_t submitted_draws = 0;

inline std::uint64_t take_deferred_uploads() noexcept
{
    const std::uint64_t value = deferred_uploads;
    deferred_uploads = 0;
    return value;
}

inline std::uint64_t take_skipped_draws() noexcept
{
    const std::uint64_t value = skipped_draws;
    skipped_draws = 0;
    return value;
}

inline std::uint64_t take_submitted_draws() noexcept
{
    const std::uint64_t value = submitted_draws;
    submitted_draws = 0;
    return value;
}

// 作用域计时：构造记起点、析构把本次耗时累加进去。
// 刻意保持极简（不用模板 / `std::function`）：项目禁用异常，不存在"中途退出漏记"的问题。
class UploadScope
{
public:
    UploadScope() noexcept : start_(std::chrono::steady_clock::now()) {}

    ~UploadScope() noexcept
    {
        upload_ms_accumulator +=
            std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - start_).count();
    }

    UploadScope(const UploadScope&) = delete;
    UploadScope& operator=(const UploadScope&) = delete;

private:
    std::chrono::steady_clock::time_point start_;
};

} // namespace backend
} // namespace asg
