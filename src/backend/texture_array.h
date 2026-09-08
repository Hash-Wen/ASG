#pragma once

// backend 私有组件：场景贴图打包为单个 TEX_2D_ARRAY（texture array）+ slice 映射。
//
// 职责（roadmap_v3 E.1.5 texture_array 拆分）：
//   - 收集场景全部贴图（RGBA8、无 mip），按最大宽高（2 的幂对齐）建 TEX_2D_ARRAY，
//     末层全白兜底无纹理几何；
//   - 维护 image 像素数据指针 → array 层号映射（slice_of_image / white_slice）；
//   - 录制期 resolve_slice() 提供「某 Geometry 该采第几层」；
//   - 运行期出现集合外新贴图 → 置 dirty，由 record() 触发下帧 rebuild。
//
// 与 ScenePipeline / GeometryCache 解耦：本组件只产出纹理资源与层序状态，不做
// shader 绑定（ScenePipeline::bind_texture），不打包顶点（GeometryCache）。
// slice 层号本身写入顶点数据的打包由编排器从本组件取值后传给 GeometryCache。

#include <cstdint>
#include <map>

#include "Common/interface/RefCntAutoPtr.hpp"
#include "Graphics/GraphicsEngine/interface/RenderDevice.h"
#include "Graphics/GraphicsEngine/interface/Texture.h"

namespace pls
{

class Geometry;
class View;

namespace backend
{

class TextureBank
{
public:
    // device：DG 渲染设备观察指针（生命周期归 RenderEngine）。
    explicit TextureBank(Diligent::IRenderDevice* device);
    ~TextureBank();
    TextureBank(const TextureBank&) = delete;
    TextureBank& operator=(const TextureBank&) = delete;

    // 是否需要重建（首帧 / 运行期出现新贴图）。
    bool requires_rebuild() const noexcept { return !texture_array_ready_ || images_dirty_; }

    // 重建 texture array。成功后更新 slice 映射与 white_slice；失败保持旧状态并返回 false。
    bool rebuild(View& view);

    // 解析某 Geometry 的采样层号：无贴图走白层；集合外新贴图置 dirty（下帧重建），
    // 本帧先用白层兜底。值写入顶点数据用（float）。
    float resolve_slice(Geometry& geometry);

    // 当前 array 的 SRV（供 ScenePipeline::bind_texture）。
    Diligent::ITextureView* srv() const noexcept { return texture_array_srv_; }

private:
    Diligent::IRenderDevice* device_ = nullptr;

    Diligent::RefCntAutoPtr<Diligent::ITexture> texture_array_;
    Diligent::RefCntAutoPtr<Diligent::ITextureView> texture_array_srv_;
    // image 像素数据指针 → array 层号。
    std::map<const void*, Diligent::Uint32> slice_of_image_;
    Diligent::Uint32 white_slice_ = 0;
    bool texture_array_ready_ = false;
    bool images_dirty_ = true; // 首帧或新 image 出现时为 true，record() 重建 array
};

} // namespace backend
} // namespace pls
