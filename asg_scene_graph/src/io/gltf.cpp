#include "gltf_builder_internal.h"

// 写入口（公开面只有这一个：`gltf.h` 的 `write_gltf`）。
// 具体写出按职责分在 `gltf_builder_{core,assets,scene,anim}.cpp`（类声明见 `gltf_builder_internal.h`）。

namespace asg
{
using namespace io_detail; // 本 TU 内使用 `Builder` 与文件级辅助

bool write_gltf(const ref_ptr<Object>& root, const Path& filename, const GltfWriteOptions& options)
{
    const bool binary = options.container == GltfContainer::Binary;
    const bool embedded = options.container == GltfContainer::Embedded;
    if (!binary && !embedded && options.container != GltfContainer::External)
    {
        // `Packaged` 仍缺：需要 2.1 的 `files` 虚拟文件系统 + External Assets 机制（TF13 未决）
        warn("write_gltf: 容器 '{}' 尚未实现（当前支持 External / Embedded / Binary）",
             container_name(options.container));
        return false;
    }
    // ⚠️ 2026-09-28（C19）：**不再拒绝 `{Native, Binary}`** —— 原守卫的前提"2.1 的 `.glb` = GLB v3"
    // 是错的 ✗：GLB 头的版本号只表示【容器版本】，与 `asset.version`（JSON 版本）**无关**
    //（`docs/planning/gltf_export_modes.md` 文首的规范核对原文 ⭐）⇒「**GLB v2 容器 + 2.1 JSON**」
    // 合法 ⇒ 直接复用已验证的 v2 码路即可（零新容器代码）。
    // `GlbVersion::V3`（64 位容器）仍显式拒绝：只在 >4 GiB 才需要，且规范 GLB 章**至今未核** ✗。
    if (binary && options.glb_version == GlbVersion::V3)
    {
        warn("write_gltf: GLB v3（64 位容器）未实现（请用 Auto / V2）");
        return false;
    }

    // `.bin` = 同目录同名、仅换扩展名（`External` 姿态）；JSON 里的 `uri` 用**相对文件名**
    //（只留文件名部分、**保留**扩展名 —— `simple_filename` 会连扩展名一起去掉，故补回）。
    // Embedded：`uri` 由 Builder 写成 **Data URI** ⇒ 这里留空、且**不产旁路 `.bin`**。
    // Binary（GLB）：`uri` **留空** ⇒ Builder 不写该键 ⇒ 载荷进 BIN chunk。
    const Path bin_path = remove_extension(filename) + Path(".bin");
    std::string bin_uri;
    if (!binary && !embedded)
    {
        bin_uri = (simple_filename(bin_path) + file_extension(bin_path)).string();
    }

    // External 容器的贴图落盘前缀（与 `.bin` 完全同法：`<dir>/<name>_tex` + `<n>.png`）：
    //   `texture_base_` = 带目录的完整前缀（落盘用）；`texture_uri_prefix_` = 只留文件名的部分
    //   （JSON 里的相对 `uri` 用）—— 两者同源，故不会指纹到不同目录。
    const Path texture_base = remove_extension(filename) + Path("_tex");
    const std::string texture_uri_prefix = simple_filename(texture_base).string();

    Builder builder(options, bin_uri, generator_for(options), embedded, texture_base, texture_uri_prefix);
    if (!builder.build(root))
    {
        return false;
    }

    const std::string text = builder.json();
    if (binary)
    {
        // 单文件：头 + JSON chunk + BIN chunk 一次写盘（不再产任何旁路 `.bin`）
        const std::vector<std::uint8_t> glb = pack_glb(text, builder.bin());
        return write_file(filename, glb.data(), glb.size());
    }

    if (!write_file(filename, text.data(), text.size()))
    {
        return false;
    }
    if (embedded)
    {
        // 载荷已 base64 内联进 JSON ⇒ **不产旁路 `.bin`**（单文件自足正是 Embedded 的意义）
        return true;
    }
    const auto& bin = builder.bin();
    if (!bin.empty() && !write_file(bin_path, bin.data(), bin.size()))
    {
        return false;
    }
    return true;
}

} // namespace asg