# core 与 VSG 差异明细（逐族审计产出）

- **基线**：VSG 1.1.16（本地 `F:\03_WORKSPACE\Clion\.github_codes\VulkanSceneGraph`）；PLS @ `0439e53`；2026-09-03。
- **与 `docs/reference/vsg_migration/01_core_mapping.md` 的关系**：本文件只记录**本次族审计的新发现/新确认**；旧档案已记录的差异给链接，不复述（避免双维护）。
- **差异分类**：
  - `缺项`：VSG 有而 PLS 无/不完整（标注：未完成 / 有意裁剪 / 有意替代 / 其他）
  - `优化`：PLS 相对 VSG 更强/更简/更安全
  - `偏离`：存在但语义或形态不一致（含 header-only 合并、命名整改等）
- **处置字段**：`保留-设计如此` / `应补` / `待定`（决定要动手的同步进 `core_todo_list.md`）。

## 族 2：Object 族（已审计 2026-09-03）

范围：Object.h/.cpp、Auxiliary.h/.cpp ↔ **`metadata.h`/`.cpp` + `observer_hook.h`/`.cpp`**（PLS 拆成两类型，2026-09-18 D92/M3）、observer_ptr.h、CopyOp/Duplicate（VSG 内联于 Object.h；PLS 拆 copy_op.h）。

### 2.1 存在性与继承结构

| VSG | PLS | 存在 | 继承/结构一致 |
|---|---|---|---|
| Object.h + Object.cpp | object.h + object.cpp | ✅ | 均独立基类（不继承）；成员同构：`atomic_uint _referenceCount` + `Auxiliary* _auxiliary`(裸指针) ↔ `atomic<size_t> ref_count_` + `Auxiliary* auxiliary_`；析构均 protected + `_attemptDelete` 协商删除。计数宽度 unsigned vs size_t（差异 2.2-①） |
| Auxiliary.h + Auxiliary.cpp | **metadata.h + observer_hook.h**（原 auxiliary.h，2026-09-18 拆分改名） | ⚠️ **不再同构** | VSG 是**一个**类型兼任两职；PLS 拆为 **`Metadata`（元数据容器）+ `ObserverHook`（断链钩子，原 `Auxiliary`）**。钩子侧成员仍同构（ref_count / mutex / connected_object），容器侧单列为新增差异（见下「偏离-拆分」条） |
| observer_ptr.h | observer_ptr.h | ✅ | 均模板 + 借 **断链钩子**（VSG `Auxiliary` ↔ PLS `ObserverHook`）弱引用；成员/比较/转换同构（命名整改见旧档） |
| CopyOp/Duplicate（Object.h 内联） | copy_op.h | ✅（PLS 独立头，扩展） | Duplicate : Object 两侧一致；PLS 拆头避免 object.h 依赖 map（旧档「CopyOp/Duplicate」段） |

### 2.2 差异明细

- **[偏离-内存序] Object ref/unref 原子序（确认旧档 🟡 待定稿项）**：VSG `ref()`=`fetch_add(relaxed)`、`unref()`=`fetch_sub(seq_cst)<=1 → _attemptDelete`、`referenceCount()`=`load(seq_cst)`；PLS `ref()`=`++ref_count_`（默认 seq_cst）、`unref()`=`fetch_sub(acq_rel)==1`、`referenceCount()`=`load(relaxed)`。正常使用语义等价；差异仅在**误用边界**（旧值 0 再 unref：VSG 仍触发删除/防崩溃，PLS 不删）与观测强度。**处置：保留**（PLS 更严格的 acq_rel + 精确 ==1，01 档「需确认」消除）。
- **[缺项-未完成] 自定义 `operator new`/`delete`**：VSG Object 覆写走 `vsg::allocate`(Allocator 亲和)；PLS Object 无覆写（对象仍走全局 new/delete）。旧档「Object 待补·自定义内存分配」至今未做——IntrusiveAllocator/Allocator 已就绪、但无消费者需要 Object 级块分配。**处置：P2 按需补**（无正确性影响）。
- **[偏离-设计] `accept/traverse(RecordTraversal&)`**：VSG Object 有（RecordTraversal 属 vsg:: 访问者体系）；PLS backend 域自研 `RecordTraversal` 非 Visitor 派发体系，core Object 无此两个虚函数（同 External/Objects 决策）。**处置：保留-设计如此**。
- **[优化 → 已随职责迁入 `Metadata`（2026-09-18）] `user_objects_` 收私有 + 全程 `mutex` 保护 + 增 `remove_object`**：VSG `userObjects` 为 public map，`setObject/getObject/getRefObject/clear` 均**无锁**（调用方自取 `getMutex` 同步），且 **VSG Auxiliary 无 remove 方法**（删除 key 靠外部 friend 直接 erase）。PLS 全部元数据访问内置锁 + 提供 `remove_object`，并发安全更省心。⚠️ **该优化现属 `Metadata`**（锁与 `remove_object` 均保留、语义不变），`ObserverHook` 侧已无元数据面。**处置：保留（PLS 优化，迁入 `Metadata`）**。⚠️ **但"更省心"有代价 —— M3.5（2026-09-18）已修两处**：内部锁把"**析构发生在谁的临界区里**"也一并接管了 ⇒ 原实现（`Auxiliary` 遗留）有四条路径**在锁内析构值对象**（`set_object` 覆写 / `remove_object` / `clear` / `assign`），而 `ref_object` 又把 `+1` 放在**锁外**（真 UAF 窗口）—— 合起来构成**一个未被验证的安全承诺**（文档称"并发安全更省心"，实际三条路径在并发下会 UAF/自死锁/破坏 `map`）。**已修**：`+1` 移入临界区；四条路径改"锁内摘旧值 → 出锁再析构"；并补**单线程可复现**的回归用例（值析构回调本容器）。**教训（对"内部锁"这一类优化的通用判据）**：VSG 那种"公开容器 + 由调用方决定锁"的安全性差，但**不隐藏**这类问题（析构发生在调用点）；一旦改由内部接管锁，就**必须同时接管析构时机**才自洽。
- **[优化] `set_value(key, const char*)` 跨 DLL 导出**：VSG 在 Object.h 头内 inline（依赖使用方含 Value.h 才能实例化模板）；PLS 因类级 PLS_API/dllimport 将该重载实现移入 object.cpp 随 DLL 导出——使用方无需含 Value.h 亦可链接（本族审计前测试暴露的 LNK2019 修复）。**处置：保留（PLS 优化，VSG 隐含依赖更脆）**。
- **[偏离-形态] Auxiliary 关联**：VSG Auxiliary `friend class Allocator`；PLS 无（PLS Allocator 不需要访问 Auxiliary）。语义无影响。**处置：保留**。
- **[一致确认] 其余**：clone/compare/type_info/is_compatible/cast 语义、Auxiliary 断链协商（signal_connected_object_to_be_deleted 竞态返回 false 放弃删除）、observer_ptr `operator ref_ptr` 锁 mutex 转强引用防销毁窗口，均与 VSG 一致；命名整改（getObject→object、_attemptDelete 等）与 class_name 带 `pls::` 前缀为既有规范，见旧档各段，不重述。

