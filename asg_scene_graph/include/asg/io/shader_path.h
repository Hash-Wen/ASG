#pragma once

// ---------------------------------------------------------------------------
// shader 根目录（v7 `C21`）—— **进程级显式 API**，替代原 `ASG_SHADER_PATH` 环境变量。
//
// 为什么是"进程级函数"而不是配置块 / `RenderSettings`：
//   - shader 加载是**全局过程**：`shader_loader` 是自由函数，调用点散在 `ModernPipeline` /
//     `ScenePipeline` / `ComputePass`，且**早于**任何引擎实例（加载期没有引擎上下文）；
//   - 参照 VSG 的做法（`vsg::Options::paths` 显式传递）与本项目"显式依赖注入"的一贯口径
//     （`DgContext`）——**不引入第二真源**：目录只有这一处，不读环境变量。
//
// 语义：
//   - 空串（默认）= 走内置查找顺序（exe 同目录 `shaders/` → 当前工作目录 `shaders/`）；
//   - 非空 = **先**找 `<dir>/<file>`，未命中再回落到内置顺序（写错目录不至于完全加载不了）。
//
// ⚠️ 进程级（不是 per-engine）：同进程多引擎共享同一目录。要按引擎区分需另行设计
//    （当前无此需求；`scene_diff` 的四端本就共用一份 shader）。
// ⚠️ 线程安全：`set_shader_root` 应在**任何 shader 加载之前**调用（引擎初始化期，单线程）；
//    `shader_root` 可任意线程读。
// ---------------------------------------------------------------------------

#include <string>

#include <asg/export.h>

namespace asg
{

// 设置 shader 根目录（空 = 回到内置查找顺序）。
void ASG_API set_shader_root(std::string dir);

// 当前 shader 根目录（未设置 = 空串）。
std::string ASG_API shader_root();

} // namespace asg
