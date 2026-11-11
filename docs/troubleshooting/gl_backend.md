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
- 结论：**问题 = asg 主 PSO 的 `SceneAttribs` uniform buffer 在 GL 后端没有真正绑定到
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
  DYNAMIC UBO 写法**）在 GL 下正常读到 MVP → 说明 DG GL 后端本身支持本用法，是 asg 侧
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
   对照 asg 声明的资源名 `SceneAttribs`，确认是否错配。
2. **`GLProgram::m_BindingsApplied` 一次性绑定**（`GLProgram.cpp:175-198`）：同一 GLProgram
   被绑定点不同的 PSO 复用时，Release 下静默沿用旧 binding（多 PSO / 多签名场景触发）。
3. DG GL 后端 UBO 路径在 separable program 与 HLSL→GLSL 转译下对 cbuffer 的处理差异，
   可能与 GL 引擎 `ShaderResourceQueries`/`SeparablePrograms` 状态有关（均已 ENABLED，仍需复核）。
4. asg 与 gl_minimal 的 PSO 资源声明差异点（值得逐字段核对）：gl_minimal `g_tex` 变量为
   `MUTABLE`，asg 为 `DYNAMIC`；asg 多 `ImmutableSampler g_tex`；其余 VS/PS 文本语义相同。

## 6. 下一里程碑建议步骤

1. 在 GL 下打印 asg 主 PSO 的 shader 反射（`pPSO->GetResourceSignature` 或 shader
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

排查过程：gl_minimal（raw DG，GL 正常）逐步搬入 asg 的深度管线/空首帧/viewport/scissor/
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
`gl_minimal` 同步改为 sRGB 表面，与 asg 引擎保持一致。

#### 验证
viewer/checker texture/model_viewer 跨 GL/VK/D3D 后端背景色与三角形/棋盘格颜色均一致；
model_viewer GL 端纹理竖条问题（§8.1）独立于本修改项，未被本修复解决。

### 8.3 model_viewer -m gl「贴图竖条」根因彻底定位：DG GL 后端 per-draw 纹理切换缺陷（2026-09-05 归档）

> ⛔ **本节结论已过时（2026-10-20 实测推翻）** —— 当前 DG（`API256019-37`，即 2.5.6 + 37 commits）
> 在 **GL 上会正确重放** per-draw 变化。证据 = `asg_verification/dg_gl_replay_probe`（四端门禁
> `gpu_dg_replay_*`）：**P1** 同 PSO 改 cbuffer offset · **P2** 切 PSO · **P3** 换纹理（两 SRB）·
> **P4** compute 换 UAV —— **四端全 ok（含 GL）**；且该探针使用与 asg **完全一致**的
> `EngineGLCreateInfo`（`SeparablePrograms` + `ZeroToOneNDZ`）。详见 `CHANGELOG` `[v7 C22]`/`[C23]`。
> ⚠️ **下文保留为历史记录，勿再作为"GL 不可用"的依据**；引用前先跑一遍那四条门禁。
>
> 📌 **本节当年的最小复现资产已入仓并成为门禁**（`v7 C26`）：
> `asg_verification/assets/test_2quad/`（两张 quad / 两张不同贴图）+ 门禁 **`gpu_two_textures`**
> （`--scene two_quad --backends vk,gl`）。元断言"必须挂到 ≥2 张不同贴图"覆盖
> "四端都一致但都错"的盲区 ⇒ 若日后再退化，这条会红。

§8.1 的"多 BufferSlot attribute bug"怀疑已证伪：asg 已按 §8.1 方案重构为 **interleaved
单 buffer + 原生 GLSL 显式 location**，竖条仍在。经最小复现与逐层实验，**真正的根因是
DG v2.5.6 GL 后端在同一 PSO 下按 draw 切换纹理（不同 SRB）时，texture unit 绑定不生效**：
所有 draw 实际采样同一张贴图。

#### 最小复现（原保留在 `asg_data_bridge/resource/model/obj/test_2quad/`，2026-09-07 已随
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
  VK/D3D 同代码正常。属 DG 后端问题，超出 asg 代码层。
- **master 实测（2026-09-07）**：切到 DG master 分支（DiligentCore，2024-09→2026-09 持续维护，
  含 ShaderResourceCacheGL/inline constants 等大量重构）重新编译 asg，`test_2quad -m gl` **仍
  全部采样同一张**（API 完全兼容、零代码改动）。结合官方"不关心 OpenGL"表态 → 该问题在 DG
  设计上长期存在，无修复预期。唯一 asg 侧绕开手段 = **纹理图集**（多贴图合成一张、UV 重映射，
  每帧只绑一张），未被采纳前 GL 后端多纹理不可用。
- **保留**：per-texture SRB 架构（`texture_srbs`/`ensure_srb`，DG 标准多纹理写法，VK/D3D
  受益）；`td.MipLevels = 1`（避免 DG GL sampler 强制 mipmap 变体采样垃圾 mip）。
- 调试探针已全部清理；`main.cpp` model_viewer 默认模型为用户本地调试路径，勿提交。

> **§8.3 已过时注记（2026-09-07）**：当时结论「唯一 asg 侧绕开手段 = 纹理图集」已被更优方案推翻——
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

> ⛔ **本节结论已过时（2026-10-20 实测推翻）** —— 当年（DG 2.5.6 早期）三种 per-draw 机制在 GL 上确实
> 全部失效；但**当前 DG 版本四项全好**（见 §8.3 顶部注记与 `dg_gl_replay_probe` 的 P1~P4）。
> ⇒ **"per-draw uniform 在 GL 系统性不可行"不再成立**，据此产生的
> **`RenderPath` 双实现分叉（`ModernPath` / `GlCompatPath`）失去了技术前提**。
> 该分叉的退役计划见 `backlog.md`「GL 属性额度 / 双路径合并」条（代价与三档修复）。
> ⚠️ 下文"架构结论"一段应读作**历史决策的依据**，不是当前事实。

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
  （`geometry_cache` / `material_util`），`asg_verification/material_diff` 四后端一致验收。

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
  `modern_pipeline.cpp` 仍照此设置。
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

`RenderEngine::initialize_offscreen` + `render_to_image`（四端离屏出 `asg::Image`）落地时确认的
GL 侧事实（其余三端无额外约束）：

