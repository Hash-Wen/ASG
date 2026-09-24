#pragma once

// ---------------------------------------------------------------------------
// 纹理纯数据（roadmap_v2.md C2，对齐 VSG vsg/state/Image.h）：
//   持 ref_ptr<Data> 像素数据 + format（VkFormat 数值，backend 据此建 DG
//   ITexture）。宽高由 Data 自身提供（width()/height()），不重复存成员，
//   避免两处数据不一致。
// 裁剪项（对齐 VSG 1.1.16 原版）：Vulkan 资源字段（_implementation/vk()/
//   compile()/usage()/layout() 等）一律不持有，纹理资源在 backend 域按需
//   创建；构造函数不做 RGB→RGBA remap（Vulkan 限制由 backend 消费时处理）。
// 详见 docs/reference/vsg_migration/04_state_mapping.md。
// ---------------------------------------------------------------------------

#include <asg/core/asset.h>
#include <asg/core/copy_op.h>
#include <asg/core/data.h>

#include <cstdint>

namespace asg
{

// 基类为 `Asset`（D93）：贴图是 glTF 实体（`images[]`/`textures[]`，有自己的 `extras`）。
class ASG_API Image : public Inherit<Asset, Image>
{
public:
    ref_ptr<Data> data;  // 像素数据（CPU 侧）
    uint32_t format = 0; // 纹理格式（VkFormat 数值，0 = 未定义）

    // 构造：format 从 data 的 properties.format 继承（对齐 VSG 构造函数）。
    Image(ref_ptr<Data> in_data = {});

    // 拷贝构造（配合 CopyOp 克隆体系）。
    Image(const Image& rhs, const CopyOp& copyop = {});

    ref_ptr<Object> clone(const CopyOp& copyop = {}) const override;
    const char* class_name() const noexcept override;
    void read(Input& input) override;
    void write(Output& output) const override;
    int compare(const Object& rhs) const override;

    // 便捷：纹理尺寸（转发 Data，无数据时为 0）。
    uint32_t width() const noexcept { return data ? data->width() : 0; }
    uint32_t height() const noexcept { return data ? data->height() : 0; }

protected:
    ~Image() override;
};

} // namespace asg
