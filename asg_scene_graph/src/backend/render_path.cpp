// 渲染路径工厂：**全工程唯一的分叉判定点**（见 render_path.h）。

#include "render_path.h"

#include "modern_path.h"

namespace asg
{
namespace backend
{

std::unique_ptr<RenderPath> create_render_path(const DgContext& dg_context)
{
    // v7 `M7`：**只有一条渲染路径**。原 v4 `F.2` 的 GL 分叉（`GlCompatPath`：attribute 折入 +
    // 单 `Texture2DArray`）已退役 —— 其存在的依据「DG GL 不按 draw 重放 per-draw 状态」
    // （`gl_backend.md` §8.3/§8.5）已被 `dg_gl_replay_probe` P1~P4 推翻，且 `M2`/`M3`/`M6`
    // 已把 GL 的 SSBO / GPU 剔除 / 属性额度对齐现代端。
    (void)dg_context;
    return std::make_unique<ModernPath>(dg_context);
}

} // namespace backend
} // namespace asg