1. **GL 仍需真实窗口**：DG 的 OpenGL 后端没有「无窗口创建设备/上下文」API
   （只有 `CreateDeviceAndSwapChainGL` / `AttachToActiveGLContext`），`EngineGLCreateInfo.Window`
   必须给 HWND（Win32 走 `GetDC(hWnd)`）。→ 离屏对拍在 GL 端用**隐藏 GLFW 窗口**提供 HWND，
   DG 自己建 GL context（与 `asg::Window` 同一做法）。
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
   GL 端为 `record.hlsl`/`record.hlsl`（读顶点属性），语义靠两文件同步维护。
   **F.4b 起现代端已合并为单文件双入口 `record.hlsl`**（`#pragma vertex`/`#pragma fragment`，
   由 asg 加载器切分下发）——即该缺陷的最终解法是"把切分责任从 DG 转译器移到 asg 一侧"，
   而不是依赖转译器的条件编译能力。
6. **GL 端不支持自定义着色程序**（v4 F.4b-2）：T2a 自定义 PS 只覆盖 VK/D3D11/D3D12——
   用户 PS 写的是 `g_base_tex.Sample(g_base_sampler, uv)`，而 GL 端是 `g_tex`（`Texture2DArray`）
   + 顶点折入的 slice，二者无法直接互换。`GlCompatPath::reject_custom_shaders` 对带
   `Material::shader` 的几何**按名告警一次**并回退内置着色——**显式拒绝**而非"碰巧没实现"
   （否则将来有人补上加载路径，会踩到"GL 报 `缺少契约资源名 g_tex`"这种不可理解的失败）。
   要让同一份用户 shader 在 GL 端生效，需走 **T1 契约轨**（`pls_*()` 函数 ABI）—— ✅ **已实现**：
  v4 F.4b-4 落成**四端通用**（`scene_diff --scene t1` 四端 PASS），证据见 `verification/README.md` §3。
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
   （`asg::Filter::Nearest` 映射它）。
4. **emissive 两端形态差异**（同一语义、两套送达）：
   - 现代端：`g_base_tex`/`g_emissive_tex` 独立纹理（含 CPU box-filter mip）+ `g_base_sampler`/
     `g_emissive_sampler`（per-material，`UseCombinedTextureSamplers = False`），系数走 DrawItem 槽；
   - GL 端：两个 `Texture2DArray`（base / emissive，各含白层）+ 顶点 `emissive_slice` 与
     `emissive` 系数折入（stride 64），采样器仍是 PSO 内烘焙的 immutable linear。
   GL 端**无 mip**（小图放大），该差异计入跨实现档。
   ⚠️ **2026-09-14 量化（`DamagedHelmet`，2048² 高细节贴图）**：差异随"贴图细节 × 缩小倍率"
   放大到 **`vk vs gl = 9.2003%`（超 2% 档）**；ToyCar（小贴图）同判据仅 `0.2941%`。
   这**不只是对拍问题**（GL 画面本身有噪点/闪烁），已登记为待办 → `decisions/backlog.md`
   2026-09-14「GL 端贴图无 mip 链」（含修法与验收判据）。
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

> ⛔ **本节结论已过时（2026-10-20 实测推翻）** —— 当前 DG 的 GL 后端**会**按 PSO 剔除背面：
> 源码侧 `DeviceContextGLImpl.cpp:102` → `GLContextState::SetCullMode` → `glEnable(GL_CULL_FACE)` +
> `glCullFace(...)` 是完整实现。
>
> **实测（`scene_diff --scene two_quad_back`，开放面片、背面固定视角、PNG 体积作判据）**：
> 双面 → 约 242 KB，**单面 → 约 220 KB（= 纯背景基线）**，**GL / VK / D3D12 / D3D11 四端一致**；
> 正面视角对照：单面与双面几乎相同（正面不被剔除）⇒ 剔除确实生效、且方向正确。
>
> ⚠️ 当年为何误判：用的是**封闭体**几何 —— 背面本就被正面遮挡，"画面对比"没有判别力。
> **这正是本节末尾那条教训本身**（"封闭体上的画面没变不能用来验收剔除类改动"）。
>
> **对 asg 的影响**：数据桥（OBJ）里的 `Material::double_sided = true` **不再是"绕过 GL 缺陷"**，
> 而只是**尊重资产语义**（这类 OBJ 的材质名即 `...noCulling`）。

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

> #### 8.10 补充：着色器层剔除**已落地**（2026-09-15），以及 `SV_IsFrontFace` 的实测
>
> **落地形态**：新增 GL **单面变体 PS**（`asg_ps_gl_cull.hlsl` / T1 包装 `asg_ps_gl_cull.hlsl`），
> 入口多收 `in bool is_front_face : SV_IsFrontFace`、首行 `if (!is_front_face) { discard; }`。
> 变体选择**复用已有的 `double_sided` PSO 维度**（`pso_[0]` 单面 / `pso_[1]` 双面；T1 侧由加载器的
> `cull_backface` 选包装源）⇒ **零新增数据通道/缓存键**，用户 T1 源**逐字不变**。
>
> **`SV_IsFrontFace` 在 DG GL 路径上可用**（此前未验，属本条最关键的可行性结论）：
> ① 静态：`HLSL2GLSLConverterImpl.cpp` 注册 `sv_isfrontface` → `GLSLDefinitions.h` 的
> `_GET_GL_FRONT_FACING(FrontFacing)` = `gl_FrontFacing`；② 实测（正对照）：把变体改成**丢正面**后
> 画面剧烈改变（`over 4.91%`、`maxblob 45292`）⇒ 变体确实被选中、`gl_FrontFacing` 是活的。
>
> **⚠️ 反证同时推翻了「GL 头发发黑 = 不剔除背面」这条归因**：正确逻辑（丢背面）下 female02 画面与
> 改动前**逐位相同**（`over=0.1940%` / `maxblob=1417` 一字未变）——封闭体上"背面被正面遮挡"，
> 剔除**必然**零变化；薄壳几何才有判别力。⇒ 该症状应改挂到**「GL 端贴图无 mip」**（`backlog.md`
> 2026-09-14）下继续查。**教训**：封闭体上的"画面没变"**不能**用来验收剔除类改动（既可能对也可能错），
> 需要**开放面片**做正对照，或直接用"丢正面"这类**反向条件**自证机制在生效。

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
10. **枚举数值不对齐禁止强转**（里程碑 C）：`asg::Filter`/`AddressMode` 与 DG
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
    的假象。做法：**重建**，或设 `ASG_SHADER_PATH=<repo>/resources` 直接读源码树。
