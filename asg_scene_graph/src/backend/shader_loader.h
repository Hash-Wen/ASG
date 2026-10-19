#pragma once

// backend 私有共享：shader 源文本加载（v4 F.2 起 ScenePipeline 与 ModernPipeline 共用）。
//
// 运行期**经 asg io 读文本**再交给 CreateShader（宽字符 fopen，中文路径安全；勿让 DG 按其
// 窄文件系统自读，否则不进本项目的路径搜索规则且不吃中文路径）。
// 文件解析顺序（资源位置解耦——搬目录/拆工程只改搜索列表，不惊动代码）：
//   1) `asg::set_shader_root(dir)` 指定的 <dir>/<file>（**显式 API**，v7 `C21` 起；原
//      `ASG_SHADER_PATH` 环境变量**已删除** —— 进程级路径不该靠环境变量互相污染）
//   2) exe 同目录 shaders/<file>（examples POST_BUILD copy_directory 产物）
//   3) 当前工作目录 shaders/<file>

#include <string>

#include <asg/io/path.h>

#include "shader_contract.h"

namespace asg
{
namespace backend
{

// 解析 shader 文件的实际路径（未命中前两项时返回相对路径 "shaders/<file>"）。
asg::Path resolve_shader_file(const asg::Path& file_name);

// 读取 shader 文件全文（UTF-8 字节原样返回）。失败返回空串。
std::string load_shader_text(const asg::Path& file_name);

// ---------------------------------------------------------------------------
// 带 include 展开 + 契约校验的加载（v4 F.4：外部 shader 接入的基础设施）
// ---------------------------------------------------------------------------

// 加载结果：ok=false 时 error 说明原因（契约符号缺失/越界、循环 include、读文件失败）。
struct ShaderLoadResult
{
    std::string source; // 展开并校验通过后的源文本（ok=false 时为空）
    std::string error;  // 失败原因（ok=true 时为空）
    bool ok = false;
};

// 读取 + 递归展开 #include + 契约校验（契约见 docs/reference/shader_contract.md §2）。
//   - include 由 asg 自行展开（不依赖 DG 的 FilePath/pShaderSourceStreamFactory），
//     使四端拿到的源逐字一致（对拍友好），并让展开时机可用于契约校验；
//   - 平台重定向：`#include "asg_psinput.hlsli"` 在 GL 平台展开为 asg_psinput_gl.hlsli
//     （成员名相同、语义索引各端自定，见契约文档 §4.3）；
//   - 校验按 (platform, stage) 检查必含/禁含的资源名；真源见 shader_contract.h。
ShaderLoadResult load_shader(const asg::Path& file_name, shader_contract::Platform platform,
                             shader_contract::Stage stage);

// v7 `V7.1`：**compute 阶段**加载（单入口，无 VS/PS 拆分）。契约 = `Stage::compute`
//（必含 `g_out`、禁含材质面）；`[numthreads]` 由 shader 自己声明，C++ 侧只给 group count。
ShaderLoadResult load_compute_shader(const asg::Path& file_name, shader_contract::Platform platform);

// ---------------------------------------------------------------------------
// 单文件双入口（P1，契约文档 §7）
// ---------------------------------------------------------------------------

// 单文件着色程序：用户在**一个文件**里写 VS 与 PS，用
//   `#pragma vertex <name>` / `#pragma fragment <name>`
// 标记两个入口（`#pragma vertex` 必须在前）。
//
// 加载器按 pragma 把文件切成两份源：**公共区**（pragma 之前）+ 各自段（pragma 之间 / 之后）。
// 这样 VS 的编译单元不含 PS 的资源声明（反之亦然），避免后端对"另一 stage 资源"的容忍度问题；
// 同时两份源各自过契约校验（§2），共用同一套校验规则。
//
// 四种形态（**由同一入口统一处理 T1 / T2a / T2b**）：
//   ① 用户源 include 了 `asg_abi.hlsli` → **T1（`asg_*()` 契约轨，四端通用）**：
//         用户只实现 `asg_material()`；PS 入口与资源声明由 **asg 包装源**提供
//         （`asg_ps_modern.hlsl` / `asg_ps_gl.hlsl`，按平台），最终 `pixel_source` = 用户源 + 包装源；
//         VS 复用内置（现代：`record.hlsl` 的 VS 区；GL：`record_vs_gl.hlsl`）→ `has_vertex = false`；
//         `is_t1 = true`。校验口径见 docs/planning/t1_contract_abi.md §5。
//   ② 双 pragma → **T2b（用户写完整 VS+PS）**：
//        公共区（两端共用：`#include "asg_psinput.hlsli"`、helper 等）
//        `#pragma vertex`   → VS 区（SceneAttribs / DrawItem / VSInput / vs_main）
//        `#pragma fragment` → PS 区（纹理与采样器 / LightParams / ps_main）
//      两侧各自过契约校验；`has_vertex = true`。
//   ③ 只有 `#pragma fragment` → T2a 的显式写法：公共区 + PS 段；`has_vertex = false`。
//   ④ 无 pragma（如 `user/example_ps.hlsl`）→ T2a 的最简写法：整文件即 PS 源；`has_vertex = false`。
//   ②③④ 由调用方复用**内置 VS**（T2a：VS 由 asg 固定提供）。
//
// `has_fragment == false`（即只给了 `#pragma vertex`）视为错误——asg 的材质必须有像素阶段。
struct ShaderProgramResult
{
    std::string vertex_source;           // 展开 + 切分后的 VS 源（无 VS 时为空）
    std::string pixel_source;            // 展开 + 切分后的 PS 源（ok=false 时为空）
    std::string vertex_entry = "main";   // VS 入口名（来自 #pragma vertex）
    std::string pixel_entry = "main";    // PS 入口名（来自 #pragma fragment）
    bool has_vertex = false;             // 文件是否提供了 VS（T2b 判据）
    bool has_fragment = false;           // 文件是否提供了 PS（T1 由包装源提供）
    bool is_t1 = false;                  // 是否走 T1 契约轨（用户源 include 了 ABI 头）
    std::string error;                   // 失败原因（ok=true 时为空）
    bool ok = false;
};

// `cull_backface`（**仅 GL 平台有意义**，其余平台忽略）：单面材质 → 取**背面剔除变体**的 GL 包装源
// （`k_abi_wrapper_gl_cull`：多收 `SV_IsFrontFace` + 首行 `discard`），双面 → 原包装源。
// 为什么要有这个参数：DG 的 GL 后端不应用 PSO 的 `CullMode`（`gl_backend.md` §8.10）⇒ 剔除只能在
// 着色器层做；而"单面/双面"是**材质级常量**，正好用**已有的** `double_sided` PSO 变体维度承担。
ShaderProgramResult load_shader_program(const asg::Path& file_name, shader_contract::Platform platform,
                                        bool cull_backface = false);

} // namespace backend
} // namespace asg
