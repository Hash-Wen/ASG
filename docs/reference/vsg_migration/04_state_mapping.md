# state/ —— 渲染状态

VSG `state` 模块的迁移档案。

## 文件清单

| h 文件 | cpp 文件 | 职责 | asg 状态 |
|--------|---------|------|:--------:|
| ArrayState.h | ArrayState.cpp | 数组状态（array 绑定）| |
| BindDescriptorSet.h | BindDescriptorSet.cpp | 描述符集绑定 | |
| Buffer.h | Buffer.cpp | 缓冲资源 | |
| BufferInfo.h | BufferInfo.cpp | 缓冲信息 | |
| BufferView.h | BufferView.cpp | 缓冲视图 | |
| ColorBlendState.h | ColorBlendState.cpp | 颜色混合状态 | |
| ComputePipeline.h | ComputePipeline.cpp | 计算管线 | |
| DepthStencilState.h | DepthStencilState.cpp | 深度模板状态 | |
| Descriptor.h | Descriptor.cpp | 描述符基类 | |
| DescriptorBuffer.h | DescriptorBuffer.cpp | 缓冲描述符 | |
| DescriptorImage.h | DescriptorImage.cpp | 图像描述符 | |
| DescriptorSet.h | DescriptorSet.cpp | 描述符集 | |
| DescriptorSetLayout.h | DescriptorSetLayout.cpp | 描述符集布局 | |
| DescriptorTexelBufferView.h | DescriptorTexelBufferView.cpp | texel 缓冲描述符 | |
| DynamicState.h | DynamicState.cpp | 动态状态 | |
| GraphicsPipeline.h | GraphicsPipeline.cpp | 图形管线 | |
| Image.h | Image.cpp | 图像资源 | ✅ C2（裁剪） |
| ImageInfo.h | ImageInfo.cpp | 图像信息 | |
| ImageView.h | ImageView.cpp | 图像视图 | |
| InputAssemblyState.h | InputAssemblyState.cpp | 输入装配状态 | |
| material.h | | 材质组合工具 | ✅ v3 E.3（include/asg/state/material.h，Material 纯数据）|
| MultisampleState.h | MultisampleState.cpp | 多重采样状态 | |
| PipelineLayout.h | PipelineLayout.cpp | 管线布局 | |
| PushConstants.h | PushConstants.cpp | 推送常量 | |
| QueryPool.h | QueryPool.cpp | 查询池 | |
| RasterizationState.h | RasterizationState.cpp | 光栅化状态 | |
| ResourceHints.h | ResourceHints.cpp | 资源提示 | |
| Sampler.h | Sampler.cpp | 采样器 | ✅ C2（裁剪） |
| ShaderModule.h | ShaderModule.cpp | 着色器模块 | |
| ShaderStage.h | ShaderStage.cpp | 着色器阶段 | |
| StateCommand.h | StateCommand.cpp | 状态命令基类 | |
| StateSwitch.h | StateSwitch.cpp | 状态开关 | |
| TessellationState.h | TessellationState.cpp | 曲面细分状态 | |
| VertexInputState.h | VertexInputState.cpp | 顶点输入状态 | |
| ViewDependentState.h | ViewDependentState.cpp | 视相关状态 | |
| ViewportState.h | ViewportState.cpp | 视口状态 | |

## C2 差异说明（已交付）

本域当前只落地 `Image`/`Sampler` 两个纯数据类（roadmap_v2.md C2），其余状态类（管线状态/描述符/缓冲等）待 C4+ 按需引入。

### Image（对齐 `vsg/state/Image.h`）

- **成员**：`ref_ptr<Data> data` + `uint32_t format`（VkFormat 数值，0 = 未定义）；宽高由 Data 提供（`width()/height()`），不重复存成员避免两处不一致。
- **构造**：`format` 从 `data->properties.format` 继承（对齐 VSG 构造函数行为）。
- **裁剪**：Vulkan 资源字段（`_implementation`/`vk()`/`compile()`/`usage()`/`layout()`/`extent` 等）一律不持有；RGB→RGBA remap 不做（Vulkan 限制由 backend 消费时按需处理）。

### Sampler（对齐 `vsg/state/Sampler.h`）

- **成员**（6 个）：`Filter mag_filter/min_filter`（Nearest/Linear）+ `AddressMode address_mode_u/v/w`（Repeat/MirrorRepeat/ClampToEdge）+ `float max_anisotropy`（0 = 禁用各向异性）。
- **裁剪**（VSG 原版 15 个 → asg 6 个）：mipmapMode、mipLodBias、anisotropyEnable（语义并入 `max_anisotropy > 0`）、compareEnable/compareOp、minLod/maxLod、borderColor、unnormalizedCoordinates。
- **枚举值对齐**：`Filter` 对齐 `VkFilter`、`AddressMode` 对齐 `VkSamplerAddressMode`，backend 与 Vulkan 1:1 数值互转。
- **回补触发**：出现 mipmap 采样 → 回补 `mipmap_mode` + `min_lod`/`max_lod`；阴影/深度采样 → 回补 `compare_enable`/`compare_op`；余者无消费者不实现（惯例见 `08_io_mapping.md`）。
