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

子代理对 DG GL 后端源码的研究结论（**当时基线 `Source_v2.5.6`**；本节的怀疑已随 §7 修复作废，仅留排查痕迹）：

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

### 8.1 model_viewer -m gl：模型可见但贴图被拉成长竖条——仍遗留

与本次空首帧修复无关（模型本身已能绘制）。特征：女性模型表面被拉成竖向条纹（贴图按
错误坐标采样，色彩偏黄）。已排查线索：

- 同一 `record_traversal` + 同一 Image 数据：VK 显示正常 → 不是数据布局问题。
- 实验 K：在 `draw_geometry` 每几何重新 `SetPipelineState`（意图触发 GL program reapply
  刷新 VAO attribute pointer）——**无效**，竖条仍存在。排除 VAO 程序级缓存假设。

**怀疑根因**：**DG GL 后端对 PSO `LayoutElement` 多 BufferSlot（0/1/2）+ 三个独立 vertex
buffer 的 attribute pointer 绑定处理存在 bug**——GL 后端在多 mesh 共享同一 PSO/SRB 时，
多 BufferSlot 的 attribute 0/1/2 未能正确分别绑定到 `SetVertexBuffers` 的 slot 0/1/2，
导致后续 mesh 的 uv/color attribute 读到前一 mesh 的 buffer 或错位采样。

**修复方案（待实施）**：interleaved vertex buffer 重构——per mesh 拼 `pos+uv+color` 为单一
IMMUTABLE buffer（stride=32, attribute offset=0/12/24），PSO LayoutElements 改为
BufferSlot=0 + 三个 InputIndex。彻底绕开多 BufferSlot 路径。改动面：`create_pipeline_resources`
LayoutElements + `draw_geometry` 的 pos/uv/color 分支合并为 interleaved buffer 创建 + 单
slot SetVertexBuffers。工作量中等；需全后端回归（D3D/VK 已验证功能不能受影响）。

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

### 8.3 model_viewer -m gl「贴图竖条」根因彻底定位：DG GL 后端 per-draw 纹理切换缺陷（2026-09-05 归档）

§8.1 的"多 BufferSlot attribute bug"怀疑已证伪：PLS 已按 §8.1 方案重构为 **interleaved
单 buffer + 原生 GLSL 显式 location**，竖条仍在。经最小复现与逐层实验，**真正的根因是
DG v2.5.6 GL 后端在同一 PSO 下按 draw 切换纹理（不同 SRB）时，texture unit 绑定不生效**：
所有 draw 实际采样同一张贴图。

#### 最小复现（原保留在 `pls_data_bridge/resource/model/obj/test_2quad/`，2026-09-07 已随
§8.4 解决而清理删除）
2 个 quad + 2 张不同 JPG（texA=01 头发、texB=02 五官）。VK 显示左右各不同贴图；GL 两个
quad 都采样同一张。曾构造单 quad 版 test_quad 证明：**单纹理（内容为头发竖条纹）在 GL 下
正常显示**——即"竖纹"不是渲染错误，而是 female02 全身 mesh 都被绑到头发那张（01，竖向
发丝）→ 看起来像"贴图被拉成竖条纹"。

#### 逐层排除（均已实验证明正确，非根因）
- CPU interleaved 打包数据 / DG InputLayout 解析（off=0/12/20, stride=32）/ assimp 解码字节
- VS→PS varying 连接（固定 out=0 → PS 全黑，连接正确）
- `in_color` attribute 读白 / GPU 纹理内容（固定坐标采样=肤色）/ `texture()` 尊重坐标
- CPU 侧 SRB/纹理绑定**完美交替**（`[probe-bind]` draw0=A/draw1=B/draw2=A…每帧交替）
- 已试无效：DYNAMIC 纹理变量、MUTABLE+ALLOW_OVERWRITE、per-texture 独立 SRB、每 draw
  SetPipelineState、每 draw context Flush、GL 改用 HLSL（DG 官方转译路径）——**均无法让 GL
  端切换纹理**；InvalidateState 过激直接崩（FBO 推断失败）。GLSL/HLSL 均复现 → 与 shader
  源语言无关。

#### 结论与保留改动
- **结论**：DG GL 后端渲染状态层缺陷/限制（同 PSO 多 SRB 按 draw 切换纹理不重绑 unit）。
  VK/D3D 同代码正常。属 DG 后端问题，超出 PLS 代码层。