19. **"渲染成功 / PASS" 不能证明轨道生效**（F.4b-3）：契约拒绝后是**回退内置**（不是报错退出），两种
    情况下都"正常出图"→ 必须靠轨道日志 / `UserShaderState` 三态区分（T2a 同理）。

**工具与平台**

20. **`NOMINMAX`**（F.1）：工具/示例引入 GLFW（→ `windows.h`）带来的 min/max 宏会破坏
    `std::min/std::max`，须在**文件最前**定义（库内已全局定义，工具/示例需自行定义）。

**HLSL → GLSL 转换（v5 G2 多光源，2026-09-14 实测）**

21. **`(int)x` 的 C 风格转换被拒**：GL 后端在 HLSL→GLSL 转换期报
    `C7503: OpenGL does not allow C-style casts` → 整个 PS 编译失败 → **GL 端全黑**
    （`content = 0.00%`，由 `scene_diff` 的"空画面判失败"兜住）。必须写 **`int(x)`**。
    ⚠️ 同一份代码在现代三端（DXC/FXC）**照过** ⇒ 这条**只在 GL 端暴露**：
    改 shader 后**必须四端都跑**，别用单端"编译通过"当结论。
22. **循环边界要编译期常量**：`for (i < <uniform count>)` 这类运行期边界在 GL 转换期不可靠；
    写法 = **常量上限 + `if (i >= int(count)) { break; }`**（见 `record.hlsl` 的多灯循环）。
23. **漏括号的报错形如"作用域错"**：少一个 `)` 会得到 `Error parsing scope` +
    指向**函数末尾**的插入符（**不是**出错行）——排查时先数括号，别被位置误导。

### 8.12 `GetDimensions` 在 GL 后端不可靠——"只有 GL 反射过亮"（v5 G3 续，2026-09-15 实测）

**现象**：IBL 接入后用 `--env <真实 HDR>` 跑，**GL 端环境反射又亮又锐**（用户实测：人物皮肤像湿
塑料、出现不该有的高光），而 **VK / D3D11 / D3D12 正常**。用户原话："VK 端和 DX11/12 没这个毛病"。

**根因**：`asg_ibl.hlsli` 用 `g_ibl_prefiltered.GetDimensions(0, w, h, mip_levels)` 取 mip 级数，
再算"粗糙度 → mip"映射：

```hlsl
const float max_mip = max(float(mip_levels) - 1.0, 0.0);
g_ibl_prefiltered.SampleLevel(g_ibl_prefiltered_sampler, refl, roughness * max_mip)
```

**DG 的 GL 后端对该调用支持不可靠** ⇒ `mip_levels` 退化成 `1` ⇒ `max_mip = 0` ⇒
`SampleLevel(..., roughness × 0 = 0)` **永远采 mip 0** = 最清晰、最亮的原始环境 ⇒ 反射过亮过锐。
现代三端 `GetDimensions` 正常 ⇒ **只有 GL 错**（这就是"只有 GL 有毛病"的完整解释）。

**修复**：改用**编译期常量**（`asg_ibl.hlsli` 的 `ASG_IBL_PREFILTERED_MIP_LEVELS` = 9），并在
`ibl_cache` 烘焙后**断言**它与 CPU 侧 `k_ibl_prefiltered_mip_levels` 相等（不等即 warn）。
**为什么不保留"纹理自述"的自动适配**：这条路上 `GetDimensions` 不可靠；而它换来的灵活性可以用一条
断言补回来 —— 漂移会**主动报警**，比静默采错 mip 好得多。

**判据（可复现）**：`scene_diff --scene toycar --env <tokyo.hdr> --env-intensity 1.0`

| | `vk vs gl` |
|---|---|
| 修前 | `max=222 mean=0.07 over(8)=4.2062% -> FAIL`（限 2%） |
| 修后 | `max=149 mean=0.06 over(8)=0.2548% -> PASS`；四端 mean 连最后一位都相同 |

**旁证（很关键）**：该修复前后**现代三端 mean 一个数字都没变** ⇒ 受影响的**只有 GL**，与用户观察一致。

**⚠️ 方法论教训（比 bug 本身值钱）**：这个缺陷**被程序生成的测试输入掩盖了** —— 程序天空是平滑
渐变，mip 0 与最粗 mip 差别小，四端对拍只有 **0.2%**（**假绿**）；换成**真实高频 HDR**（实拍天空盒）
立刻暴露（**4.21%**）。⇒ **"程序生成的测试输入"会掩盖真实资产的缺陷**：签收级验收至少要跑一个
**真实实拍 / 真实资产**输入，不能只用自己造的干净数据。

**边界**：本条只证明 **GL 对 `TextureCube::GetDimensions` 不可靠**。同族调用（`Texture2D::GetDimensions`、
`Load`、`GetSamplePosition`…）在 GL 上**未逐个验证** ⇒ 契约侧口径宜定为「**shader 不依赖
`GetDimensions` 做控制流 / 尺寸判断**」，需要尺寸就由 CPU 经 uniform 传入。

### 8.13 等距柱状天空盒的 u 接缝竖线（v5 G3 续，2026-09-15 实测）

**现象**：天空盒背景上有一条**竖线**（被物体遮挡处断开，故看起来像"虚线"）。

**根因**：等距柱状 UV 在经度 ±180° 处 `u` 从 ≈1 跳到 ≈0 ⇒ 相邻像素 **`ddx(u)` 爆炸** ⇒ 硬件按导数
选 mip 会选到**最粗级**（整张图的平均色，一片灰）⇒ 那一列像素显现为竖线。

⚠️ **注意它与"纹理左右边缘是否连续"无关**：即使源图左右边缘完美衔接也**照样有线** —— 病根在
**mip 选择**，不在采样值。这决定了修法方向（不是去修图，而是不按导数选 mip）。

