---
name: Bug 报告
about: 崩溃、渲染错误、构建失败等可复现的问题
title: '[bug] '
labels: bug
assignees: ''
---

## 环境

| 项 | 值 |
|---|---|
| 构建配置 | Debug / Release |
| 渲染后端 | Vulkan / D3D12 / D3D11 / OpenGL |
| GPU / 驱动 |  |
| 提交 hash |  |

## 复现步骤

1.
2.
3.

**数据/资产**：用的是哪份资产？（仓内 `asg_scene_graph/tests/assets/...`，还是外部数据集？外部数据请给**来源与规模**，不必附文件）

## 期望行为

## 实际行为

## 崩溃信息（若为崩溃）

本仓自带崩溃转储：运行 `osgb_probe` 会在其目录写出 `crash_<时间>_pid<pid>.dmp`。

```
# 拿到调用栈（需要与 dump 同一次构建的 .pdb，Debug 目录里有）
cdb -z crash_xxx.dmp -y <pdb目录> -c ".ecxr; kb" 
```

<!-- 贴出 asg 侧的栈帧（asgd!asg::... 那几行）即可，不必贴全量日志。 -->

## 附加信息

<!-- 日志、截图、`.ai_scratch` 产物等。 -->
