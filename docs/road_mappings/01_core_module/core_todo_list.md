# core 待办清单（审计产出，按优先级影响度排序）

- **基线**：VSG 1.1.16；PLS master @ `0439e53`；审计 2026-09-03。
- **优先级判据**：
  - **P0**：正确性 / 对应项缺失 / 跨平台或链接隐患（先修）
  - **P1**：与 VSG 一致性 / 本项目规范不符（改前先评估影响）
  - **P2**：C++20 现代化 / 锦上添花（权衡后再动，不为用而用）
- **来源**：各族审计（族 2–7）与全局发现 G-1，明细见 `core_different.md`。
- **汇总**：P0 ×1（+1 旧档候选）· P1 ×5 · P2 ×10。

## P0（正确性 / 缺失 / 隐患）

1. **RTTI 虚接口覆盖（G-1，全局发现）**：全部 `Inherit<Base,Derived>` 派生类型（Node/Group/Geometry/Options/External/Objects/MipmapLayout/ScratchMemory/Image/Sampler/app 各类型等）未覆写 `type_info()`/`is_compatible()`/`sizeof_object()` → `obj->type_info()` 错误返回 `typeid(Object)`。修复：`inherit.h` CRTP 内提供 `typeid(Derived)` 默认 override（Data/Value/Array 家族不经 Inherit、已手动覆写，不受影响）；修后抽查各类型 RTTI + 补测试。
   - 影响度：高（公开 RTTI API 大面积失真；dynamic_cast/type_name 路径不受影响故此前未暴露）。**[✅ 2026-09-03 已实施]**：inherit.h CRTP 补三件套 override；配套 `tests/core/rtti_test.cpp`（20 断言）+ pls_core 全绿。
2. 旧档已知候选（族审计确认仍成立）：
   - `type_name` GCC/Clang demangle 失败静默回退 mangled 名 → 建议 ObjectFactory 注册处断言防 mangled key（01_core_mapping「type_name」）。影响：跨平台序列化类名稳定性。

## P1（一致性 / 规范）

1. **`MipmapLayout::read/write` 补全**（族 3·缺项）：VSG 有 read/write，PLS 未实现。实现 = 读写 `mipmaps` 数 + 逐级 Mipmap x/y/z（通道齐备），并配合 ObjectFactory 注册。影响：含 mipmap 布局的 Data 序列化丢布局。**[✅ 2026-09-04 已实施]**：mipmap_layout read/write + ObjectFactory add + 连带补 MipmapLayout/ScratchMemory class_name；round-trip 测试 10 断言通过。
2. **评估 Visitor apply 降级转调语义**（族 5·语义差异，重要）：VSG apply 逐级向上转调（覆写祖先 apply 可收到叶子）；PLS 空实现截断。补链对齐 VSG + 对第三方访问者友好，但**改变全部现有 Visitor 派生行为**——先评估 + 配套测试；或明确保留截断并记文档。
3. **评估补 `ref_ptr::operator=(T*)`**（族 6·接口差异）：VSG 有（ref 新 unref 旧）；PLS 无（`reset(T*)` 为转移语义、内部用临时构造+move 规避）。补可对齐 VSG 惯用法并降误用风险；同时为 reset 转移语义补文档。
4. **清理过时注释**（族 3·规范）：`data.h`/`array.h` 的 `TODO(io 阶段 6)` 残留（read/write 已实现）；`mipmap_layout.h` 的 TODO 随 P1-1 移除；`visitor.h` 头注释勘误（族 5：称 vsg::Visitor 为 Inherit 派生，实测直接 `: public Object`）。**[✅ 2026-09-04 已实施]**：data.h/array.h TODO 改写为「已回补」说明；visitor.h 注释勘误（标注 1.1.16 实测 + 误记说明）；mipmap_layout TODO 随 P1-1 移除。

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

> 处置约定：`core_different.md` 中标「保留」的差异默认**不动**；本清单只列**决定要动手/待评估**项。P0/P1 项建议集中一次实施并配套测试；P2 项随需求触发。
