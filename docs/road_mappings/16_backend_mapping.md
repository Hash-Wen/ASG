# backend/ —— Diligent 渲染后端（对应 VSG vk 模块）

VSG `vk` 模块的迁移档案。PLS 用 **Diligent Engine** 替代 Vulkan 原生，`backend` 域即 `vk`
的替代实现：一套代码同时支撑 D3D11 / D3D12 / OpenGL / Vulkan。

> 与 [15_vk_mapping.md](15_vk_mapping.md) 的关系：前者列 VSG `vk` 原版文件清单（全部 ➖，
> 已被 DG 替代）；本文件记录 PLS `backend` 域的实现要点与**多后端踩坑**。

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

当前 `backend` 域仅 `render_engine.h/.cpp` 两个文件，所有 DG 封装内联在
`RenderEngine::Impl`（PIMPL）内，不拆分子文件——遵循「最小可用」原则，M4 再按需拆分。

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