**修复**：`sky_ps.hlsl` 改 `SampleLevel(g_sky_sampler, uv, 0.0)`。天空盒是**无限远背景、与屏幕近似
1:1**，本就不需要 mip ⇒ 固定 mip 0 既消除接缝又更清晰（对"背景 ↔ 反射方位对照"这个验证用途反而更好）。

**边界 / 后续排查**：换 HDR 后若仍有竖线，先看**线的外观**——

- 「一片均匀的灰 / 平均色」⇒ mip 选择问题（本条修复未生效或被回退）；
- 「两块颜色 / 内容错位拼接」⇒ **源图自身左右边缘不连续**（许多实拍 HDR 处理后残留 1px 误差），
  那是**资产缺陷**不是渲染缺陷。

彻底消除后者需上 `AddressU = WRAP`（让双线性跨接缝融合）；当前未做（CLAMP + mip 0 已够）。
⚠️ 若要做，**两端必须一起改**（GL 的 immutable sampler desc 与现代端的 sampler 创建），并保持与
`V` 方向（CLAMP）不一致的**有意差异**。

### 8.14 多视角对拍把「引擎生命周期」夹成了唯一解（2026-09-15 实测）

**背景**：`scene_diff` 新增多视角扫描（`--views N`，默认 6：绕焦点水平环绕 N 个方位，每方位各跑
一轮"四端渲染 + 全部对拍"）。加这一维的**理由**见 `asg_verification/scene_diff/main.cpp` 的长注释 ——
单张正面视图会让「只在特定角度看得到」的缺陷**假绿**（实测代价：GL 不剔除背面导致人物头发发黑，
正脸看不到、侧面一眼可见，而当时门禁全绿）。

**代价：暴露了两条互相夹逼的硬约束**（都不是理论顾虑，是实测）：

1. **同一进程内反复创建 Vulkan device 会失败** —— 若让"每个视角重建一次引擎"，实测 view 0 正常、
   **view 1..N-1 全报 `vk initialize_offscreen failed`** ⇒ 每个引擎**只能建一次**，且要一次渲染
   完它的全部 N 个视角。
2. **同时常驻 4 个引擎会出问题** —— 若"4 引擎全建好后逐视角轮流用"，实测 **D3D12 在 v4/v5 吐回
   崩坏帧**（`vk vs d3d12 over=95.5% / 98.2%`、max=255、mean≈31~44）。**定位关键**：只启
   `--backends vk,d3d12`（2 引擎）时**完全正常** ⇒ 属**资源压力**，不是逻辑错。
   （同轮对照：toycar 4端×6视角**全过**，female02 + 真实 HDR 才崩 ⇒ 与资产规模 / HDR 内存相关。）

⇒ **唯一同时满足两者的循环嵌套**：**后端在外、视角在内**，引擎逐个建 / 用 / 销毁（= 原代码的
生命周期，回到"同一时刻只有 1 个引擎"）。代价是图像要缓存到对拍阶段（N×4 张 ≈ 3.7MB/张）。
⚠️ 不要"顺手优化"成引擎常驻 —— 那正是约束 ② 的触发条件。

**同轮踩的坑（值得记，因为它是 `exact` 档的典型失效形态）**：`--scene t1 / t1mr / lights` 的
**基线视图用的是另一个相机对象**（`base_setup.camera`）。只给主视图摆新机位 → view 1..N-1 变成
"**两个机位互比**" → 逐位档必然失败。实测代价：`gpu_t1` / `gpu_t1_mt` / `gpu_t1mr` 三个用例全红。
**修法**：基线相机用**它自己的** focus/radius 跟着 `aim_orbit_camera` 一起摆位。

### 8.15 `t1mr` 多视角下 GL 侧画面偏白 —— GL 单贴图集缓存 + 主视图单帧（**已修**；2026-09-15）

**现象**：`gpu_t1mr`（ToyCar glTF + 真 MR 贴图 + T1 复刻材质）在 `--views 6` 下，
**view 0 正常、view 1..5 全错**：

```
[cross-impl] vk vs gl:      max=255 mean=6.143 over(8)=8.1165% limit=2.0000% -> FAIL
[replica]    builtin vs t1: max=255 mean=6.146 over(1)=8.1165% limit=0.0000% -> FAIL
```

两行百分比**逐位相同**是本案的关键指纹（见下"排除项"第 2 条）。

#### 根因（2026-09-15 定位并修复；**与下面排除项里猜的两处读点无关**）

`GlCompatPath::render_frame` **先绘制、后才发现贴图集变了**：

- GL 的 `TextureBank` 是**单贴图集**缓存（`texture_array.h`：`requires_rebuild()` = `!ready || images_dirty_`）；
- `resolve_slice` 命中不了 bank 里的贴图时 → **本帧退化为全白层**并置 `images_dirty_`，**第 2 帧**才重建
  （`texture_array.cpp` 的既定行为，注释写明"不闪错贴图"—— 宁可白一帧，也不闪一张不属于本资产的贴图）；
- replica 模式下**同一个引擎要渲染两个贴图集不同的视图**（主视图 = T1 材质场景 / 基线视图 = 内置材质
  场景；两边**各自独立加载**，`Image`/`Data` 是不同指针）；
- 主视图此前只渲 **1 帧**（`--repeat` 默认 1；基线则固定 `max(2, repeat)`）⇒ 视角 0 因"**引擎首帧**恰好
  重建了主视图的贴图集"而正确，**视角 1 起**引擎上一次渲染的是**基线视图** ⇒ 主视图那唯一 1 帧就是
  **白层帧**，被对拍采到。

**为什么只有 `t1mr`**：需要**同时**满足「真贴图」（`gpu_t1` 是程序化几何，白层即正确）＋「replica 双视图」
（其余场景只有**一个**视图，首帧即正确）＋「同一引擎内交替」—— 这是唯一占齐的组合。

**证据（A/B，同一二进制）**：

| GL 主视图（视角 1） | mean rgb |
|---|---|
| 修前（1 帧） | `(178.92, 193.82, 215.82)` —— 明显偏白 |
| 修后（2 帧） | `(172.71, 186.70, 208.52)` —— 与视角 0 的 `(172.59, 186.53, 208.39)` 只差机位 |

