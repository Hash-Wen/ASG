# backend/ —— Diligent 渲染后端（对应 VSG vk 模块）

VSG `vk` 模块的迁移档案。PLS 用 **Diligent Engine** 替代 Vulkan 原生，`backend` 域即 `vk`
的替代实现：一套代码同时支撑 D3D11 / D3D12 / OpenGL / Vulkan。

> VSG `vk` 模块全部 ➖（已被 DG 替代；原 `15_vk_mapping.md` 空壳清单档案已随收拢删除，
> 见本目录 `road_mappings.md`「未迁移 / 不迁移模块」）；本文件记录 PLS `backend` 域的
> 实现要点与**多后端踩坑**。

## Diligent 版本基线

- **当前基线**：官方 **master 分支**（`Source_latest`，本地 commit `bf9b8ae`，2026-09-07 构建）；
  master 无 release tag（官方最新 tag 仍为 v2.5.6，2024-09）。
- **策略演进**：原锁定 v2.5.6 稳定 tag（"不追 daily master"，因 DG API 演进快、breaking change 多）；
  后为排查 / 验证 GL 后端缺陷切回 master 复现（2026-09-07，见 `docs/troubleshooting/gl_backend.md` §8.3），
  此后以 master 为基线。路径演进见 `docs/decisions/decisions.md` D11。
- **源码位置**：`F:\03_WORKSPACE\Clion\.github_codes\DiligentEngine\Source_latest`（submodule 结构），
  独立构建于同层 `BUILD/`。
- **产物位置**：`F:\03_WORKSPACE\Clion\.github_codes\DiligentEngine\INSTALL`，
  `src/CMakeLists.txt` 经 `DILIGENT_INSTALL_DIR` 缓存变量 PRIVATE 引用，只集成 DiligentCore。
- **布局注意**：头文件在 `include/DiligentCore/` 子目录；各后端独立产出
  `GraphicsEngine*_64<d|r>.lib`；工厂函数为 `GetEngineFactory*`；master 另需显式链接
  `volk.lib` / `xxhash.lib`（Vulkan 后端引用）与 `nvapi64.lib`（D3D11/D3D12 引用）。

## 对应关系

| VSG（`vsg/vk/`） | PLS（`pls/backend/`） | 说明 |
|------------------|----------------------|------|
| Instance / PhysicalDevice / Device | `IRenderDevice` | DG 工厂一步创建 |
| Surface / Swapchain | `ISwapChain` | DG 交换链 |
| RenderPass / Framebuffer | `IPipelineState`（PSO） | DG 管线状态 |
| Pipeline / PipelineLayout | `GraphicsPipelineStateCreateInfo` | DG 图形管线 |
| CommandPool / CommandBuffer | `IDeviceContext` | DG 即时上下文 |
| DescriptorPool / DescriptorSet / Slots | `IShaderResourceBinding` | DG 资源绑定 |
| Buffer / DeviceMemory | `IBuffer` | DG 缓冲 |
| Fence / Semaphore | DG 内部管理 | 最小化不暴露 |

当前 `backend` 域含 `render_engine.h/.cpp`（设备+交换链+呈现）与
`record_traversal.h/.cpp`（场景遍历 → DG 命令）。绘制链路已在 C4 从 `RenderEngine`
拆到 `RecordTraversal`（对齐 VSG `vsg::RecordTraversal`），`RenderEngine` 瘦身为
「设备 + 交换链 + 呈现」。

## RecordTraversal（C4 拆分，对齐 VSG vsg::RecordTraversal）

- **职责**：遍历场景收集 Geometry 分离数组（position/uv/color/indices），建/复用 DG
  缓冲与纹理资源，提交 `DrawIndexed`（有索引）或 `Draw`（无索引），上传 MVP，呈现。
