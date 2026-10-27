#include <asg/state/render_settings.h>

#include <asg/io/input.h>
#include <asg/io/output.h>

#include <cstdint>

namespace asg
{

void RenderSettings::read(Input& input)
{
    // ⚠️ 每次 `read("key", v)` 在键缺失时**保持 `v` 的现值**（`Input::read` 先 match 再读）
    //    ⇒ 用"当前成员值"作入参即可天然实现"缺失 = 保持块内默认值"（值约定 §4.2 第 3 条）。
    //    同 `app/trackball_settings.cpp` 的既有手法。
    input.read("sample_count", sample_count);
    input.read("shadow_map_size", shadow_map_size);
    input.read("prep_workers", prep_workers);
    input.read("upload_budget_per_frame", upload_budget_per_frame);
    // ⚠️ 配置层**没有 bool**（同 `app/trackball_settings.cpp` 的 `supports_throw`）：统一用 `int8_t`
    //    0/1 承载 —— 直接 `read(name, bool)` 会按 uint8 写 `0/1` 而读侧语义不清（实测文本是 `0`）。
    std::int8_t gpu_cull_flag = gpu_cull ? 1 : 0;
    input.read("gpu_cull", gpu_cull_flag);
    gpu_cull = gpu_cull_flag != 0;



    std::int8_t bench_flag = bench ? 1 : 0;
    input.read("bench", bench_flag);
    bench = bench_flag != 0;

    std::int8_t dg_info_flag = dg_info ? 1 : 0;
    input.read("dg_info", dg_info_flag);
    dg_info = dg_info_flag != 0;

    // v7 `V7.10` 色调映射（0 = 关闭；1 = ACES；2 = Reinhard）。
    input.read("tone_map", tone_map);
    input.read("exposure", exposure);
    input.read("white_point", white_point);

    // v7 `V7.8` GPU 调试标记（同上：bool 用 int8 承载）。
    std::int8_t gpu_markers_flag = gpu_markers ? 1 : 0;
    input.read("gpu_markers", gpu_markers_flag);
    gpu_markers = gpu_markers_flag != 0;
}

void RenderSettings::write(Output& output) const
{
    // 键序由后端负责（`JsonOutput` 用 `std::map` 收集 ⇒ 字典序，**不依赖**此处的书写顺序）。
    output.write("sample_count", sample_count);
    output.write("shadow_map_size", shadow_map_size);
    output.write("prep_workers", prep_workers);
    output.write("upload_budget_per_frame", upload_budget_per_frame);
    output.write_value<std::int8_t>("gpu_cull", gpu_cull ? 1 : 0);

    output.write_value<std::int8_t>("bench", bench ? 1 : 0);
    output.write_value<std::int8_t>("dg_info", dg_info ? 1 : 0);

    // v7 `V7.10` 色调映射（同上：键序不依赖书写顺序）。
    output.write("tone_map", tone_map);
    output.write("exposure", exposure);
    output.write("white_point", white_point);

    output.write_value<std::int8_t>("gpu_markers", gpu_markers ? 1 : 0);
}

} // namespace asg
