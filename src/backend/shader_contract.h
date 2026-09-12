#pragma once

// backend 私有共享：外部 shader 契约的**单一真源**（权威文档：docs/reference/shader_contract.md）。
//
// 本文件是「硬约束名单」的唯一权威，三处共用，避免字符串字面量散落漂移：
//   1) C++ 侧的资源绑定（modern_pipeline / scene_pipeline 的 ResourceLayout 与 SRB 查找）；
//   2) shader 加载期的契约校验（shader_loader::load_shader）；
//   3) 文档 docs/reference/shader_contract.md §2.1（手工同步，由校验器兜底）。
//
// ⚠️ 改动本文件的名字 → 必须同步：docs/reference/shader_contract.md §2.1 与 resources/shaders/*。
//
// 约束性质（详见契约文档 §2）：
//   - 资源名：DG 按名字查找 SRB 变量，改即绑定失败（`modern_pipeline.cpp` 的 GetVariableByName）；
//   - 顶点语义：**必须是 ATTRIB<N>**——DG 的 LayoutElement::HLSLSemantic 默认 "ATTRIB"，
//     其他值只在 D3D11/D3D12 可用（InputLayout.h:71-77），GL/VK 端直接不可用；
//   - InputLayout 元素上限：DG 硬编码 16（InputLayout.h:40）。

#include <cstddef>

namespace pls
{
namespace backend
{
namespace shader_contract
{

// ---------------------------------------------------------------------------
// 资源名（硬约束）
// ---------------------------------------------------------------------------

// 帧粒度 uniform
inline constexpr const char* k_scene_attribs = "SceneAttribs"; // VS：MVP
inline constexpr const char* k_light_params = "LightParams";   // PS：灯参（20 floats）

// per-draw 数据源（走甲后**仅 VS 声明**：PS 所需的 per-draw 值经 PlsPSInput 传入）
inline constexpr const char* k_draw_item = "DrawItem";

// 现代端（VK / D3D11 / D3D12）：独立纹理 + per-material 采样器
inline constexpr const char* k_base_tex = "g_base_tex";
inline constexpr const char* k_emissive_tex = "g_emissive_tex";
inline constexpr const char* k_base_sampler = "g_base_sampler";
inline constexpr const char* k_emissive_sampler = "g_emissive_sampler";

// GL 端：Texture2DArray + immutable sampler（主色 array 名为 g_tex；自发光 array 复用
// k_emissive_tex 同名，但类型为 Texture2DArray）。
inline constexpr const char* k_gl_base_tex_array = "g_tex";

// ---------------------------------------------------------------------------
// 顶点输入（硬约束）
// ---------------------------------------------------------------------------

// 语义名前缀：实际语义为 "ATTRIB0" / "ATTRIB1" / ...（跨后端硬要求）。
inline constexpr const char* k_attrib_semantic_prefix = "ATTRIB";

inline constexpr std::size_t k_modern_attribute_count = 4; // pos/uv/color/normal
inline constexpr std::size_t k_gl_attribute_count = 8;     // + slice/emissive_slice/emissive/params（F.4 收尾）
inline constexpr std::size_t k_max_layout_elements = 16;   // DG 硬编码上限（InputLayout.h:40）

// ---------------------------------------------------------------------------
// VS → PS 接口结构体（走甲：成员名为契约，语义索引各端自定）
// ---------------------------------------------------------------------------

inline constexpr const char* k_psinput_include = "pls_psinput.hlsli";       // 现代端实现
inline constexpr const char* k_psinput_gl_include = "pls_psinput_gl.hlsli"; // GL 端实现
inline constexpr const char* k_psinput_struct = "PlsPSInput";

// ---------------------------------------------------------------------------
// T1 契约轨（`pls_*()` ABI）：设计见 docs/planning/t1_contract_abi.md
// ---------------------------------------------------------------------------
// T1 与 T2 的区别：用户**不声明**资源、**不写入口**，只实现一个材质函数并调用 ABI 函数；
// 入口与资源声明由 PLS 的**包装源**（下面的 wrapper）提供，两端各一份实现头吸收差异。

// 用户源唯一 include（轨道判据）：GL 平台重定向到 GL 实现（同 k_psinput_include 的做法）。
inline constexpr const char* k_abi_include = "pls_abi.hlsli";
inline constexpr const char* k_abi_gl_include = "pls_abi_gl.hlsli";

// PLS 提供的 PS 入口（包装源）文件名，按平台分列；与内置程序（record*.hlsl）**并存但互斥使用**。
inline constexpr const char* k_abi_wrapper_modern = "pls_ps_modern.hlsl";
inline constexpr const char* k_abi_wrapper_gl = "pls_ps_gl.hlsl";

// 用户必须实现的材质函数（包装入口调用它）。T1 下这是**唯一**要求用户提供的东西。
inline constexpr const char* k_material_entry = "pls_material";

// ABI 内部成员名——**禁用项**（不是可调用符号，故不在下面的白名单里）：用户源出现即拒绝。
inline constexpr const char* k_abi_internal_slices = "pls_slices";

// T1 允许出现在用户源里的 `pls_*` 符号白名单（**只列可调用/可实现的符号**）。
// 作用：拼错一个字符（如 pls_sample_bass）在此被拦下，而不是等到编译期才发现。
inline constexpr const char* k_t1_symbols[] = {
    "pls_material",        // 用户实现（包装入口调用）
    "pls_sample_base",     // ABI 函数：主色贴图采样
    "pls_sample_emissive", // ABI 函数：自发光贴图采样
    "pls_light",           // ABI 函数：光照（两端同一模型）
};
inline constexpr std::size_t k_t1_symbol_count = sizeof(k_t1_symbols) / sizeof(k_t1_symbols[0]);

// ---------------------------------------------------------------------------
// 加载期契约校验：按 stage 的必含 / 禁含名单
// ---------------------------------------------------------------------------

// 校验用的平台（决定 PS 侧纹理名与 DrawItem 归属）。
enum class Platform
{
    modern,
    gl,
};

enum class Stage
{
    vertex,
    pixel,
};

} // namespace shader_contract
} // namespace backend
} // namespace pls