- **与 VSG 差异**：VSG 用 Geometry 的 DrawIndexed 命令 + `DescriptorImage` 描述符；
  PLS（决策 D3 砍 Command 体系）由本类直接消费 Geometry 的分离数组与 `image`/`sampler`
  纯数据建 DG 资源。VSG 记录到 commandBuffer，PLS 直接在 `IDeviceContext` 执行。
- **纹理挂载**：`Geometry` 新增 `ref_ptr<Image> image` + `ref_ptr<Sampler> sampler` 成员
  （纹理随几何走，替代被砍的 StateGroup/DescriptorImage 挂载点）；`image` 空 → 1×1 白
  纹理兜底；`sampler` 空 → 默认线性。
- **统一纹理管线**：PS 采样纹理 × 顶点颜色，无纹理几何经白纹理兜底仍走同一 PSO。
- **资源缓存**：缓冲/纹理按 `Data*`/`Image*` 指针 + 修改计数（`Data::get_modified_count`）
  缓存，数据未变时不重建。注意缓存为弱引用（场景生命周期由调用方保证）。

## C4 新踩坑 / 实现注意

- **PLS 枚举 → DG 枚举数值不对齐，禁止强转**：`pls::Filter`（Nearest=0/Linear=1）vs DG
  `FILTER_TYPE`（UNKNOWN=0/POINT=1/LINEAR=2）；`pls::AddressMode`（Repeat=0/MirrorRepeat=1/
  ClampToEdge=2）vs DG `TEXTURE_ADDRESS_MODE`（UNKNOWN=0/WRAP=1/MIRROR=2/CLAMP=3）。必须用
  switch 显式映射（`to_dg_filter` / `to_dg_address_mode`）。
- **DG 枚举是 typed enum 类，不支持链式赋值**：`sd.A = sd.B = X` 编译错（C2659），须逐字段赋值。
- **`TextureDesc::ArraySizeOrDepth` 是 const 函数（非成员）**：非 SHARP_GEN 下实际成员是 union
  的 `ArraySize`（或 `Depth`），赋值用 `td.ArraySize`。
- **`RefCntAutoPtr` 无 `.Get()`**：取裸指针用 `.RawPtr()`（或隐式 `operator T*`）。
- **UV 原点**：`create_box` 产 `(0,0)` 左下 UV（VSG 默认分支）；Vulkan 图像原点左上。C5
  棋盘格需在消费时对齐（本阶段 PS 不做 y 翻转，纹理数据上传时按需处理）。

## D 里程碑新坑（DrawIndexed / 多纹理 / 兜底缓冲，2026-09-02）

> 都是真实多 mesh 模型（female02，6 mesh 多贴图）才暴露；C5 单纹理单几何从未踩到。

### 坑 A：`DrawIndexed` 索引类型写死 uint16，uint32 索引被错位解释

- **现象**：模型顶点乱连、看似共用顶点、网格错乱。
- **根因**：`DrawIndexed` 原写死 `attribs.IndexType = VT_UINT16`，但 AssimpReaderWriter 用
  `UIntArray`（uint32）存索引 → DG 按 16 位错位解释索引流。
- **修复**：按 `geometry.indices->value_size() == sizeof(uint16_t)` 动态选 `VT_UINT16` /
  `VT_UINT32`。

### 坑 B：`g_tex` 纹理变量 `MUTABLE` 不能多纹理

- **现象**：真实模型 6 mesh 多贴图，同一 SRB 上 MUTABLE 变量已绑非空资源再绑另一个，DG 报
  `Non-null texture view already bound ... disallowed`。
- **根因**：MUTABLE 变量一经绑定即固定，per-geometry 切换纹理须用 DYNAMIC。
- **修复**：`g_tex` 改 `SHADER_RESOURCE_VARIABLE_TYPE_DYNAMIC`（MVP 的 `SceneAttribs` 本就是
  DYNAMIC），`CommitShaderResources` 前 `Set`，per-geometry 多纹理正常。

### 坑 C：兜底缓冲固定容量假设崩溃

