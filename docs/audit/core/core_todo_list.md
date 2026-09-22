# core 待办清单（审计产出，按优先级影响度排序）

- **基线**：VSG 1.1.16；审计 2026-09-03；本清单随实施持续维护，最近更新 2026-09-04（基线 commit `d839c27`，core 补测收尾）。
- **优先级判据**：
  - **P0**：正确性 / 对应项缺失 / 跨平台或链接隐患（先修）
  - **P1**：与 VSG 一致性 / 本项目规范不符（改前先评估影响）
  - **P2**：C++20 现代化 / 锦上添花（权衡后再动，不为用而用）
- **来源**：各族审计（族 2–7）与全局发现 G-1，明细见 `core_different.md`。
- **汇总**：**当前活跃待办** P0 ×0 · P2 ×**9**（= 下方列表条目数）· **已关闭归档** ×**10**（= 原 7 条 + 2026-09-15 关闭的 3 条）。
  ⚠️ 原文汇总写"P2 ×11 / 归档 ×6"与列表实际（P2 11 条 / 归档 7 条）**本就不符**（归档少算 1 条）—— 本次统一按**列表条目数**计，避免"数字与列表两套账"。

## 当前待办（未完成）

### P2（C++20 / 优化）

1. **Object 自定义 operator new/delete**（族 2·缺项）：接 `Allocator::allocate(AllocatorAffinity::Objects)` 块分配；IntrusiveAllocator/Allocator 已就绪但无消费者，按需补。
2. **Object ref/unref 内存序**（族 2·偏离）：PLS acq_rel+`==1` vs VSG seq_cst+`<=1`；正常使用等价，处置「保留」，如需完全对齐再动。
3. **Object `accept/traverse(RecordTraversal&)`**（族 2·偏离-设计）：backend RecordTraversal 非 core Visitor 体系；如需并入再议。
4. **Array 家族 storage/offset 序列化分支**（族 3·偏离-设计简化）：storage 共享语义写盘丢失；round-trip 需要时再补。
5. **内存族默认池参数确认**（族 4·偏离）：PLS 四池 512KB + 恒 8 对齐 vs VSG DATA=16MB/PHYSICS 对齐 16；暂无 Data/Physics 消费者，用池前对齐。
6. **`ConstVisitor` Object 化评估**（族 5·偏离：VSG `: public Object`）。
7. **`Inherit` 扩展 RTTI/create_if**（族 5·策略）。
8. **compare.h 三态工具族 / DereferenceLess**（族 6·语义分歧）**均无消费者，出现需求再补**；~~**`apply(MipmapLayout&)` 精确派发**（族 5）~~ —— **已随 `MipmapLayout` 整体删除（2026-09-18，D92）**。
9. **Window 遍历扩展去留**（族 5·PLS 独有 `apply(Window&)`，留痕见 core_different 5.2-⑤）：休眠扩展、零行为影响；**随 Window 后续重构一并评估**——保留精确派发或回归 VSG 的 apply(Object&) 兜底。
10. **`object<T>(key)` / `ref_object<T>(key)` 模板入口在 MSVC 下不可用**（2026-09-18 发现，来源 = M1 测试）：`include/pls/core/object.h` 的类型化取回模板与**同名非模板重载**构成重载集 ⇒ `obj->object<T>(key)` 被 MSVC 解析成 `(obj->object) < T > (key)`（**C3867**「非标准语法」+ **C2275**）。**全仓零调用点**（`->object<` / `->ref_object<` 命中 0）⇒ 自 2026-09「完整 core」落地以来**从未暴露**。**现状可用等价写法**：`obj->object(key)->cast<T>()`（文档本就注明二者等价）。**待决**：① 仅记录（改名为 `object_as<T>` / `ref_object_as<T>` 会偏离 VSG 的 `getObject<T>` 命名）；② 或先验证 GCC/Clang 行为再定。**触发**：出现第一个以模板形式调用它的消费者时。 —— ✅ **已解决（M5，2026-09-18）：直接删除**（零调用点 ⇒ 无迁移成本；等价替代 = `get_value<T>` / `object(key)->cast<T>()`），删除处保留理由注释，见 `CHANGELOG.md` M5(部分) 节。
11. **`Metadata` 遮蔽 `Object` 同名 API（M4 实测踩到，归 M5 / A8）**：`Metadata` **自身也是 `Object`**，它用容器 API（`object` / `set_object` / `ref_object` / `remove_object`）**遮蔽**了基类同名成员；而 `Object::get_value<T>` / `set_value<T>`（`value.h`）内部调的是**基类** `Object::object()`（**宿主语义** = 查"该 Metadata **作为宿主**"的容器）⇒ **对 `Metadata` 调 `get_value` 会静默返回 false**（`metadata_test.cpp` 有"已知陷阱"用例钉桩）。**现行用法**：读表用 `object()` / `kind()` / `cast<Value<T>>()`。**待决（M5 / A8 公开面收口时）**：① 让基类 `object`/`set_object` 变 `virtual` 并由 `Metadata` 覆写（两者语义合一），还是 ② 把容器 API 改成不遮蔽的名字（如 `entry()` / `value()`）。**触发**：M5 收口公开面时一并定。 —— ✅ **已解决（M5 / D93，2026-09-18）：陷阱连同它的前提一起消失** —— `Metadata` **不再是 `Object`**（宿主 `unique_ptr` 独占的基础部件）⇒ 不存在"宿主 API 与容器 API 同名"这回事，`md->get_value` 那个静默 false 的走法已不可能出现（`Object` 上的元数据面整体撤出，容器 API 改名/新增为 `entry`/`ref_entry`/`get_entry`/`keys`/…）。见 `decisions.md` **D93**。
12. **`std::mutex` 的体积偏贵（实测 80B）**（2026-09-18，体积账副产物）：x64 Debug 实测 `sizeof(Metadata)=104B`，其中 **`std::mutex` 独占 80B**（`map` 只有 24B）—— 即"锁比表贵 3 倍"。当前代价可接受（**惰性**：只有真带元数据的 `Asset` 才分配一次），故**不动**。**若将来**出现"大量小元数据容器"的场景，可评估：① 直接用 `SRWLOCK`（8B）；② 或按"容器是否可能被并发访问"分档（单线程域用无锁容器）。**触发**：出现大量 `Metadata` 实例的性能/内存报告时。