### 2.3 代码规范 / C++20 / 测试

- **规范**：族内文件均符合本项目命名/注释/导出约定；无可记违规。
- **C++20**：Object 族当前无需更新（atomic/mutex/map 用法已现代；无可受益重构点）。
- **测试**：现有 `value_test.cpp` 仅触及 Object 元数据面；Object 族本体（ref/unref 计数、compare、clone/CopyOp 图共享、Auxiliary 断链、observer_ptr）无测试。差距见 `core_test.md` 族 2 行。

## 族 3：数据族（已审计 2026-09-03）

范围：Data.h/.cpp、~~MipmapLayout.h/.cpp~~（**已于 2026-09-18 删除，见 §3.2 末条**）、Array.h、Array2D.h、Array3D.h、Value.h（含 Object 元数据模板）。

### 3.1 存在性与继承结构

| VSG | PLS | 存在 | 继承/结构一致 |
|---|---|---|---|
| Data.h + Data.cpp | data.h + data.cpp | ✅ | 均 `: public Object`；Properties 十字段全集一致（format/stride/mip_levels/block_w/h/d/origin/image_view_type/data_variance/allocator_type）；ModifiedCount/block64/block128/stride_iterator 同构 |
| MipmapLayout.h + MipmapLayout.cpp | ~~mipmap_layout.h + mipmap_layout.cpp~~ | ❌ **已删除（2026-09-18，`decisions.md` D92）** | 曾均为 `Inherit<Object, MipmapLayout>` + `Mipmaps mipmaps`；**PLS 删除理由 = 零消费者**（与 VSG 的**有意偏离**登记见 §3.2 末条） |
| Array.h | array.h | ✅ | 均 `: public Data`（非 Inherit），header-only；storage 序列化分支差异（3.2-②） |
| Array2D.h / Array3D.h | array2d.h / array3d.h | ✅ | 同上，Array 家族同构；2D/3D 差异（read/write 简化、别名裁剪）本会话实现时已记录 |
| Value.h | value.h | ✅ | 均 `: public Data` header-only；std::string 特化差异已记录（08 档）；PLS 另承载 Object 元数据模板 |

### 3.2 差异明细

