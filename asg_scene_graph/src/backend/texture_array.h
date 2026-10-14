#pragma once

// backend 私有组件：场景贴图打包为 Texture2DArray + slice 映射（GL 兼容路径专用）。
//
// v4 F.2b 起维护**两个** array：主色（base_color）与自发光（emissive）；v5 G2 收尾加**第三个**
// MR（metallicRoughness）；v6 批次 3 步 1 加**第四个** occlusion（遮蔽）；步 2 加**第五个**
// normal（法线）。GL 后端不按 draw 重放绑定，故所有贴图打包进 array、用顶点 slice 选择，单 SRB
// 零切换；现代端不走本组件（用 TextureCache 的独立纹理 + per-material SRB）。
//
// ⚠️ 五个 array 的**像素格式分两类**：base/emissive 是颜色 → `RGBA8_UNORM_SRGB`；
//    MR（roughness/metallic）、occlusion（R 通道遮蔽因子）与 normal（切线空间扰动法线）是**数据**
//    → `RGBA8_UNORM`（按 sRGB 采会误解码 → 取值错误；法线贴图必须线性，不能解码成 sRGB）。
//
// 职责：
//   - 收集场景贴图（RGBA8、无 mip），按最大宽高（2 的幂对齐）建 TEX_2D_ARRAY，末层全白兜底；
//   - 维护 image 像素数据指针 → array 层号映射（resolve_base_slice / resolve_emissive_slice /
//     resolve_mr_slice / resolve_occlusion_slice / resolve_normal_slice）；
//   - 运行期出现集合外新贴图 → 置 dirty，由 record() 触发下帧 rebuild。
//
// 与 ScenePipeline / GeometryCache 解耦：本组件只产出纹理资源与层序状态，不做 shader 绑定、
// 不打包顶点。slice 层号写入顶点数据的打包由编排器取值后传给 GeometryCache。

#include <cstdint>
#include <map>
#include <vector>

#include <asg/core/ref_ptr.h>

#include "Common/interface/RefCntAutoPtr.hpp"
#include "Graphics/GraphicsEngine/interface/RenderDevice.h"
#include "Graphics/GraphicsEngine/interface/Texture.h"
#include "Graphics/GraphicsEngine/interface/TextureView.h"

namespace asg
{

class Data;
class Geometry;
class Image;
class View;

namespace backend
{

class PrepPool; // v6 V6.3 M3a：CPU 准备的并行派发件（定义见 prep_pool.h）

class TextureBank
{
public:
    // device：DG 渲染设备观察指针（生命周期归 RenderEngine）。
    // prep_pool（v6 V6.3 M3a）：准备工作的并行派发件**观察指针**（生命周期归 RenderEngine）；
    // nullptr ⇒ 全程串行（与 M3a 之前**逐位等价**）。本组件只用它摊 resize / mip 两段纯数据。
    explicit TextureBank(Diligent::IRenderDevice* device, PrepPool* prep_pool = nullptr);
    ~TextureBank();
    TextureBank(const TextureBank&) = delete;
    TextureBank& operator=(const TextureBank&) = delete;

    // 是否需要重建（首帧 / 运行期出现新贴图）。
    bool requires_rebuild() const noexcept { return !base_.ready || images_dirty_; }

    // 重建 base / emissive / mr / occlusion / normal 五个 array。成功后更新 slice 映射；失败保持旧状态并返回 false。
    bool rebuild(View& view);

    // 解析某 Geometry 的采样层号：无贴图走白层；集合外新贴图置 dirty（下帧重建），
    // 本帧先用白层兜底。值写入顶点数据用（float）。
    float resolve_base_slice(Geometry& geometry);
    float resolve_emissive_slice(Geometry& geometry);
    float resolve_mr_slice(Geometry& geometry);
    float resolve_occlusion_slice(Geometry& geometry);
    float resolve_normal_slice(Geometry& geometry);

    // 当前 base / emissive / mr / occlusion / normal array 的 SRV（供 ScenePipeline::bind_texture）。
    Diligent::ITextureView* srv() const noexcept { return base_.srv; }
    Diligent::ITextureView* emissive_srv() const noexcept { return emissive_.srv; }
    Diligent::ITextureView* mr_srv() const noexcept { return mr_.srv; }
    Diligent::ITextureView* occlusion_srv() const noexcept { return occlusion_.srv; }
    Diligent::ITextureView* normal_srv() const noexcept { return normal_.srv; }

private:
    // 一个 texture array 及其 image→slice 映射。
    struct Bank
    {
        Diligent::RefCntAutoPtr<Diligent::ITexture> texture;
        Diligent::RefCntAutoPtr<Diligent::ITextureView> srv;
        std::map<const void*, Diligent::Uint32> slice_of_image;
        Diligent::Uint32 white_slice = 0;
        bool ready = false;
        // v6 V6.3 M2 保活（`mt_upload.md` §4.2）：`slice_of_image` 的键是**贴图像素 `Data`**
        // ⇒ 本 array 持这些 `Data` 的强引用，键就不会指向已释放内存
        //（上游 release 后新像素数据无法复用同一地址 ⇒ 不会误命中旧 slice）。
        // 与 `slice_of_image` 同序（按 keys 顺序），一起在 rebuild 成功时整体替换。
        std::vector<asg::ref_ptr<const asg::Data>> held;
    };

    // 用给定贴图数据指针集合建 array（含末层全白兜底）。srgb 决定像素格式（颜色贴图 true；
    // MR / occlusion / normal 这类**数据**贴图 false）。
    bool rebuild_bank(const char* name, const std::vector<const void*>& keys, Bank& bank, bool srgb);

    // 解析层号：无贴图 → 白层；未命中 → 置 dirty 并返回白层。
    float resolve_slice(Bank& bank, const Image* image);

    Diligent::IRenderDevice* device_ = nullptr;
    // v6 V6.3 M3a：CPU 准备并行派发件（可为 nullptr ⇒ 串行）。见构造参数注释。
    PrepPool* prep_pool_ = nullptr;

    Bank base_;
    Bank emissive_;
    Bank mr_;
    Bank occlusion_;
    Bank normal_;
    bool images_dirty_ = true; // 首帧或新 image 出现时为 true，record() 重建 array
};

} // namespace backend
} // namespace asg
