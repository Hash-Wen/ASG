// record_vs_gl_instanced_ssbo.hlsl —— GL 兼容变体的**实例化** VS（SSBO 版，v7 `M2`）。
//
// 与 `record_vs_gl_instanced.hlsl` 的唯一差别：**逐实例矩阵不再走顶点属性**（原 ATTRIB13/14/15），
// 改从 `StructuredBuffer<float4> g_instances` 读（每实例 3 个 float4，stride 48）。
//
// 为什么改：
//   原变体把"矩阵整槽"塞进属性 ⇒ 属性用量 **16/16 顶格**（`GL_MAX_VERTEX_ATTRIBS`）。
//   那条折入路线源于「GL 拿不到 per-draw 数据」的旧结论，**该结论已被推翻**
//   （`dg_gl_replay_probe` P1~P4 四端全 ok，见 `gl_backend.md` §8.3/§8.5 顶部注记）。
//   GL 4.3+ 支持 SSBO ⇒ 逐实例数据改走 SSBO，**属性占用 16 → 13**，为蒙皮/morph 腾出额度。
//
// 布局（与 CPU 侧 `GeometryCache` 写出的内容一致，行主序 4×3）：
//   g_instances[i*3 + 0] = { A[0][0], A[0][1], A[0][2], t[0] }
//   g_instances[i*3 + 1] = { A[1][0], A[1][1], A[1][2], t[1] }
//   g_instances[i*3 + 2] = { A[2][0], A[2][1], A[2][2], t[2] }
//   （A = `parent · T_i · R_i · S_i` 的 3×3，t = 平移；缺省实例在 CPU 侧已写成单位矩阵）
//
// 索引口径与 `record_vs_ssbo_instanced.hlsl` 一致：`g_visible[SV_InstanceID]` → `g_instances`。
// 现阶段沿用**恒等表**（CPU 写 0..N-1），接入 compute 剔除后由 cull CS 填表、GPU 决定实例数。
//
// ⚠️ **本文件不出现任何"由向量构造的矩阵"** —— 硬约束，原因同 `record_vs_gl_instanced.hlsl`
//    文件头（DG 的 HLSL→GLSL 转换器只替换类型名，`float3x3(a,b,c)` 会被**转置**）。世界坐标与
//    法线一律逐分量点积/叉积，全程不经矩阵。
//
// 加载方：backend::ScenePipeline（文本读入 + shader_loader 展开 include）。

#include "asg_psinput.hlsli"

cbuffer SceneAttribs
{
    float4x4 g_mvp;
};

// 逐实例数据（SSBO，只读）。每实例 3 个 float4 —— 与 CPU 侧打包一致。
StructuredBuffer<float4> g_instances;

// 可见实例索引表（SSBO，只读）：`g_visible[i]` = 第 i 个"要画的实例"在 `g_instances` 里的下标。
// v7 `M3` 起走**间接索引**：现阶段 CPU 写**恒等表**（0..N-1）⇒ 画面与直接索引逐像素相同；
// 接入 compute 剔除后，cull CS 会把命中视锥的下标压进这张表，`DrawIndexedIndirect` 的实例数也由 GPU 决定。
StructuredBuffer<uint> g_visible;

struct VSInput
{
    float3 pos            : ATTRIB0; // **局部**坐标（本变体不折入 world）
    float2 uv             : ATTRIB1;
    float3 color          : ATTRIB2;
    float3 normal         : ATTRIB3; // **局部**法线
    float  slice          : ATTRIB4; // 主色 texture array slice index
    float  emissive_slice : ATTRIB5; // 自发光 texture array slice index
    float3 emissive       : ATTRIB6; // 自发光系数（逐几何常量折入）
    float4 params         : ATTRIB7; // 自定义参数（逐几何常量折入）
    float2 mr             : ATTRIB8; // PBR metallic/roughness（逐几何常量折入）
    float  mr_slice       : ATTRIB9; // MR 贴图 array slice index
    float3 alpha_params   : ATTRIB10; // 半透明参数（x = cutoff，y = 主色系数 a，z = BLEND 开关）
    float2 occlusion      : ATTRIB11; // 遮蔽（x = occlusion slice，y = 遮蔽强度）
    float2 normal_params  : ATTRIB12; // 法线（x = normal slice，y = **有效**法线强度）
    uint   instance_id    : SV_InstanceID; // 逐实例索引（非实例化路径恒为 0）
};

AsgPSInput main(in VSInput vs_input)
{
    AsgPSInput ps_output;

    // 逐实例矩阵（4×3）：3 行分别由三个 float4 承载（xyz = 线性部分行，w = 平移分量）。
    // **间接索引**：`g_visible[i]` 才是在 `g_instances` 里的真实下标（恒等表时二者相同）。
    // v7 `M3`：每实例 **4 个 float4**（3 行矩阵 + radius/color）⇒ 步长 4；本 VS 只读前 3 个。
    const uint base = g_visible[vs_input.instance_id] * 4u;
    const float4 inst_m0 = g_instances[base + 0u];
    const float4 inst_m1 = g_instances[base + 1u];
    const float4 inst_m2 = g_instances[base + 2u];

    // 解开成三个行向量 + 平移向量（**不建矩阵** —— 见文件头）。
    const float3 r0 = inst_m0.xyz;
    const float3 r1 = inst_m1.xyz;
    const float3 r2 = inst_m2.xyz;
    const float3 t  = float3(inst_m0.w, inst_m1.w, inst_m2.w);

    // 位置：`W_i · p` = A·p + t（顶点已是局部坐标 ⇒ 一次补上"父级 × 实例 × 顶点"）。
    const float3 world_pos =
        float3(dot(r0, vs_input.pos), dot(r1, vs_input.pos), dot(r2, vs_input.pos)) + t;

    ps_output.pos   = mul(g_mvp, float4(world_pos, 1.0));
    ps_output.uv    = vs_input.uv;
    ps_output.color = vs_input.color;
    // 法线：`A⁻ᵀ · n`（伴随矩阵的行 = 余子式行 ⇒ `C / det == A⁻ᵀ`）。
    const float3 c0  = cross(r1, r2);
    const float3 c1  = cross(r2, r0);
    const float3 c2  = cross(r0, r1);
    const float  det = dot(r0, c0);
    ps_output.normal = normalize(float3(dot(c0, vs_input.normal), dot(c1, vs_input.normal),
                                        dot(c2, vs_input.normal)) / det);
    ps_output.world  = world_pos;
    ps_output.slice          = vs_input.slice;
    ps_output.emissive_slice = vs_input.emissive_slice;
    ps_output.emissive       = vs_input.emissive;
    ps_output.params         = vs_input.params;
    ps_output.mr             = vs_input.mr;
    ps_output.mr_slice       = vs_input.mr_slice;
    ps_output.alpha_params   = vs_input.alpha_params;
    ps_output.occlusion      = vs_input.occlusion;
    ps_output.normal_params  = vs_input.normal_params;
    return ps_output;
}
