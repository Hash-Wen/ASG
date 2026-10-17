#pragma once

// ---------------------------------------------------------------------------
// GltfReaderWriter —— **glTF 原生读写插件**（asg × glTF 强绑定；v6「桥出局」Phase 0）
//
// 与 `read_gltf` / `write_gltf` 自由函数的关系（**这是本类存在的唯一理由**）：
//   自由函数**不经过** `asg::read` / `asg::write` 的插件分发（`gltf.h:75-77` 明写"不是
//   `Object::read/write` 的通道"）⇒ 在此之前，**库内测试走原生读器、上层应用（viewer 等）
//   走桥**，同一份 glTF 有两条语义不同的读路径（历史叠加，非设计）。本类把原生读器
//   接进分发层 ⇒ **同一个读器**服务测试与应用，"测试绿但 viewer 不显示"的路径分裂消失。
//
// 契约（与桥 `AssimpReaderWriter` 同款，见 `io/reader_writer.h:47-54`）：
//   - 扩展名不是 `.gltf` / `.glb` ⇒ `NotSupported`（分发层据此**继续尝试下一个插件**，
//     如桥的非 glTF 格式 obj/fbx/…）；
//   - 识别格式但解析失败 ⇒ `ParseError`（**透传**给调用方，**不回退**给其它插件 ——
//     格式已识别却静默换读器会掩盖缺陷）。
//
// ⚠️ **参数通道**（对抗审查 HIGH-002 的闭合口径 A）：`ReaderWriter::read/write`
//    只带 `asg::IoOptions`（io 运行配置），而 glTF 的读写配置是独立结构
//    （`GltfWriteOptions` / `GltfReadOptions`）⇒ 由**本类成员**携带
//    （`set_write_options` / `set_read_options`）。插件实例由调用方持有
//    （`IoOptions::add` 存 `ref_ptr`）⇒ 不需要改 `ReaderWriter` 公共契约。
// ---------------------------------------------------------------------------

#include <asg/io/gltf.h>
#include <asg/io/io_options.h>
#include <asg/io/reader_writer.h>

namespace asg
{

class ASG_API GltfReaderWriter : public ReaderWriter
{
public:
    // 工厂：侵入式引用计数的受控构造点。
    static ref_ptr<GltfReaderWriter> create() { return ref_ptr<GltfReaderWriter>{new GltfReaderWriter()}; }

    // 写侧配置（默认 `{Compat, External}`，与 `GltfWriteOptions` 的成员默认值一致）。
    void set_write_options(const GltfWriteOptions& options) { write_options_ = options; }
    const GltfWriteOptions& write_options() const noexcept { return write_options_; }

    // 读侧配置（默认 = `GltfReadOptions{}` = 不补任何数据；同"写侧参数通道"口径）。
    void set_read_options(const GltfReadOptions& options) { read_options_ = options; }
    const GltfReadOptions& read_options() const noexcept { return read_options_; }

    // 读：`.gltf` / `.glb` → `read_gltf`。扩展名不符 ⇒ NotSupported；解析失败 ⇒ ParseError。
    Result<ref_ptr<Object>> read(const Path& filename, ref_ptr<const IoOptions> options) const override;

    // 写：`write_gltf`。文件名 `.glb` 且容器仍是默认 `External` 时**自动改用 `Binary`**
    //（否则会把 `.glb` 名字写成 glTF 文本 + 旁路 `.bin`，属静默错档）。
    bool write(const Object* object, const Path& filename, ref_ptr<const IoOptions> options) const override;

protected:
    ~GltfReaderWriter() override;

private:
    GltfWriteOptions write_options_{};
    GltfReadOptions read_options_{};
};

} // namespace asg
