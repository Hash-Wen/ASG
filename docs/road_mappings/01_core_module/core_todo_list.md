# core 待办清单（审计产出，按优先级影响度排序）

- **基线**：VSG 1.1.16；PLS master @ `0439e53`；审计 2026-09-03。
- **优先级判据**：
  - **P0**：正确性 / 对应项缺失 / 跨平台或链接隐患（先修）
  - **P1**：与 VSG 一致性 / 本项目规范不符（改前先评估影响）
  - **P2**：C++20 现代化 / 锦上添花（权衡后再动，不为用而用）
- **来源**：各族审计（族 2–7）与全局发现 G-1，明细见 `core_different.md`。
- **汇总**：P0 ×1（+1 旧档候选）· P1 ×3 · P1-V ×1（专项，Visitor 降级链）· P2 ×11。

## P0（正确性 / 缺失 / 隐患）

1. **RTTI 虚接口覆盖（G-1，全局发现）**：全部 `Inherit<Base,Derived>` 派生类型（Node/Group/Geometry/Options/External/Objects/MipmapLayout/ScratchMemory/Image/Sampler/app 各类型等）未覆写 `type_info()`/`is_compatible()`/`sizeof_object()` → `obj->type_info()` 错误返回 `typeid(Object)`。修复：`inherit.h` CRTP 内提供 `typeid(Derived)` 默认 override（Data/Value/Array 家族不经 Inherit、已手动覆写，不受影响）；修后抽查各类型 RTTI + 补测试。
   - 影响度：高（公开 RTTI API 大面积失真；dynamic_cast/type_name 路径不受影响故此前未暴露）。**[✅ 2026-09-03 已实施]**：inherit.h CRTP 补三件套 override；配套 `tests/core/rtti_test.cpp`（20 断言）+ pls_core 全绿。
2. 旧档已知候选（族审计确认仍成立）：
   - `type_name` GCC/Clang demangle 失败静默回退 mangled 名 → 建议 ObjectFactory 注册处断言防 mangled key（01_core_mapping「type_name」）。影响：跨平台序列化类名稳定性。

## P1（一致性 / 规范）

1. **`MipmapLayout::read/write` 补全**（族 3·缺项）：VSG 有 read/write，PLS 未实现。实现 = 读写 `mipmaps` 数 + 逐级 Mipmap x/y/z（通道齐备），并配合 ObjectFactory 注册。影响：含 mipmap 布局的 Data 序列化丢布局。**[✅ 2026-09-04 已实施]**：mipmap_layout read/write + ObjectFactory add + 连带补 MipmapLayout/ScratchMemory class_name；round-trip 测试 10 断言通过。
2. ~~评估 Visitor apply 降级转调语义~~（族 5·语义差异，重要）：VSG apply 逐级向上转调（覆写祖先 apply 可收到叶子）；PLS 空实现截断。**[✅ 2026-09-04 已实施：方案 A 对齐 VSG，转调链落地见 P1-V]**——评估结论见下节（现有 4 个 Visitor 派生逐一核对零破坏，可安全实施）。
3. **补 `ref_ptr::operator=(T*)` 并移除带参 `reset(T*)`**（族 6·接口差异）：VSG 有 `operator=(T*)`（ref 新 unref 旧）且 `reset()` 仅无参。PLS 原无 operator=、自造带参 `reset(T*)`（不 ref 的转移语义——取名与 std 冲突、本质是 move）。**[✅ 2026-09-04 已实施]**：补 `operator=(T*)`（VSG 语义 + 先 ref 后 unref 次序）；移除带参 `reset(T*)`（全库外部零调用，无破坏面）；保留无参 `reset()`；赋值族统一对齐次序 + 同址 guard（模板 const 版补 guard）；配套 `tests/core/ref_ptr_test.cpp`（引用计数断言，core 组 12 用例 154 断言全绿）。
4. **清理过时注释**（族 3·规范）：`data.h`/`array.h` 的 `TODO(io 阶段 6)` 残留（read/write 已实现）；`mipmap_layout.h` 的 TODO 随 P1-1 移除；`visitor.h` 头注释勘误（族 5：称 vsg::Visitor 为 Inherit 派生，实测直接 `: public Object`）。**[✅ 2026-09-04 已实施]**：data.h/array.h TODO 改写为「已回补」说明；visitor.h 注释勘误（标注 1.1.16 实测 + 误记说明）；mipmap_layout TODO 随 P1-1 移除。