- **master 实测（2026-09-07）**：切到 DG master 分支（DiligentCore，2024-09→2026-09 持续维护，
  含 ShaderResourceCacheGL/inline constants 等大量重构）重新编译 pls，`test_2quad -m gl` **仍
  全部采样同一张**（API 完全兼容、零代码改动）。结合官方"不关心 OpenGL"表态 → 该问题在 DG
  设计上长期存在，无修复预期。唯一 PLS 侧绕开手段 = **纹理图集**（多贴图合成一张、UV 重映射，
  每帧只绑一张），未被采纳前 GL 后端多纹理不可用。
- **保留**：per-texture SRB 架构（`texture_srbs`/`ensure_srb`，DG 标准多纹理写法，VK/D3D
  受益）；`td.MipLevels = 1`（避免 DG GL sampler 强制 mipmap 变体采样垃圾 mip）。
- 调试探针已全部清理；`main.cpp` model_viewer 默认模型为用户本地调试路径，勿提交。

> **§8.3 已过时注记（2026-09-07）**：当时结论「唯一 PLS 侧绕开手段 = 纹理图集」已被更优方案推翻——
> **texture array 统一纹理路线成功落地**（见 §8.4），GL 端多纹理已恢复可用，无需图集/UV 重映射。

### 8.4 texture array 统一纹理路线——GL/VK 多纹理缺陷彻底绕开（2026-09-07 落地）

在 §8.3 确认「DG GL 后端 per-draw 切换纹理（同 PSO 多 SRB）不重绑 texture unit、master 实测仍复现、
无修复预期」后，放弃图集方案，改用 DG 官方（Tutorial05/09 同款）**`Texture2DArray` + 每对象 slice**：
让 GL/VK 走同一条**无纹理切换**路径，从结构上不再触碰 GL 缺陷路径。

#### 方案（`src/backend/record_traversal.cpp` 单文件改动）
1. **资源**：场景内所有贴图（RGBA8、MipLevels=1、sRGB 沿用）+ 1 个全白层（无纹理几何兜底，
   替代原白色 1×1 纹理）打包进单个 `TEX_2D_ARRAY`；尺寸取场景最大宽高（female02=512），小图
   bilinear 放大（新增 `bilinear_resize_rgba8`）。`slice_of_image` 维护 image 数据指针→层号。
2. **slice 传递**：per-vertex attribute（ATTRIB3，float）随 interleaved 顶点打包；stride 32→36
   （pos+uv+color+slice，offset=0/12/20/32），与 DG AUTO offset 顺序严格一致。
3. **绑定**：per-texture SRB 收敛为**单 SRB**（array SRV 绑 `g_tex`、MVP 绑 `SceneAttribs`），
   每 draw 只 Commit 同一 SRB → draw 间零纹理/零绑定切换。
4. **shader**：HLSL `Texture2DArray` + GLSL `sampler2DArray`，采样 `float3(uv, slice)`；GLSL 端
   属性 location 顺序与 InputLayout 一致（pos0/uv1/color2/slice3）。

#### 实施中修正的两个错位（同类教训）
- **slice 插入 color 之前**（CPU 打包 offset slice=20/color=24）与 DG AUTO offset（依 element 序
  连续，color=20/slice=32）不符 → 两端颜色读错（偏红/条纹）。修：slice 放内存末尾（offset 32）。
- **GLSL 属性 location 顺序颠倒**（slice@2/color@3，而 InputLayout 是 color@2/slice@3）→ GL 独有
  偏红+条纹。修：location 与 InputLayout/HLSL ATTRIB 顺序统一。

#### 验证
`model_viewer -m vk` 与 `-m gl` 画面一致且贴图正确（VK 与旧路径几乎相同；GL 竖纹/错贴图消失）。

#### 附带收益 / 残余
- 纹理绑定收敛为「1 个 SRV + 静态顶点 slice」，是后续 command 拆分多线程（Tutorial06/09 模式）
  录制的最优形态——每 worker 只读共享单 SRB，无纹理绑定竞争。
- 残余：256 等小贴图统一放大到 512 有轻微柔化（显存静态占用上升可忽略）；运行期出现新 image
  会触发 array 重建（`images_dirty` 机制，本帧先用白层兜底、下帧重建后恢复）。