- **[缺项-未完成 → ✅ 已补 2026-09-04] `MipmapLayout::read/write` 缺失**：VSG 声明 `read(Input&)/write(Output&) const override` 并有 cpp 实现；PLS `mipmap_layout.h` 原仅留 TODO 注释。现已补全：按 PLS 显式循环模式读写 `mipmap_count` + 逐级 `Mipmap` 的 x/y/z（属性 "mipmap"，替代 VSG 已裁的 readValues/writeValues 容器模板）；ObjectFactory 集中注册 `add<MipmapLayout>()`；**连带发现并修复**：MipmapLayout 缺 `class_name()`（序列化写对象按 class_name 标识类型，缺则写成 "pls::Object" 读回失败）——已补；ScratchMemory 一并补 class_name（RTTI 一致性，虽不可序列化）。验证：`tests/core/mipmap_layout_test.cpp` ascii 流式 round-trip 10 断言通过 + pls_core 全绿。**⚠️ 2026-09-18：该类型已整件删除（D92）—— 本条的"已补"结论与测试均随之作废，留作历史痕迹。**
- **[偏离-删除] `MipmapLayout` 整件删除（2026-09-18，`decisions.md` D92）**：VSG 有该类且**真在用**（`TransferTask` 读它算各级 mip / 压缩块尺寸与偏移）；PLS **连类型一起删**（`core/mipmap_layout.h`/`.cpp` + 序列化 + `ObjectFactory` 注册 + 测试 + `Data`/`Array`/`Array2D`/`Array3D` 挂载参数 + `Data` 的两个消费分支）。**依据 = 零消费者**（`MipmapLayout::create` 全仓仅出现在 `tests/`；`data.cpp` 两个 `if (get_mipmap_layout())` 分支永不执行），**不是"这个能力不需要"**。**重引入触发条件**：采用"**预生成 mip 的压缩纹理资产**"（KTX2 / DDS 用法 B）时**按届时需求重建**（形状很可能 = 尺寸 + 字节偏移 + 编码），见 `planning/auxiliary_split.md` §4.3。**处置：记录-偏离（有意）**。
- **[偏离-拆分] `Auxiliary` 一分为二：`Metadata` + `ObserverHook`（2026-09-18，`decisions.md` D92 / M1~M3）**：VSG 的 `vsg::Auxiliary` 是**一个**类型兼任两职 —— 元数据容器（`userObjects`）＋ 观察者断链钩子，且 **`Object::read/write` 序列化全表**（故那边的元数据边是"**真图边**"）。PLS 拆为**两个**类型：**`Metadata`**（`core/metadata.h`，容器；另加 PLS 独有整表接口 `snapshot()`/`assign()`，因 `userObjects` 在 VSG 是 public 无需此接口）＋ **`ObserverHook`**（`core/observer_hook.h`，钩子，**原名 `Auxiliary`**）。**依据**：元数据要**落盘**（glTF `extras`），断链钩子**不可落盘** ⇒ 两职责的"是否可序列化"需求**相反**（D92）。**连带**：`Object` **+8B**（`Metadata* metadata_`）；元数据自 M2 起**不再**挂在断链钩子对象上（"只有元数据"的对象不再背 `mutex_` + 空 `map`）；PLS 的元数据在 `Object::read/write` 为空期间是**侧表**（**休眠件**）—— M5 落 `extras` 后才成为真落盘边。⚠️ **竞态协商逻辑未动**（`signal_connected_object_to_be_deleted`，本族「[一致确认] 其余」条所述"与 VSG 一致"仍然成立）。**处置：记录-偏离（有意）**。
  **M4 追加（2026-09-18）**：① **值域收窄**为只 `Value`（判据 = `Data` 派生 ∧ `Data::value_kind() != nullptr`）⇒ 与 VSG 的元数据容器（可挂**任意** `ref_ptr<Object>`、且被 `Object::read/write` 序列化全表）**彻底分道**；PLS 的值域是**闭集**（`ValueKindTraits` 决定）且**可无损 JSON 化** —— 这正是 `extras` 的要求。② **`kind` 标签**（EXT_structural_metadata 风格 `type/componentType`）为 PLS 自有约定（VSG 无）。③ **`compare` 升级为内容比较**（VSG 侧无对应物）。④ ⚠️ **遮蔽陷阱（实测）**：`Metadata` **自身也是 `Object`** ⇒ 它用容器 API 遮蔽基类同名成员，而 `Object::get_value<T>` 内部走**基类** `Object::object()`（**宿主语义**）⇒ 对 `Metadata` 调 `get_value` 静默返回 false。已登记 `metadata.h` 头注释 + 用例钉桩，去留归 **M5（A8）**。
  **M5 追加（2026-09-18，`decisions.md` D93 —— 本节与 VSG 的偏离扩到四处）**：① **`Metadata` 不再是 `Object`**（宿主 `unique_ptr` 独占的基础部件；VSG 那边容器是 `Auxiliary` 的成员、而 `Auxiliary` 是独立类型 ⇒ 两边不同构但都不进对象图，然而 PLS 此前是 `Inherit<Object,...>` ⇒ 已纠正）；② **新增 `Asset` 基类**（VSG **无此概念** ⇒ `Auxiliary*` 挂在 `Object` 上、每个对象都付 8B；PLS 只让"会被写出到 glTF 的资产对象"付）；③ **extras 走内联而非"真图边"**（VSG 由 `Object::read/write` 序列化全表 ⇒ 元数据是可共享、可去重的图边；PLS 的 `Metadata::write/read` 是普通方法、由写出器按需内联，宿主 `read/write` 仍空）；④ **`Object` 无元数据面**（VSG 的 `setObject/getObject/getRefObject/removeObject` 在 `Object` 上；PLS 全撤，改显式经容器）。**体积实测**：`Asset` 比 `Object` 只多 8B，`Value<int>` 不受影响（`Metadata=104B`，其中 `std::mutex` 独占 80B ⇒ 内嵌方案的真实代价是 +104B/对象）。
- **[偏离-设计简化] Array 家族 read/write 不搬 storage/offset 分支**：VSG `Array::read` 先尝试读 `storage` 对象 + `offset` 并以子区间还原、`write` 写 `storage` 引用 + `offset`（storage 模式共享语义可 round-trip）；PLS Array/Array2D/Array3D 统一简化为「只写 count/尺寸 + 自有载荷，读回重建独立存储」（08 档记录同款）。storage 子区间模式的序列化共享语义丢失。**处置：保留-设计**（PLS 无序列化消费场景；若未来 round-trip 需支持再补，P2 候选）。
- **[一致确认] 其余**：
  - Properties::compare：VSG `compare_memory`（整结构 memcmp，含未初始化 padding 风险）；PLS 逐字段手写（更稳，规避 padding 未初始化比较）。**处置：保留（PLS 优化）**。
  - Properties::operator= stride 保留最小值规则（`rhs.stride!=0` 才覆盖）两侧一致 ✓。
  - format：VSG `VkFormat` 枚举（含 vulkan 依赖）↔ PLS `uint32_t` 数值（零依赖 + backend 互转）——已记录，处置保留。
  - image_view_type/origin/data_variance：VSG 裸 `int8_t`/`uint8_t`/enum → PLS `enum class`（规范整改，已记录）。
  - Data 无 operator new/delete override（VSG Data 有）——同 Object 族 2.2-② 连锁，P2 按需。
  - compute_value_count_including_mipmaps / pixel_extents / face_depth_and_count / dirty 修改计数等计算语义两侧一致（基于 MipmapLayout 或 mip_levels 块对齐逐级累加）。
  - Value 家族差异（std::string 不特化、data_release 返回空、别名裁剪、read/write 单值通道）为既有记录（08 档），不再重述。