## 已关闭归档（✅，2026-09-03 ~ 09-04）

> 处置约定：`core_different.md` 中标「保留」的差异默认**不动**；本清单只列**决定要动手/待评估**项，实施后回填关闭并移入本节（详细过程留存在 git 历史与 `core_different.md`/`core_mapping.md` 对应行，此处仅留结论 + 追溯）。

1. **P0-G1 RTTI 虚接口覆盖**（2026-09-03）：`inherit.h` CRTP 补 type_info()/is_compatible()/sizeof_object() 三件套（以 Derived 为准、沿 Base 兼容）；配套 `tests/core/rtti_test.cpp`（20 断言）。
2. **P1-1 MipmapLayout read/write 补全**（2026-09-04，commit `9f245d5`）：read/write + ObjectFactory add + 连带 class_name；`tests/core/mipmap_layout_test.cpp`（10 断言）。**⚠️ 2026-09-18：该类型已整件删除（D92，零消费者）⇒ 本条成果随之作废**（保留为历史追溯）。
3. **P1-2 + P1-V Visitor apply 降级转调**（2026-09-04，commit `d19e10b`）：方案 A 对齐 VSG——visitor.h/const_visitor.h apply 改纯声明，新建 `src/core/visitor.cpp`（Visitor 26 + ConstVisitor 13 条转调）；评估结论「现有 4 个 Visitor 派生零破坏」及实现细节见 core_different §5.2 与 commit message；`tests/core/visitor_test.cpp`（3 用例 28 断言）。
4. **P1-3 ref_ptr operator=(T*) 与带参 reset(T*) 移除**（2026-09-04，commit `c42fe82`）：补 VSG 语义 operator=(T*)，删转移式 reset(T*)，赋值族统一"先 ref 后 unref"+同址 guard；`tests/core/ref_ptr_test.cpp`（20 断言）。后续增强（2026-09-04，commit `841fd3c`）：C++20 `ReferenceCounted` concept 约束（duck-typing，函数体断言保 incomplete 成员用法）。
5. **P1-4 清理过时注释**（2026-09-04，commit `9f245d5`）：data.h/array.h TODO 改写、visitor.h 头注释勘误（VSG Visitor 直接 `: public Object`）。
6. **core 测试族缺口补测**（2026-09-04，多 commit）：族 5/6 全覆盖、族 2/3/4/7 主要缺口补齐（41 用例 / 453 断言全绿），明细见 `core_test.md`；type_name 补测顺带修复既存 `unint8_t` 替换 bug（commit `0ac4942`）。
7. **P0 旧档候选 type_name mangled 回退 → ObjectFactory 防御**（2026-09-04，commit `f1c6368`）：GCC/Clang demangle 失败时 type_name 回退 mangled 名会污染注册 key——`ObjectFactory::add` 统一入口拒绝 `_Z`/`?` 前缀的 mangled 类名（打 error 不注册）；配套 io 域首个测试 `tests/io/object_factory_test.cpp`（2 用例 7 断言，注册 `pls_io` ctest 组）。至此 P0 区无活跃项。
8. **P2-6 `IntrusiveAllocator::report()` 补 `validate()`**（**✅ 2026-09-15 已实施**）：`report()` 末尾输出 `validate() = OK/FAILED`。⚠️ 与 VSG 的**刻意差异**：VSG 只**调用** `validate()`（损坏时由它自己打 stderr），PLS **多打一行结论** —— 为让"校验确实跑了"**可断言**（新用例断言 `report()` 输出含该行，依据"断言优先于叙述"/D84）。测试：`tests/core/allocator_test.cpp`。
9. **P2-7 `delete_empty_memory_blocks` 记账语义核对**（**✅ 2026-09-15 核对完成**）：返回值 = **释放掉的内存总字节数**（非"块数量"）；非空块返回 0；该值随碎片度变化（详见新 P2 第 10 项）。核对依据 = 实现（`intrusive_allocator.cpp` 的 `MemoryBlocks::delete_empty_memory_blocks`）+ **实测数值**（262124 → 262128）；测试已把语义钉住（`freed >= before` 且 `freed - before < 16`，注释写明 +4/次合并的成因）。同时修正基类 `allocator.h` 的注释（"删除数量"→"释放字节数"）。结论全文见 `core_different.md` 族 4。
10. **P2-10 `total_memory_size()` 注释与实义不符**（**✅ 2026-09-15 按①结案：改注释 + 文档化，不改实现**）：口径明确为"**用户空间**（按 `next_ - 1` 累加 ⇒ 不含每槽 4B 槽头）"+ 恒等式 `total_memory_size() == total_available_size() + total_reserved_size()`，并写明**随碎片度变化**（实测 262124 → 262128）。**不动实现的理由**：该函数无真实消费者；改实现 = 改公共 API 返回值语义；真需要"块足迹"应**另加**语义明确的新接口而非偷换含义。落点：`allocator.h` / `intrusive_allocator.h` 注释 + 测试断言（恒等式）。结论全文见 `core_different.md` 族 4。