- **现象**：无 UV/无颜色几何顶点数超过固定 256 容量即 assert 崩溃（真实模型 mesh 几千顶点必崩）。
- **根因**：`record_traversal` 原用 `k_fallback_vertex_capacity=256` 的全 0 UV / 全白颜色固定缓冲。
- **修复**：按需创建——`ensure_fallback_buffer` 按 `vertex_count` 建 IMMUTABLE 填充缓冲，
  以 `vertex_array` 指针缓存于 `zero_uv_buffers` / `white_color_buffers` map。

## 多后端踩坑记录

> 下面四个坑都是「某后端正常、某后端报错」的跨后端差异，最容易在只测单一后端时漏掉。
> **每次改动 shader / 资源绑定后，至少验证 D3D11 + OpenGL 两个后端**（Vulkan 通常一次通过，
> OpenGL 因 HLSL→GLSL 转换最容易踩坑）。

### 坑 1：shader 资源变量默认 STATIC，无法逐帧绑定（Vulkan 报错）

- **现象**：`No resource is assigned to static shader variable 'SceneAttribs'`、`No resource
  is bound to variable 'SceneAttribs'`，最后 `Failed to submit command buffer`。
- **根因**：`PipelineResourceLayoutDesc::DefaultVariableType` 默认
  `SHADER_RESOURCE_VARIABLE_TYPE_STATIC`。STATIC 变量在创建 PSO 时即被固定，无法通过
  `IShaderResourceBinding::GetVariableByName` 获取（该接口只能拿到 MUTABLE / DYNAMIC 变量）。
- **修复**：在 PSO `ResourceLayout.Variables` 显式声明
  `{SHADER_TYPE_VERTEX, "SceneAttribs", SHADER_RESOURCE_VARIABLE_TYPE_DYNAMIC}`；绑定处判空，
  失败即 `return false`。

### 坑 2：OpenGL 强制要求 CombinedTextureSamplers

- **现象**：`Combined texture samplers are required to convert HLSL source to GLSL`，Shader
  创建失败。
- **根因**：`ShaderDesc::UseCombinedTextureSamplers` 默认 `False`；OpenGL 后端 HLSL→GLSL 转换
  强制要求 `True`，**即使 shader 里根本没有纹理采样器**。
- **修复**：所有 shader 显式 `Desc.UseCombinedTextureSamplers = True`。

### 坑 3：`input` / `output` 是 NVIDIA GLSL 保留字

- **现象**：`syntax error, unexpected reserved word, expecting ';' or '(' at token "output"`。
- **根因**：NVIDIA GLSL 编译器将 `input` / `output` 视为保留字；当 HLSL 用 `out` 参数且参数名
  为 `output` 时，DG 转换出的 GLSL 会生成名为 `output` 的变量，触发编译错误。
- **修复**：shader 的参数名 / 局部变量避开 `input` / `output`，改用 `vs_in` / `ps_in` / `ps_out`。

### 坑 4：阶段间 varying 名由参数名决定，VS 输出名必须 == PS 输入名

- **现象**：`error: "_ps_in_color" not declared as an output from the previous stage`，PSO 链接
  失败。
- **根因**：DG 的 HLSL→GLSL 转换器用**参数名**（而非语义 / 字段名）生成阶段间传递变量
  （varying）的名字。VS 用「返回值风格」时，输出名基于返回类型名（`PSInput` →
  `_PSInput_color`）；PS 用「in 参数风格」时，输入名基于参数名（`ps_in` → `_ps_in_color`），
  两者不一致。
- **修复**：统一用 `out` 参数风格，且 **VS 的 `out` 参数名 == PS 的 `in` 参数名**（都叫
  `ps_in`）。这与 DG 官方 `Tutorial01_HelloTriangle` 约定一致（VS 的 `out` 参数与 PS 的 `in`
  参数同名 `PSIn`）。

### 坑 5：`Inherit<Group, View>` 双重派发精确匹配，只覆写 `apply(Group&)` 会静默跳过 View

