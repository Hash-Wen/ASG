// ---------------------------------------------------------------------------
// 间接绘制参数生成（v7 `V7.2`，现代三端）
//
// 目的：把 `asg_cull_cs.hlsl` 写出的**可见计数**转成 `DrawIndexedIndirect` 的参数块。
// 为什么单独一趟（1 线程）：cull 是 `[numthreads(64,1,1)]` 的多线程派发，**不能**在同一趟里
// "等所有线程写完再写参数"（compute 无跨组同步）；所以第二步用 1 个线程收口。
//
// 输入：
//   g_params : cbuffer（`IndirectParams`）—— 计数所在下标 + 每实例索引数 + 起始索引 / 基顶点
//   g_count  : SRV —— cull 输出缓冲（`[N]` = 可见计数）
// 输出：
//   g_out    : UAV —— 5 个 uint，布局 = `DrawIndexedIndirect` 的 args
//              [0] IndexCountPerInstance  [1] InstanceCount  [2] StartIndexLocation
//              [3] BaseVertexLocation     [4] StartInstanceLocation
//
// ⚠️ 名字 `g_out` 是**契约要求**（`Stage::compute` 必含 `g_out`，见 `backend/shader_contract.h`）。
// ---------------------------------------------------------------------------

cbuffer IndirectParams : register(b0)
{
    uint g_count_index;   // 计数在 `g_count` 里的下标（= 实例数 N）
    uint g_index_count;   // 每个实例的索引数（该网格的 index count）
    uint g_start_index;   // StartIndexLocation
    uint g_base_vertex;   // BaseVertexLocation
};

StructuredBuffer<uint> g_count : register(t0);
RWStructuredBuffer<uint> g_out : register(u0);

[numthreads(1, 1, 1)]
void main(uint3 id : SV_DispatchThreadID)
{
    const uint instance_count = g_count[g_count_index];
    g_out[0] = g_index_count;
    g_out[1] = instance_count;
    g_out[2] = g_start_index;
    g_out[3] = g_base_vertex;
    g_out[4] = 0u; // StartInstanceLocation
}
