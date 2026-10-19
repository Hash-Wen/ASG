// ---------------------------------------------------------------------------
// 视锥剔除 compute shader（v7 `V7.2`，现代三端）
//
// 输入：
//   g_params : cbuffer（`CullParams`）—— 6 个视锥平面（法线指向内侧）+ 实例数
//   g_in     : 实例 SSBO —— 每实例 3 个 vec4（见 `backend/instance_data.h`）：
//              [i*3+0] = (T.xyz, radius) / [i*3+1] = quat / [i*3+2] = (S.xyz, 0)
// 输出：
//   g_out    : 长度 = 实例数 + 8 的 uint 缓冲
//              [0 .. N-1] = 可见实例索引（紧凑）
//              [N]        = 可见计数（原子累加）
//              [N+1 .. N+5] = 间接绘制参数（由 `asg_indirect_args_cs.hlsl` 填）
//
// 剔除口径 = **保守包围球**：球心 T、半径 = 单位立方体半对角线 × 最大缩放（见 `instance_data.cpp`）。
// 任一平面满足 `dot(n, c) + d < -r` ⇒ 整球在外侧 ⇒ 剔除。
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

    const float4 center_radius = g_in[index * 4u]; // 每实例 4 个 vec4（T+radius / quat / S / color）
    const float3 center = center_radius.xyz;
    const float radius = center_radius.w;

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