- 注：§8.3 保留的 per-texture SRB 架构已被本方案取代删除（VK/D3D 虽受益但为统一架构一并收敛）。

### 8.5 per-draw uniform 在 GL 后端不可用——结论与架构影响（2026-09-09 归档）

§8.3 的缺陷（同 PSO 连续 draw 间按 draw 变化不被 GL 重放）不是纹理专属。E3-s-b 把
`slice` 从顶点属性迁到 per-draw uniform 时系统性验证了三种官方 per-draw 机制，GL 全部失效：

| 机制 | VK/D3D | OpenGL |
|---|---|---|
| 大 UBO + 槽 + `SetBufferOffset`（dynamic uniform offset） | ✅ | ❌（draw 间不切，全场景读到首槽 → 竖条纹） |
| 每 draw `SetBufferRange` 重选 UBO 范围 | ✅ | ❌（同上） |
| inline constants（`SHADER_VARIABLE_FLAG_INLINE_CONSTANTS` + `SetInlineConstants`，
  VK push / D3D12 root / GL 模拟 CB） | ✅ | ❌（VK 正常对照、GL 全部 draw 仍用首几何值 → 竖条纹） |

其中 inline constants 的 GL 模拟在 DG 源码上按 draw 更新（
`PipelineResourceSignatureGLImpl::UpdateInlineConstantBuffers` 每个 draw 重传共享 CB），
实测仍不生效——同 §8.3 结论：**该 DG GL 后端对「同一 PSO 连续 draw 之间」的任何变化
都不按 draw 重放**，VK/D3D 同代码正常。官方把 GL 定位为 legacy 模拟后端、不按 draw
同步的资源差异在本项目可视为不可用。

**架构结论**：per-draw uniform / 每对象 uniform 分化在 DG GL 后端系统性不可行。材质/
slice 等「每几何一份、draw 内恒定」的差异改用**顶点属性冗余表达**（attribute 路线）：
每个几何的常量按顶点重复打包（与 DG 官方 Tutorial05_TextureArray 的 per-vertex slice
同款惯例），四后端一致。落地：
- E3-s-b（slice 上移 per-draw uniform）**整体回退**（2026-09-09，未提交，保留 E3-s-a
  多 SRB）；slice 继续走顶点属性；
- E.3 材质参数（`base_color_factor`）按 attribute 路线折进每顶点 color 打包
  （`geometry_cache` / `material_util`），`tools/material_diff` 四后端一致验收。

---

## 9. 附录：早期黑屏排查归档（原 `docs/debug_black_screen.md`，2026-08，该文件已删除）

> **归档说明**：原记录写于「native GLSL + 分离数组顶点缓冲」时代，相关代码路径（分离式顶点
> slot、GLSL shader 路线）已随架构演进（**单一 HLSL + interleaved 顶点 + texture array**）整体
> 重写，原记录的多数坑已失效。原文已并入本节、独立文件已删除；下方仅保留**对当前仍然有效**的
> DG 通用约束，失效项一句话留痕。

### 仍然有效（DG 通用约束）

- **UBO 变量必须声明为 `DYNAMIC`**：`SHADER_RESOURCE_VARIABLE_TYPE_STATIC` 下
  `GetVariableByName` 返回 null，无法逐帧绑定（`SceneAttribs` 即用 DYNAMIC）。
- **GL 后端必须 `UseCombinedTextureSamplers = True`**：OpenGL 强制要求；当前
  `scene_pipeline.cpp` 仍照此设置。
- **`USAGE_IMMUTABLE` 缓冲的 `Size` 必须精确等于初始数据大小**：DG `ValidateBufferInitData`
  不允许向上取整；数据变化即按新大小重建。
- **D3D12 动态缓冲使用前必须 Map**：否则触发 `DvpVerifyDynamicAllocation` 断言；deferred 并行
  路径下须在**录制该 draw 的 context** 上 Map（见 CHANGELOG 里程碑 E 踩坑）。

### 已失效（勿再参考）

- GL `SeparablePrograms` 未启用导致 UBO 不绑定——§7 已证真正根因是「空首帧破坏 GL 状态」
  （空 view 直接返回即可），与 separable 开关无关。
- native GLSL 源不能写 `#version`——属已废弃的 GLSL 路线约定，现统一 HLSL。
- GL `g_tex` 临时移除、y 翻转方向未定论——均为当时诊断中间态，结论已随 NDC 翻转适配与
  texture array 路线落定。

