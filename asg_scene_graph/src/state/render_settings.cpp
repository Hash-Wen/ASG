#include <asg/state/render_settings.h>

#include <asg/io/input.h>
#include <asg/io/output.h>

namespace asg
{

void RenderSettings::read(Input& input)
{
    // ⚠️ 每次 `read("key", v)` 在键缺失时**保持 `v` 的现值**（`Input::read` 先 match 再读）
    //    ⇒ 用"当前成员值"作入参即可天然实现"缺失 = 保持块内默认值"（值约定 §4.2 第 3 条）。
    //    同 `app/trackball_settings.cpp` 的既有手法。
    input.read("sample_count", sample_count);
    input.read("prep_workers", prep_workers);
    input.read("upload_budget_per_frame", upload_budget_per_frame);
    input.read("gpu_cull", gpu_cull);
}

void RenderSettings::write(Output& output) const
{
    // 键序由后端负责（`JsonOutput` 用 `std::map` 收集 ⇒ 字典序，**不依赖**此处的书写顺序）。
    output.write("sample_count", sample_count);
    output.write("prep_workers", prep_workers);
    output.write("upload_budget_per_frame", upload_budget_per_frame);
    output.write("gpu_cull", gpu_cull);
}

} // namespace asg
