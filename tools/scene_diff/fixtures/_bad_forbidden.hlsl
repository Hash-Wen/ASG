// 契约校验负例 2：T1 用户源自行**声明契约资源名**（该资源由 PLS 包装源提供，用户不得声明/引用）。
// 期望：每个参与后端都在加载期精确拒绝。
// 用途：tools/CMakeLists.txt 的 `gpu_neg_forbidden` 用例（`scene_diff --expect rejected`）。
//
// 注意：本文件**不在 resources/shaders/ 内**，故不随库安装（理由同 _bad_typo.hlsl）。
#include "pls_abi.hlsli"

Texture2D g_base_tex;

float4 pls_material(PlsFragmentIn f)
{
    return pls_sample_base(f);
}
