# ui/ —— 事件/UI

VSG `ui` 模块的迁移档案（对齐 VSG 1.1.16，本地基准 `F:\03_WORKSPACE\Clion\.github_codes\VulkanSceneGraph`）。

## 文件清单

| VSG 文件 | 职责 | 类清单 | asg 状态 |
|--------|------|--------|:--------:|
| UIEvent.h/.cpp | UI 事件基类 | `UIEvent`（+ `clock`/`time_point`/`UIEvents`/`EventHandlers`） | ✅已实现（`ui_event.h`，header-only） |
| WindowEvent.h/.cpp | 窗口事件 | `WindowEvent`、`ExposeWindowEvent`、`ConfigureWindowEvent`、`CloseWindowEvent`、`FocusInEvent`、`FocusOutEvent` | ⚠️部分实现（缺 `ExposeWindowEvent`/`ConfigureWindowEvent`） |
| KeyEvent.h/.cpp | 按键事件 | `KeySymbol`、`KeyModifier`、`KeyEvent`、`KeyPressEvent`、`KeyReleaseEvent` | ✅已实现（`key_event.h`，全量） |
| PointerEvent.h/.cpp | 指针事件 | `ButtonMask`、`PointerEvent`、`ButtonPressEvent`、`ButtonReleaseEvent`、`MoveEvent` | ✅已实现（`pointer_event.h`，全量） |
| ScrollWheelEvent.h/.cpp | 滚轮事件 | `ScrollWheelEvent` | ✅已实现（`scroll_wheel_event.h`） |
| ApplicationEvent.h/.cpp | 应用事件 | `TerminateEvent`、`FrameEvent` | ⚠️ 部分：**`FrameEvent` ✅ 已实现**（`frame_event.h`，2026-10-08 **C37**）；`TerminateEvent` 未实现（asg 用窗口关闭语义） |
| CollectEvents.h/.cpp | 收集事件 | `CollectEvents` | 未实现 |
| DropEvent.h/.cpp | 拖放事件 | `DropEvent`、`DropHoverEvent`、`DropLeaveEvent`、`DropFilesEvent` | 未实现 |
| FrameStamp.h/.cpp | 帧时间戳 | `FrameStamp` | ❌ **不迁移（裁剪）**：asg 的 `FrameEvent` 自带时间戳 + 帧序号，无需独立类 |
| Keyboard.h/.cpp | 键盘（按键状态跟踪） | `Keyboard` | ✅ **已实现**（`ui/keyboard.h/.cpp`，2026-10-08 **C37**）—— ui 域**唯一** .cpp |
| PlayEvents.h/.cpp | 播放事件 | `PlayEvents` | 未实现 |
| PrintEvents.h/.cpp | 打印事件 | `PrintEvents` | 未实现（example 的简化版已随 B3 移除，被 Trackball 替换） |
| RecordEvents.h/.cpp | 记录事件 | `RecordEvents` | 未实现 |
| ShiftEventTime.h/.cpp | 时间平移事件 | `ShiftEventTime` | 未实现 |
| TouchEvent.h/.cpp | 触摸事件 | `TouchEvent`、`TouchDownEvent`、`TouchUpEvent`、`TouchMoveEvent` | 未实现 |

> VSG 侧共 15 个文件、32 个类（含 3 个枚举）。asg 已实现 5 个文件、13 个类（含 3 个枚举），缺口为 19 个类。

## 对照说明

### 1. 根本差异：序列化 read/write 的有无

VSG 每个事件类之所以**「基本所有 h 都有 cpp」**，根源是 VSG 的 `Object` 要求子类实现序列化虚函数 `void read(Input&)` / `void write(Output&) const`。有数据成员的类都在 `.cpp` 里写序列化逻辑：

- `UIEvent`：读写 `time`、`handled`
- `WindowEvent`：读写 `window`
- `PointerEvent`/`KeyEvent`/`ScrollWheelEvent`/`ExposeWindowEvent`/`ConfigureWindowEvent` 等：读写各自数据

asg **无 `io` 序列化域**，因此所有事件类砍掉 `read/write`，退化为纯数据/标记类，全部做成 **header-only**（无 `.cpp`）。

### 2. 导出宏的使用规律（本次纠正重点）

VSG 的 `VSG_DECLSPEC` 不是「每个类都加」，而是**严格区分两类**：

