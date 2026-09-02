# GL 端 MVP UBO 读为零 —— 排查记录（未解决，下里程碑处理）

> 状态：**已接受现状收尾**（2026-09）。OpenGL 后端几何可正常绘制（三角形位置正确），但
> **MVP uniform（`cbuffer SceneAttribs { float4x4 g_mvp; }`）在 GL shader 内恒读到全零矩阵**。
> D3D11 / D3D12 / Vulkan 三端用同一份代码 + 同一 MVP 数据均正常。已做大量黑盒二分，
> 确认问题位于 DG GL 后端 UBO 绑定/反射层与 PLS PSO 资源布局交互的具体环节，超出黑盒能力，
> 记录全部线索后收尾，下里程碑再处理。

---

## 1. 现象与已确认事实

- model_viewer / viewer 四个后端中，GL 无几何画面；但窗口清屏背景色正常可见。
- GL 端 draw_calls 正确（15 个 mesh / 2 三角形均提交），无任何 DG ERROR。
- 已确认 GL 下**三角形能画出来**：让 VS 顶点位置直通 NDC（`pos = float4(vs_input.pos,1)`），
  三角形正常显示 → **顶点缓冲/attribute/纹理/PSO/draw 全链路 GL 正常**。
- 把 `g_mvp` 对角线编码为输出颜色探针（MVP 传 scale(0.5)）：三角形显示但**纯黑**，
  说明 `g_mvp` 在 GL shader 里读到的是 **全零矩阵**（UBO 数据从未绑定/到达 shader）。
- 同一份 CPU 侧 MVP 矩阵在 D3D/VK 后端 shader 读取正确（三端正常显示模型）。
- 结论：**问题 = PLS 主 PSO 的 `SceneAttribs` uniform buffer 在 GL 后端没有真正绑定到
  shader 的 uniform block**（GLSL 里 block 停在默认 0 / 未初始化 → 读 0）。

## 2. 已尝试并**排除**的路线（全部无效，勿重复尝试）

| 路线 | 做法 | 结果 |
|------|------|------|
| 深度设置 | DepthEnable=True+GREATER+ClearDepth 0 / False / 不绑 dsv | 均无关（顶点直通后仍能画三角形；MVP=0 与深度无关） |
| 首帧 Present | 首帧仅 clear+Present 会坏 GL 交换链使后续 draw 丢 | **这是另一个真实 bug，已单独修复**（见 §4） |
| ZeroToOneNDZ | 引擎设 true/false 各试 | 无关（false 下探针仍全 0） |
| MVP buffer Usage | USAGE_DYNAMIC+每帧 Map DISCARD / USAGE_DEFAULT+每帧 UpdateBuffer / 只写一次静态 | 上传方式无关（均读 0） |
| MVP buffer 内容 | 单位矩阵 / 真实 camera MVP / 纯 scale(0.5) / 对角线编码探针 | CPU 值都正确 dump 到；shader 全读 0 |
| MVP 计算 | Camera::projection×view_transform 逐帧 dump | 矩阵本身正确（列主序，含透视/平移） |
| 深度绑定 | SetRenderTargets 绑 dsv / 不绑 | 不绑 dsv 会另坏 VK/GL（已修，恢复绑 dsv） |
| GL 引擎特性 | SeparablePrograms 启用、UseCombinedTextureSamplers=True | 均已设；仍读 0 |

## 3. 曾有效（但与主线无关 / 阶段性）的观察

- `gl_minimal`（独立最小工程，**同一个 DG GL 后端 + 几乎相同的 cbuffer/DYNAMIC variable/
  DYNAMIC UBO 写法**）在 GL 下正常读到 MVP → 说明 DG GL 后端本身支持本用法，是 PLS 侧
  某个细节与之不同导致。
- GL 下 draw 命令确认到达 DG（frame 统计 draw_calls>0）。
- 首帧「窗口显示后仅 ClearRenderTarget+Present」会破坏 GL 交换链 → 后续 draw 全丢（已修）。

## 4. 已确认修复（保留）

1. **首帧 Present 跳过**（`window.cpp` / `render_engine.cpp` / `render_engine.h`）：
   Window 构造里 ShowWindow 后首帧 `render_frame(空 view)` 前设 `set_skip_next_present(true)`，
   让首帧只 ClearRenderTarget、不 Present；等 run 循环第一帧（有几何）再一起提交。
   修复 GL 首帧空提交导致后续帧绘制全部被丢弃的问题。
2. **SetRenderTargets 必须绑 dsv**：PSO `DSVFormat` 取交换链深度格式时，绑定空 DSV 会让
   Vulkan 报 render pass 不兼容、GL FBO 不完整（gl_minimal 注释同样警告）。

## 5. 最终怀疑目标（下里程碑切入点）

子代理对 DG GL 后端源码的研究结论（`Source_v2.5.6/.../GraphicsEngineOpenGL`）：

1. **`PipelineResourceSignatureGLImpl.cpp:327-329` `ApplyBindings`/`ApplyUBBindigs` 静默跳过**：
   若 GLSL 转译后的 uniform block 名/ShaderStage 与 PSO 签名里声明的资源
   （`{SHADER_TYPE_VERTEX,"SceneAttribs",DYNAMIC}`）**匹配不上**，`glUniformBlockBinding`
   从未被调用 → buffer 绑到 signature 分配的 slot X，但 shader block 停在默认 binding →
   **无 GL 错误、命令正常、UBO 读 0**。这与现象完全吻合。
   下里程碑第一步：**打印 DG shader/PSO 资源反射**（block 实际名/所在 stage/绑定点），
   对照 PLS 声明的资源名 `SceneAttribs`，确认是否错配。
2. **`GLProgram::m_BindingsApplied` 一次性绑定**（`GLProgram.cpp:175-198`）：同一 GLProgram
   被绑定点不同的 PSO 复用时，Release 下静默沿用旧 binding（多 PSO / 多签名场景触发）。
3. DG GL 后端 UBO 路径在 separable program 与 HLSL→GLSL 转译下对 cbuffer 的处理差异，
   可能与 GL 引擎 `ShaderResourceQueries`/`SeparablePrograms` 状态有关（均已 ENABLED，仍需复核）。
4. PLS 与 gl_minimal 的 PSO 资源声明差异点（值得逐字段核对）：gl_minimal `g_tex` 变量为
   `MUTABLE`，PLS 为 `DYNAMIC`；PLS 多 `ImmutableSampler g_tex`；其余 VS/PS 文本语义相同。

## 6. 下一里程碑建议步骤

1. 在 GL 下打印 PLS 主 PSO 的 shader 反射（`pPSO->GetResourceSignature` 或 shader
   `GetConstantBufferDesc` / `GetResourceDesc`），拿到 uniform block 实际名字与 stage。
2. 用该实际名重写 PSO `ResourceLayout.Variables`（或反向改 cbuffer 名），再做 g_mvp 颜色探针。
3. 若仍读 0，改用非 cbuffer 方案绕过：VS 直接声明 4 个 `uniform vec4 g_mvp_rows[4]`（或用
   DG constant buffer 而非 cbuffer 语义），验证是否能绕开 UBO block 绑定。
4. 对照 DG issue/示例：确认是否 DG 2.5.6 GL 后端 + 当前 HLSL/glslang 版本有已知 bug。
5. 修复后恢复 GL 深度基线：ZeroToOneNDZ=true + DepthEnable=True + GREATER + ClearDepth 0.0。