## P1-V：Visitor apply 降级转调专项（族 5 → 立项 → ✅ 2026-09-04 实施）

> **实施结果（2026-09-04）**：visitor.h / const_visitor.h 的 apply 全部改为纯声明（链终点 `apply(Object&)` 保留空实现），降级转调定义于新建 `src/core/visitor.cpp`（Visitor 26 条 + ConstVisitor 13 条）并纳入库源列表。配套 `tests/core/visitor_test.cpp` 3 用例 / 28 断言（Node 域链、ui 事件域链、ConstVisitor 对称）；core 组 10 用例 134 断言全绿，现有访问者（Trackball/CloseHandler/GeometryCollector/CountingVisitor）回归无损。文档联动完成（本表 + core_different/mapping/test）。
>
> 来源：族 5 语义差异（`core_different.md` §5.2）→ 决策「方案 A 对齐 VSG」（逐级降级转调：覆写祖先 apply 可收到叶子）。

**影响评估（2026-09-04）**：

- **降级链映射**（链终点 = `apply(Object&)` 唯一空实现；`apply(Object&)` 之后不再上抛）：
  `Data/External/Objects/Node/Window/Viewer/ViewMatrix/UIEvent → Object`；`Group/Geometry/Camera → Node`；`View → Group`；`LookAt → ViewMatrix`；`WindowEvent → UIEvent`；`CloseWindowEvent/FocusInEvent/FocusOutEvent/PointerEvent/KeyEvent/ScrollWheelEvent → WindowEvent`；`ButtonPressEvent/ButtonReleaseEvent/MoveEvent → PointerEvent`；`KeyPressEvent/KeyReleaseEvent → KeyEvent`。
- **现有 Visitor 派生逐一核对：零行为破坏**（因均只覆写叶子/所需具体类型，未覆写中间层的事件本就被丢弃，补链后沿链上抛止于 `apply(Object&)` 空实现，仍静默）：
  - `Trackball`（覆写 6 个叶子：ButtonPress/ButtonRelease/Move/ScrollWheel/KeyPress/FocusOut）——未覆写的 FocusIn/CloseWindow 等依旧丢弃 ✓；
  - `CloseHandler`（仅 KeyPressEvent）✓；
  - `GeometryCollector`（record_traversal.cpp：覆写 View/Group/Geometry；其 `apply(View&)` 手动转调 `apply(Group&)` 与补链后的自动降级**等价**——可保留亦可删掉依赖基类链）✓；
  - `objects_test` `CountingVisitor`（覆写 `apply(Object&)` = 链终点，语义本不变）✓。
- **架构约束（补链唯一正解）**：转调需完整类型定义 → `visitor.h` 27 个 apply 改纯声明 + 新建 `src/core/visitor.cpp` out-of-line 实现（含 `ConstVisitor` 13 条 const 链）；`visitor.h` 保留前向声明以维持「core 头不依赖 nodes/app/ui」、规避循环包含（node.h→inherit.h→visitor.h 环）；`visitor.cpp` 是**派发枢纽** TU，横跨各域头（单库内可行，与 VSG Visitor.cpp 同构）。
- **Data 家族特例**：`Data` 本身无 accept override（Object::accept → apply(Object&)）；Array/Value/Array2D/Array3D 各自 accept 手动派发 `apply(Data&)`。补链后 `apply(Data&) → apply(Object&)`，只覆写 `apply(Object&)` 的访问者会对容器内 Data 子对象**间接命中**——库内现无此路径（objects_test 只放纯 Object），无破坏，新测试覆盖。
- **ConstVisitor 一并实施**：与 Visitor 同构（VSG ConstVisitor.cpp 同降级）；库内无派生类（objects_test 直接实例），破坏为零。

