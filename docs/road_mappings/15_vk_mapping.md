# vk/ —— Vulkan 封装

VSG `vk` 模块的迁移档案。PLS 用 Diligent Engine 替代 Vulkan 原生，本模块通常标注 ➖。

> PLS `backend` 域的实现要点与多后端踩坑记录见 [16_backend_mapping.md](16_backend_mapping.md)。

## 文件清单

| h 文件 | cpp 文件 | 职责 | PLS 状态 |
|--------|---------|------|:--------:|
| AllocationCallbacks.h | AllocationCallbacks.cpp | 分配回调 | |
| CommandBuffer.h | CommandBuffer.cpp | 命令缓冲 | |
| CommandPool.h | CommandPool.cpp | 命令池 | |
| Context.h | Context.cpp | 上下文（设备/队列聚合）| |
| DescriptorPool.h | DescriptorPool.cpp | 描述符池 | |
| DescriptorPools.h | DescriptorPools.cpp | 描述符池集合 | |
| Device.h | Device.cpp | 逻辑设备 | |
| DeviceExtensions.h | DeviceExtensions.cpp | 设备扩展 | |
| DeviceFeatures.h | DeviceFeatures.cpp | 设备特性 | |
| DeviceMemory.h | DeviceMemory.cpp | 设备内存 | |
| Fence.h | Fence.cpp | 栅栏 | |
| Framebuffer.h | Framebuffer.cpp | 帧缓冲 | |
| Instance.h | Instance.cpp | 实例 | |
| InstanceExtensions.h | InstanceExtensions.cpp | 实例扩展 | |
| MemoryBufferPools.h | MemoryBufferPools.cpp | 内存缓冲池 | |
| PhysicalDevice.h | PhysicalDevice.cpp | 物理设备 | |
| Queue.h | Queue.cpp | 队列 | |
| RenderPass.h | RenderPass.cpp | 渲染 pass | |
| ResourceRequirements.h | ResourceRequirements.cpp | 资源需求 | |
| Semaphore.h | Semaphore.cpp | 信号量 | |
| Slots.h | Slots.cpp | 槽位 | |
| State.h | State.cpp | 状态 | |
| SubmitCommands.h | SubmitCommands.cpp | 提交命令 | |
| Surface.h | Surface.cpp | 表面 | |
| Swapchain.h | Swapchain.cpp | 交换链 | |
| vk_buffer.h | | Vulkan 缓冲封装 | |
| vulkan.h | | Vulkan 头聚合 | |