### 3.3 代码规范 / C++20 / 测试

- **规范问题（注释残留 → ✅ 已清 2026-09-04）**：`data.h` 与 `array.h` 的 `TODO(io 阶段 6)` 注释在 read/write 已实现后残留（过时）——已改为「序列化见下方 read()/write() 声明（io 阶段 6 已回补）」；`mipmap_layout.h` 的 TODO 为真实未实现（3.2-①），已随功能补全移除。
- **C++20**：数据族当前无需更新（模板/constexpr/if constexpr 已用；无可受益重构）。
- **测试**：`array3d_test` 覆盖 3D 面、`value_test` 覆盖元数据面；Data/Array/Array2D/MipmapLayout 及序列化 round-trip、Array3D 的 storage/data_release 等面未覆盖。差距见 `core_test.md` 族 3 行。

## 族 4：内存族（已审计 2026-09-03）

范围：Allocator.h/.cpp、IntrusiveAllocator.h/.cpp、ScratchMemory.h、MemorySlots.h/.cpp。

### 4.1 存在性与继承结构

| VSG | PLS | 存在 | 继承/结构一致 |
|---|---|---|---|
| Allocator.h/.cpp | allocator.h/.cpp | ✅ | 均抽象基类 + instance() 单例；接口对称（allocate/deallocate/delete_empty_memory_blocks/total_*/set_block_size/report + allocator_affinity_adapter）。PLS 将 allocator_type_/mutex_/nested_allocator_ 移入 protected（VSG public，加固） |
| IntrusiveAllocator.h/.cpp | intrusive_allocator.h/.cpp | ✅ | 均 `: Allocator`，MemoryBlock/MemoryBlocks 结构与算法逐行等价；命名整改已记录 |
| ScratchMemory.h | scratch_memory.h | ✅ | 均 header-only；VSG public struct ↔ PLS class 私有化 + protected 析构 + `ref_ptr` next（加固）；align/release 链语义逐行等价 |
| MemorySlots.h/.cpp | memory_slots.h/.cpp | ✅ | 实现期（§9.6）已完整审计并记录：命名整改、report(LogOutput) 裁、check 静默、零 io 依赖。此处不重述 |

### 4.2 差异明细（本次审计新发现，均非旧档命名整改类）

- **[偏离-默认参数] 池默认块大小/对齐与 VSG 不同**：VSG 各 affinity 默认块含 **DATA=16MB**（大纹理/数据池）、**PHYSICS 对齐=16**（非 8）等；PLS **四池统一 512KB + 恒 `default_alignment_`(=8)**。影响：大数据 affinity 池偏小易频繁新块；Physics 超大对象若需 >8 对齐则 PLS 不满足。**处置：待确认**（PLS 暂无 Data/Physics affinity 消费者、未暴露；若未来按 affinity 用池需对齐 VSG——P2）。
- **[偏离-可扩展性] 自定义 affinity（≥Last）行为**：VSG `set_block_size`/`allocate` 对自定义 affinity **动态扩容新建池**；PLS 直接丢弃（`set_block_size` return）/退回大分配（`allocate`）。PLS 失去 VSG 的 affinity 动态扩展能力。**处置：保留**（PLS 无扩展 affinity 需求，Last 仅作池数组大小哨兵）。
- **[优化-修复 bug] deallocate 空池守卫**：VSG 在 memoryBlocks 为空时走 `rbegin()`（**空 map UB**）；PLS 增加 `else if(!empty)` 守卫修复。**处置：保留（PLS 修复，已确认）**。
- **[偏离-记账/清理] delete_empty_memory_blocks 语义（✅ 2026-09-15 核对完成）**：VSG 累计 `totalAvailableSize()` 并用 swap 重建 vector（**不清理 memoryBlockWithSpace/父 map，留残留引用**）；PLS 累计 `block->total_memory_size()` 并**显式清空缓存与父 map**（清理更彻底）。**核对结论**：
  - 返回值实义 = **释放掉的内存总字节数**（**不是**"块数量"）；对**空块**两侧量级一致（都是"块内可用字节"口径）。
  - ⚠️ 但 PLS 这个数**不是稳定的"块足迹"**：`total_memory_size()` 按各槽位 `next_ - 1` 累加 ⇒ **不含每槽 4 字节槽头**，故**释放触发的空槽合并会让它变大**（实测同一块：释放前 `total_memory_size()` = **262124**，删空块返回 **262128**，差 **4 = 一个 `Element`**，成因 = 合并后槽数减少、被回收的槽头计入用户空间）。
  - **非空块返回 0**（不会误清仍有活分配的块）—— 已由测试钉住（`tests/core/allocator_test.cpp`）。
  - 派生出**新待办**：`total_memory_size()` 的注释与实义不符 → `core_todo_list.md` P2 第 10 项。
