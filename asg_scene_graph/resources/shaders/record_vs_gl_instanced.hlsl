// record_vs_gl_instanced.hlsl —— GL 兼容变体的**实例化**顶点着色器（v6 `V6.5` 步 3）。
//
// 与 `record_vs_gl.hlsl` 的关系：**PS 逐字复用**（`record_ps_gl.hlsl`，`AsgPSInput` 成员与语义
// 索引一致）⇒ 本文件只换 VS，不复制 PS（避免两份 PS 漂移）。差异只有两处：
//
//   ① 顶点属性是**局部**的（不折入 world）。GL 端既有路径把世界矩阵烘焙进位置/法线
//      （DG GL 不按 draw 重放 per-draw 状态，见 docs/troubleshooting/gl_backend.md §8.3/§8.5），
//      而实例化的前提是"**一份**顶点缓冲被 N 个实例共享" ⇒ 顶点**不能**含任何实例相关变换；
//   ② 多三个**逐实例率**属性（槽 1，stride 48 = 3 × float4）承载
//      `W_i = parent · T_i · R_i · S_i` 的 **4×3** 部分（CPU 侧预乘）。
//
// 为什么是"整槽矩阵"而不是像现代端那样传 T/R/S 再在 shader 里合成：
//   GL 端**没有** per-draw uniform 通道（不重放）⇒ 父级 `world` 无处可传；而 GL 的属性上限是
//   `GL_MAX_VERTEX_ATTRIBS` = **16**、asg 已用 13 ⇒ 只剩 3 个位置。故只能在 CPU 侧预乘、
//   整槽传下来。实测依据 = docs/verification/instancing.md **P7**（16 元素顶格 + 矩阵整槽，四端 ok）。
//   ⚠️ 若将来 GL 端属性预算再被挤压（新通道要占位），本变体是**第一个**该被重新评估的地方
//      —— 它是全仓唯一顶格 16 的布局。
//
// ⚠️ **本文件不出现任何"由向量构造的矩阵"**（`g_mvp` 是 cbuffer 矩阵，不算）—— 这是硬约束：
//   DG 的 GL 后端把 HLSL 交给 `HLSL2GLSLConverterImpl`，其 GLSL 方言（`GLSLDefinitions.h`）只做
//   类型名替换 —— `#define float3x3 mat3x3` + `#define mul(a, b) ((a)*(b))`，**不重写构造器**。
//   而 HLSL `float3x3(r0, r1, r2)` 按**行**填、GLSL `mat3x3(r0, r1, r2)` 按**列**填 ⇒ 转译后矩阵
//   被**转置**，`mul(a, p)` 实际算的是 `aᵀ·p`（实测与排障记录 = docs/troubleshooting/gl_backend.md §8.18）。
//   故世界坐标与法线一律写成**逐分量点积 / 叉积**，全程不经矩阵。
//
// 法线：本变体的顶点法线是**局部**的 ⇒ 需要 `A⁻ᵀ · n`（A = `W_i` 的 3×3）。用伴随矩阵：
//   余子式行 `c0 = cross(r1, r2)` / `c1 = cross(r2, r0)` / `c2 = cross(r0, r1)`、`det = dot(r0, c0)`，
//   而 `C / det == A⁻ᵀ` ⇒ 逐分量 `dot(c_i, n) / det`。`det` 自带符号 ⇒ 镜像缩放（det < 0）的法线
//   方向也正确，与展开档（CPU 侧 `transpose(inverse_3x3(world))` 折入）数学等价 —— 这是
//   "实例化档 vs 展开档"对拍（容差 ≤1）能成立的前提。
//
// 加载方：backend::ScenePipeline（经 asg io 读文本 + shader_loader 展开 include）。
// MVP 乘法约定：CPU 侧 mat4 为列主序，shader 用「矩阵 × 列向量」mul(g_mvp, pos)。

#include "asg_psinput.hlsli"

cbuffer SceneAttribs
{
    float4x4 g_mvp;
};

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
    float3 alpha_params   : ATTRIB10; // 半透明参数（x = 有效 cutoff，y = 主色系数 a，z = BLEND 开关）
    float2 occlusion      : ATTRIB11; // 遮蔽（x = occlusion slice，y = 遮蔽强度）
    float2 normal_params  : ATTRIB12; // 法线（x = normal slice，y = **有效**法线强度）
    // 逐**实例**率属性（槽 1，stride 48）：`W_i = parent · T_i · R_i · S_i` 的 4×3 部分，行主序
    //   行 i = { A[i][0], A[i][1], A[i][2], t[i] }（A = 3×3 线性部分，t = 平移）。
    // 缺省实例在 CPU 侧已写成**单位矩阵**（A = I、t = 0）⇒ 这里无需分支。
    float4 inst_m0        : ATTRIB13;
    float4 inst_m1        : ATTRIB14;
    float4 inst_m2        : ATTRIB15;
};

AsgPSInput main(in VSInput vs_input)
{
    AsgPSInput ps_output;

    // 逐实例矩阵（4×3）：3 行分别由三个 float4 承载（xyz = 线性部分行，w = 平移分量）。
    // 解开成三个行向量 + 平移向量（**不建矩阵** —— 见文件头）。
    const float3 r0 = vs_input.inst_m0.xyz;
    const float3 r1 = vs_input.inst_m1.xyz;
    const float3 r2 = vs_input.inst_m2.xyz;
    const float3 t  = float3(vs_input.inst_m0.w, vs_input.inst_m1.w, vs_input.inst_m2.w);

    // 位置：`W_i · p` = A·p + t（逐分量点积；顶点已是局部坐标 ⇒ 这里一次性补上
    //"父级 × 实例 × 顶点"）。
    const float3 world_pos =
        float3(dot(r0, vs_input.pos), dot(r1, vs_input.pos), dot(r2, vs_input.pos)) + t;

    ps_output.pos   = mul(g_mvp, float4(world_pos, 1.0));
    ps_output.uv    = vs_input.uv;
    ps_output.color = vs_input.color;
    // 法线：`A⁻ᵀ · n`（伴随矩阵的**行** = 余子式行 ⇒ `C / det == A⁻ᵀ`，见文件头）。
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