**子任务**：

1. `visitor.h`：27 个 apply 改纯声明（`apply(Object&)` 保留为空实现 + 头注释改述降级约定）；`const_visitor.h` 13 个同理。
2. 新建 `src/core/visitor.cpp`：实现 26 条非 const 降级转调 + ConstVisitor 13 条 const 链（include 全部具体类型头；`Group/View` 等节点需注意 `static_cast` 目标为继承层级直接基类）。
3. 库构建：`visitor.cpp` 纳入 pls 库源列表（确认 src 源收集方式，GLOB 则无需改动）。
4. 配套 `tests/core/visitor_test.cpp` `[core][visitor]`（回归重点，覆盖新语义 + 不破坏面）：a) 覆写 `apply(Node&)` 收到 Group/Geometry/Camera/View 各一；b) 覆写 `apply(Group&)`+`apply(Geometry&)` 精确优先、不重复；c) 覆写 `apply(WindowEvent&)` / `apply(UIEvent&)` 收到 12 个事件叶子各一；d) 覆写 `apply(ViewMatrix&)` 收到 LookAt；e) Data 兜底（Objects 容器内放 Value，覆写 apply(Data&)/apply(Object&) 的访问者收到）；f) ConstVisitor 对称链。
5. 回归验证：`pls_core` 全绿（objects_test 的 CountingVisitor/ConstVisitor 用例确认无破坏）+ `record_traversal` 冒烟（example/manual 跑一遍，确认 View→Group 收集路径正常）。
6. 文档联动：`core_different.md` §5.2 语义差异条处置更新、`core_mapping.md`「visitor.h / const_visitor.h 无 .cpp」行、`core_test.md` 族 5 差距行。

## P2（C++20 / 优化）

1. **Object 自定义 operator new/delete**（族 2·缺项）：接 `Allocator::allocate(AllocatorAffinity::Objects)` 块分配；IntrusiveAllocator/Allocator 已就绪但无消费者，按需补。
2. **Object ref/unref 内存序**（族 2·偏离）：PLS acq_rel+`==1` vs VSG seq_cst+`<=1`；正常使用等价，处置「保留」，如需完全对齐再动。
3. **Object `accept/traverse(RecordTraversal&)`**（族 2·偏离-设计）：backend RecordTraversal 非 core Visitor 体系；如需并入再议。
4. **Array 家族 storage/offset 序列化分支**（族 3·偏离-设计简化）：storage 共享语义写盘丢失；round-trip 需要时再补。
5. **内存族默认池参数确认**（族 4·偏离）：PLS 四池 512KB + 恒 8 对齐 vs VSG DATA=16MB/PHYSICS 对齐 16；暂无 Data/Physics 消费者，用池前对齐。
6. **`IntrusiveAllocator::report()` 补 `validate()`**（族 4·调试完备）。
7. **`delete_empty_memory_blocks` 记账语义核对**（族 4·偏离，PLS 清理更彻底）。
8. **`ConstVisitor` Object 化评估**（族 5·偏离：VSG `: public Object`）。
9. **`Inherit` 扩展 RTTI/create_if**（族 5·策略；注意 P0-G1 修复若走 Inherit 即部分覆盖此条）。
10. **compare.h 三态工具族 / DereferenceLess**（族 6·语义分歧）+ **`apply(MipmapLayout&)` 精确派发**（族 5）均无消费者，出现需求再补。
11. **Window 遍历扩展去留**（族 5·PLS 独有 `apply(Window&)`，留痕见 core_different 5.2-⑤）：休眠扩展、零行为影响；**随 Window 后续重构一并评估**——保留精确派发或回归 VSG 的 apply(Object&) 兜底。

> 处置约定：`core_different.md` 中标「保留」的差异默认**不动**；本清单只列**决定要动手/待评估**项。P0/P1 项建议集中一次实施并配套测试；P2 项随需求触发。