### 8.6 离屏渲染与读回（v4 F.1 对拍基建，2026-09-11 落地）

`RenderEngine::initialize_offscreen` + `render_to_image`（四端离屏出 `pls::Image`）落地时确认的
GL 侧事实（其余三端无额外约束）：

1. **GL 仍需真实窗口**：DG 的 OpenGL 后端没有「无窗口创建设备/上下文」API
   （只有 `CreateDeviceAndSwapChainGL` / `AttachToActiveGLContext`），`EngineGLCreateInfo.Window`
   必须给 HWND（Win32 走 `GetDC(hWnd)`）。→ 离屏对拍在 GL 端用**隐藏 GLFW 窗口**提供 HWND，
   DG 自己建 GL context（与 `pls::Window` 同一做法）。
2. **只能映射 `USAGE_STAGING` 纹理**：`DeviceContextGLImpl::MapTextureSubresource` 对非 staging
   纹理直接 `LOG_ERROR "Only staging textures can be mapped in OpenGL"`。→ 读回统一走
   `CopyTexture(color → staging)` + Map，而不是直接映射渲染目标纹理（VK/D3D 本可直映，但为
   四端一致统一走 staging）。
3. **`CopyTexture` 的 GL 实现其 Y 轴是反的**：GL 的 `glReadPixels` 原点在左下（GL 约定），
   DG 的 `CopyTexture(default→staging)` 直接以该行序填充 staging，而 D3D/VK 的行 0 是图像顶部。
   → **读回时必须按后端翻转行序**（`render_engine.cpp` 仅对 OpenGL 翻转）。不翻转时 GL 出图
   与其它端**垂直镜像**；症状极具迷惑性：整图均值完全相同、却有 ~18% 像素超限、max≈186
   （镜像不改变像素集合，只重排，故均值不变）。窗口显示路径不受影响（DG 的 viewport 适配处理）。
4. **staging Map 需要显式同步**：VK/D3D12 下 DG 不会在 Map staging 时等 GPU
   （官方警告 "backend never waits for GPU when mapping staging textures for reading"）→ 拷贝后
   `EnqueueSignal(fence)` + `Flush` + `fence->Wait(value)`；`FENCE_TYPE_GENERAL` 在 **D3D11/GL
   创建会失败**（`Failed to create Fence`），故只在这两个后端创建 fence，D3D11/GL 的 Map 本身同步。
5. 离屏颜色格式仍用 `TEX_FORMAT_RGBA8_UNORM_SRGB`（与窗口交换链一致），GL 的读回字节与
   VK/D3D 一致（无额外的 sRGB 编解码差异）；PSO 的 RTV/DSV 格式改由 `RenderTargetDesc` 传入，
   不再直接依赖交换链。

### 8.7 分叉后的现代端约束（v4 F.2a，2026-09-11 落地）

F.2 把「每 draw 可变状态如何送达 shader」按后端切开（`RenderPath`：默认现代端 per-draw uniform
槽，GL 走 attribute 折入）。现代端落地过程中实测确认的 5 条硬约束（**均为静默失败或断言，勿改回**）：

1. **D3D11：不能用 `USAGE_DEFAULT` + `UpdateBuffer` 写已绑定为 CBV 的槽缓冲**。
   `UpdateSubresource` 对「已绑定为 CBV」的 buffer 不生效 → 槽内容保持 0 → world 矩阵全零 →
   顶点退化 → **画面只剩背景色且无报错**。改用 `USAGE_DYNAMIC` + `Map` 写入。
2. **D3D11 deferred context：`Map` 只接受 `MAP_FLAG_DISCARD`**。`MAP_FLAG_NO_OVERWRITE` 会直接
   失败（DG 断言 `Failed to map buffer '…'`）。因此不共享槽缓冲，而是**每录制路径一块**（与 SRB
   索引一一对应），DISCARD 整块即安全（未写入的尾部槽不会被任何 draw 引用）。
3. **D3D11 deferred context：不能在「已 Commit（绑定为 CBV）之后」再 Map 同一块槽缓冲**。
   故槽写入必须先于任何 `CommitShaderResources`：`ModernPath` 采用两阶段——
   ① CPU 准备槽数据（`fill_draw_item` + slice）；② 每路径一次 Map 写完区间内所有槽 →
   逐 draw 只 `SetBufferOffset` + Commit + Draw。
