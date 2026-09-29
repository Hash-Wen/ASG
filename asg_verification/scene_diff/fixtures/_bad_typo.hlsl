// 契约校验负例 1：T1 ABI 的**函数名拼写错误**（下方实参即为错拼）→ 白名单应拦下。
// 期望：每个参与后端都在**加载期**精确拒绝，不得进入渲染。
// 用途：tools/CMakeLists.txt 的 `gpu_neg_typo` 用例（`scene_diff --expect rejected`）。
//
// 注意：本文件**不在 resources/shaders/ 内**，故不随库安装（`share/asg/shaders` 是随库分发的
// 契约资产，不该混入测试用的非法文件）；仅由 CMake POST_BUILD 部署到 scene_diff 运行目录。
#include "asg_abi.hlsli"

float4 asg_material(AsgFragmentIn f)
{
    return asg_sample_bass(f);
}