**修复**：`scene_diff` 主视图在 **replica 模式**下也用 `max(2, opts.repeat)` 帧（与基线同机制、同理由）；
非 replica 场景只有单视图、首帧即正确 ⇒ 帧数不变（**零扰动**，其余 gpu 用例逐位不变）。
**视角 0 的 PNG 哈希与修前逐位相同**（`6A63E2C6…`）⇒ 未破坏"视角 0 == 历史单视角"这条硬约束。

**验证**：六视角对拍全绿 —— `replica max=0` ×6（GL 一处 `max=1 · 0.0000%`，既有 exact 档口径）；
`vk vs gl` `0.2609 / 0.2245 / 0.2501 / 0.2139 / 0.2088 / 0.2509%`（限 2%）；全量门禁 **33/33**（**当时口径**；现为 **48**）。

**GL 能力边界（补一条）**：**GL 端的一次贴图集切换需要 ≥2 帧才稳定**（第 1 帧采白层）。消费方若在两个
贴图集不同的视图/场景之间切换、并在**切换后第 1 帧**取图，会拿到白层帧 —— 这是 `TextureBank` 的既定
单集设计（代价换"不闪错贴图"），不是渲染缺陷；要取稳定帧须至少渲染 2 帧。

**对原"下次的读点"的核验结果（两处都已读 —— 都不是根因，勿再怀疑）**：
① **GL 折入几何的缓存键**（`geometry_cache_modern.h`）：含 pos/uv/color/normal + **`geometry.material.get()`** +
三个贴图**来源指针** + 世界矩阵等折入值的位模式 —— T1 与内置是**不同的 `Geometry`/`Material` 对象**
⇒ 键本就分开；resolve 后的 **slice 层号不进键**，但每次层序变化都伴随 `invalidate_vertex_buffers()`，
故不存在串用。
② **`t1_psos_` 的 `cache_key`**（`modern_pipeline.cpp`）= `(shader 文件, double_sided)`，单/双面**完备**
（日志里该轮只建 2 个 PSO 正是两个 `double_sided`，符合预期）。

**已排除的路线（都有实测证据，勿重复试）**：

1. **引擎共存的资源压力**（§8.14 约束 ②）：只启 `--backends vk,gl`（2 引擎）**照样复现**
   （8.1165 / 8.1463 / 7.8471 / 8.1720 / 7.9694%）⇒ 与引擎数量无关。
2. **相机不同步**：相机若不同步会**同时**打坏 GL 的 builtin 侧；而此处 `vk vs gl` 与 `replica`
   的偏差**同源同量** ⇒ 偏差落在 "**GL 渲染 T1 材质**" 这一侧（GL 的 builtin 侧是好的）。
3. **T1 机制本身**：`gpu_t1`（**程序化几何** + T1）在 6 视角下**全绿** ⇒ 必须触发
   "**真实 glTF 资产**"那一面（t1mr 是"第三张 array + **ATTRIB9 折入**"的唯一用例 +
   混合单/双面材质）。
4. **读回同步**：GL 的 `Map` 语义本身同步，且 `render_engine.cpp` 的 fence 路径与本案无关
   （崩坏表现为 8% 稳定偏差，不是随机噪声）。

**当时的收窄方向 —— 已被上面的根因证伪（留档备查）**：原判断是"差值只在**同一引擎内多轮交替渲染
T1 / builtin** 时出现（round 0 正常 ⇒ **累积型状态**，不是每轮算错）"，并怀疑 **GL 折入几何的缓存键**
与**单/双面 PSO 变体**。实测证明：真正累积的是**引擎内"上一个被渲染视图所用的贴图集"**，与 PSO /
顶点缓存**无关**（那两处的键经核验都是完备的，见上方"对原读点的核验结果"）。
教训同 §8.12：**"状态在引擎内累积"这个观察是对的，但"累积的是什么"必须实测**，不能顺着读点猜。

### 8.16 GL 材质阵列采样器丢失「寻址模式」—— Repeat 材质被 CLAMP 采成"边沿单色"（**已修**；2026-09-15）

**现象**：人物资产 female02 在 GL 端**头发整片发黑**（现代三端正常，发丝纹理清晰；`model_viewer --quad`
四窗并排一眼可见）。跨实现对拍 `vk vs gl` 六视角**全部 FAIL**（`over(8)` 0.17~0.43%、`maxblob` 1222~3884、
`max` 36~218），且**六视角同量级** —— 正是 §8.14 那把"多视角"尺子量出来的东西。
> 即 `backlog.md` 2026-09-15 段 A 记的"GL 头发大片发黑"。§8.10 的着色器层剔除补完后它**依旧存在**
> ⇒ 当初归因"背面暴露 + 法线朝外"是**错的**（薄壳剔除另有价值，但与本症状无关）。

**根因（一条链，每环可查）**：
1. 数据桥 `convert_material`：**只要材质有 base color 贴图就挂一个默认 `asg::Sampler`**
   （`asg_data_bridge/src/assimp_reader_writer.cpp`）—— glTF 的 `wrapMode` 缺省 = REPEAT，故这是**对的**；
2. `asg::Sampler` 默认寻址 = **Repeat**（`include/asg/state/sampler.h`，枚举值对齐 Vk）；
3. 现代端**按 draw 绑材质采样器**（`modern_path.cpp` → `make_sampler_desc`），如实执行 WRAP；
4. **GL 的 combined 模式只能把采样器烤进 PSO**（DG GL 不按 draw 重放绑定状态，§8.3/§8.5），而
   `modern_pipeline.cpp` 早先把它**写死 `TEXTURE_ADDRESS_CLAMP`**；
5. female02 头发 UV **-25.49 ~ 110.98**（`vt` 实测；平铺头发贴图）⇒ CLAMP 下**整片头发只采到贴图边沿那一个
   纹素** ⇒ 平色发黑。而 **UV ∈ [0,1] 的资产上 CLAMP ≡ REPEAT 恒等** ⇒ 门禁（ToyCar/materials/T1）
   全绿 —— 这是**结构性盲区**，不是判据松。

**判据（消歧用；把"贴图内容"与"采样寻址"两类差异分开）**：临时把 array 采样器改 WRAP 后 `max`
**逐位相同**（36/51/218/58/57/53）。**若差异来自贴图采样内容（mip / 放大缩小），改采样状态的数值不可能
一模一样** ⇒ 差异在"采样**位置**"或几何侧。同轮据此先否证了 mip 链与 array 尺寸统一两条假设
（上限压到 256² 后 `maxblob` 1226→1222、`max` 逐位相同）。