- **[偏离-调试] report() 不调 validate()（✅ 2026-09-15 已补）**：VSG `report()` 末尾调用 `validate()`；PLS 原未调用，现已在 `report()` 末尾输出 `validate() = OK/FAILED`。**刻意与 VSG 不同的一点**：VSG 只"调用"（损坏时由 `validate()` 自己打 stderr），PLS 额外打一行**结论** —— 目的是把"校验确实跑了"变成**可断言**的（新用例断言 `report()` 输出含该行；依据 AGENTS「断言优先于叙述」/ D84）。实现上放在 `mutex_` 持锁区内安全（`validate()` 为只读遍历、不加锁）。
- **[语义明确-记账] 三个 `total_*_size()` 的口径（✅ 2026-09-15 结案：改注释 + 文档化，**不改实现**）**：
  - 三者统计的都是**用户空间**（各槽位 `next_ - 1` 个 `Element`），**不含每槽自身的 4 字节槽头**；恒等式 `total_memory_size() == total_available_size() + total_reserved_size()`（由实现保证，已写成断言）。
  - `total_memory_size()` **随碎片度变化**（合并回收槽头 ⇒ 变大：实测 262124 → 262128）。原注释写"所有内存块占用的总字节数（**含内部记账开销**）"**与实现不符**。
  - **为什么选"改注释"而不是"改实现"**：① 该函数**无真实消费者**（只服务报表/诊断）；② 改实现 = 改**公共 API 的返回值语义**（外部可能已按"载荷"口径使用），为一个措辞动 API 不值；③ 真需要"块足迹"时应**另加**语义明确的新接口（如 `block_footprint_size()`），而不是把 `total_memory_size()` 的含义偷换掉。
  - 已在 `allocator.h` / `intrusive_allocator.h` 写明口径 + 恒等式 + 历史（原注释有误）；`intrusive_allocator.h` 只留指针、不复制解释（避免两处漂移）。→ 关闭 `core_todo_list.md` P2 第 10 项。
- **[行为记录] 超大分配会先建出一个空块**（2026-09-15 实测，两侧未对照）：请求超过块内上限时，池会**先建出一个块**再把请求交给 `large_allocations_` 兜底 ⇒ 池里**留一个空块**（`delete_empty_memory_blocks()` 能清掉它）。写测试时不能假设"兜底路径不建块"（本审计曾如此假设，被实测否掉）。

- **[内部一致性] largeAllocations 条目字段序互换**：VSG 存 `(alignment, size)`、PLS 存 `(size, alignment)`——两侧各自自洽（无功能差异），但易混淆，记录在案不动。
- **[一致确认] 其余**：allocate 块池算法、affinity adapter 语义、nested_allocator 替换机制、ScratchMemory align/release/链式扩容均与 VSG 等价；枚举 enum class 化 + 命名整改见旧档，不重述。

### 4.3 代码规范 / C++20 / 测试

- **规范**：族内文件符合约定；protected/private 加固（4.1）为规范正向偏离；无违规记录。
- **C++20**：无必要更新（无受益重构点）。
- **测试（2026-09-15 更新：原判据已过期）**：`tests/core/allocator_test.cpp` 已覆盖 **Allocator / IntrusiveAllocator** 的块分配 / 回收 / 复用、`validate()`、`report()`、超大分配兜底、`delete_empty_memory_blocks` 记账语义、空槽合并路径、亲和性隔离、`affinity_adapter`（5 用例，2026-09-04 建、2026-09-15 补齐后 4 面；core 组 43 用例 / 487 断言全绿）。**仍无测试**：ScratchMemory arena、**并发**（`mutex_` 保护面）。差距见 `core_test.md` 族 4 行。

## 族 5：派发族（已审计 2026-09-03）

范围：visitor.h、const_visitor.h、inherit.h、visit.h（两侧均为 header-only + 各自 .cpp 差异见下）。

### 5.1 存在性与继承结构

| VSG | PLS | 存在 | 继承/结构 |
|---|---|---|---|
| Visitor.h + Visitor.cpp | visitor.h + **visitor.cpp（P1-V 新增）** | ✅ | 均 `: public Object` ✓（已核实 VSG Visitor.h L182） |
| ConstVisitor.h + ConstVisitor.cpp | const_visitor.h（const 链实现并入 visitor.cpp，P1-V） | ✅（有差异）| VSG `ConstVisitor : public Object`；**PLS 为无基类独立类**（5.2-②） |
| Inherit.h | inherit.h | ✅ | 均 CRTP；**PLS 精简**（仅 create/accept/构造透传；VSG 另含 create_if/RTTI/compare/RecordTraversal accept——策略差异 5.2-④） |
| visit.h | visit.h | ✅ | 10 重载（构造新 5 + 复用 5）**逐行同构，无语义差异** ✓ |

### 5.2 差异明细