| 类别 | VSG 做法 | 例子 |
|------|---------|------|
| **有数据成员、需序列化** | `VSG_DECLSPEC` + `.cpp` 实现 `read/write` | `UIEvent`、`WindowEvent`、`ExposeWindowEvent`、`ConfigureWindowEvent`、`PointerEvent`、`ButtonPressEvent`、`ButtonReleaseEvent`、`KeyEvent`、`ScrollWheelEvent` |
| **纯标记类（无额外数据，仅表事件类型）** | **不加** `VSG_DECLSPEC`、**无** `.cpp`、完全 header-only | `TerminateEvent`、`CloseWindowEvent`、`FocusInEvent`、`FocusOutEvent`、`MoveEvent`、`KeyPressEvent`、`KeyReleaseEvent`、`TouchDownEvent`/`TouchUpEvent`/`TouchMoveEvent`、`DropLeaveEvent`/`DropFilesEvent` |

**asg 现状（路线 A，已修正）**：asg 砍掉序列化后所有类都是「纯数据/标记类」，本质全是 header-only，已**去掉全部 `ASG_API`**（13 个类），符合 VSG「纯标记类不加导出宏」规律 + `AGENTS.md`「header-only 不加导出宏」约定。

> **vtable 锚定与 RTTI 说明（路线 A 的决策依据 + 回补约定）**：
> asg 事件类虽是多态类（经 `Inherit` 覆写 `accept` + 自覆写 `class_name`），但这些虚函数全部 inline，无 out-of-line key function，vtable/typeinfo 靠 COMDAT/弱符号按翻译单元折叠生成。当前事件流走 `Inherit::accept` 的 `static_cast` 静态双重派发，**不跨 DLL 边界使用 `dynamic_cast`/`type_info`**，故去掉导出宏是安全的。
> **回补约定**：待 `io` 域实现序列化（`Input`/`Output`）后，事件类将补 `read/write`（成为 out-of-line 符号）并**加回 `ASG_API` + 建 `.cpp`**，届时 vtable 由 out-of-line 符号锚定、跨 DSO RTTI 严格一致。在此之前若需跨 `.so` 比较事件类型，须先补 `.cpp` 锚定 vtable。

### 3. 类型细节差异

| 项 | VSG | asg | 结论 |
|----|-----|-----|------|
| `ButtonMask` 底层类型 | `uint16_t` | `uint16_t` | ✅ 已对齐 |
| `KeyEvent` 成员默认初始化 | `= {}`（零值） | `KEY_Undefined`/`MODKEY_OFF` | 语义等价，asg 更明确，保留 |
| `ScrollWheelEvent::delta` | `vec3 delta;`（无默认初始化） | `= {0, 0, 0}` | asg 更安全，保留 |
| `type_name` 机制 | `VSG_type_name(vsg::Xxx)` 宏注册全局 type_name | `class_name() const noexcept override` 虚函数 | asg 用 `class_name()` 替代（无序列化故不需 type_name 注册） |

### 4. 架构依赖方向（重要）

| 方向 | VSG | asg |
|------|-----|-----|
| `ui → app` | `WindowEvent.h` **include `<vsg/app/Window.h>`**，反向依赖 app 域 | 前向声明 `class Window;` + `observer_ptr<Window>`，**打破反向依赖** |
| `ui → io` | 依赖 `vsg/io`（`Path`、`Input`/`Output` 序列化） | 零依赖（无序列化） |
| `ui → core` | 依赖 `Object`/`Inherit`/`Visitor`/`observer_ptr` | 同左 |

**asg 的 `ui` 域零外部依赖**，通过前向声明 + `observer_ptr` 避免了对 `app` 域的反向依赖，比 VSG 更干净。代价是 `DropEvent` 将来依赖 `io` 的 `Path` 类型时，需先迁移 `io` 域。

## 迁移清单（缺失类 + 可迁移性评估）

按「是否当前里程碑（B 相机交互）需要」排序。每个事件类迁移时，**都需同步在 `visitor.h` 补充对应 `apply` 虚函数**（VSG `Visitor` 注册了 25 个 ui 事件 `apply`，asg 目前只注册了 13 个）。