**修复**：把**阵列寻址模式**做成 GL 的第二个 PSO 变体维度（与"单面/双面"同一套路）：
- `material_util.h::address_mode(geometry)`：材质级取值，**无材质/无 sampler → ClampToEdge**（与现代端
  `default_sampler_desc()` 同源，避免双轨漂移）；
- `scene_pipeline`：2 剔除 × 3 寻址 = **6 份内置 PSO** + 每模式一份 PSO 模板；采样器表按模式各一套，
  **IBL 三张恒 clamp**（材质可能 repeat，cube/LUT 复用会让环境边缘出现接缝 —— 同 `modern_path.h` 的
  `ibl_sampler_` 注释）；T1 的 PSO 缓存键加该维度；**PSO 名字带变体**（6 份同名时 DG 断言只报
  `'RecordTraversal PSO'`，无法定位）；
- `gl_compat_path`：材质 PSO 条目的失效维度加 `address_mode`；四处选择点（单线程循环 / worker 循环 /
  预热复用判断 / 命中判断）改传模式。

**⚠️ 新增硬约束（踩过一次）：SRB 必须与 PSO 同为寻址变体。**
**immutable sampler 的描述是 DG 资源签名的组成部分** ⇒ clamp 与 repeat 是**两个不同的签名**：从
`pso_[0][0]` 建的 SRB 拿去给 repeat 变体的 PSO draw，会直接触发 `DvpVerifySRBCompatibility` 断言
（`DeviceContextBase.hpp`）。早先"单面/双面共用一个 SRB"能成立，**只因那两个 PSO 的采样器描述恰好相同**。
⇒ `ScenePipeline` 的 SRB 按 (录制路径 × 寻址变体) 展开，取用走 `srb(path_index, address_mode)`。

**验证**：female02 六视角 `over(8)` 全 0.0000%、`maxblob` → 0、`max` 4/3/218/2/1/2；`gpu_rg_*`(8) +
`gpu_dgarrays_gl` + `gpu_ibl_gl` + `gpu_t1_params_*` = **12/12 Passed**（UV ∈ [0,1] 者**零扰动**）；
新增门禁 **`gpu_uv_tiled`**（入库资产 female02）—— 换资产时须重新确认它**确实带超出 [0,1] 的 UV**，
否则该用例退化成恒真摆设。

### 8.17 新增一条 GL 材质阵列时**必须两处同时登记**，否则被当 static 变量（2026-10-12，v6 批次 3 步 2）

**现象**：给 GL 端正则地加了第 5 条材质阵列（法线，`C62`）—— 代码路径全通、**GL 不报错但像素不对**：
`vk vs gl` `max=174` / 超限 2.83% / `maxblob` 2.83%（现代三端之间 `max=1` 完全一致 ⇒ 问题独在 GL）。
日志里真正的线索是 DG 的 **ERROR**（易被当作噪声略过）：

```
ERROR: [dg] No resource is assigned to static shader variable 'g_normal_tex' in pipeline resource signature
           'Implicit signature of PSO 'RecordTraversal PSO [addr=clamp]''.
ERROR: [dg] No resource is bound to variable 'g_normal_tex' in shader 'asg_ps_gl_cull.hlsl' of PSO ...
```

**根因**：GL 端「材质阵列」有**两张必须同步的登记表**，新 array 只加了 shader 声明与绑定，两处都漏了：

1. **`ScenePipeline` 的资源变量声明表**（`modern_pipeline.cpp` 的 `ShaderResourceVariableDesc` 列表）——
   漏了 ⇒ DG 认为该变量是 **static**、建 PSO 时直接要求赋值（而不是由 SRB `Set`）⇒ 报上面第一条；
2. **`PsoSamplerTables` 的 immutable sampler 表**（`k_material_arrays` 计数 + `material_names[]`）——
   GL 是 **combined 模式**（纹理与采样器按**纹理变量名**配对烤进 PSO，§8.16）⇒ 漏列 ⇒ 该纹理没有兜底采样器。

**修复**（两处各一行 + 一个计数）：
- `modern_pipeline.cpp`：`{SHADER_TYPE_PIXEL, k_normal_tex, SHADER_RESOURCE_VARIABLE_TYPE_MUTABLE}`；
- `PsoSamplerTables`：`k_material_arrays` `4 → 5`、`material_names[]` 加 `k_normal_tex`。

**教训（写入纪律）**：`main`/MR/遮蔽/法线**每次加阵列都要动这两处** —— 与"双轨漂移"是同一类坑
（`texture_array` / `vertex_layout` / `geometry_cache` / `scene_pipeline` **四处同一变更**）；
且**判据必须包含 GL**：现代三端自己一致时，GL 的问题最容易表现为"画面糊了一点点"而不是报错。
本次靠 `gpu_normal_diff`（`--scene normal`，四端对拍）在**加完当天**抓到，未流出。

**方法论（比本案值钱）**：
1. **测试输入要覆盖"语义边界"，不只是"更多场景"**：本例边界 = **UV 是否超出 [0,1]**。门禁资产全是归一化
   UV ⇒ "寻址模式"这一维**恒等不可见**。同类盲区候选：负 UV、UV 常量（退化）、`MirrorRepeat` 材质
   （代码路径已完备，无资产覆盖）。
2. **"数值逐位相同"是强判据**：它把"看起来能解释"的假设一刀切掉，省掉一整轮试错。
3. **折入路线的代价要成对记录**：材质级状态塞进 PSO ⇒ 每加一维就是 ×N 份 PSO **与 SRB**，且 DG 的
   签名/断言会把"漏配"变成**崩溃**而非静默（这次是好事）。

### 8.18 HLSL→GLSL 转译**不重写矩阵构造器** ⇒ 向量构造的矩阵在 GL 端被转置（2026-10-17，v6 `V6.5` 步 3 实测）

**现象**：GL 实例化档（`record_vs_gl_instanced.hlsl`，逐实例矩阵整槽）与展开档（N 个 `MatrixTransform`）
画面不一致 —— 8 个立方体的**位置与法线**都不对，而 DG **一条错误都不报**。