4. **`SetBufferOffset` 必须配合 `SetBufferRange`，不能 `Set(整块 buffer)` 后叠加偏移**。
   DG 的 `VerifyDynamicBufferOffset` 要求 `base + range + dynamic_offset ≤ buffer size`；
   绑整块（64KB）后再加偏移必然越界断言。正确写法：`SetBufferRange(buffer, 0, payload_size)`
   + 每 draw `SetBufferOffset(slot * slot_size)`。
5. **shader 不能用条件编译做双变体**。DG 的 HLSL→GLSL 转换对「含 `#ifdef` 的双 `main` 源」
   不稳定——实测 GL 报 `error C7527: OpenGL requires main to take no parameters` 与结构体成员
   错配。改为**一变体一文件**：现代端曾为 `record_vs.hlsl`/`record_ps.hlsl`（读槽），
   GL 端为 `record_vs_gl.hlsl`/`record_ps_gl.hlsl`（读顶点属性），语义靠两文件同步维护。
   **F.4b 起现代端已合并为单文件双入口 `record.hlsl`**（`#pragma vertex`/`#pragma fragment`，
   由 PLS 加载器切分下发）——即该缺陷的最终解法是"把切分责任从 DG 转译器移到 PLS 一侧"，
   而不是依赖转译器的条件编译能力。
6. **GL 端不支持自定义着色程序**（v4 F.4b-2）：T2a 自定义 PS 只覆盖 VK/D3D11/D3D12——
   用户 PS 写的是 `g_base_tex.Sample(g_base_sampler, uv)`，而 GL 端是 `g_tex`（`Texture2DArray`）
   + 顶点折入的 slice，二者无法直接互换。`GlCompatPath::reject_custom_shaders` 对带
   `Material::shader` 的几何**按名告警一次**并回退内置着色——**显式拒绝**而非"碰巧没实现"
   （否则将来有人补上加载路径，会踩到"GL 报 `缺少契约资源名 g_tex`"这种不可理解的失败）。
   要让同一份用户 shader 在 GL 端生效，需走 **T1 契约轨**（`pls_*()` 函数 ABI，未实现）。
   注：`ShaderCreateInfo.Macros` 传宏本身可用（宏生效）——问题是**同一文件内两份 main/结构体**。

**验收**（`scene_diff` 三场景四端，`--threads 0` 与 `--threads 4`）：现代三端逐通道 max=0；
GL↔VK max ≤5（transform 场景的旋转矩阵在 CPU 折入 vs GPU uniform 两条路径上的浮点差），
全部落在同源档 ≤3 / 跨实现档 ≤8 内。

### 8.8 分叉后的现代端纹理与材质绑定（v4 F.2b，2026-09-11 落地）

F.2b 把现代端的纹理组织与绑定切到标准形态（独立纹理 + per-material SRB），GL 侧继续走
双 Texture2DArray + 顶点折入。本节记实测约束与跨实现容差的最终校准。

1. **GL 顶点布局扩展必须同步 PSO 的 InputLayout**：F.2b 给 GL 顶点加了 `emissive_slice`(ATTRIB5)
   与 `emissive 系数`(ATTRIB6)，stride 48→64。只改打包、忘改 `ScenePipeline` 的 LayoutElement 时，
   属性错位导致 GL 画面大面积错乱（实测 toycar 99.5% 像素不同、max=255）。两处必须同步
   （`vertex_layout.h` 有注释提醒）。
2. **per-material SRB / 纹理缓存不能在 worker 线程写**：DG 的 `CreateShaderResourceBinding` 与
   纹理创建都不是线程安全的缓存操作；worker 录制期用 `map::operator[]` 插入会竞态（实测
   `--threads 4` 直接无输出/崩溃）。做法：**主线程预热**（`create_if_missing=true`）建齐所有
   (材质 × 录制路径) 的 SRB 与纹理，worker 只查缓存（`false`，未命中报错跳过该 draw）。
3. **DG 过滤枚举名**：`FILTER_TYPE_NEAREST` 不存在——对应值是 `FILTER_TYPE_POINT`
   （`pls::Filter::Nearest` 映射它）。
