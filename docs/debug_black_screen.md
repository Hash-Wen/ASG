# 黑色渲染问题排查记录（Black Screen Debug Log）

> 目的：记录 OpenGL 后端黑色渲染问题的排查历程与已踩坑，避免反复重读源码、重复踩坑。
> 涉及代码：`src/backend/render_engine.cpp`（设备/交换链）、`src/backend/record_traversal.cpp`（管线/绘制）。
> 更新：每踩一个新坑或得到一个结论就追加一条，别让记忆"外置"失效。

---

## 1. 问题概述

- **后端**：OpenGL（native GLSL 直通，绕开 hlsl2glsl 转换器）；按文档要求每次改 shader/绑定后应同时验证 D3D11 等至少两个后端。
- **现象**：窗口清屏色正常（深蓝灰 `k_clear_color`），但几何/三角形不显示（整体仍是清屏色/黑）。
- **排查主线**：分离数组顶点（position/uv/color 三 slot）+ MVP UBO（`SceneAttribs`，binding=0），PS 输出纯色定位「顶点/Draw 基础」是否工作。

---

## 2. 已踩的坑（按排查顺序）

### 坑 1：STATIC 变量无法 `GetVariableByName` ✅ 已解决
- `SceneAttribs` 若声明为 `SHADER_RESOURCE_VARIABLE_TYPE_STATIC`，`srb->GetVariableByName(SHADER_TYPE_VERTEX, "SceneAttribs")` 返回 **null**，UBO 无法绑定。
- **解决**：改为 `SHADER_RESOURCE_VARIABLE_TYPE_DYNAMIC`。
- **当前验证**：诊断输出 `GetVariableByName(SceneAttribs)=非空, buffer_size=64` → 已解决。

### 坑 2：OpenGL 后端 `SeparablePrograms` 未启用 → UBO 无法绑定 ✅ 已解决
- OpenGL 后端默认 `SeparablePrograms = DISABLED`，走 non-separable（monolithic program）路径，该路径下 `ShaderResourceQueries` 被连带禁用，导致 UBO 数据无法绑定到 shader。
- **解决**（`render_engine.cpp` `create_opengl`）：
  ```cpp
  engine_ci.Features.SeparablePrograms = DEVICE_FEATURE_STATE_ENABLED;
  ```
- **连带约束**：separable program 下，VS 写 `gl_Position` 前必须显式重声明 `gl_PerVertex`：
  ```glsl
  out gl_PerVertex { vec4 gl_Position; };
  ```
  否则 GLSL 编译报错。

### 坑 3：native GLSL 源不能写 `#version`
- DG 的 `BuildGLSLSourceString` 会自动加版本前缀，手写 `#version` 会重复/冲突。
- **约定**：shader 源里一律不写 `#version`。

### 坑 4：`UseCombinedTextureSamplers` 必须为 True（OpenGL）
- OpenGL 后端强制要求 `ShaderDesc.UseCombinedTextureSamplers = True`。
- 当前临时移除纹理变量（`g_tex`），本坑暂不触发，回补纹理时需注意。

### 坑 5：y 翻转方向未定论（实验5）
- 怀疑 DirectX 左上角 vs OpenGL 左下角差异导致图元在视口外。
- Diligent 统一 DirectX **左上角**约定（viewport/scissor 均按左上角设置）。
- 实验5 去掉 y 翻转，结论尚未归档（黑色问题未因此解决，暂搁置）。

### 坑 6：`USAGE_IMMUTABLE` 缓冲大小必须精确等于初始数据
- DG `ValidateBufferInitData` 要求 IMMUTABLE 缓冲 `DataSize` 必须等于缓冲 `Size`（不能向上取整）。
- **做法**：几何静态数据缓冲 `Size = data_size()`（精确），数据变化（`modified` 变）时重建为新大小。

### 坑 7：D3D12 每帧动态缓冲必须 Map（DvpVerifyDynamicAllocation 断言）
- 为避开 D3D12「每帧动态缓冲首次使用前必须 Map」的断言，本阶段 Geometry 数据视为静态
  （`StaticData`），统一用 `USAGE_IMMUTABLE` 创建时一次性上传、永久复用。
- MVP uniform 缓冲仍走 `DYNAMIC`（每帧 `MapHelper` `MAP_FLAG_DISCARD`），动态路径独立处理。

---

## 3. 当前诊断开关状态（`record_traversal.cpp` 顶部）

| 开关 | 当前值 | 作用 |
|------|--------|------|
| `k_use_identity_matrix` | `false` | 上传 identity 替代真实 view_proj（实验7①） |
| `k_visualize_mvp_elements` | `true` | 诊断版 shader：位置直通 + 把 `g_mvp` 元素输出为颜色（实验7②） |
| `k_use_immutable_mvp` | `true` | MVP 用 IMMUTABLE buffer 创建时上传固定矩阵，绕开每帧 Map（实验8） |
| `k_hardcode_vs_color` | `false` | VS 硬编码红，绕开 `g_mvp` 读取（实验10） |

诊断版 shader 预期颜色（当前 `k_visualize_mvp_elements=true` + `k_use_immutable_mvp=true`）：
- `g_mvp` 正确到达 → `ps_in_color = vec3(g_mvp[3][3], g_mvp[0][0], 0.0)` = `(2.0, 0.974, 0.0)` → clamp 后 **橙黄 (1.0, 0.974, 0.0)**。
- identity → **黄 (1.0, 1.0, 0.0)**。
- `g_mvp` 零矩阵（UBO 未绑定）→ **黑**。

---

## 4. 当前现象与已排除项

- 最新诊断输出（用户贴）：
  ```
  [diag] CreateGraphicsPipelineState pso=000001CE7F9B8B00
  [diag] GetVariableByName(SceneAttribs)=000001CE02910EC0, buffer_size=64
  ```
  → PSO 创建成功、`SceneAttribs` 变量非空、`buffer_size=64`（= 16×float，MVP 正确）。**坑1 已排除**。
- 但渲染**仍是黑色**。按诊断版预期，若 UBO 绑定生效应显示橙黄 → 仍未橙黄说明问题在
  **UBO 绑定/反射层** 或 **varying 链路** 或 **顶点/Draw 未生效**。

---

## 5. 下一步排查方向（待验证）

1. **二分 varying vs UBO**：置 `k_hardcode_vs_color = true`（VS 硬编码红，绕开 `g_mvp` 读取）。
   - 显示红 → varying 正常，`g_mvp` 是零矩阵（UBO 绑定/反射问题）。
   - 仍黑 → varying 断裂 或 顶点/Draw 根本没提交。
2. **native GLSL UBO binding 重映射**：shader 显式 `layout(std140, binding=0)` 与 DG 反射分配的
   binding 点是否冲突/错位（separable + native GLSL 下 DG 是否重映射 binding）。
3. **顶点缓冲 slot 对齐**：slot0 position / slot1 uv / slot2 color 与连续 layout（`BufferSlot=InputIndex=0,1,2`）是否对得上。
4. **Draw 是否真正提交**：`SetVertexBuffers` 的 3 个缓冲、`DrawIndexed`/`Draw` 的 NumIndices/NumVertices 是否正确。
