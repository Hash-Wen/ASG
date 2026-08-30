# state/ —— 渲染状态

VSG `state` 模块的迁移档案。

## 文件清单

| h 文件 | cpp 文件 | 职责 | PLS 状态 |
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
| Image.h | Image.cpp | 图像资源 | |
| ImageInfo.h | ImageInfo.cpp | 图像信息 | |
| ImageView.h | ImageView.cpp | 图像视图 | |
| InputAssemblyState.h | InputAssemblyState.cpp | 输入装配状态 | |
| material.h | | 材质组合工具 | |
| MultisampleState.h | MultisampleState.cpp | 多重采样状态 | |
| PipelineLayout.h | PipelineLayout.cpp | 管线布局 | |
| PushConstants.h | PushConstants.cpp | 推送常量 | |
| QueryPool.h | QueryPool.cpp | 查询池 | |
| RasterizationState.h | RasterizationState.cpp | 光栅化状态 | |
| ResourceHints.h | ResourceHints.cpp | 资源提示 | |
| Sampler.h | Sampler.cpp | 采样器 | |
| ShaderModule.h | ShaderModule.cpp | 着色器模块 | |
| ShaderStage.h | ShaderStage.cpp | 着色器阶段 | |
| StateCommand.h | StateCommand.cpp | 状态命令基类 | |
| StateSwitch.h | StateSwitch.cpp | 状态开关 | |
| TessellationState.h | TessellationState.cpp | 曲面细分状态 | |
| VertexInputState.h | VertexInputState.cpp | 顶点输入状态 | |
| ViewDependentState.h | ViewDependentState.cpp | 视相关状态 | |
| ViewportState.h | ViewportState.cpp | 视口状态 | |
