#pragma once

// backend 私有：渲染路径（提交策略）接口 —— v4 F.2 分叉层的落点（roadmap_v4 §3 MD1）。
//
// 共享层（场景遍历 collect_draw_items / 材质纯数据 / per-draw 数据填充 fill_draw_item /
// 光照语义 pack_light_params）保持不变；差异只在这里：
//   - 「每 draw 可变状态如何送达 shader」（现代端 per-draw uniform 槽 vs GL 折顶点）；
//   - 纹理组织（独立 mip 纹理 vs 单 Texture2DArray）；
//   - PSO / SRB 绑定形态。
//
// 实现：
//   - GlCompatPath：attribute 折入 + 单 Texture2DArray + 单 SRB（DG GL 不按 draw 重放，见
//     docs/troubleshooting/gl_backend.md §8.3/§8.5）；
//   - ModernPath（F.2a 起）：per-draw uniform 槽 + 独立纹理 + per-material SRB。
//
// ⚠️ 分叉判定只在 create_render_path（工厂）一处；业务代码禁止散落 if (backend == GL)。

#include <memory>
#include <string>
#include <vector>

#include <asg/backend/render_engine.h> // UserShaderState（公共概念，供本接口声明使用）
#include <asg/maths/mat4.h>

#include "dg_context.h"
#include "light_array.h"
#include "scene_collect.h"

namespace Diligent
{
struct IDeviceContext;
} // namespace Diligent

namespace asg
{

class View;

namespace backend
{

// 一帧的输入（编排器解析后交给路径；两轨共用同一份输入，见 roadmap_v4 §2.2 注）。
struct FrameInput
{
    // 提交用的设备上下文（单线程 = immediate；并行路径在路径内部走 worker contexts）。
    Diligent::IDeviceContext* context = nullptr;
    // 本帧渲染目标（窗口交换链 back buffer 或离屏纹理），编排器已解析。
    RenderTarget target;
    // 绘制项（Geometry + 世界矩阵），由 collect_draw_items 产出，生命周期覆盖本帧调用。
    const std::vector<DrawGeometry>* draw_items = nullptr;
    // 帧粒度 MVP（projection × view，列主序）。
    asg::mat4 view_proj{};
    // 帧粒度灯参（见 light_params.h 的布局说明）。⚠️ **ABI 冻结面**（`asg_light()` 与 T1 用户源
    // 按名读那 5 个 float4）——不得追加字段或改偏移（D82 / D86）。
    float light_params[20] = {};
    // 帧粒度**多光源数组**（见 light_array.h 的布局说明；与 shader 的 `LightArray` cbuffer 对齐）。
    // 与 light_params **并列**（后者冻结、前者承载点/聚光与多盏灯）。
    float light_array[k_light_array_floats] = {};
};

// 渲染路径（提交策略）。生命周期归 RecordTraversal（unique_ptr）。
class RenderPath
{
public:
    virtual ~RenderPath() = default;

    RenderPath(const RenderPath&) = delete;
    RenderPath& operator=(const RenderPath&) = delete;

    // 惰性创建资源（PSO / 缓冲 / 纹理）。幂等；失败返回 false（本帧跳过绘制）。
    virtual bool create() = 0;

    // 渲染一帧：清屏 / 视口 / MVP 与灯参上传 / 逐 draw 提交 / Flush（不 Present）。
    // 返回是否完成（false 表示本帧未提交，调用方可直接返回）。
    virtual bool render_frame(View& view, const FrameInput& input) = 0;

    // [bench] 周期/退出前上报（默认无操作；各路径按需实现）。
    virtual void report_bench() {}

    // 本路径**能否一次提交画 N 个实例**（`InstancingNode`，v6 `V6.5` 步 2/3）。
    // 意义在**收集期**：不支持 ⇒ 收集层把 `InstancingNode` **展开**成 N 个绘制项（画面正确、
    // 走既有通道，见 `scene_collect.h::collect_instancing`）；支持 ⇒ 收**一个**绘制项带逐实例数据。
    // ⚠️ 默认 `false`（fail-closed）：新路径不表态就退回"展开"，绝不会静默画错。
    [[nodiscard]] virtual bool supports_instancing() const noexcept { return false; }

    // 指定用户 shader（文件名，相对 shaders/）在本路径上的落地状态（v4 F.4 收尾）。
    // 用途：区分「用户 shader 真生效」与「被拒/未加载后回退内置」——两者画面都可能"正常"、
    // 退出码都是成功；不把这件事变成可判定，F.4b 的自动化验收就只能是"永远绿的空测试"。
    [[nodiscard]] virtual UserShaderState user_shader_state(const std::string& shader_file) const = 0;

protected:
    RenderPath() = default;
};

// 创建渲染路径：**全工程唯一的分叉判定点**。
// 构造期调用（此时 DgContext 的 worker 观察指针有效，路径内部 addref 保存）；
// 路径资源在首个带 view 的帧经 create() 惰性创建。
std::unique_ptr<RenderPath> create_render_path(const DgContext& dg_context);

} // namespace backend
} // namespace asg