- **[勘误-注释 → ✅ 已修 2026-09-04] visitor.h 头注释与 VSG 事实不符**：PLS visitor.h 注释曾称 "vsg::Visitor 本身是 Inherit<Object, Visitor> 派生"；实测 VSG Visitor.h L182 为 `class Visitor : public Object`（直接继承，同 PLS 行为）。已勘误：注释改为「直接 : public Object（1.1.16 实测；旧注释误记）」，PLS 实际继承本正确。
- **[偏离-继承] ConstVisitor 独立类**：VSG ConstVisitor 是 Object 子类（可 ref_ptr/可遍历/可被 Visitor 处理）；PLS 为裸独立类。PLS 无「引用管理/遍历 const visitor」需求故简化。**处置：记录 + P2 评估**（如需 Object 化，影响小但非必需）。
- **[语义差异-重要 → ✅ 已立项 2026-09-04] Visitor apply 默认行为：VSG 逐级降级转调 vs PLS 空实现截断**：VSG Visitor.cpp 几乎所有 apply 都 `apply(Group&) { apply(static_cast<Node&>); }` 向上转调（仅 apply(Object&) 为空）——**只覆写祖先 apply（如 apply(Node&)）的访问者也能收到叶子（Group/Geometry 等）**；PLS apply 全部类内 `{}` 空实现 → **未覆写即静默丢弃，不向上传递**。现有 PLS 访问者（如测试 CountingVisitor、节点 collect_bounds）都按需显式覆写具体类型，故现状可用；但这是与 VSG 的重要行为分歧，影响所有第三方访问者编写方式。**处置：✅ 已实施 2026-09-04（方案 A 对齐 VSG，降级转调链落地；见 core_todo_list P1-V）**。影响评估结论：**现有 4 个 Visitor 派生零行为破坏**——Trackball/CloseHandler/GeometryCollector/CountingVisitor 逐一核对，均只覆写叶子/所需具体类型；未覆写中间层的分派补链后沿链上抛止于 `apply(Object&)` 空实现，仍静默（原「改变全部现有 Visitor 派生行为」表述经核对修正为：**仅改变「覆写中间祖先类型、期望收到派生叶子」的访问者行为**，库内现无此类）。实现约束：降级转调需完整类型定义 → `visitor.h`/`const_visitor.h` 改纯声明 + 新建 `src/core/visitor.cpp` out-of-line（26 条非 const + 13 条 const 链），头文件保留前向声明防循环包含。
- **[策略-差异] Inherit 精简 vs VSG 自动 RTTI**：VSG Inherit 自动生成 create_if、sizeofObject/className/type_info/is_compatible、compare、accept(RecordTraversal)×3；PLS Inherit 仅 create（变参）/accept×2/构造透传，派生 RTTI 全手动逐类覆写（类如 Node/Group/Options/External/Objects/MipmapLayout 均手写 class_name 等）。**处置：保留策略**（PLS 设计；继承 Inherit 类型的 RTTI 覆写完整性属各域审计）；如希望 Inherit 自动 RTTI/create_if 再扩展（P2）。
- **[偏离-形态] apply 全集范围**：VSG Visitor.h 有大量 apply（数据族 Array/Value/Array2D/3D 由宏生成、Vulkan state/command、nodes 扩展类型、ui 事件集 > PLS）；PLS 仅含 PLS 现有可遍历类型。其中**数据族无 apply 是有意**（08 档：数组/单值不参与双重派发，统一兜底 apply(Data&)）；nodes/state 未含类型随 PLS 域演进自然补（visitor.h 注释已约定「每新增可遍历类型同步补 apply」）。MipmapLayout 无 apply（VSG 有）——PLS 中 MipmapLayout 不被 accept 使用，如需精确派发再补（P2）。**[留痕-待重构 2026-09-04] PLS 独有 `apply(Window&)` / `apply(const Window&)`**：本地 VSG 1.1.16（`F:\03_WORKSPACE\Clion\.github_codes\VulkanSceneGraph`，CMakeLists `VERSION 1.1.16`）Visitor.h 仅事件族 apply（L442 起），**无 Window 重载**；VSG Window 同为 `Inherit<Object, Window>`（app/Window.h L30），故其 `window->accept(vis)` 会兜底落到 `apply(Object&)`，PLS 补精确重载为一致化扩展。库内现无任何代码遍历 Window（非 Node、不进场景图；事件分发走 event->accept），该重载为**休眠扩展、零行为影响**。**Window 后续重构时评估此扩展去留**。
- **[一致确认] 其余**：Object::accept 派发 apply(Object&)、Inherit accept 静态提升到 Derived&、visit 两族 10 重载（值返回 + 引用复用）均与 VSG 等价。

### 5.3 代码规范 / C++20 / 测试

- **规范**：visitor.h 头注释勘误（5.2-①）为本次规范问题；其余符合约定。
- **C++20**：无必要更新。
- **测试**：现有测试仅间接使用 Visitor（objects_test 的 CountingVisitor / value_test 元数据）；无派发族专项（apply 双重派发覆盖、Inherit accept、visit 各重载）。差距见 `core_test.md` 族 5 行。

## 族 6：工具与引用族（已审计 2026-09-03）

范围：ref_ptr.h、type_name.h、export.h（顶层 `pls/export.h`，非 `pls/core/export.h`）、mask.h、compare.h、contains.h（全部 header-only，VSG 同）。

### 6.1 存在性与继承结构

全部存在且与 VSG 一一对应（VSG `include/vsg/core/` 含 Mask.h/compare.h/contains.h/type_name.h/Export.h/ref_ptr.h）；非 Object 工具/模板，无继承差异。位置差异：VSG 的 Export.h 在 `vsg/core/`，PLS 的 export.h 在顶层 `pls/`（导出宏是构建配置，不归入 core 功能域，有意如此）。

### 6.2 差异明细

- **[接口/语义差异-重要] ref_ptr 的 reset/赋值/转换面与 VSG 不同**：
  - VSG：`reset()` 仅无参（unref 清空）；新指针引用靠构造 `explicit ref_ptr(T*)` 与 **`operator=(T*)`（ref 新指针再 unref 旧）**；另有 `valid()` 与隐式 `operator T*`。
  - PLS（P1-3 处理后，2026-09-04）：已补 VSG 语义的 **`operator=(T*)`**（ref 新指针→unref 旧指针次序，防「旧指针对象持有新指针唯一引用」时提前析构，本地 VSG 原注释同述）；原自造的**带参 `reset(T* ptr=nullptr)`（不 ref 的转移语义）已移除**——全库仅 ref_ptr.h 内部 4 处 operator= 使用、外部零调用，且取名与 std 冲突（本质是 move），转移统一走 move / release()；**无参 `reset()` 保留**（std 清空语义）。仍与 VSG 不同：无 `valid()`（以 `operator bool` 取代）、无隐式 `operator T*`（防裸指针误用，收紧）。
  - 处置过程：原「内部惯用 `ref_ptr<T>{raw}` 临时构造 +1 规避」的评估随补 `operator=(T*)` 作废；赋值族同时统一为「先 ref 新、后 unref 旧」+ 同址 guard（模板 const 版补齐 guard，消除同址二次赋值的 unref 抖动）。配套 `tests/core/ref_ptr_test.cpp`（引用计数断言，core 组 12 用例 154 断言全绿）。
