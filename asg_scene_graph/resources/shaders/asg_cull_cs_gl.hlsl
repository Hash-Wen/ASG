// ---------------------------------------------------------------------------
// 视锥剔除 compute shader —— **GL 变体**（v7 `M3`）
//
// ⚠️ **这是一处有意的分叉，且有明确死期**（见文末「何时删除」）。
//
// 与 `asg_cull_cs.hlsl`（现代三端）的**唯一差别**：怎么从实例数据里取出 `center` / `radius`。
//   现代端：每实例 4 个 vec4 = (T, radius) / quat / (S, 0) / color ⇒ `center = [i*4+0].xyz`、`radius = [i*4+0].w`。
//   GL 端：每实例 4 个 vec4 = **矩阵 3 行** + (radius, color.rgb) —— 因为 GL 路径**没有 `DrawItem`
//          cbuffer**，"父级 world"只能提前烘进矩阵 ⇒ 实例数据里没有独立的 T。
//          ⇒ `center` 取三行的 `w` 分量（即矩阵的平移列），`radius` 取第 4 个 vec4 的 `x`。
//
// 剔除公式、可见表写入、原子计数 —— **与现代版逐字相同**（不复制逻辑，只换取数方式）。
//
// 输入：
//   g_params : cbuffer（`CullParams`）—— 6 个视锥平面（法线指向内侧）+ 实例数
//   g_in     : 实例 SSBO，每实例 4 个 vec4（见 `GeometryCache::ensure_instance_matrices`）
//              [i*4+0..2] = 矩阵 3 行（行主序，w = 平移分量）
//              [i*4+3]    = (radius, color.rgb)
// 输出：
//   g_out    : 长度 = 实例数 + 8 的 uint 缓冲
//              [0 .. N-1] = 可见实例索引（紧凑）；[N] = 可见计数（原子累加）
//
// 何时删除：`M6`（GL 接入 `DrawItem`）完成后，父级变换可走 per-draw cbuffer ⇒ 实例布局
//   统一为标准 T/quat/S ⇒ 本文件**直接删除**，GL 改用 `asg_cull_cs.hlsl`。
//   （注释纪律：改这里之前先读 `docs/planning/gl_unify.md` §2.6。）
// ---------------------------------------------------------------------------

cbuffer CullParams : register(b0)
{
    float4 g_frustum[6];    // xyz = 平面法线（内侧），w = 平面常数 d
    uint   g_instance_count;
    uint   g_pad0;
    uint   g_pad1;
    uint   g_pad2;
};

StructuredBuffer<float4> g_in : register(t0);
RWStructuredBuffer<uint> g_out : register(u0);

[numthreads(64, 1, 1)]
void main(uint3 id : SV_DispatchThreadID)
{
    const uint index = id.x;
    if (index >= g_instance_count)
    {
        return;
    }

    // GL 布局：矩阵 3 行 → 平移在三个 `w` 里；半径在附加的第 4 个 vec4。
    const uint base = index * 4u;
    const float3 center = float3(g_in[base + 0u].w, g_in[base + 1u].w, g_in[base + 2u].w);
    const float radius = g_in[base + 3u].x;

    [unroll]
    for (int p = 0; p < 6; ++p)
    {
        if (dot(g_frustum[p].xyz, center) + g_frustum[p].w < -radius)
        {
            return; // 完全在某个平面外侧
        }
    }

    // 计数槽在 [N]，与可见列表共用**同一个 UAV**（`ComputePass` 只暴露一个 `g_out`）。
    uint slot = 0u;
    InterlockedAdd(g_out[g_instance_count], 1u, slot);
    g_out[slot] = index;
}
