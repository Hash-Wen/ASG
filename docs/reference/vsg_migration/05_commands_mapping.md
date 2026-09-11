# commands/ —— 渲染命令

VSG `commands` 模块的迁移档案。

> **处置（2026-09-10 归档）：➖ 不迁移。** v3 决策 D2 已结案——PLS 不恢复 CommandGraph / Commands
> 体系（并行录制走 DG deferred context，见 `docs/planning/archive/roadmap_v3.md` §3 D2）。
> 下方 VSG 文件清单仅作对照留档，**不得据此认为 PLS 待实现**。

## 文件清单

| h 文件 | cpp 文件 | 职责 | PLS 状态 |
|--------|---------|------|:--------:|
| BeginQuery.h | BeginQuery.cpp | 开始查询 | |
| BindIndexBuffer.h | BindIndexBuffer.cpp | 绑定索引缓冲 | |
| BindVertexBuffers.h | BindVertexBuffers.cpp | 绑定顶点缓冲 | |
| BlitImage.h | BlitImage.cpp | 图像 blit | |
| ClearAttachments.h | ClearAttachments.cpp | 清除附件 | |
| ClearImage.h | ClearImage.cpp | 清除图像 | |
| Command.h | Command.cpp | 命令基类 | |
| Commands.h | Commands.cpp | 命令容器 | |
| CopyAndReleaseBuffer.h | CopyAndReleaseBuffer.cpp | 复制并释放缓冲 | |
| CopyAndReleaseImage.h | CopyAndReleaseImage.cpp | 复制并释放图像 | |
| CopyImage.h | CopyImage.cpp | 复制图像 | |
| CopyImageToBuffer.h | CopyImageToBuffer.cpp | 图像复制到缓冲 | |
| CopyImageViewToWindow.h | CopyImageViewToWindow.cpp | 图像视图复制到窗口 | |
| CopyQueryPoolResults.h | CopyQueryPoolResults.cpp | 查询结果复制 | |
| Dispatch.h | Dispatch.cpp | 计算分发 | |
| Draw.h | Draw.cpp | 绘制命令 | |
| DrawIndexed.h | DrawIndexed.cpp | 索引绘制命令 | |
| DrawIndexedIndirect.h | DrawIndexedIndirect.cpp | 索引间接绘制 | |
| DrawIndexedIndirectCommand.h | | 索引间接绘制命令结构 | |
| DrawIndirect.h | DrawIndirect.cpp | 间接绘制 | |
| DrawIndirectCommand.h | | 间接绘制命令结构 | |
| EndQuery.h | EndQuery.cpp | 结束查询 | |
| Event.h | Event.cpp | 事件命令 | |
| ExecuteCommands.h | ExecuteCommands.cpp | 执行子命令 | |
| NextSubPass.h | NextSubPass.cpp | 下一子 pass | |
| PipelineBarrier.h | PipelineBarrier.cpp | 管线屏障 | |
| ResetQueryPool.h | ResetQueryPool.cpp | 重置查询池 | |
| ResolveImage.h | ResolveImage.cpp | 解析图像 | |
| SetDepthBias.h | SetDepthBias.cpp | 设置深度偏置 | |
| SetLineWidth.h | SetLineWidth.cpp | 设置线宽 | |
| SetPrimitiveTopology.h | SetPrimitiveTopology.cpp | 设置图元拓扑 | |
| SetScissor.h | SetScissor.cpp | 设置裁剪 | |
| SetViewport.h | SetViewport.cpp | 设置视口 | |
| WriteTimestamp.h | WriteTimestamp.cpp | 写入时间戳 | |
