# GL 端「无几何 / MVP UBO 读为零」—— 排查记录（已解决）

> 状态：**已解决（2026-09）**。根因不在 MVP uniform 绑定，而在 **Window 构造的空首帧
> （ShowWindow 后立即 render_frame(空 view)：create_pipeline_resources + SetPipelineState +
> Clear + Flush、不 Present）在 DG OpenGL 后端破坏状态**，导致后续 Draw 提交但像素不上屏
> （viewer/checker_texture/model_viewer -m gl 只有背景色）。此前的 set_skip_next_present
> （跳过首帧 Present，见 §4.1）只修了表象；真正的修复是「空 view 时 RecordTraversal::record
> 直接返回、Window 构造不再渲染空首帧」（见 §7），改动后四后端全部正常，当初观察到的
> 「MVP 读 0」疑云（顶点直通可画、带 MVP 全黑）随之消失——是同一空首帧破坏的后遗症。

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

1. **首帧 Present 跳过**（已废弃，2026-09 由 §7 取代）：曾用「空首帧清屏 + 跳过 Present」
   规避 GL 交换链被 Clear-only 帧破坏；但空首帧内的资源初始化 + SetPipelineState + Flush
   在 GL 后端同样破坏状态（§7），故该 workaround 已连同 `set_skip_next_present` API 一起移除。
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

> 注：§5/§6 的怀疑（资源签名静默跳过 UBO 绑定等）随 §7 修复已无需继续验证——gl_minimal
> 实验 A 曾证明「ZeroToOneNDZ + DepthEnable + GREATER + ClearDepth(0.0)」组合在 GL 下能正常
> 显示（含真实 MVP），最终根因是空首帧而非 UBO 绑定。

## 7. 根因修复落地（2026-09，取代 §4.1）

排查过程：gl_minimal（raw DG，GL 正常）逐步搬入 PLS 的深度管线/空首帧/viewport/scissor/
DYNAMIC 变量等差异均无法复现黑屏；最终用 viewer -m gl 加 `[probe]` 日志确认 Draw 提交但
像素不上屏，再以「Window 构造空首帧整体 #if 0」一次性复现「去掉空帧即恢复显示」，锁定根因。

落地改动：

- `RecordTraversal::record`：`view` 为空时**直接返回**——不初始化资源、不清屏、不 Flush；
  PSO/SRB/白纹理/MVP 的惰性初始化推迟到首个带 view 的帧。
- `Window::Window`：ShowWindow 后**不再渲染空首帧**（删除 `render_frame(ref_ptr<View>{})`）。
- `RenderEngine`：删除 `set_skip_next_present` API 与首帧跳过分支，record 后直接 Present。
- `gl_minimal`：排查期实验改动已全部回退，保持原样。

验证：viewer/checker_texture/model_viewer 在 D3D11/D3D12/Vulkan/OpenGL 四后端全部正常
（model_viewer GL 见 §8.1），MVP uniform 正常读取。

## 8. 后续工作（2026-09 记录）

### 8.1 model_viewer -m gl：模型可见但贴图被拉成长竖条——已修

#### 现象
女性模型表面被拉成竖向条纹（贴图按错误坐标采样，色彩偏黄/偏棕）。

#### 排查过程与最终根因
- 同一 `record_traversal` + 同一 Image 数据：VK 正常 → 排除数据布局问题。
- interleaved 单 buffer（对齐 DG 官方）→ 仍竖条；显式 stride/offset → 仍竖条；AUTO → 仍竖条。
- `[probe-layout]` 打印确认 PSO desc 的 stride=32 / offset=0/12/20 **全部正确** → 排除 VAO
  attribute 绑定与顶点布局问题。
- 最终定位：**DG 的 HLSL→GLSL 转换在 GL 端对多 attribute 语义（`ATTRIB0/1/2`）的 layout
  location 映射错误**——导致 GL shader 把 position 数据当 uv 采样，整模型 UV 异常、贴图被
  压成竖条纹。DG 官方示例（Tutorial03 只用 2 attribute：pos+uv）未覆盖该多 attribute 路径。

#### 修复（2026-09）：GL 端改用原生 GLSL 着色器源
- `DgContext` 增加 `is_gl` 标志（由 `RenderEngine::initialize` 按 backend 置位），传给
  `RecordTraversal`。
- `record_traversal.cpp`：GL 后端用**原生 GLSL** VS/PS（显式 `layout(location=0/1/2)`），
  其他后端保持 HLSL；`create_pipeline_resources` 按 `use_glsl` 选择语言与源码。
- GLSL 源要点（对齐 DG 官方 GLSL 约定）：不带 `#version`（DG 自动 prepend）；separable
  shader 下顶点着色器需显式重声明 `out gl_PerVertex { vec4 gl_Position; }`。
- 同时落地 interleaved 顶点布局（per-mesh 单 IMMUTABLE buffer，pos+uv+color stride=32，
  官方 Tutorial03 单缓冲写法），替代原三个独立 buffer + 三个 BufferSlot。

#### 验证
`model_viewer -m gl` 贴图正确（衣服纹理正常，无竖条）；viewer/checker_texture/model_viewer
四后端均正常。GL 与 VK 的 sRGB 纹理 decode 仍有极细微亮度差异（DG 后端差异，纹理映射正确）。

### 8.2 所有 GL 实例纯色背景与其他后端不一致——已修

#### 根因
GL 默认 UNORM 表面与其他后端 UNORM 显示路径不一致（GL 表面按 sRGB decode 显示 → 同一
写入值显示更暗）。直接改 GL 单端的颜色格式或解码行为无法简单对齐。

#### 修复（2026-09）
所有后端交换链 `sc_desc.ColorBufferFormat` 统一改为 `TEX_FORMAT_RGBA8_UNORM_SRGB`：
`render_engine.cpp` 的 `create_d3d11/d3d12/create_vulkan/create_opengl` 四个分支同步修改，
`record_traversal.cpp` 的 PSO `RTVFormats[0]` 跟随 swapchain desc 自动为 sRGB。
`gl_minimal` 同步改为 sRGB 表面，与 PLS 引擎保持一致。

#### 验证
viewer/checker texture/model_viewer 跨 GL/VK/D3D 后端背景色与三角形/棋盘格颜色均一致；
model_viewer GL 端纹理竖条问题（§8.1）独立于本修改项，未被本修复解决。