4. **emissive 两端形态差异**（同一语义、两套送达）：
   - 现代端：`g_base_tex`/`g_emissive_tex` 独立纹理（含 CPU box-filter mip）+ `g_base_sampler`/
     `g_emissive_sampler`（per-material，`UseCombinedTextureSamplers = False`），系数走 DrawItem 槽；
   - GL 端：两个 `Texture2DArray`（base / emissive，各含白层）+ 顶点 `emissive_slice` 与
     `emissive` 系数折入（stride 64），采样器仍是 PSO 内烘焙的 immutable linear。
   GL 端**无 mip**（小图放大），该差异计入跨实现档。
5. **跨实现容差最终校准**：GL↔VK 的差异集中在几何**边缘像素**（两条路径浮点顺序不同 → 边缘落在
   不同三角形覆盖，单像素差可达 255），占比 0.63%~1.46%、视觉无感 → 判定改为
   「**超限像素占比 ≤ 2%**」（`scene_diff --gl-over`）。同源档（VK/D3D11/D3D12）保持逐像素严格
   （超限占比必须为 0，实测 max=0）。

### 8.9 槽位通道与帧生命周期（v4 F.3，2026-09-11 落地）

F.3 把现代端 per-draw 数据从「每路径一块 64KB 槽缓冲（上限 256 draw）」升级为**槽位通道**：每路径
一组 64KB 块，块数按帧的 draw 数**按需增长**。落地时实测确认 4 条约束（**均为断言或静默失效，勿改回**）：

1. **单块不可能大于 64KB**（D3D11 constant buffer 硬上限 `D3D11_REQ_CONSTANT_BUFFER_ELEMENT_COUNT`）
   → 容量只能靠"多块"而非"更大的一块"。帧内第 i 个 draw（**路径局部**序号）落在 块 `i/256`、
   槽 `i%256`；容量 = `k_draw_item_slots_per_block (256) × k_draw_item_max_blocks (64) = 16384` draw/路径。
2. **每帧 `Map(DISCARD)` 之后，SRB 里的变量绑定必须刷新**：动态缓冲的分配按帧管理，`FinishFrame`
   之后上一帧的分配即失效；绑定仍指向旧分配时 DG 断言
   `Dynamic allocation of dynamic buffer ... in frame N is out-of-date. Note: contents of all dynamic
   resources is discarded at the end of every frame. A buffer must be mapped before its first use in
   any frame.`
   ⚠️ **但不要逐 draw 重绑**：重复 `Set` + `SetBufferRange` 会让 DG 无法复用已提交的绑定——实测同场景
   （1600 draw）CPU 提交从 **17.3ms → 33.2ms（约翻倍）**。做法：按「本帧该 SRB 是否已绑过这个块」
   备忘（`slot_binding_memo_`，**每录制路径一份**——worker 并发录制时各写各的，避免同一个 map 竞态），
   只在首次 / 换块时刷新，块内仍只 `SetBufferOffset`。
3. **离屏路径必须显式 `FinishFrame`，且每个 deferred context 各调一次**：DG 的动态内存是在"帧结束"
   回收的，窗口路径由 `Present` 内部触发；离屏（`RenderEngine::render_to_image`）不 Present → 不调用
   则动态堆只增不减。且 **deferred context 各自的动态分配由各自的帧计数管理**——只对 immediate
   context 调用时，Vulkan 多 worker 下实测逐帧吃光堆（`Space in dynamic heap is exhausted`，
   `--threads 4` 必现）。时机：本帧全部命令（含 deferred 提交的 command list）已
   `ExecuteCommandLists` + `Flush` + fence 等待**之后**。
4. **VK 动态堆尺寸要跟上 F.3 的容量**：单帧槽数据上限 4MB（64 块 × 64KB），DG 默认
   `DynamicHeapSize = 8MB` 在「2 帧在途 + 上传」下余量偏紧 → `render_engine` 显式设为其 2 倍 + 4MB
   余量（下限保持 8MB）。`EngineD3D12CreateInfo` **没有**该成员（D3D12 动态内存下一帧即回收），
   故只对 Vulkan 设置。

> **仍存在的边界**：容量仍是**硬上限**（16384 draw/路径），超出即报错并截断；未做"帧内分批提交
> （Finish/Execute 后复用块）"的无界方案。GL 端不参与槽位通道（仍走顶点折入）。

### 8.10 GL 后端**不应用 PSO 的光栅状态（剔除）**（v4 收官补齐时实测，2026-09-12）