**探针指纹（值钱的是这条）**：在实例化 VS 里同时算两种读法并输出 `abs(world_pos - alt_pos) * 64`：
`world_pos = mul(a, p) + t`（`a = float3x3(inst_m0.xyz, inst_m1.xyz, inst_m2.xyz)`），
`alt_pos = float3(dot(r0,p), dot(r1,p), dot(r2,p)) + t`（逐分量）。
读数 = **实例 0 全黑、其余洋红，且 G 分量恒为 0**。
判读：逐实例旋转只绕 Y 轴，`A` 的 y 行恒为 `(0,1,0)` ⇒ **只有 x/z 两分量会受"转置"影响**，G 恒 0
正是"`mul(a,p)` 实际在算 `aᵀ·p`"的指纹；实例 0 的 `A` 是对角（非均匀缩放）⇒ 对角阵转置无差 ⇒ 黑。

**根因（DG 源码，逐行可查）**：GL 后端的 HLSL 路径 = `ShaderGLImpl.cpp:229-238`
`BuildGLSLSourceString(...)` → `ShaderTools/src/GLSLUtils.cpp:362-397` 把它交给 `HLSL2GLSLConverterImpl`。
该转换器的 GLSL 方言（`HLSL2GLSLConverterLib/include/GLSLDefinitions.h`）**只做类型名替换**：

```cpp
#define float3x3 mat3x3                    // :65
#define mul(a, b) ((a)*(b))                // :99
```

**没有任何"为矩阵构造器插 `transpose`"的处理** ⇒ HLSL `float3x3(r0, r1, r2)` 按**行**填、GLSL
`mat3x3(r0, r1, r2)` 按**列**填 ⇒ 转译后矩阵是原矩阵的**转置**，`mul(a, p)` 于是等于 `aᵀ·p`。

⇒ DG 官方给的手法是**在 shader 源码里显式写** `MatrixFromRows(row0, …)`
（GLSL 侧 `GLSLDefinitions.h:1161-1174` = `transpose(mat4x4(...))`；HLSL 侧 `ShaderTools/include/HLSLDefinitions.fxh:66-79`
= 恒等 ⇒ 同一份源码两边语义一致）。**转换器不会自动套用它** —— DiligentFX 是手写调用的。

**同一页顺带钉死"不受影响的面"**（避免过度修正，把 cbuffer 矩阵也一起改坏）：

| 面 | 是否受转置影响 | 依据 |
|---|---|---|
| cbuffer 矩阵（`g_mvp` / `g_world` / `g_normal`） | **不受影响** | HLSL cbuffer 缺省 `column_major`、GLSL std140 `mat4` 也是列主序 ⇒ 同一份字节 = 同一个数学矩阵，`mul(M, v) → M*v` 语义一致（四端既有画面即为证） |
| `(float3x3)g_normal`（4×4 → 3×3 **截断**） | **不受影响** | GLSL `mat3x3(mat4x4)` 取左上 3×3，与 HLSL 同义 |
| **向量参数构造** `float3x3(v0,v1,v2)` / `float4x4(r0..r3)` | **受影响（转置）** | 见上 |
| `m[i]` 单下标（HLSL 取**行** / GLSL 取**列**） | **受影响**（本仓未依赖） | DG 只给 `MATRIX_ELEMENT(mat, row, col)` 宏让**作者**自己写对（`GLSLDefinitions.h:1159`） |

**修复**：`record_vs_gl_instanced.hlsl` 里**彻底去掉矩阵**（`g_mvp` 这个 cbuffer 矩阵除外）——
world 坐标改**逐分量点积** `(dot(r0,p), dot(r1,p), dot(r2,p)) + t`；法线改**伴随矩阵的点积**：
`c0 = cross(r1,r2)` / `c1 = cross(r2,r0)` / `c2 = cross(r0,r1)`、`det = dot(r0,c0)`，
`float3(dot(c0,n), dot(c1,n), dot(c2,n)) / det`（== `A⁻ᵀ·n`，`det` 自带符号 ⇒ 镜像缩放方向也对）。
原 `asg_inverse3()`（构造 `float3x3(...)` 再 `mul(n, A⁻¹)`）一并删除 —— 它在 GL 端同样被转置两次而不自洽。

**验证（2026-10-17）**：
- `scene_diff --scene instanced --backends vk,d3d12,d3d11,gl` ⇒ 四端 `[replica] expanded vs instanced`
  **`max=0`（逐像素完全相同）**、`[cross-impl] vk vs gl max=1` ⇒ **PASSED**；
- `ctest -R gpu_instancing` ⇒ **7/7 Passed**（`gpu_instancing_diff` / `_meta` / `_gl` + 4 条 DG 探针）。

**硬约束（写入 `record_vs_gl_instanced.hlsl` 头部）**：**GL 端 shader 不得用向量参数构造矩阵**。
需要"行矩阵"语义时二选一：① 逐分量点积 / 叉积（本仓默认，零矩阵参与）；② 显式
`transpose(mat3x3(r0, r1, r2))`（= HLSL 的 `MatrixFromRows`）。`inverse()` 同理不走（本仓用伴随矩阵展开）。

**复核触发条件**：DG 升级后重跑 `gpu_instancing_diff_gl`；若某天 `GLSLDefinitions.h` 里出现构造器
重写（或 `float3x3` 不再是裸 `#define`），本页结论作废。

---

## 卡住时：拉一个独立视角做**代码级**审查（2026-10-22 实战验证，**建议保留为常规手段**）

**触发条件**（满足任一）：
- 已排除 N 项（N ≥ 10）、每次改动"数值逐位不变"；
- 连续两次**自己的假设被推翻**；
- 结论开始出现"这是浮点噪声 / 不可修"这类**无法证伪**的表述。

**做法**：
1. 把结论写成**可证伪的断言清单** `C1…Cn`，每条注明证据来源（`文件:行号` 或命令输出）；
2. 派一个**只读**的独立 agent，任务是**逐条找反例**，强制要求给出 `文件:行号` 证据与替代解释；
3. 自己只当执行者：对审查给出的**最便宜探针**照做一次，用数据判决，不辩论。

**本仓实例（GL/IBL 差异）**：查了 20+ 项后我判定"掠射角浮点放大、不可修"。
审查指出 —— GL 的 **IBL immutable 采样器寻址是 `WRAP`，而三端是 `CLAMP`**
（BRDF LUT 查表 `u = n·v`，掠射时 `u → 0`，正是两者唯一分歧处）。
**一行改动** ⇒ `two_quad` view1 由 `14.5%` 变为 `max=1`；全量门禁 **97/124 → 124/124**。