- **现象**：窗口只有清屏背景色，三角形完全不渲染，无任何报错。
- **根因**：`View` 是 `Inherit<Group, View>`，`accept` 会精确分发到 `apply(View&)`（而非
  `apply(Group&)`）。渲染遍历器 `VertexCollector` 只覆写了 `apply(Group&)` / `apply(Geometry&)`，
  未覆写 `apply(View&)`，于是走到 `Visitor` 基类的空实现 → 不遍历 View 的 children →
  收集不到任何顶点 → 只清屏不绘制。
- **修复**：任何需要遍历整棵场景树（含 `View` 根节点）的 visitor，都必须同时覆写
  `apply(View&)`，并转调 `apply(static_cast<Group&>(view))` 复用 Group 遍历逻辑。
- **通用规则**：`Inherit<Base, Derived>` 会精确派发到**最派生类型**。给组合节点写 visitor 时，
  不要只覆写基类重载而漏掉派生类型，否则该类型会静默走基类空实现（不报错、只丢数据）。

## 开发守则

1. 逐帧更新的 uniform（cbuffer）一律显式声明 `SHADER_RESOURCE_VARIABLE_TYPE_DYNAMIC`。
2. 所有 shader 显式 `UseCombinedTextureSamplers = True`。
3. shader 命名避开 `input` / `output` 等 GLSL 保留字。
4. 阶段间传递变量：VS 输出参数名 == PS 输入参数名（`out` 参数风格）。
5. 每次改 shader / 绑定后，至少验证 D3D11 + OpenGL 两个后端。
6. 遍历器遇到继承组合节点（如 `View : Inherit<Group, View>`）时，必须同时覆写派生类型的
   `apply`，否则会静默跳过整棵子树（只清屏、不绘制，且无报错）。

## 多后端排障记录（2026-09-01，里程碑 B 相机交互期）

> 背景：multi_backend / viewer 多后端验证（VK/D3D11/D3D12/GL）期间集中爆发的问题。
> 前 6 项已修复；最后一项「viewer 单独 OpenGL 不显示」经漫长调试仍未解决，记录全部事实与
> 排除项，供后续专项排查。

### 问题 1：MVP 乘法约定错位（核心根因，VK/D3D 已修复）

- **现象**：单位矩阵 MVP 时三角形正常；换成真实透视 MVP 后三角形消失（VK/D3D）。
- **根因**：PLS `mat4` 列主序存储（`view_proj = projection * view`），但 shader 用
  `mul(float4(pos, 1.0), g_mvp)`（行向量左乘），与列主序不匹配，等于把矩阵转置解释。
  单位矩阵对称不受转置影响，故此前单位矩阵测试显示正常；非对称透视矩阵一上场就崩。
- **修复**：VS shader 改为 `mul(g_mvp, float4(vs_input.pos, 1.0))`（矩阵 × 列向量），并移除
  上传前临时加的 `transpose(view_proj)`。`examples/gl_minimal/main.cpp` 同步修改。
- **对照结论**：Diligent 官方示例用行主序 + `mul(v, M)`；omni-engine 用列主序 + `mul(M, v)`。
  两种写法都对，关键是**存储方式与 mul 操作数顺序必须匹配**。

### 问题 2：Trackball 缺 Y 翻转（鼠标映射乱，已修复）

- **现象**：初始化不显示三角形、鼠标拖拽映射很乱。
- **根因**：对照 VSG 原版 `Trackball.cpp`，其 `tbc()` 球面坐标有 `-v.y` 翻转；PLS
  `src/app/trackball.cpp` 的 `tball()` 漏了 Y 翻转。
- **修复**：球面坐标 `a(n1.x, -n1.y, ...)`、`b(n2.x, -n2.y, ...)`。

### 问题 3：perspective 投影 Y 分量符号（已修复）

- `include/pls/maths/transform.h` 投影矩阵 Y 分量 `-f` 改为 `+f`：Diligent 各后端统一
  DirectX 约定，不再手动做 Y 翻转。