**现象**：v4 收官补齐 `Material::double_sided` 时，对 GL 端做与 VK 同样的**反证**——把 GL 路径
**两份**内置 PSO 的 `CullMode` **无条件**设为 `CULL_MODE_FRONT`（剔除正面）后重建，
`scene_diff --scene materials --backends gl` 的输出与基线**逐位相同**
（`mean rgb = (90.69, 106.49, 142.18) content = 13.78%`）；而**同一反证在 VK 上立即改变画面**
（89.83 vs 90.69）。

**结论（实测）**：**DG 的 GL 后端不响应 PSO 里的 `RasterizerDesc.CullMode`** —— `CULL_MODE_BACK`
与 `CULL_MODE_FRONT` 都得到与"完全不剔除"相同的画面。故在 GL 端：

- `Material::double_sided` 的 PSO 变体**会照常创建**（缓存/`UserShaderState` 逻辑不变），但**无视觉效果**；
- GL 端行为等价于**始终双面渲染**（与 v4 之前完全一致 → **零回归**，但也**拿不到剔除收益**）；
- ⚠️ **不是"OpenGL 不支持剔除"**（`glCullFace` 原生支持）——是 **DG 的 GL 后端没有把它映射下去**，
  与 §8.3 / §8.5 同属"legacy 模拟后端能力不完整"这一类。
- **旁证（同源疑点）**：GL 端 `--scene t1` 的「builtin vs T1 = max 0」**不能证明 T1 PSO 真被使用**
  ——T1 是内置效果的逐位复刻，若切 PSO 在 GL 上静默失效，两者画面**也**会相同。即该判据在 GL 侧
  **无判别力**（仍需一个"用户 shader 明显改变画面"的 GL 用例才能验证切 PSO 的有效性）。

**待澄清（未做）**：无法从外部区分"完全忽略 `CullMode`"与"仅在 `CULL_MODE_FRONT` 上失效"——
但既然本次实现里 `false → CULL_MODE_BACK` 亦得到不剔除的画面，"忽略"是最简一致解释。

**对能力边界清单的含义**：GL 端再添一条 —— **面剔除（含逐材质单/双面）在 GL 端不生效**。若将来
GL 画面必须反映单/双面，只能在**几何或着色器层**解决（按 `double_sided` 生成两套几何 / 翻转背面
法线），**不能依赖管线状态**。

### 8.11 跨后端通用约束与踩坑（历史归档，2026-09-12 自 `CHANGELOG.md` 搬入）

> 本节点为 CHANGELOG 精简（D84「每步 ≤30 行」）的搬迁落点：收录**别处没有**的踩坑根因。
> 已在 §8.3 / §8.5 / §8.6 / §8.7 / §8.8 / §8.9 记录的内容**不在此重复**（如 D3D11 槽缓冲
> `USAGE_DYNAMIC`、`MAP_FLAG_DISCARD`、`SetBufferOffset` 须配 `SetBufferRange`、动态缓冲绑定时效、
> `FinishFrame`、GL 离屏读回行序等）。

**生命周期与内存**

1. **worker contexts 指针悬垂**（里程碑 E，`0xDD`/`0xCD` 填充值）：`RenderEngine::initialize` 把
   `dg_context.worker_contexts` 指向 `if` 块内**局部 vector** 的 `raw.data()`，而
   `make_unique<RecordTraversal>` 在块外调用 → traversal 读到已释放/被复用的内存，deferred
   `Begin`/`AddRef` 处 AV。修：`raw` 声明**移出块**，生命周期覆盖构造调用。
2. **DYNAMIC 缓冲必须在"录制该 draw 的那个 context"上 Map**（DG Vulkan
   `DvpVerifyDynamicAllocation` 校验）：deferred 路径下把 MVP Map 移入各 worker 的 deferred context
   完成；单线程路径保留 immediate context 上 Map。
3. **窗口启动白闪**：窗口创建即 `glfwShowWindow`，首帧渲染前暴露空窗口 → 改为**隐藏创建**，首次
   `render_frame` Present 完成后再显示。

**并发**

4. **缓存并发写**（F.2b）：worker 录制期若往 per-material SRB / 纹理缓存插入（`map::operator[]`）
   会竞态（实测 `--threads 4` 无输出/崩溃）→ 改**主线程预热**（`create_if_missing=true`），worker
   只查（`false`，未命中报错跳过）。