| VSG 类 | 继承 | 依赖 | 可迁移性 | 建议 |
|--------|------|------|:--------:|------|
| `TerminateEvent` | `Inherit<UIEvent>` | 无 | ★★★★★ 极高（一行） | 需要时随手加，纯标记类 |
| `ShiftEventTime` | `Inherit<Visitor>` | 无 | ★★★★★ 极高（极简） | 调试/回放辅助，需要时加 |
| `CollectEvents` | `Inherit<Visitor>` | 无 | ★★★★★ 极高（极简） | 调试/测试辅助，需要时加 |
| `PrintEvents` | `Inherit<Visitor>` | `ostream` | ★★★★☆ 高 | 已在 example 有简化版，可提升为库内工具类 |
| `ExposeWindowEvent` / `ConfigureWindowEvent` | `Inherit<WindowEvent>` | `observer_ptr<Window>`（已有） | ★★★★☆ 高（纯数据） | GLFW 无 expose/configure 事件源，暂缓 |
| `TouchEvent` 族（4 类） | `Inherit<WindowEvent>` | 无 | ★★★★☆ 高（纯数据） | GLFW 桌面触屏弱，低优先级 |
| `FrameStamp` | `Inherit<Object>` | `CopyOp`（asg 已有） | ★★★☆☆ 中 | 动画/帧事件时间基准，milestone C/D 需要 |
| `FrameEvent` | `Inherit<UIEvent>` | ~~`ref_ptr<FrameStamp>`~~（asg 无需 FrameStamp） | ✅ **已迁移** | **2026-10-08（C37）**：`frame_event.h` 自带时间戳 + 帧序号，驱动 Trackball 的 throw / 视点缓动 |
| `Keyboard` | `Inherit<Visitor>` | `KeyEvent`/`TerminateEvent` | ✅ **已迁移** | **2026-10-08（C37）**：`ui/keyboard.h/.cpp` 持续按键状态跟踪 —— Trackball 键盘漫游已改用它，**不再依赖 GLFW auto-repeat** |
| `DropEvent` 族（4 类） | `Inherit<WindowEvent>` | `vsg::Path`（io 域） | ★★☆☆☆ 中低 | 需先迁移 `io` 的 `Path`；milestone D 拖放加载 |
| `RecordEvents` | `Inherit<Visitor>` | `vsg::Objects`（asg core 无） | ★★☆☆☆ 中低 | 需先补 `Objects` 容器（或用 asg 容器替代） |
| `PlayEvents` | `Inherit<Visitor>` | `RecordEvents` 记录格式 | ★★☆☆☆ 中低 | 依赖 `RecordEvents` 先迁移 |

**结论（2026-10-08 更新）**：milestone B 用 13 个事件类完成；**C37 补上 `FrameEvent` + `Keyboard`（共 15 类）** ⇒ Trackball 已按 VSG 完整对齐，`decisions.md` **D58** / **D59** 兑现。未迁移的只剩：`FrameStamp`（**明确裁剪**：不需要独立类）、`DropEvent` 族 / `RecordEvents` / `PlayEvents`（低频调试 / 拖放，按需）。

## 关联文件

**asg 侧依赖 `asg/ui` 的文件**（迁移/改动事件类时需同步检查）：

| 文件 | 关联方式 |
|------|---------|
| `include/asg/core/visitor.h` | 前向声明 **14 个**事件类 + 注册 **14 个** `apply` 虚函数（派发入口，**新增事件类必须在此补 `apply`**）；C37 新增 `FrameEvent`（降级到 `UIEvent`） |
| `include/asg/app/window.h` | `#include <asg/ui/ui_event.h>`（`poll_events(UIEvents&)` 参数） |
| `include/asg/app/viewer.h` | `#include <asg/ui/ui_event.h>`（`event_handlers_`/`events_` 成员） |
| `include/asg/app/close_handler.h` | 经 `visitor.h` 前向声明 `KeyPressEvent`（不直接 include ui） |
| `src/app/window.cpp` | include `key_event`/`pointer_event`/`scroll_wheel_event`/`window_event`（GLFW 回调构造事件） |
| `src/app/close_handler.cpp` | include `key_event`/`window_event` |
| `examples/viewer/main.cpp` | include `trackball.h`（B3：`viewer->add_event_handler(Trackball::create(camera))`，替换原 B1 验收用的 `PrintEvents`） |
| `examples/multi_backend/main.cpp` | include `trackball.h` + `ui_event`（B3：事件循环加 `event->accept(*trackball)`，MVP 每帧重算） |

**VSG 侧 `vsg/ui` 的依赖**：

| 依赖 | 用途 |
|------|------|
| `vsg/app/Window.h` | `WindowEvent` 携带窗口指针（asg 已用前向声明打破） |
| `vsg/io`（`Path`/`Input`/`Output`/`stream`） | `DropEvent` 的路径 + 所有类的序列化 |
| `vsg/core`（`Object`/`Inherit`/`Visitor`/`observer_ptr`/`Objects`） | 继承与派发基础设施 |

## 已修正项（路线 A）

1. ✅ **去掉 `asg/ui` 下 13 个类的 `ASG_API`**：asg 无序列化，全部 header-only，符合 VSG「纯标记类不加导出宏」规律 + `AGENTS.md`「header-only 不加导出宏」约定。
2. ✅ **`ButtonMask` 底层类型 `uint32_t` → `uint16_t`**：对齐 VSG 原版（`enum ButtonMask : uint16_t`）。

> **后续回补约定（不堵死演进）**：`io` 域实现序列化后，事件类将补 `read/write` 并**加回 `ASG_API` + 建 `.cpp`**（届时 out-of-line 符号锚定 vtable，跨 DSO RTTI 严格一致）。详见上文第 2 节。
