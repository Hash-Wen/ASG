// shader 文本加载实现（见 shader_loader.h）。原为 scene_pipeline.cpp 的匿名 namespace
// 实现，v4 F.2 起被 ScenePipeline（GL 变体）与 ModernPipeline（现代变体）共用而提出。
//
// v4 F.4 起新增 include 展开 + 契约校验（load_shader）：
//   - include 由 asg 自行展开，四端输入逐字一致，且展开时机可用于契约校验；
//   - 契约真源在 shader_contract.h（C++ 绑定与校验器共用，避免字符串散落漂移）。

#include "shader_loader.h"

#include <asg/io/file_system.h>
#include <asg/io/path.h>
#include <asg/io/shader_path.h> // v7 C21：shader 根目录（显式 API，替代 ASG_SHADER_PATH）

#include <cctype>
#include <cstddef>
#include <cstdio>
#include <cstring>
#include <string>
#include <unordered_set>
#include <vector>

namespace asg
{
namespace backend
{

namespace
{

// 按**完整路径**读取文本（不做搜索路径解析）。include 展开内部用它，避免对已解析出的
// 完整路径再走一遍 resolve_shader_file（那会把 "shaders/user/x.hlsli" 拼成
// "shaders/shaders/user/x.hlsli"）。
std::string read_text_file(const asg::Path& full)
{
    FILE* f = asg::fopen(full, "rb");
    if (f == nullptr)
    {
        return {};
    }
    std::string text;
    if (std::fseek(f, 0, SEEK_END) == 0)
    {
        const long size = std::ftell(f);
        std::fseek(f, 0, SEEK_SET);
        if (size > 0)
        {
            text.resize(static_cast<size_t>(size));
            const size_t got = std::fread(text.data(), 1, static_cast<size_t>(size), f);
            text.resize(got);
        }
    }
    std::fclose(f);
    return text;
}

// 剥离注释（`//` 与 `/* */`），供契约校验使用——避免注释里出现契约符号造成误判。
std::string strip_comments(const std::string& text)
{
    std::string out;
    out.reserve(text.size());
    bool in_line = false;
    bool in_block = false;
    for (std::size_t i = 0; i < text.size(); ++i)
    {
        const char c = text[i];
        const char next = (i + 1 < text.size()) ? text[i + 1] : '\0';
        if (in_line)
        {
            if (c == '\n')
            {
                in_line = false;
                out.push_back(c);
            }
            continue;
        }
        if (in_block)
        {
            if (c == '*' && next == '/')
            {
                in_block = false;
                ++i;
            }
            else if (c == '\n')
            {
                out.push_back(c); // 保留换行，便于错误定位
            }
            continue;
        }
        if (c == '/' && next == '/')
        {
            in_line = true;
            ++i;
            continue;
        }
        if (c == '/' && next == '*')
        {
            in_block = true;
            ++i;
            continue;
        }
        out.push_back(c);
    }
    return out;
}

// 定位形如 `#pragma vertex NAME` / `#pragma fragment NAME` 的行（P1 单文件双入口）。
// 命中时返回该行的 [line_start, line_end) 与入口名；keyword 需自带 `#pragma ` 前缀。
bool find_entry_pragma(const std::string& text, const char* keyword, std::size_t& line_start,
                       std::size_t& line_end, std::string& name)
{
    const std::size_t keyword_len = std::strlen(keyword);
    std::size_t pos = 0;
    while (pos < text.size())
    {
        std::size_t eol = text.find('\n', pos);
        const bool has_newline = (eol != std::string::npos);
        if (!has_newline)
        {
            eol = text.size();
        }
        const std::string line = text.substr(pos, eol - pos);
        const std::size_t first = line.find_first_not_of(" \t");
        if (first != std::string::npos && line.compare(first, keyword_len, keyword) == 0)
        {
            std::size_t i = first + keyword_len;
            while (i < line.size() && (line[i] == ' ' || line[i] == '\t'))
            {
                ++i;
            }
            const std::size_t name_begin = i;
            while (i < line.size() &&
                   (std::isalnum(static_cast<unsigned char>(line[i])) != 0 || line[i] == '_'))
            {
                ++i;
            }
            if (i > name_begin)
            {
                name = line.substr(name_begin, i - name_begin);
                line_start = pos;
                line_end = has_newline ? eol + 1 : text.size();
                return true;
            }
        }
        pos = has_newline ? eol + 1 : text.size();
    }
    return false;
}

// 契约结构体头：GL 平台重定向到 GL 实现（成员名相同、语义索引不同，见契约文档 §4.3）。
// T1 的 ABI 头同法重定向（用户在两端写同一个 `#include "asg_abi.hlsli"`）。
std::string redirect_include(const std::string& name, shader_contract::Platform platform)
{
    if (platform == shader_contract::Platform::gl)
    {
        if (name == shader_contract::k_psinput_include)
        {
            return shader_contract::k_psinput_gl_include;
        }
        if (name == shader_contract::k_abi_include)
        {
            return shader_contract::k_abi_gl_include;
        }
    }
    return name;
}

// 解析 include：**优先相对 includer 所在目录**（支持用户把 shader 放子目录并 include
// 同级文件），失败再回退 shaders/ 搜索路径（见 resolve_shader_file）。
asg::Path resolve_include(const asg::Path& base_dir, const asg::Path& include_name)
{
    if (!base_dir.empty())
    {
        const asg::Path candidate = base_dir / include_name;
        if (asg::file_exists(candidate))
        {
            return candidate;
        }
    }
    return resolve_shader_file(include_name);
}

bool expand_file(const asg::Path& file_name, const asg::Path& base_dir, shader_contract::Platform platform,
                 std::unordered_set<std::string>& open_set, std::string& out, std::string& error);

// 逐行展开 `#include "..."`（只认双引号形式）。展开后的源不再残留 include 指令，
// 因此交给 DG 的始终是自包含文本（DG 不参与 include 解析）。
// base_dir = 本文件所在目录，作为其 include 的解析基准（空 = 顶层，走 shaders/ 搜索路径）。
bool expand_text(const std::string& text, const asg::Path& base_dir, shader_contract::Platform platform,
                 std::unordered_set<std::string>& open_set, std::string& out, std::string& error)
{
    std::size_t pos = 0;
    while (pos < text.size())
    {
        std::size_t eol = text.find('\n', pos);
        const bool has_newline = (eol != std::string::npos);
        if (!has_newline)
        {
            eol = text.size();
        }
        const std::string line = text.substr(pos, eol - pos);
        pos = has_newline ? eol + 1 : text.size();

        const std::size_t first = line.find_first_not_of(" \t");
        const std::string trimmed = (first == std::string::npos) ? std::string{} : line.substr(first);
        if (trimmed.rfind("#include", 0) == 0)
        {
            const std::size_t q1 = trimmed.find('"');
            const std::size_t q2 = (q1 == std::string::npos) ? std::string::npos : trimmed.find('"', q1 + 1);
            if (q1 != std::string::npos && q2 != std::string::npos && q2 > q1 + 1)
            {
                const std::string include_name = trimmed.substr(q1 + 1, q2 - q1 - 1);
                if (!expand_file(asg::Path(redirect_include(include_name, platform)), base_dir, platform,
                                 open_set, out, error))
                {
                    return false;
                }
                out.push_back('\n');
                continue;
            }
        }
        out += line;
        out.push_back('\n');
    }
    return true;
}

bool expand_file(const asg::Path& file_name, const asg::Path& base_dir, shader_contract::Platform platform,
                 std::unordered_set<std::string>& open_set, std::string& out, std::string& error)
{
    // 顶层（base_dir 空）走 shaders/ 搜索路径；被 include 的文件优先相对 includer 目录。
    const asg::Path full = resolve_include(base_dir, file_name);
    const std::string key = full.string();
    if (!open_set.insert(key).second)
    {
        error = "检测到循环 include: " + key;
        return false;
    }
    const std::string text = read_text_file(full);
    if (text.empty())
    {
        error = "无法读取 shader 文件（检查 shader_root / exe 目录 / cwd）: " + key;
        open_set.erase(key);
        return false;
    }
    // 本文件所在目录作为其 include 的基准（子目录组织下可 include 同级文件）。
    const bool ok = expand_text(text, asg::file_path(full), platform, open_set, out, error);
    open_set.erase(key);
    return ok;
}

// 契约校验：按 (platform, stage) 检查必含 / 禁含的资源名。
// 规则与理由见 docs/reference/shader_contract.md §2；名字真源见 shader_contract.h。
// abi_surface：true = 校验对象是 **T1 的"用户源 + ABI 头 + 包装源"拼装结果**（asg 侧自检）→
//   必含名单额外要求 ABI 契约资源（如 MR 贴图）；false = 校验**用户自写的 T2 源**，此时不宜
//   强制要求用户声明他根本没用的 ABI 资源（否则新增一张内置材质贴图就会拒绝既有 T2 源）。
std::string validate_contract(const std::string& source, shader_contract::Platform platform,
                              shader_contract::Stage stage, bool abi_surface = false)
{
    using shader_contract::Platform;
    using shader_contract::Stage;

    std::vector<const char*> required;
    std::vector<const char*> forbidden;

    // v5 G3：**天空盒背景**自成一档（它不是材质着色，两端同一份源、契约相同）：
    //   VS：`SkyParams`（逆 VP，仅此处用）    PS：环境源图 + 采样器
    // 两阶段都**禁** `DrawItem` —— 天空盒是帧粒度的一遍，不碰 per-draw 数据。
    // 单列此档的理由：否则会拿材质那套 required 名单去要求天空盒 PS，必然校验失败。
    if (stage == shader_contract::Stage::sky_vertex || stage == shader_contract::Stage::sky_pixel)
    {
        forbidden = {shader_contract::k_draw_item};
        if (stage == shader_contract::Stage::sky_vertex)
        {
            required = {shader_contract::k_sky_params};
        }
        else
        {
            required = {shader_contract::k_sky_tex, shader_contract::k_sky_sampler};
        }
    }
    else if (stage == Stage::compute)
    {
        // v7 `V7.1`：compute **只要求输出 UAV**（`g_out`）；禁含**材质面**（它不是材质着色，
        // 没有 `AsgPSInput` / `DrawItem` / 贴图采样器）—— 与 sky 档同理，单列免得被材质名单误伤。
        required = {shader_contract::k_compute_out};
        forbidden = {shader_contract::k_draw_item,     shader_contract::k_scene_attribs,
                     shader_contract::k_light_params,  shader_contract::k_base_tex,
                     shader_contract::k_emissive_tex,  shader_contract::k_gl_base_tex_array,
                     shader_contract::k_base_sampler,  shader_contract::k_emissive_sampler};
    }
    else if (stage == Stage::ibl_bake_vertex || stage == Stage::ibl_bake_pixel)
    {
        // v8（2026-11-08）：**IBL 烘焙**（自研，替代 DiligentFX 的 3 个预计算 PS）。
        // 与 sky / compute 同理单列一档 —— 它不是材质着色，拿材质 required 名单去要求必然失败。
        //   VS：全屏三角形由 `SV_VertexID` 生成 ⇒ **零资源**；
        //   PS：`IblBakeParams` 必含；环境源图**不进 required**（BRDF LUT 不需要它）。
        forbidden = {shader_contract::k_draw_item, shader_contract::k_scene_attribs};
        if (stage == Stage::ibl_bake_vertex)
        {
            required = {};
        }
        else
        {
            required = {shader_contract::k_ibl_bake_params};
        }
    }
    else if (platform == Platform::modern)
    {
        if (stage == Stage::vertex)
        {
            required = {shader_contract::k_scene_attribs, shader_contract::k_draw_item};
        }
        else
        {
            required = {shader_contract::k_light_params, shader_contract::k_base_tex,
                        shader_contract::k_emissive_tex, shader_contract::k_base_sampler,
                        shader_contract::k_emissive_sampler};
            if (abi_surface)
            {
                // T1 自检：ABI 头必须声明 MR 贴图（asg_sample_mr 的采样源）与多光源数组
                // （asg_pbr 的灯来源）。
                required.push_back(shader_contract::k_mr_tex);
                required.push_back(shader_contract::k_mr_sampler);
                required.push_back(shader_contract::k_light_array);
                // v5 G3：IBL 三张图 + 三个采样器（asg_pbr 的环境项来源）。同 MR 的处理——
                // **只加在 abi_surface 分支**：T2 用户源根本不用它们，强制要求会拒绝既有 T2 源
                //（这正是 D86 立下的口径）。
                required.push_back(shader_contract::k_ibl_irradiance);
                required.push_back(shader_contract::k_ibl_prefiltered);
                required.push_back(shader_contract::k_ibl_brdf);
                required.push_back(shader_contract::k_ibl_irradiance_sampler);
                required.push_back(shader_contract::k_ibl_prefiltered_sampler);
                required.push_back(shader_contract::k_ibl_brdf_sampler);
            }
            // 走甲（§4.2）：PS 所需的 per-draw 值经 AsgPSInput 传入，PS 不得再声明 DrawItem。
            forbidden = {shader_contract::k_draw_item};
        }
    }
    else
    {
        // GL 端：v7 `M6-b` 起 VS 使用 `DrawItem`；PS 仍禁止（走甲）。
        if (stage == Stage::vertex)
        {
            required = {shader_contract::k_scene_attribs, shader_contract::k_draw_item};
        }
        else
        {
            forbidden = {shader_contract::k_draw_item};
            required = {shader_contract::k_light_params, shader_contract::k_gl_base_tex_array,
                        shader_contract::k_emissive_tex};
            if (abi_surface)
            {
                // T1 自检：同现代端——ABI 头须声明 MR array（采样器由 DG 按纹理名自动关联）
                // 与多光源数组。
                required.push_back(shader_contract::k_mr_tex);
                required.push_back(shader_contract::k_light_array);
                // v5 G3：IBL 三张图（GL 端采样器由 DG 按 `<纹理名>_sampler` 自动关联，
                // 故此处只要求纹理名——与 k_mr_tex 的口径一致）。
                required.push_back(shader_contract::k_ibl_irradiance);
                required.push_back(shader_contract::k_ibl_prefiltered);
                required.push_back(shader_contract::k_ibl_brdf);
            }
        }
    }

    for (const char* name : required)
    {
        if (source.find(name) == std::string::npos)
        {
            return std::string("缺少契约资源名 \"") + name + "\"";
        }
    }
    for (const char* name : forbidden)
    {
        if (source.find(name) != std::string::npos)
        {
            return std::string("出现禁用符号 \"") + name + "\"";
        }
    }
    return {};
}

// ---------------------------------------------------------------------------
// T1 契约轨（`asg_*()` ABI）的加载与校验
// 口径见 docs/planning/t1_contract_abi.md §5：**按「展开前用户源 / 展开后包装源」分工**
// （展开后 ABI 头的内容会混入，无法区分"用户写的"与"ABI 提供的"，故禁用项必须在展开前查）。
// ---------------------------------------------------------------------------

// 去掉 `#include "..."` 指令行：include 名里含 `asg_abi` 等，若参与 `asg_*` 白名单扫描会被误判。
std::string strip_include_directives(const std::string& text)
{
    std::string out;
    out.reserve(text.size());
    std::size_t pos = 0;
    while (pos < text.size())
    {
        std::size_t eol = text.find('\n', pos);
        const bool has_newline = (eol != std::string::npos);
        if (!has_newline)
        {
            eol = text.size();
        }
        const std::string line = text.substr(pos, eol - pos);
        const std::size_t first = line.find_first_not_of(" \t");
        const std::string trimmed = (first == std::string::npos) ? std::string{} : line.substr(first);
        if (trimmed.rfind("#include", 0) != 0)
        {
            out += line;
            out.push_back('\n');
        }
        pos = has_newline ? eol + 1 : text.size();
    }
    return out;
}

// T1 用户源校验（**输入必须是 include 展开前、且已剥离注释与 include 行的文本**）：
//   ① 必须实现 `asg_material`（T1 下唯一要求用户提供的东西）；
//   ② 不得出现 §2.1 原始资源名 + `SceneAttribs` + ABI 内部成员名（两端名字取并集）；
//   ③ 出现的一切 `asg_*` 符号必须在函数白名单内（拼错即拦下，而非等到编译期）。
std::string validate_t1_user_source(const std::string& scan_text)
{
    using namespace shader_contract;

    if (scan_text.find(k_material_entry) == std::string::npos)
    {
        return std::string("T1 用户源必须实现 ") + k_material_entry + "()";
    }

    const char* forbidden[] = {k_scene_attribs,      k_light_params, k_draw_item,
                               k_base_tex,           k_emissive_tex, k_base_sampler,
                               k_emissive_sampler,   k_gl_base_tex_array, k_abi_internal_slices};
    for (const char* name : forbidden)
    {
        if (scan_text.find(name) != std::string::npos)
        {
            return std::string("T1 用户源不得声明/引用 \"") + name + "\"（由 asg 包装源提供）";
        }
    }

    // ⚠️ 前缀必须与 shader_contract.h 的白名单同源（`asg_`）。C10 改名时这一处**漏改**（仍是旧前缀 ✗）：
    //    扫描器永远匹配不到 ⇒「拼错的 ABI 符号」不再被拦 ⇒ 只能等 DG 编译期报错，而
    //    scene_diff 期望的是**加载期 rejected** ⇒ `gpu_neg_typo` 假红（实测 2026-09-28，30/31）✗。
    const std::string prefix = "asg_";
    std::size_t pos = scan_text.find(prefix);
    while (pos != std::string::npos)
    {
        std::size_t end = pos + prefix.size();
        while (end < scan_text.size() &&
               (std::isalnum(static_cast<unsigned char>(scan_text[end])) != 0 || scan_text[end] == '_'))
        {
            ++end;
        }
        const std::string symbol = scan_text.substr(pos, end - pos);
        bool allowed = false;
        for (std::size_t i = 0; i < k_t1_symbol_count; ++i)
        {
            if (symbol == k_t1_symbols[i])
            {
                allowed = true;
                break;
            }
        }
        if (!allowed)
        {
            return "未知的 ABI 符号 \"" + symbol + "\"（T1 只允许 " + k_material_entry + " / " +
                   k_t1_symbols[1] + " / " + k_t1_symbols[2] + " / " + k_t1_symbols[3] + "）";
        }
        pos = scan_text.find(prefix, end);
    }
    return {};
}

} // namespace

asg::Path resolve_shader_file(const asg::Path& file_name)
{
    // v7 `C21`：显式 API 优先（原 `ASG_SHADER_PATH` 环境变量已删除）。
    // `set_shader_root()` 传的是**shaders 目录本身**（直接含 .hlsl），故不再拼 `shaders/`。
    if (const auto base = asg::shader_root(); !base.empty())
    {
        const asg::Path candidate = asg::Path(base) / file_name;
        if (asg::file_exists(candidate))
        {
            return candidate;
        }
    }
    if (!asg::executable_file_path().empty())
    {
        const asg::Path candidate = asg::file_path(asg::executable_file_path()) / "shaders" / file_name;
        if (asg::file_exists(candidate))
        {
            return candidate;
        }
    }
    return asg::Path("shaders") / file_name;
}

std::string load_shader_text(const asg::Path& file_name)
{
    return read_text_file(resolve_shader_file(file_name));
}

ShaderLoadResult load_shader(const asg::Path& file_name, shader_contract::Platform platform,
                             shader_contract::Stage stage)
{
    ShaderLoadResult result;

    std::unordered_set<std::string> open_set;
    std::string expanded;
    std::string error;
    if (!expand_file(file_name, asg::Path{}, platform, open_set, expanded, error))
    {
        result.error = error;
        return result;
    }

    error = validate_contract(strip_comments(expanded), platform, stage);
    if (!error.empty())
    {
        result.error = file_name.string() + ": " + error;
        return result;
    }

    result.source = std::move(expanded);
    result.ok = true;
    return result;
}

ShaderLoadResult load_compute_shader(const asg::Path& file_name, shader_contract::Platform platform)
{
    ShaderLoadResult result;

    std::unordered_set<std::string> open_set;
    std::string expanded;
    std::string error;
    if (!expand_file(file_name, asg::Path{}, platform, open_set, expanded, error))
    {
        result.error = error;
        return result;
    }

    error = validate_contract(strip_comments(expanded), platform, shader_contract::Stage::compute);
    if (!error.empty())
    {
        result.error = file_name.string() + ": " + error;
        return result;
    }

    result.source = std::move(expanded);
    result.ok = true;
    return result;
}

ShaderProgramResult load_shader_program(const asg::Path& file_name, shader_contract::Platform platform,
                                        bool cull_backface)
{
    ShaderProgramResult result;
    std::string error;

    // 轨道判据（T1）：**用户源原文**（include 展开前）是否 include 了 ABI 头。
    // 必须在展开前判定——展开后 ABI 头的内容会混入文本，届时无法区分"用户写的"与"ABI 提供的"。
    const asg::Path resolved = resolve_shader_file(file_name);
    const std::string raw_user = read_text_file(resolved);
    if (raw_user.empty())
    {
        result.error = "无法读取 shader 文件（检查 shader_root / exe 目录 / cwd）: " + resolved.string();
        return result;
    }
    if (raw_user.find(std::string("#include \"") + shader_contract::k_abi_include + "\"") != std::string::npos)
    {
        result.is_t1 = true;

        // ① 用户源校验：展开前原文（剥注释与 include 行）——禁用项在此拦截（见 t1_contract_abi.md §5）
        error = validate_t1_user_source(strip_include_directives(strip_comments(raw_user)));
        if (!error.empty())
        {
            result.error = file_name.string() + ": " + error;
            return result;
        }

        // ② 展开用户源（平台重定向在此把 asg_abi.hlsli 换成 GL 实现）
        std::unordered_set<std::string> user_open;
        std::string user_expanded;
        if (!expand_text(raw_user, asg::file_path(resolved), platform, user_open, user_expanded, error))
        {
            result.error = error;
            return result;
        }

        // ③ 装载 + 展开 asg 包装源（PS 入口），并做 **asg 侧自检**（它是 asg 自己的文件，不约束用户）
        // GL **单面材质**取剔除变体（`asg_ps_gl_cull.hlsl`）；现代端无此分叉（管线状态就够）。
        const char* wrapper_name =
            (platform == shader_contract::Platform::gl)
                ? (cull_backface ? shader_contract::k_abi_wrapper_gl_cull
                                 : shader_contract::k_abi_wrapper_gl)
                : shader_contract::k_abi_wrapper_modern;
        std::unordered_set<std::string> wrapper_open;
        std::string wrapper_expanded;
        if (!expand_file(asg::Path(wrapper_name), asg::Path{}, platform, wrapper_open, wrapper_expanded, error))
        {
            result.error = error;
            return result;
        }
        // ④ 拼接：**用户源（含其 include 展开）在前、包装入口在后**（入口调用 asg_material）。
        //    再对**拼装结果**做 asg 侧自检：契约资源齐备（required）+ PS 侧禁用符号（forbidden）。
        //    注意 required 的检查对象就是"包装源 + ABI 头的展开结果"（用户侧不提供这些名字）。
        const std::string combined = user_expanded + "\n" + wrapper_expanded;
        error = validate_contract(strip_comments(combined), platform, shader_contract::Stage::pixel,
                                  /*abi_surface=*/true);
        if (!error.empty())
        {
            result.error = std::string("T1 拼装后自检失败（用户源 + ABI 头 + ") + wrapper_name + "）: " + error;
            return result;
        }

        result.pixel_source = combined;
        result.pixel_entry = "main";
        result.has_fragment = true;
        result.has_vertex = false; // VS 复用内置（现代：record.hlsl 的 VS 区；GL：record_vs_gl.hlsl）
        result.ok = true;
        return result;
    }

    std::unordered_set<std::string> open_set;
    std::string expanded;
    if (!expand_file(file_name, asg::Path{}, platform, open_set, expanded, error))
    {
        result.error = error;
        return result;
    }

    std::size_t vs_start = 0;
    std::size_t vs_end = 0;
    std::size_t ps_start = 0;
    std::size_t ps_end = 0;
    std::string vs_entry;
    std::string ps_entry;
    result.has_vertex = find_entry_pragma(expanded, "#pragma vertex", vs_start, vs_end, vs_entry);
    result.has_fragment = find_entry_pragma(expanded, "#pragma fragment", ps_start, ps_end, ps_entry);
    if (result.has_vertex && !result.has_fragment)
    {
        // 只给了 `#pragma vertex`：asg 的材质必须有像素阶段，无法构成着色程序
        //（无任何 pragma 的文件是合法的 T2a 最简写法，不在此列）。
        result.error = file_name.string() +
                       ": 缺少像素阶段——请写 `#pragma fragment <name>`，或整文件作为 PS"
                       "（仅写 `#pragma vertex` 无法构成着色程序）";
        return result;
    }
    if (result.has_vertex && vs_start >= ps_start)
    {
        result.error = file_name.string() + ": `#pragma vertex` 必须写在 `#pragma fragment` 之前";
        return result;
    }

    // 三种形态（见头文件注释）；pragma 行本身不下发（DG 对其无意义，避免无谓告警）。
    if (result.has_vertex)
    {
        // T2b：公共区（pragma 之前）+ VS 段 + PS 段。
        const std::string common = expanded.substr(0, vs_start);
        result.vertex_source = common + expanded.substr(vs_end, ps_start - vs_end);
        result.pixel_source = common + expanded.substr(ps_end);
        result.vertex_entry = vs_entry;
        result.pixel_entry = ps_entry;
    }
    else if (result.has_fragment)
    {
        // T2a（显式）：只有 `#pragma fragment` → 公共区 + PS 段。
        result.pixel_source = expanded.substr(0, ps_start) + expanded.substr(ps_end);
        result.pixel_entry = ps_entry;
    }
    else
    {
        // T2a（最简，如 user/example_ps.hlsl）：无任何入口 pragma → 整文件即 PS 源，
        // 由调用方复用内置 VS（VS 由 asg 固定提供）。
        result.pixel_source = expanded;
    }

    // 校验：有 VS 就按 VS 规则校验 VS 源；PS 源一律按 PS 规则校验（同一套规则，见 validate_contract）。
    if (result.has_vertex)
    {
        error = validate_contract(strip_comments(result.vertex_source), platform, shader_contract::Stage::vertex);
    }
    if (error.empty())
    {
        error = validate_contract(strip_comments(result.pixel_source), platform, shader_contract::Stage::pixel);
    }
    if (!error.empty())
    {
        result.error = file_name.string() + ": " + error;
        return result;
    }

    result.ok = true;
    return result;
}

} // namespace backend
} // namespace asg