5. **空子区间的 worker 不能完全不设 PSO**（F.4b-2）：改为"仅 PSO 变化时切换"后，空子区间 worker
   一次都不设 PSO → 其**空 command list 提交时进程崩溃**（`0xC0000005`；toycar + `--threads 4`
   必现，materials 因每 worker 都有 draw 而不触发）。修：**外层先设一次内置 PSO**。

**资源绑定与反射**

6. **「声明但未使用」的资源会被编译器剔除**（F.4b-2）→ `GetVariableByName` 返回 null；若一律判失败
   → SRB 创建失败 → 整批 draw **静默跳过**（当时三端都是空画面，却因"三端一致"而对拍**假 PASS**）。
   修：核心变量（`SceneAttribs` / `LightParams` / `DrawItem`）严格，**纹理/采样器容忍缺失**（跳过绑定）。
7. **`g_tex` 的 `MUTABLE` 不能在同一 SRB 上重复绑非空资源**（里程碑 D）→ 改 `DYNAMIC`。
8. **DG 过滤枚举名**（F.2b）：`FILTER_TYPE_NEAREST` **不存在**，对应值是 `FILTER_TYPE_POINT`。

**顶点布局 / 打包 / 上传**

9. **纹理上传的 `Stride` 是 row pitch**（里程碑 C）：DG 期望 `width × value_size`，不是元素 stride；
   写错在 Vulkan 断言 `stride is too small`。
10. **枚举数值不对齐禁止强转**（里程碑 C）：`pls::Filter`/`AddressMode` 与 DG
    `FILTER_TYPE`/`TEXTURE_ADDRESS_MODE` 数值不同（0 起 vs 1 起）→ 必须 switch 显式映射。
11. **索引类型不能写死**（里程碑 D）：`DrawIndexed` 写死 `VT_UINT16` 而桥层用 `UIntArray`（uint32）
    → 顶点乱连；按 `indices->value_size()` 动态选型。
12. **兜底缓冲不能定额**（里程碑 D）：固定 256 顶点兜底缓冲遇真实模型（几千顶点）即 assert → 按需创建。
13. **GL 顶点布局扩展必须同步改 InputLayout**（F.2b）：打包 stride 48→64 后忘改 PSO 的 LayoutElement
    → 属性错位 → GL 画面大面积错乱（toycar **99.5%** 像素不同）。两处必须同步（见 `vertex_layout.h` 注释）。
14. **obj 的 V 方向**（里程碑 D）：obj 与 DirectX 的 V 约定相反 → import flags 加 `aiProcess_FlipUVs`。

**shader 契约与轨道判定**

15. **GL 的 PSO 模板要求契约常量数组 `static`**（F.4b-4）：T1 复用 `create()` 装配的
    `GraphicsPipelineStateCreateInfo`（只换 `pPS`），该结构体内是**指向**布局/资源变量/sampler 数组的
    **指针** → 若数组是普通局部变量，`create()` 返回后悬垂。改 `static`（3 处）后才可安全复用。
16. **`UseCombinedTextureSamplers` 两端相反**（F.4b-4）：GL 必须 `True`、现代端必须 `False`
    （见 §3.6）——两条落地路径分别照此设置，勿张冠李戴。
17. **轨道判据必须在 `#include` 展开前做**（F.4b-4）：展开后 ABI 头内容混入用户源，`forbidden` 检查
    会把**合法输入误判为违约**（第 2 轮对抗审查的 HIGH，见 `planning/t1_contract_abi.md` §10）。
18. **改 shader 不重建 → A/B 假阴性**（F.4b-3）：运行期从 **exe 目录**的 `shaders/` 加载（`resources/shaders`
    由 POST_BUILD `copy_directory` 部署），改源文件不重建则部署副本未更新 → 首次 A/B 得到"哈希完全相同"
    的假象。做法：**重建**，或设 `PLS_SHADER_PATH=<repo>/resources` 直接读源码树。
19. **"渲染成功 / PASS" 不能证明轨道生效**（F.4b-3）：契约拒绝后是**回退内置**（不是报错退出），两种
    情况下都"正常出图"→ 必须靠轨道日志 / `UserShaderState` 三态区分（T2a 同理）。

**工具与平台**

20. **`NOMINMAX`**（F.1）：工具/示例引入 GLFW（→ `windows.h`）带来的 min/max 宏会破坏
    `std::min/std::max`，须在**文件最前**定义（库内已全局定义，工具/示例需自行定义）。