- **[语义分歧] compare.h 与 VSG 函数集/语义不同**：VSG compare.h 为 **int 三态工具族**：`compare_pointer`(int)、`compare_value`(int)、`compare_values`、`compare_memory`(memcmp 结构)、`compare_region`、`compare_pointer_container/value_container/container`、`DereferenceLess`（ref_ptr 有序容器按解引用排序）；**无 compare_objects**。PLS 为 **bool 相等语义**子集 + 自创 `compare_objects`（is_same_object/内容）；缺三态族与 DereferenceLess。01 档 Auxiliary 段已注「PLS compare.h bool 语义、无三态 compare_pointer（待升级）」。**处置：保留**（PLS 无三态排序消费者）；P2：若需 ref_ptr 有序容器/三态排序再补 DereferenceLess 等。
- **[偏离-取舍] type_name 机制**：VSG `constexpr noexcept const char*` + `VSG_type_name` 宏逐类特化（稳定名、零运行时）；PLS 运行时 demangle + strip 自动去 `pls::`/`class `/内建类型名归一（开箱即用但非 constexpr、返回 std::string 需调用点缓存）。GCC/Clang demangle 失败**静默退回 mangled 名**的隐患已在旧档记录（建议 ObjectFactory 注册处加断言）。**处置：保留（PLS 优化取舍）**；断言落地仍为候选（P0 旧档）。
- **[一致确认] 其余**：Mask（`using Mask=uint64_t` + 全 0/全 1，仅常量命名整改 mask_off/mask_all）；Export（VSG 双宏 VSG_DECLSPEC/VSG_TEMPLATE_DECLSPEC + vsg_EXPORTS 条件 ↔ PLS 单宏 PLS_API + PLS_BUILD_DLL/PLS_USE_DLL，单库单宏设计已记录；**位置**：VSG `vsg/core/Export.h` ↔ PLS 顶层 `pls/export.h`，有意置于顶层）；contains（set/vector/参数包三重载一致）；ref_ptr 构造/拷贝/move/比较运算/类外 cast 均一致。**[2026-09-04 增强] PLS 给 ref_ptr 增加 C++20 `ReferenceCounted` concept 约束**：duck-typing（要求 `ref()/unref()`，不要求继承 Object——`ObserverHook` 亦满足）；断言置于「需完整 T」的成员函数体（构造/赋值/析构/reset），不挂在声明级 requires-clause——后者会在转换/候选探测阶段对不完整 T（external.h ref_ptr\<Options\>、options.h ref_ptr\<ReaderWriter\>）求值失败，破坏 incomplete 成员声明模式；负例编译期拦截已验证。

### 6.3 代码规范 / C++20 / 测试

- **规范**：type_name strip 逻辑与 ref_ptr 无裸 new，均合规；无违规记录。
- **C++20**：无需更新。
- **测试**：无工具族专项测试（ref_ptr 计数/转换、compare 工具、type_name 断言、contains、cast）；现有用例间接覆盖（array3d/value/objects 全走 ref_ptr）。差距见 `core_test.md` 族 6 行。

## 族 7：容器与错误族（已审计 2026-09-03）

范围：external.h/.cpp、objects.h/.cpp、status.h/.cpp、result.h（对应 VSG：External、Objects、Exception.h——Status/Result 为替代）。

### 7.1 存在性与继承结构

| VSG | PLS | 存在 | 继承/结构 |
|---|---|---|---|
| External.h/.cpp | external.h/.cpp | ✅ | 实现期（roadmap §9.5）已逐行全迁并记录差异（CollectIDs ID 区间、无 RecordTraversal、read 用循环 pls::read 替代 vsg::read(Paths)、options 前向声明）；`Inherit<Object, External>` + 手动 class_name。补充：继承 Inherit 但 RTTI 虚接口未覆写 → 受全局 G-1 影响 |
| Objects.h/.cpp | objects.h/.cpp | ✅ | 实现期（§9.7）已记录（序列化显式循环替代 readObjects/writeObjects、无 RecordTraversal、add_child 整改）；同上受 G-1 影响 |
| Exception.h | status.h/.cpp + result.h | ➖ 有意替代 | 无对应（设计替代：禁用异常 → Status/Result 值类型错误体系，01 档「Status/Result」段完整） |

### 7.2 差异明细

