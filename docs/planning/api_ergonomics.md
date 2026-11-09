# API 易用性审计（2026-10-27）

> **结论先行**：当前公开 API 的定位是"**能精确表达**"，不是"**能轻松上手**"。
> 写 README quickstart 之前必须先承认这一点 —— 否则 quickstart 会变成"111 行样板的教学"。
>
> 本文只记录**实测到的摩擦点**与**已/未处理**，不做泛泛而谈的"应该更好用"。

## 1. 证据：最小可用程序的成本

| 示例 | 行数 | 与内容无关的样板 |
|---|---|---|
| `asg_examples/checker_texture`（显示一个贴图盒子） | **111 → 96**（本轮之后） | 相机/Viewer/处理器/后端解析 ≈ 25 行 + 4 条**隐性前提** |
| `asg_examples/viewer`（三角形/阴影演示） | 226 | 同上 + 场景构建 |
| `asg_examples/model_viewer`（glTF + 动画） | 555 | 同上 + 动画管理器 |

## 2. 摩擦点清单（按"新手第 5 分钟会卡住"排序）

| # | 摩擦点 | 证据 | 状态 |
|---|---|---|---|
| 1 | **不装 `CloseHandler` 窗口关不掉、不装 `Trackball` 转不动** | `checker_texture/main.cpp` 原先必须手写两行 `add_event_handler` | ✅ 本轮 `quickstart` 默认装 |
| 2 | `aspect = 16/9` 与窗口默认尺寸**隐式耦合** | `camera->set_perspective(60°, 16/9, 0.1, 100)` | 🟡 `quickstart` 给默认值；`Camera` 本身仍要求显式 aspect |
| 3 | 贴图要手填 **Vulkan 枚举数字** `properties.format = 37` | `checker_texture/main.cpp:36`（`k_rgba8_unorm = 37`） | ⬜ 后端概念泄漏进用户代码，应改为 `asg::PixelFormat::RGBA8_UNorm` |
| 4 | 场景**没有默认灯光**，不加灯就是黑的（示例里看不出为什么） | `quickstart` 之前各示例各自手写 ambient+directional | ✅ 本轮默认灯光 |
| 5 | `Viewer::set_view` 两个重载（`view` / `camera+scene`），且**只有 `View` 能挂灯** | `viewer.h:41/44` | 🟡 文档未点明；建议 `set_view(camera, scene, lights)` 便捷重载 |
| 6 | 每加一个能力都要碰 `RenderSettings` + `DgContext` + `ModernPath` + `ModernPipeline` 四层 | 本轮 `gpu_markers` / `tonemap` 各改 5~6 个文件 | ⬜ 属架构（参数下行通道缺统一入口），非本轮范围 |
| 7 | 数组/几何构造偏底层（`Vec3Array::create({...})`、索引手写绕序） | 各示例 `build_scene()` | ⬜ `create_box/quad` 已有；`create_sphere/capsule/cylinder/plane` 已落地（L1，2026-10-28）；缺 `create_grid/uv_sphere` |
| 8 | 错误反馈是 `warn` 日志，**没有返回值语义**（如 `write_gltf` 只能说 true/false） | `gltf.h:191` | ⬜ 需要 `Result<T>` 化（io 域已有 `Result`，渲染侧没有） |
| 9 | `create_box`/`create_sphere` 是**自由函数，不能带位姿创建**——指定位置要手包 `MatrixTransform::create(translate(...))` 一层 | 本会话 L1 `create_sphere` 用法 | ⬜ 加带位姿重载（如 `create_box(box, position)`）；注：变换/几何分离本身是**对齐 VSG/OSG 的正当结构**（共享/实例化），只补"糖"不改结构 |
| 10 | 只有统一 `MatrixTransform`，无 OSG 风格**语义化变换节点**（`PositionAttitudeTransform::setPosition`） | 对比 OSG 典型写法 | ⬜ 属便捷层，评估后再定是否补 |
| 11 | `asg::show` 相机是**写死默认值**（eye/center 固定），不自动适配场景物体 | `quickstart.h:40-41`；`model_viewer` 的"AABB→包围球→自动适配"（约 30 行）未进 show | ⬜ 把包围球自动适配收进 quickstart 默认 |
| 12 | **无"显示模式"切换**（带贴图 / 纯面片 / 纯网格·线框 / 纯顶点·点）——这类"怎么看"的状态没有统一入口 | 本会话 `lod_viewer` 讨论 | ⬜ **全局 + Group 可继承**（照 `Group::set_render_bin`/`set_skeleton` 的"子树继承、内层覆盖外层"）：`RenderMode` 枚举 + `RenderState` 继承 + `DrawGeometry` 传递 + PSO 接 `FillMode`/`g_shaded`/点图元。**设计已评估，往后放**。平台注意：D3D11/12 的 `FillMode` **无 POINT**（纯顶点须走点图元 topology），Vulkan 线框需 `fillModeNonSolid` 特性 |

## 3. 本轮已落地：`asg::app/quickstart.h`

```cpp
return asg::show(build_scene(), {});   // 相机/灯光/Esc/轨道/后端 ≈ 全默认
```

- 只做"**把隐性前提变成默认值**"，不引入新的渲染抽象；
- 每一项都能用 `QuickstartOptions` 关掉（`add_default_lights` / `add_trackball` / `add_close_handler`），
  头注释里给了**等价手写**的 12 行，随时可退回底层；
- `checker_texture` 的 `main` 由 **28 行 → 16 行**，且不再需要知道 `CloseHandler`/`Trackball` 的存在。

**这一层的判据**：`checker_texture -m vk` 能起窗口（本轮实测 5 秒不退出）；
`gpu_*` 全量回归不受影响（quickstart 不被渲染路径引用，只被示例引用）。

## 4. 建议的处理顺序（未排期）

1. **`PixelFormat` 枚举**（消掉 `37` 这种魔法数）—— 改动面小、收益立刻可见；
2. **`set_view(camera, scene, lights)` 便捷重载** + `View` 的 "自带灯光" 说明；
3. **几何工具补齐**（`create_grid` / `uv_sphere`）—— 示例与判据场景都受益；
4. 参数下行通道统一（#6）：属架构级，建议随 V8 一起评估，不要现在动。

## 5. 决策记录：**先不做**（2026-10-27，用户拍板）

> 原话："不着急，这个是要有对照的，先这样吧。"

**约束**：易用性改造必须有**对照基准**才能排优先级 —— 否则就是"凭手感改 API"，改完既不能量化收益，
也容易把"精确表达"那部分能力改坏。`quickstart`（§3）只是"把隐性前提变默认"的低风险一层，到此为止。

**"有对照"具体指什么**（下次要动之前先做这三步，任何人接手都按这个来）：

1. **等价程序的 LOC 对照**：同一个 demo（载入 glTF + 轨道相机 + 一盏灯 + 阴影）分别用
   ① 本工程、② `VulkanSceneGraph`（我们有同源 API 血统）、③ Diligent 官方 sample、
   ④ three.js（"好用"的事实基准）实现，**只统计"与内容无关的样板行数"**；
2. **"必须知道才能跑"的清单对照**：每个实现列出"不写就会失败/卡住"的前置知识条数
   （本工程当前 4 条，见 §2）；
3. 用 ①②③ 的**现状**作基线，改造后重跑同一组 demo 对比 —— 没有基线数据前不动 API。

**风险提示**：`api_ergonomics.md` §2 的第 3/5/6/7/8 条都属于"改了会影响既有使用方"的面，
其中 **#6（参数下行四层）** 是架构级，明确建议随 V8 评估；不要在 V7 收尾阶段动。