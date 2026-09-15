// sky_ps.hlsl —— IBL **天空盒背景**的像素着色器（v5 G3）
//
// ---------------------------------------------------------------------------
// 为什么存在（不只是"好看"）
// ---------------------------------------------------------------------------
// IBL 把环境图烘成三张图给**物体着色**，它**不画背景** —— 所以"加载了 HDR 却看不到天"是
// 预期内的现象，直到有本文件。而天空盒的价值不止观感：
//
//   **它是验证 IBL 方向映射的唯一直观手段** —— 有了背景，"金属上反射到的内容"与"背景里的
//   实际方位"可以直接对照。为此本文件的 UV 公式**必须与 FX 烘焙时的约定逐字一致**，
//   否则两者系统性错位，且**看不出是谁错**。
//
// ---------------------------------------------------------------------------
// 它是"源图"不是"烘焙产物"（别混）
// ---------------------------------------------------------------------------
// `g_sky_tex` = 环境**源图**（等距柱状 HDR），给背景用；
// 物体着色用的是 `g_ibl_irradiance` / `g_ibl_prefiltered` / `g_ibl_brdf` 三张**烘焙产物**。
// 两者同源于 `backend/ibl_cache`（一个组件、两处用途）⇒ 背景与反射必然同源一致。
//
// ---------------------------------------------------------------------------
// 参考实现与**两个"能借结构、不能借约定"的坑**（2026-09-15 核对）
// ---------------------------------------------------------------------------
// 本机参考：`F:\00_ENV\02_CORE_SOURCE\09_OSGVERSE\pipeline\SkyBox.{h,cpp}` +
// `assets/shaders/skybox.{vert,frag}.glsl`（osgVerse）。注意：
//   - VSG 核心库**没有**天空盒（在其源码树 305 头 + 252 cpp 上搜 `kybox|SkyBox|skybox`
//     → 0 命中）⇒ 这一遍是自研，参考对象只有 osgVerse。
//   - osgVerse 把它做成**场景图节点**（`SkyBox : osg::Transform` + 独立 Camera + 跟随相机的
//     矩阵技巧）。PLS **不做成可放置节点**：天空盒 = 无限远的环境，**可放置就会露馅**
//    （与"灯可放置"性质不同）。开关由 `AmbientLight::environment_image` 是否存在决定。
//   - ⚠️ **坑 1（v 方向）**：它的 `sphericalUV` 是 `v = asin(y)/π + 0.5`（+Y → v=1），与 FX 的
//     `-asin(y)/π + 0.5`（+Y → v=0）**符号相反**。等距柱状的 v 朝向**没有统一标准**，必须跟着
//     **烘焙方**（FX）走 —— 借它的结构可以，借它的 v 会得到**上下颠倒**的天空。
//   - ⚠️ **坑 2（gamma）**：它的 PS 有 `pow(skyColor, 1/2.2)`。**不能抄**：PLS 的渲染目标/交换链
//     是 `TEX_FORMAT_RGBA8_UNORM_SRGB`，**硬件已做 sRGB 编码** ⇒ 再加一次 pow 会二次提亮。
//     （它需要 pow 是因为它的目标格式非 sRGB —— 格式不同，这一步的正确答案就不同。）
//
// DiligentFX 侧：`DiligentFX/Shaders/` 下**没有任何环境/背景 shader**（已搜，0 命中）。

Texture2D    g_sky_tex;     // 等距柱状 HDR 源图（RGBA32F；无 --env 时是程序生成的天空）
SamplerState g_sky_sampler; // linear + clamp（U 方向接缝靠 clamp 兜底）

struct SkyVSOut
{
    float4 pos    : SV_Position;
    float3 ray_ws : TEXCOORD0;
};

float4 main(SkyVSOut i) : SV_Target
{
    const float3 dir = normalize(i.ray_ws);

    // ⚠️ **与 FX 逐字一致的等距柱状映射** —— 权威实现：
    //     DiligentFX/Shaders/Common/public/ShaderUtilities.fxh
    //       `float2 TransformDirectionToSphereMapUV(float3 Direction, bool Row0IsNegativeY)`
    //       { Latitude = asin(Direction.y); Latitude *= Row0IsNegativeY ? +1 : -1;
    //         return OneOverPi * float2(0.5*atan2(Direction.z, Direction.x), Latitude) + float2(0.5,0.5); }
    //
    // 我们传给 `PrecomputeCubemapsAttribs::SphereMapRow0IsNegativeY` 的是**默认值 false**，
    // 故取 false 分支（Latitude 取负）。语义：
    //     +Y（天顶） → v = 0（**row 0 = 天顶**）    地平线 → v = 0.5    -Y（地面） → v = 1
    //     u = 0.5*atan2(z, x)/π + 0.5（d=(1,0,0) → 0.5；d=(0,0,1) → 0.75；d=(0,0,-1) → 0.25）
    //
    // **复用同一公式 = "背景与反射对得上"的充分条件**。改这里必须同步核对 FX 侧是否也变了
    //（升级 DiligentFX 时尤其要回归这条），否则天空盒会与物体反射系统性错位。
    const float one_over_pi = 0.3183098862;
    const float latitude = -asin(dir.y);
    const float2 uv = one_over_pi * float2(0.5 * atan2(dir.z, dir.x), latitude) + float2(0.5, 0.5);

    // ⚠️ **必须 `SampleLevel(..., 0)`，不能裸 `Sample`** —— 等距柱状图的 **u 接缝**（经度 ±180°）
    // 两侧 u 从 ≈1 跳到 ≈0，相邻像素的 `ddx(u)` 因此**爆炸** ⇒ 硬件按导数选 mip 会选到**最粗级**
    //（整张图的平均色，一片灰）⇒ 接缝那一列显现为**一条竖线**（实测：tokyo.hdr 上可见）。
    // 注意：这**不是**"纹理边缘不连续"——即使源图左右边缘完美衔接也照样有线，因为病根在 **mip 选择**
    // 而非采样值。天空盒是**无限远背景、与屏幕近似 1:1**，本就不需要 mip ⇒ 固定 mip 0 既消除接缝
    // 又更清晰（对"背景 ↔ 反射方位对照"这个验证用途反而更好）。
    // 不做 gamma 编码：目标为 sRGB 格式，硬件负责（见上面"坑 2"）。
    return float4(g_sky_tex.SampleLevel(g_sky_sampler, uv, 0.0).rgb, 1.0);
}