### 问题 4：`create_pipeline_resources` 幂等保护不完整（已修复）

- **现象**：中途失败后重试会绕过后续创建，资源缺失但不报错。
- **根因**：原 `if (pso) return true` 只检查 PSO；若 PSO 已建而 SRB / buffer 缺失，重试会
  直接 return true。
- **修复**：改为 `if (pso && srb && mvp_buffer && tex_var && white_texture_view)` 全量检查；
  清理重复的 `srb.Release()`；失败路径重置 `mvp_var = nullptr; tex_var = nullptr;`。

### 问题 5：DSV 格式与绑定不一致（VK 报错，已修复）

- **现象**：VK 刷 "Active render pass incompatible with PSO"。
- **根因**：PSO `DSVFormat` 用的是 `swap_chain->GetDesc().DepthBufferFormat`（D32），
  `SetRenderTargets` 却未绑定实际的深度缓冲视图。
- **修复**：`SetRenderTargets` 绑定 `swap_chain->GetDepthBufferDSV()`，并加
  `ClearDepthStencil`。

### 问题 6：MSVC「条件始终为 true」误报（已修复）

- **现象**：`CreateXXX(..., &out)` 后 `if (!out)` 被 MSVC 静态分析误报（认为 out 恒非空）。
- **修复**：改用局部变量接收：`device->CreateGraphicsPipelineState(pso_ci, &new_pso);
  pso = std::move(new_pso);`，随后对 `new_pso` 判空不再误报。

### 问题 7（未解决）：viewer 单独 OpenGL 不显示

- **事实清单**：
  - 背景色 `#596c95` = clear_color `{0.1, 0.15, 0.3}` 的 sRGB 编码 → clear / present 正常；
  - GL 端 `draw_geometry count = 2` → 几何已被收集处理；
  - MVP / 顶点 / shader / 配置与正常显示的 gl_minimal (GL) 逐字节一致；
  - gl_minimal (GL) 正常显示，RecordTraversal (GL) 不显示 → 差异集中在 RecordTraversal 的
    提交路径。
- **已排除**：MVP 数学、shader、顶点数据、几何收集、zero_uv 兜底、幂等保护、DSV 格式/绑定、
  显式视口/scissor（注释掉无效）、GL 转置上传（撤掉）、SetVertexBuffers 与
  CommitShaderResources 顺序（对齐 gl_minimal 仍无效）。
- **崩溃教训**：GL combined sampler + immutable sampler 要求 PS **必须真实采样 `g_tex`**。
  删除采样会崩 "Immutable sampler 'g_tex' ... not assigned"；连 `g_tex.Sample(...) * 0.0`
  也会被 HLSL 优化剔除而崩溃。gl_minimal 白纹理兜底、`UseCombinedTextureSamplers = true`、
  immutable sampler `"g_tex"` 均与 RecordTraversal 一致。
- **下一步方向（推测，未验证）**：GL 后端对顶点缓冲 stride / offset / input layout 的处理
  与 VK/D3D 有差异，重点对照 Diligent 官方 GL 示例的
  `IVertexBufferBinding` 提交方式与 RecordTraversal 的差异。

> **后续结论已深化（见 `docs/troubleshooting/gl_backend.md`）**：黑盒二分确认问题**不是**顶点缓冲
> stride/offset/input layout，而是 GL 端 `cbuffer SceneAttribs { float4x4 g_mvp }` 的 MVP
> uniform 恒读到**全零矩阵**——VS 顶点位置直通 NDC 时三角形能正常显示（证明顶点/attribute/
> 纹理/PSO/draw 全链路 GL 正常），但用 g_mvp 对角线编码颜色探针显示纯黑。根因怀疑 DG GL
> 后端 UBO 绑定/反射层与 PLS PSO 资源声明不匹配导致 `glUniformBlockBinding` 静默跳过。
> 该问题已收尾，下里程碑先打印 shader 反射确认 block 实际名再修。
