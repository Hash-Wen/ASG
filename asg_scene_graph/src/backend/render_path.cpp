// 渲染路径工厂：**全工程唯一的分叉判定点**（见 render_path.h）。

#include "render_path.h"

#include "gl_compat_path.h"
#include "modern_path.h"

namespace asg
{
namespace backend
{

std::unique_ptr<RenderPath> create_render_path(const DgContext& dg_context)
{
    // v4 F.2 分叉（roadmap_v4 §3 MD1）：
    //   - DG GL 后端（legacy 模拟）不按 draw 重放任何 per-draw 变化（换 SRB/纹理、per-draw
    //     uniform、inline constants 均失效，见 docs/troubleshooting/gl_backend.md §8.3/§8.5）
    //     → attribute 折入 + 单 Texture2DArray（GlCompatPath）；
    //   - 现代端（VK/D3D11/D3D12）→ per-draw uniform 槽 + raw 顶点（ModernPath；F.2b 接
    //     独立 mip 纹理与 per-material SRB）。
    if (dg_context.legacy_gl)
    {
        return std::make_unique<GlCompatPath>(dg_context);
    }
    return std::make_unique<ModernPath>(dg_context);
}

} // namespace backend
} // namespace asg
