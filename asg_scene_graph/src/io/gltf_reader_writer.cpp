// GltfReaderWriter 实现（见 include/asg/io/gltf_reader_writer.h 的长注释）。
//
// 本文件是"asg × glTF 强绑定"的**接入口**：把 `gltf.h` 的自由函数接进 `asg::read` /
// `asg::write` 的插件分发，使同一读器服务库内测试与上层应用（v6「桥出局」Phase 0）。

#include <asg/io/gltf_reader_writer.h>

#include <asg/io/logger.h>

namespace asg
{

GltfReaderWriter::~GltfReaderWriter() = default;

Result<ref_ptr<Object>> GltfReaderWriter::read(const Path& filename, ref_ptr<const IoOptions> options) const
{
    // ① 扩展名判定：不认 ⇒ NotSupported（分发层继续尝试下一个插件）。
    if (!compatible_extension(filename, options.get(), ".gltf", ".glb"))
    {
        return StatusCode::NotSupported;
    }

    // ② 命中 ⇒ 原生读器。**失败即 ParseError，不回退**：格式已识别却静默换读器会掩盖缺陷
    //    （桥的白名单已移除 .gltf/.glb ⇒ 这里失败就是真失败，必须显式暴露）。
    auto object = read_gltf(filename, read_options_);
    if (!object)
    {
        return Status(StatusCode::ParseError, "read_gltf failed: '" + filename.string() + "'");
    }
    return object;
}

bool GltfReaderWriter::write(const Object* object, const Path& filename,
                             ref_ptr<const IoOptions> options) const
{
    (void)options; // 写侧配置由本类成员携带（见头文件"写侧参数通道"注释）
    if (object == nullptr)
    {
        warn("write_gltf(plugin): 根对象为空 ⇒ 不写");
        return false;
    }
    if (!compatible_extension(filename, nullptr, ".gltf", ".glb"))
    {
        warn("write_gltf(plugin): 文件名 '{}' 不是 .gltf/.glb ⇒ 不写", filename.string());
        return false;
    }

    GltfWriteOptions options_used = write_options_;
    // 文件名是 `.glb` 而容器仍是默认 `External` ⇒ 自动改 `Binary`（否则会把 .glb 名字写成
    // glTF 文本 + 旁路 .bin，属静默错档）。显式设过容器（非 External）则尊重调用方。
    if (options_used.container == GltfContainer::External && compatible_extension(filename, nullptr, ".glb"))
    {
        options_used.container = GltfContainer::Binary;
    }

    // `write_gltf` 只读入参（不持有/不改写）⇒ 这里的 const_cast 语义安全；
    // `ref_ptr` 构造会 ref()、出作用域会 unref()，引用计数自洽。
    ref_ptr<Object> root{const_cast<Object*>(object)};
    return write_gltf(root, filename, options_used);
}

} // namespace asg
