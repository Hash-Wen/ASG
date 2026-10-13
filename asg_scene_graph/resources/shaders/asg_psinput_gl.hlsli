// asg_psinput_gl.hlsli —— VS → PS 接口结构体（**GL 端**）。
//
// 与 asg_psinput.hlsli（现代端）**成员名相同**、语义索引不同（见
// docs/reference/shader_contract.md §4.3）：GL 端额外携带 slice / emissive_slice
// （折入的顶点属性，见 vertex_layout.h），且 emissive 沿用 TEXCOORD5（保持既有分配，
// 不改动 GL 端 shader 的语义编号）。
//
// ⚠️ GL 端的 emissive **不加 nointerpolation**：其值来自折入的顶点属性（每顶点相同），
//    普通插值结果恒定，且避免老 GL 驱动对 flat 的额外要求。现代端则从 cbuffer 取，
//    加 nointerpolation（源码已确认 DG 转换器支持 → GLSL flat）。
//
// 用户 shader 引用 asg_psinput.hlsli；加载期为 GL 平台时由 shader_loader 重定向到本文件。

struct AsgPSInput
{
    float4 pos            : SV_Position;
    float2 uv             : TEXCOORD0;
    float3 color          : COLOR0;
    float3 normal         : TEXCOORD1;
    float3 world          : TEXCOORD2;
    float  slice          : TEXCOORD3;
    float  emissive_slice : TEXCOORD4;
    float3 emissive       : TEXCOORD5;
    float4 params         : TEXCOORD6; // 自定义参数（折入顶点属性 ATTRIB7；v4 F.4 收尾验证实例）
    float2 mr             : TEXCOORD7; // PBR metallic/roughness（折入 ATTRIB8；v5 G2）
                                       //   不加 nointerpolation：与本文件既有取舍一致（折入属性一律
                                       //   插值；实测逐位差仅 ±1ulp，跨实现档容差内）
    float  mr_slice       : TEXCOORD8; // MR 贴图 array slice（折入 ATTRIB9；v5 G2 收尾）
    float3 alpha_params   : TEXCOORD9; // 半透明参数（折入 ATTRIB10；v6 批次 1：x = 有效 cutoff，
                                       //   y = 主色系数 alpha）。同本文件既有取舍：**不加
                                       //   nointerpolation**（折入属性一律插值；逐顶点同值 ⇒ 恒定）
    float2 occlusion      : TEXCOORD10; // 遮蔽（折入 ATTRIB11，float2；v6 批次 3 步 1：x = occlusion
                                        //   array slice，y = 遮蔽强度）。同本文件既有取舍：**不加
                                        //   nointerpolation**。PS 用法：**环境 / 间接光项**乘
                                        //   lerp(1, tex.r, y)（直接光不乘，glTF 语义）
    float2 normal_params  : TEXCOORD11; // 法线（折入 ATTRIB12，float2；v6 批次 3 步 2：x = normal
                                        //   array slice，y = **有效**法线强度（无贴图 ⇒ 0））。同
                                        //   本文件既有取舍：**不加 nointerpolation**。PS 用法：
                                        //   asg_tbn.hlsli::asg_normal_map(..., y)；y == 0 ⇒ 直接
                                        //   返回几何法线（构造性零扰动）
};
