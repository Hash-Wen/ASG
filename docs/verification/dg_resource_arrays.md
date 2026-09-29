# DG 资源数组 / descriptor indexing 支持度（实测）

> **性质**：一次性**实测**数据（非设计文档）。工具：`asg_verification/dg_array_probe/`。
> **为什么测**：`reference/shader_contract.md` §13.4 / `planning/roadmap_v4.md` §3 **MD2** /
> `decisions.md` **D82** 把"先实测 Diligent 的 descriptor indexing / 资源数组支持度"定为将来
> 任何「很多纹理」路线的**唯一入口**——在事实到手之前所有方案都只是猜测。本文件即该事实。
>
> - 日期：2026-09-11
> - 环境：NVIDIA GeForce RTX 4070 Laptop / 驱动 48.376.0；Windows
> - Diligent：`F:\03_WORKSPACE\Clion\.github_codes\DiligentEngine`（master 基线，含 v2.5.6 之后特性）
> - 复现：`dg_array_probe -m d3d11|d3d12|gl|vk [--runtime-arrays]`
> - **本表已固化为回归断言**：`ctest -C Debug -L gpu -R dgarrays`（5 条，见 `asg_verification/CMakeLists.txt`）。
>   若将来 DG 升级或后端行为变化（如 VK 的 glslang 补上 `NonUniformResourceIndex`），
>   这些用例会主动报警 → 回来复核本文件与 `roadmap_v4.md` MD2。

## 0. 方法与可信度

探针建 4 张 1×1 纯色纹理（红/绿/蓝/黄）绑成数组 → 全屏三角形按索引采样 → 离屏
**RGBA8_UNORM**（非 sRGB，保证逐字节精确）渲染 → 回读 → **断言采样点颜色 = 期望的那个数组元素**。
即判据是"**采到了正确的元素**"，不是"没崩"。

**对照项 L0（单纹理，非数组）四端全部 `ok`** → 探针自身管线（设备/SRB/绘制/回读/断言）可信，
其余各量的失败可归因于后端能力而非探针。

## 1. 设备能力（`device->GetDeviceInfo().Features`，实测）

| 后端 | `ShaderResourceStaticArrays` | `ShaderResourceRuntimeArrays` | `BindlessResources` |
|---|---|---|---|
| D3D11 | ENABLED | **DISABLED** | DISABLED |
| D3D12 | ENABLED | **ENABLED** | ENABLED |
| Vulkan（默认） | ENABLED | **DISABLED** | ENABLED |
| Vulkan（`--runtime-arrays` 显式请求后） | ENABLED | **ENABLED** | ENABLED |
| OpenGL | ENABLED | DISABLED | DISABLED |

> ⚠️ **Vulkan 的 `RuntimeArrays` 默认是关的**：DG 的 VK 工厂只在 `EngineVkCreateInfo::Features`
> 里看到该特性时才启用 `VK_EXT_descriptor_indexing`（`EngineFactoryVk.cpp`）。
> 未显式请求 → 能力恒为 DISABLED。**仓内引擎（`src/backend/render_engine.cpp`）没有请求。**

## 2. 五级量级实测结果

| 量级 | 内容 | D3D11 | D3D12 | Vulkan | OpenGL |
|---|---|---|---|---|---|
| **L0** | 单纹理（**对照项**） | ok | ok | ok | ok |
| **L1** | `Texture2D g_tex[4]` + **均匀索引**（cbuffer） | ❌ | ✅ | ✅ | ✅ |
| **L2** | 定长数组 + **逐像素索引**（非均匀） | ❌ | ✅ | ✅ | ❌ |
| **L2n** | L2 + `NonUniformResourceIndex`（**真 descriptor indexing 语义**） | ❌ | ✅ | ❌ | ❌ |
| **L3** | **运行时尺寸数组** `Texture2D g_tex[]` | ❌ | ❌ | ❌ | ❌ |
| | **合计** | **1/5** | **4/5** | **3/5** | **2/5** |

## 3. 失败原因（DG 报错原文）

**D3D11**（FXC，SM 5.0）
- L1/L2：`error X3512: sampler array index must be a literal expression` —— 动态索引纹理数组不被接受
  （改用**分离采样器**后仍报同错，说明不是 combined sampler 的问题）
- L2n：`error X3535: 'NonUniformResourceIndex' requires shader model 5 or higher`
- L3：`error X3074: 'g_tex': implicit array missing initial value`（SM 5.0 无无界数组）

**Vulkan**
- L2n：glslang 前端 `'NonUniformResourceIndex' : no matching overloaded function found` ——
  **DG 的 HLSL→SPIR-V（glslang）路径不实现 `NonUniformResourceIndex`**
- L3（未 opt-in）：`Incorrect Desc.Resources[0].Flags (RUNTIME_ARRAY). The flag can only be used if
  ShaderResourceRuntimeArrays device feature is enabled.` —— **证实必须显式 opt-in**
- L3（已 opt-in）：签名建成，但 **`CreateShaderResourceBinding` 失败**

**D3D12**
- L0–L2n 全通过 —— **四端中唯一支持 `NonUniformResourceIndex` 的后端**（`Max device shader model: 6_7`）
- L3：运行时数组签名建成、能力 ENABLED，但 **`CreateShaderResourceBinding` 失败**

**OpenGL**
- L1 通过（**均匀索引**可用），L2/L2n/L3 均 `Failed to compile shader`
- `BindlessResources = false`（DG 硬编码 `ENABLE_FEATURE(BindlessResources, false)`）

## 4. 结论（对 MD2 的答复）

1. **「bindless / descriptor indexing」这条路线现在走不通**：四端**无一**能建出并绑定
   **运行时尺寸数组**（L3 全灭）。D3D11/GL 连能力都没有；D3D12/VK 有能力但 SRB 建不出来
   （待查是 DG 用法细节还是限制——**但它不影响结论**，因为 D3D11/GL 已出局）。
2. **唯一具备完整语义的是 D3D12**（per-pixel 索引 + `NonUniformResourceIndex` 均通过）。
3. **Vulkan 需显式 opt-in**，且即使 opt-in，`NonUniformResourceIndex` 被 glslang 挡住
   → **VK 与 D3D12 之间不存在"同一份 HLSL bindless 代码两跑"的可行路径**。
4. **GL 是所有方案的短板**，与既有认知一致（`shader_contract.md` §2.4 / §8）：只有
   **静态定长数组 + 均匀索引**（L1）可用；逐像素索引不可用。
5. **对将来的含义**：若要"很多纹理"，可行方向**不是** bindless/资源数组，而是回到
   **`Texture2DArray` + slice**（正是仓内 GL 端 `texture_array.*` 的既有做法）或
   **多趟/多 SRB**；任何"整体 array 化"仍受 `decisions.md` **D82** 与 MD1 **架构红线**约束。

## 5. 遗留（未解决，不阻塞结论）

- D3D12/VK 上 `CreateShaderResourceBinding` 失败的确切原因未查明（可能需
  `SRBAllocationGranularity` / 运行时数组的显式绑定方式）。若将来真要 bindless，从这里续。
- 探针未覆盖 `Texture2DArray` + 动态 slice 这一替代路线（如需，可扩一个量级）。