- **[设计替代] Status/Result ↔ VSG Exception**：VSG Exception 为 `{message, result}` 纯结构（01 档）；PLS 升级为 `StatusCategory`(继承点)/`Status`(值类型 int code + category + message，18 静态工厂 + 18 StatusCode)/`Result<T>`/`Result<void>`（optional 状态源）——align absl/error_category，扩展域靠继承 category。处置保留（设计替代，已记录）。
- **[偏离-未验证] External/Objects 序列化 round-trip 无运行验证**：实现期仅编译/链接通过；read/write 的 ID 区间与对象引用机制未经 ascii/binary round-trip 端到端测试（需 helpers 注册 Options + 格式插件 + ObjectFactory）。处置：P2 补测试时验证（列 core_test 差距）。
- **[现状-休眠] `External` 的作用与"零消费者"处境（2026-09-18 查证）**：作用 = 「**对象图拆文件 + 跨文件引用续接**」——
  **写端**从主流 ID 游标起，用 `CollectIDs`（`ConstVisitor`）为外链对象子树分配自增 ID 得区间 `[start,end)`、**推高** `output.object_id` 并把 `对象→ID` 登记进 `object_id_map`，主流只写 `{NumEntries, 每条 [start,end,filename]}` **表**（不写本体；本体经 `pls::write(obj, filename, options)` 走 ReaderWriter 插件写到独立文件，**各有 id 空间**）；
  **读端**按文件名 `pls::read` 读回（失败/空文件名 ⇒ 该条置空**并把整个 ID 区间置空引用**），从 `start` 起重新收集 ID 并**回填** `input.object_id_map` ⇒ 主流里按 ID 的引用读回后命中**同一实例**（**跨文件复用去重**，这是它唯一不可替代的能力）；
  **运行时**另有 `traverse` 覆写 ⇒ 外链对象**仍在对象图内**（区别于元数据那种"侧表"）。**注意：它 ≠ 资源加载器**（按扩展名分派读写的是 ReaderWriter），也 ≠ 缓存。
  **现状**：全仓**零调用点**（`ObjectFactory` 仅注册了类型）；`external_test.cpp` 只覆盖三种构造 / `entries` / `traverse`（文件头自记"round-trip 未测"）⇒ **上述 ID 区间机制一次都没执行过**；唯一的"用法"是**抄自 VSG 的注释** `scene->set_object("external", external)`。**处置：保留-休眠**（与已删的 `MipmapLayout` 同属"半搬件"，但**不删** —— 见下条，它是 glTF 2.1 的对应物）。
- **[待定-形态] `External` 与 glTF 2.1「External Assets / Unified File References」形态未必一致**（`decisions.md` **D90 档 A**；`planning/target_format_mapping.md` **§11.3** 已把 2.1 的顶层 `files` 数组对应到本类的"外链表"）：
  PLS 现形态 = 「**主文件写区间 + 外文件写本体**」的**双文件往返**；2.1 = 「**顶层 `files` 数组 + 引用**」（带 `mimeType`，单/多文件皆可）⇒ 落档 A 时这段机制**很可能重写**，而不是"给 `Object` 加个字段就能用"。
  ⇒ 这正是 **A4 建议"等对岸给规格"** 的技术依据：现在给 `Object` 加 `ref_ptr<External>` = 在形态未定时先付 **+8B × 全引擎每个对象**，且很可能白付（详见 `planning/auxiliary_split.md` §5 的 A4 行）。
- **[跨族 RTTI] 见全局 G-1**：External/Objects（及 Node/Group/Options/MipmapLayout/ScratchMemory 等全部 Inherit 派生）未覆写 type_info()/is_compatible()。

### 7.3 代码规范 / C++20 / 测试

- **规范**：族内文件（status.h 等）符合约定，无违规。
- **C++20**：无需更新（Result 已用 optional/if constexpr 等）。
- **测试**：**Status/Result 原有用例已随旧 test_main.cpp 删除丢失**（roadmap §9.2 曾记 64 用例含 Status/Result）；External/Objects 序列化 round-trip 无测试。差距见 `core_test.md` 族 7 行。

## 全局发现（跨族，2026-09-03 族审计汇总）

### G-1（P0）`type_info()`/`is_compatible()` RTTI 虚接口大量类型未覆写

- **现象**：全库仅 Object/Data/Value/Array/Array2D/Array3D 覆写 `type_info()/is_compatible()`（含 sizeof_object 亦多数未覆写）；Node/Group/Geometry/Options/External/Objects/MipmapLayout/ScratchMemory/Image/Sampler/Camera/View/Window/Viewer 等**全部经 `Inherit<Base,Derived>` 派生的类型均未覆写** → `obj->type_info()` 实际返回 `typeid(Object)`、`is_compatible(typeid(Derived))` 判 false。
- **根因**：PLS Inherit 精简（不自动生成 RTTI，族 5 已记策略差异）；VSG Inherit 自动生成 `typeid(Derived)`。各派生实现只补了 class_name。
- **影响**：type_info/is_compatible 是对齐 VSG 的公开 RTTI API（01 档 Object RTTI ②），当前仅对 Data 家族有效；dynamic_cast 与 type_name/class_name 路径不受影响，故此前未暴露。
- **修复候选（✅ 已实施 2026-09-03）**：已在 `inherit.h` 的 `Inherit<Base,Derived>` 内以 CRTP 提供 `type_info()`（`typeid(Derived)`）/`is_compatible()`/`sizeof_object()` 的 override（成员函数体内实例化时 Derived 已完整）；Data 家族不经 Inherit 已手动覆写，不受影响。验证：新增 `tests/core/rtti_test.cpp`（单层 Inherit + Group→Node 多层链 + Data 家族不受影响，20 断言）+ pls_core 全绿。遗留：直接 `: public Object` 的 Visitor 未覆写（与 VSG Visitor 同态，不追）。

## 已记录差异引用（不重述）

- Object 析构可见性 / RTTI / 元数据模板 / 序列化待补：`docs/reference/vsg_migration/01_core_mapping.md`「Object」段。
- Value 数据家族差异：`docs/reference/vsg_migration/01_core_mapping.md`「Value 数据家族」段。
- CopyOp 拆分 / default-arg 拆分：`docs/reference/vsg_migration/01_core_mapping.md`「CopyOp/Duplicate」段。
- Allocator/IntrusiveAllocator/ScratchMemory/Auxiliary/observer_ptr/Mask/contains/visit/Inherit 差异：`docs/reference/vsg_migration/01_core_mapping.md` 各段。
- Data 体系（Data/Array/MipmapLayout + Array2D/3D/Value 同构差异）：`docs/reference/vsg_migration/08_io_mapping.md`「Data 体系」段。
- Status/Result：`docs/reference/vsg_migration/01_core_mapping.md`「Status/Result」段。
