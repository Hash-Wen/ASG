# core 待办清单（审计产出，按优先级影响度排序）

- **基线**：VSG 1.1.16；审计 2026-09-03；本清单随实施持续维护，最近更新 2026-09-04（基线 commit `d839c27`，core 补测收尾）。
- **优先级判据**：
  - **P0**：正确性 / 对应项缺失 / 跨平台或链接隐患（先修）
  - **P1**：与 VSG 一致性 / 本项目规范不符（改前先评估影响）
  - **P2**：C++20 现代化 / 锦上添花（权衡后再动，不为用而用）
- **来源**：各族审计（族 2–7）与全局发现 G-1，明细见 `core_different.md`。
- **汇总**：**当前活跃待办** P0 ×0 · P2 ×11；**已关闭归档** ×6（见文末）。

## 当前待办（未完成）

### P2（C++20 / 优化）

1. **Object 自定义 operator new/delete**（族 2·缺项）：接 `Allocator::allocate(AllocatorAffinity::Objects)` 块分配；IntrusiveAllocator/Allocator 已就绪但无消费者，按需补。
2. **Object ref/unref 内存序**（族 2·偏离）：PLS acq_rel+`==1` vs VSG seq_cst+`<=1`；正常使用等价，处置「保留」，如需完全对齐再动。
3. **Object `accept/traverse(RecordTraversal&)`**（族 2·偏离-设计）：backend RecordTraversal 非 core Visitor 体系；如需并入再议。
4. **Array 家族 storage/offset 序列化分支**（族 3·偏离-设计简化）：storage 共享语义写盘丢失；round-trip 需要时再补。
5. **内存族默认池参数确认**（族 4·偏离）：PLS 四池 512KB + 恒 8 对齐 vs VSG DATA=16MB/PHYSICS 对齐 16；暂无 Data/Physics 消费者，用池前对齐。
6. **`IntrusiveAllocator::report()` 补 `validate()`**（族 4·调试完备）。
7. **`delete_empty_memory_blocks` 记账语义核对**（族 4·偏离，PLS 清理更彻底）。
8. **`ConstVisitor` Object 化评估**（族 5·偏离：VSG `: public Object`）。
9. **`Inherit` 扩展 RTTI/create_if**（族 5·策略）。
10. **compare.h 三态工具族 / DereferenceLess**（族 6·语义分歧）+ **`apply(MipmapLayout&)` 精确派发**（族 5）均无消费者，出现需求再补。
11. **Window 遍历扩展去留**（族 5·PLS 独有 `apply(Window&)`，留痕见 core_different 5.2-⑤）：休眠扩展、零行为影响；**随 Window 后续重构一并评估**——保留精确派发或回归 VSG 的 apply(Object&) 兜底。

## 已关闭归档（✅，2026-09-03 ~ 09-04）

> 处置约定：`core_different.md` 中标「保留」的差异默认**不动**；本清单只列**决定要动手/待评估**项，实施后回填关闭并移入本节（详细过程留存在 git 历史与 `core_different.md`/`core_mapping.md` 对应行，此处仅留结论 + 追溯）。

1. **P0-G1 RTTI 虚接口覆盖**（2026-09-03）：`inherit.h` CRTP 补 type_info()/is_compatible()/sizeof_object() 三件套（以 Derived 为准、沿 Base 兼容）；配套 `tests/core/rtti_test.cpp`（20 断言）。
2. **P1-1 MipmapLayout read/write 补全**（2026-09-04，commit `9f245d5`）：read/write + ObjectFactory add + 连带 class_name；`tests/core/mipmap_layout_test.cpp`（10 断言）。
3. **P1-2 + P1-V Visitor apply 降级转调**（2026-09-04，commit `d19e10b`）：方案 A 对齐 VSG——visitor.h/const_visitor.h apply 改纯声明，新建 `src/core/visitor.cpp`（Visitor 26 + ConstVisitor 13 条转调）；评估结论「现有 4 个 Visitor 派生零破坏」及实现细节见 core_different §5.2 与 commit message；`tests/core/visitor_test.cpp`（3 用例 28 断言）。
4. **P1-3 ref_ptr operator=(T*) 与带参 reset(T*) 移除**（2026-09-04，commit `c42fe82`）：补 VSG 语义 operator=(T*)，删转移式 reset(T*)，赋值族统一"先 ref 后 unref"+同址 guard；`tests/core/ref_ptr_test.cpp`（20 断言）。后续增强（2026-09-04，commit `841fd3c`）：C++20 `ReferenceCounted` concept 约束（duck-typing，函数体断言保 incomplete 成员用法）。
5. **P1-4 清理过时注释**（2026-09-04，commit `9f245d5`）：data.h/array.h TODO 改写、visitor.h 头注释勘误（VSG Visitor 直接 `: public Object`）。
6. **core 测试族缺口补测**（2026-09-04，多 commit）：族 5/6 全覆盖、族 2/3/4/7 主要缺口补齐（41 用例 / 453 断言全绿），明细见 `core_test.md`；type_name 补测顺带修复既存 `unint8_t` 替换 bug（commit `0ac4942`）。
7. **P0 旧档候选 type_name mangled 回退 → ObjectFactory 防御**（2026-09-04，commit `f1c6368`）：GCC/Clang demangle 失败时 type_name 回退 mangled 名会污染注册 key——`ObjectFactory::add` 统一入口拒绝 `_Z`/`?` 前缀的 mangled 类名（打 error 不注册）；配套 io 域首个测试 `tests/io/object_factory_test.cpp`（2 用例 7 断言，注册 `pls_io` ctest 组）。至此 P0 区无活跃项。