**同一轮审查还挖出潜伏 bug**：`MaterialKey` 不含三张 IBL SRV ⇒ 换环境图后 SRB 不重绑
（也解释了"替换 LUT 实验为何无效"）。见 `docs/decisions/backlog.md` 2026-10-22 条目。

---

## 给 `Node`/`Object` 加成员后必须**全量重建**（2026-10-22 实测）

**症状**：编译链接都通过，运行时断言

```
Assertion failed: !"allocated slot found in freeList",
file asg_scene_graph\src\core\intrusive_allocator.cpp, line 130
```

**原因**：`Object`/`Node` 系列走**侵入式分配器**（按类型固定槽尺寸）。给 `View`（继承 `Group`）加一个
`std::vector<Skeleton>` 成员 ⇒ `sizeof(View)` 变了，但增量编译只重编了"看到新头文件"的部分 TU，
其余 TU 仍按**旧尺寸**分配/释放 ⇒ 槽尺寸错位 ⇒ freeList 损坏。

**处理**：`cmake --build .build --config Debug --clean-first`（约 90 秒）后恢复全绿。
**预防**：凡是改 `Object`/`Node`/`Group`/`View` 的**数据成员**，直接全量重建，别信增量。

**排查捷径**（2026-10-23 实测）：跑全量门禁时，若**某一族用例集体 SEGFAULT**（本次是 `gpu_upload_stress_*` 的 13 条），
在怀疑逻辑之前先查**该 exe 是不是漏编**：

```powershell
cmake --build .build --config Debug            # 不带 --target ⇒ 全部目标，包括示例/探针
```

本次根因：给 `Geometry` 加 `ref_ptr<MorphData> morph`、给 `MorphData` 加 `std::vector<float>` 之后，
只重编了 `asg / scene_diff / asg_tests / upload_probe`，**漏了 `upload_stress.exe`** ⇒ 它仍按旧尺寸
分配 `Geometry` ⇒ 侵入式分配器错位 ⇒ 一族用例全崩。补编后 22/22 通过。

**反模式**（都真实发生过，别再犯）：
- 用"改了没变化"直接推出"该项不是原因" —— 先怀疑**实验装置**（SRB 缓存键、绑定时机、编译是否真的完成）；
- 探针取样太少（"LUT 四端一致"只由 **2 个 texel** 支撑，整表实测差 6.49%）；
- 在**同一个假设**上反复加探针，而不换视角。

---

### 8.19 自研「全屏三角形」烘焙 shader 漏了 GL 的 NDC-y 翻转 —— IBL 四端不一致（**已修**；2026-11-11）

**现象**：自研 IBL 烘焙（替代 DiligentFX）之后，`scene_diff` 显示**只有 GL 与三端不一致**：
`vk↔d3d11` / `vk↔d3d12` 均 `max=1`（全绿），而 `vk↔gl` **`max=85`、`mean=0.602`、
`over(8)=5.3472%`、`maxblob=46283px（5.02%）`** —— 局部成片差异、肉眼可见
（金属/玻璃的反射方向不对、整体偏亮）。用 `model_viewer --quad` 四窗并排也能看出来。

**根因（一行）**：DG **不统一** D3D 与 GL 的 NDC y 方向（D3D12 / VK 向下，GL 向上）。
烘焙用的全屏三角形 VS（`resources/shaders/asg_ibl_bake_vs.hlsl`）**没有平台分支**
⇒ GL 上这个三角形是**上下颠倒**的 ⇒ 烘出的 cube 每个面内容随之颠倒 ⇒ 反射方向错。

DiligentFX 一直有这句（`DiligentFX/Shaders/PBR/private/CubemapFace.vsh:29-31`）：

```hlsl
#if (defined(GLSL) || defined(GL_ES)) && !defined(VULKAN)
    Pos.y *= -1.0;
#endif
```

**修法**：在自研 VS 里补同样的宏分支。翻转后三角形的屏幕位置与三端一致 ⇒
插值出来的 `ndc` 也一致 ⇒ 面内容一致。

**验证**：`vk↔gl` 从 `max=85 / over=5.35%` 降到 **`max=1~3 / over(8)=0.0000%`**；
`scene_diff --scene toycar --views 3` 四端 **PASSED**（`vk↔d3d11/d3d12 max=1`）。

**同案顺手修的两处**（GL 对 float 纹理的 mip 过滤不可靠，同类问题见 §8.12）：
- 烘焙**固定采源图 mip 0**（去掉按立体角自适应的 `EnvironmentMipForSample`）；
  噪点改由采样数控制（`k_bake_num_samples` 256 → **512**）。
  将来接真实 HDR（含太阳亮点）应在 **CPU 侧预过滤**源图，而非 shader 内自适应 mip；
- cube RTV 写法对齐 FX 的 `ProcessCubemapFaces`：`TextureDim = RESOURCE_DIM_TEX_2D_ARRAY`
  + 只设 `MostDetailedMip` / `FirstArraySlice` / `NumArraySlices = 1`，
  **不设** `NumMipLevels` 与 `Format`。

**排查过程中被证伪的方向（勿重复）**：
- `TextureDim` 改成 cube / 单 mip 视图 —— 无效（RTV 属性诊断显示本来就对）；
- 运行时强制采 mip 0 / mip 8 —— 无效（每一级内容都不同）；
- viewport 显式按 mip 尺寸设置 —— 代码本来就正确，与本案无关；
- **用「窗口截图 + 逐像素差分」当判据 —— 不可靠**：窗口位置不可控（`SetWindowPos` 在有其他窗口
  交互时失效），两次截图可能拍到完全不同的画面，曾得出 `mean=122/255` 的假差异。
  **判据只信 `scene_diff` 的 `max / mean / over(8) / maxblob`**。

**通用教训**：任何**自研的、直接写渲染目标的 shader**（全屏三角形 / 逐面逐 mip 烘焙 / 后处理），
只要 VS 输出 `SV_Position`，就**必须**处理 GL 的 y 方向差异 —— 照抄 FX 对应 VS 的宏分支是最省事的做法。
