# core/ —— 基础设施

VSG `core` 模块 → PLS `core` 域的迁移档案。记录命名整改、bug 修复、设计差异。

## 文件清单

| h 文件 | cpp 文件 | 职责 | PLS 状态 |
|--------|---------|------|:--------:|
| Allocator.h | Allocator.cpp | 全局内存分配器单例 | ✅已实现 |
| Array.h | | 一维数据数组（GPU 数据抽象）| |
| Array2D.h | | 二维数据数组 | |
| Array3D.h | | 三维数据数组 | |
| Auxiliary.h | Auxiliary.cpp | Object 的附加元数据容器 | ✅已实现（auxiliary.h/auxiliary.cpp，对照说明见下）|
| compare.h | | 对象比较工具 | ✅已实现（compare_value/compare_pointer/compare_objects，内容比较随 Object 扩展）|
| ConstVisitor.h | ConstVisitor.cpp | 常量访问者基类（双重派发）| ✅已实现（const_visitor.h）|
| contains.h | | 容器包含判断工具 | ✅已实现（contains.h，对照说明见下）|
| Data.h | Data.cpp | 数据抽象基类（format/stride）| |
| Exception.h | | 异常类型定义（{message,result}）| ✅已实现（改为 Status/StatusCategory/Result，见对照说明「Status/Result」）|
| Export.h | | 动态库导出宏 | ✅已实现（export.h，单库单宏 PLS_API）|
| External.h | External.cpp | 外部对象引用（跨 scene 共享）| |
| Inherit.h | | CRTP 派生模板（create/RTTI/accept）| ✅已实现（inherit.h，create 已支持带参）|
| IntrusiveAllocator.h | IntrusiveAllocator.cpp | 侵入式块分配器（Allocator 默认实现）| ✅已实现 |
| Mask.h | Mask.cpp | 位掩码类型 | ✅已实现（mask.h，对照说明见下）|
| MemorySlots.h | MemorySlots.cpp | 内存槽位管理 | |
| MipmapLayout.h | MipmapLayout.cpp | 纹理 mipmap 布局 | |
| Object.h | Object.cpp | 根类：引用计数/RTTI/accept/元数据 | 🔶部分实现（object.h/object.cpp，缺 compare/元数据模板/序列化等，待补清单见下）|
| Objects.h | | Object 集合别名 | |
| observer_ptr.h | | 弱引用智能指针（防循环引用）| ✅已实现（observer_ptr.h，对照说明见下）|
| ref_ptr.h | | 侵入式引用计数智能指针 | ✅已实现（ref_ptr.h）|
| ScratchMemory.h | ScratchMemory.cpp | 临时内存（arena）| ✅已实现（scratch_memory.h，对照说明见下）|
| type_name.h | | 编译期类型名 | ✅已实现（type_name.h，MSVC 直裁 / GCC/Clang __cxa_demangle）|
| Value.h | Value.cpp | 单值封装（vec3Value/mat4Value 等）| |
| visit.h | | 类型派发访问工具 | ✅已实现（visit.h，对照说明见下）|
| Visitor.h | Visitor.cpp | 访问者基类（双重派发）| ✅已实现（visitor.h）|

## 对照说明

- `Status` / `StatusCategory` / `Result`（**替代 VSG `Exception.h`，2026-09「完整 core」目标第一项落地**）：
  - VSG 的 `Exception` 是 `{std::string message, int result}` 纯结构体（不 throw 也能作错误载体）；PLS 按「禁用异常」约定将其升级为**错误处理值类型体系**（与 Object/ref_ptr 侵入式引用计数**平行**，不继承 Object）：
    - `StatusCategory`（`status.h`，抽象基类，**继承点**）~ `std::status_category`：虚 `name()`/`message(int)`/`equivalent(int,int)`；核心域 `pls::status_category()` 静态单例。
    - `Status`（`status.h`，值类型）~ `std::error_code`：持 `int code + const StatusCategory* + std::string message`，默认构造 = Success（category=nullptr、code=0）；`code==0` 恒表示成功（与 category 无关）；`to_string()` 输出 `"[域名] 码名: 消息"`。
    - `Result<T>`（`result.h`，header-only）~ `absl::StatusOr`/`std::expected`：以 `status_.is_ok()` 为**唯一状态源**（无独立 has_value_，避免双源错位），`Result<void>` 特化。
  - **扩展性（关键决策）**：`Status` 用 `int code + StatusCategory*` 而非纯 enum——扩展工程（如未来地球引擎）继承 `StatusCategory` 定义自己的错误域与任意 int 码（如 HTTP 状态码），不必侵入 PLS 头文件；这正是「枚举封闭无法跨工程扩展」的标准解。
  - `StatusCode`（18 个）：Success/Unknown/Cancelled/InvalidArgument/NotFound/AlreadyExists/PermissionDenied/ResourceExhausted/FailedPrecondition/OutOfRange/Unimplemented/Internal/Unavailable/DeadlineExceeded/DataLoss/NotSupported/FileError/ParseError，语义对齐 `absl::StatusCode` + PLS 领域特化（NotSupported 供 read 分发、FileError/ParseError 供资源加载）。
  - 文件：`core/status.h` + `core/status.cpp`、`core/result.h`（header-only）。注意 `StatusCategory` 必须静态存储期（Status 持裸指针，禁止栈上临时 category 被持有）；状态码序列化为英文（码名/数值，稳定标识），中文靠 message。

- `Object`（根类，**未完全对照重写，以下为待补问题清单**；因引用计数/元数据/序列化等依赖库尚未重写，当前 object.h/.cpp 为阶段性实现）：
  - ✅ **析构可见性（已修复）**：`~Object()` 已由 public 移到 **protected**（与 VSG 一致，与 `_attempt_delete`/`set_auxiliary` 同区），从编译期封死「栈上声明 `Object obj` / 裸 `delete`」的误用。此前 public 析构导致栈对象被 `ref_ptr` 接管后归零触发 `delete this` 时崩溃（`_CrtIsValidHeapPointer` 事故根因），现已杜绝。
  - ✅ **RTTI（② 已完成）**：`virtual const std::type_info& type_info() const`、`virtual bool is_compatible(const std::type_info&) const`、`virtual std::size_t sizeof_object() const`、成员模板 `template<class T> T* cast()` / `const T* cast()` 均已补齐（头内联，对齐 VSG）。类外 cast 已对齐 VSG 签名：`cast<T>(R*)` 置于 object.h、`cast<T>(const ref_ptr<R>&)` 置于 ref_ptr.h（依赖 ref_ptr 完整定义，规避头文件循环依赖）。
  - ✅ **工厂（① 已完成）**：`static ref_ptr<Object> create()`、`static ref_ptr<Object> create_if(bool)`（实现于 object.cpp；因 object.h 不能 include ref_ptr.h 以规避循环依赖，故与 VSG 头内联不同，声明于头、实现于 cpp）。
  - ✅ **比较（已补）**：`virtual int compare(const Object&) const` 已实现（object.cpp，对齐 VSG 三态比较：同对象返回 0，否则按动态类型 `std::type_index` 字典序，类型相同再比较附加数据 `Auxiliary::compare`，无附加数据一方视为较小）。
  - 🔶 **遍历**：`virtual void traverse(Visitor&)`、`virtual void traverse(ConstVisitor&) const` 已补（空实现 `{}`，与 VSG 一致）；`accept(RecordTraversal&)` / `traverse(RecordTraversal&)` 依赖 RecordTraversal（app 层，未实现，暂缓）。
  - ⬜ **元数据模板（依赖 Value 数据家族，暂缓）**：缺 `set_value<T>` / `get_value<T>` / `set_value(const char*)`、`object<T>(key)`（dynamic_cast 版 getObject<T>）、`ref_object<T>(key)`（getRefObject<T>）。
  - ⬜ **序列化（依赖 io，暂缓）**：缺 `virtual void read(Input&)`、`virtual void write(Output&) const`。
  - ⬜ **自定义内存分配（依赖 Allocator，暂缓）**：缺 `static void* operator new(std::size_t)` / `static void operator delete(void*)`（VSG 走 `vsg::allocate(ALLOCATOR_AFFINITY_OBJECTS)`）。
  - ⬜ **类外工具**：缺 `has_read_write<T>()` 模板（含 Object 特化 `true`）、`RefObjectPath`/`ObjectPath` 别名、`clone<T>(key, container)` 模板。
  - 🟡 **内存序/类型差异（需确认）**：`unref()` 归零判断 VSG 用 `fetch_sub(1, seq_cst) <= 1`（防御性），PLS 用 `fetch_sub(1, acq_rel) == 1`（更严格）；`ref()` VSG 用 `fetch_add(1, relaxed)`，PLS 用 `++ref_count_`（默认 seq_cst）；`reference_count()` 返回 VSG `unsigned int`，PLS `std::size_t`。语义等价但需对齐定稿。
- `Allocator`：接口与 VSG 原版一致（`AllocatorType`/`AllocatorAffinity` 枚举、双构造、`instance()`、`allocate`/`deallocate`/`delete_empty_memory_blocks`/`total_available_size`/`total_reserved_size`/`total_memory_size`/`set_block_size`/`report`、`nested_allocator_`、`allocator_affinity_adapter` 模板）。差异点：
  - 枚举改为 `enum class` + PascalCase 值（VSG 为无作用域枚举）
  - **命名整改**：VSG 原版 camelCase 方法名（`deleteEmptyMemoryBlocks`/`totalAvailableSize` 等）全部改为 snake_case；参数去掉 VSG 的 `in_` 前缀；成员变量统一加 `_` 后缀并移入 `protected`（`default_alignment_`/`nested_allocator_`/`mutex_`/`allocator_type_`）
  - 构造函数/统计函数补 `noexcept`/`[[nodiscard]]`，虚析构 `= default`
  - `instance()` 默认实现与 VSG 一致：使用 `IntrusiveAllocator`（块池），可通过返回的引用替换
  - 删除 PLS 旧版自创的 `get_global_allocator`/`set_global_allocator`（VSG 无此接口，用 `Allocator::instance()` 替换）
- `IntrusiveAllocator`：结构（`Element` 位域 union、`FreeList`、`MemoryBlock`/`MemoryBlocks` 池、大分配退回对齐 new/delete）与算法照搬 VSG。差异点：
  - **命名整改**：方法名/位域成员/局部变量全部 snake_case（`within`→`is_within`、`SlotTester::slot`→`record_slot`）；成员加 `_` 后缀（`memory_`/`free_lists_`/`memory_blocks_` 等），嵌套类型移入 `protected`/`private`
  - 禁用异常：`throw "..."` → `assert(...)`
  - `vsg::make_string` → `std::to_string`；不依赖 `Exception.h`/`Logger.h`/`FileSystem.h`
  - 修复 VSG 原版越界 bug：`allocatorAffinity > AllocatorAffinity::Last` 改为 `>=`
  - 拼写修正：`computeMaxiumAllocationSize` → `compute_maximum_allocation_size`、`freeSlotsAvaible` → `free_slots_available`（均为 VSG 原拼写笔误）；后按 bool 谓词规范再更名为 `has_free_slots`
  - `DEBUG_ALLOCATOR` 调试输出精简；`validate()` 保留
- `Mask`：结构与 VSG 原版一致（`Mask = uint64_t` + 全 0/全 1 两常量），纯 header、零依赖。差异点：
  - **命名整改**：constexpr 常量按 PLS 规范（constexpr 用 snake_case）由 `MASK_OFF`/`MASK_ALL` 改为 `mask_off`/`mask_all`；类型名 `Mask` 不变
- `contains`：与 VSG 原版一致（set / vector / 参数包三重重载），命名本就符合 snake_case 无需整改
- `visit`：10 个模板重载与 VSG 原版一一对应（构造新 visitor 5 个 + 复用已有 visitor 5 个）。差异点：
  - 仅 include `ref_ptr.h`（模板只在实例化时需要 visitor 完整定义，头文件无需引入，比原版少 include 两个 visitor 头）
- `ScratchMemory`：结构（链式 arena + `allocate<T>`/`release`/`align`）照搬 VSG。差异点：
  - **命名整改**：成员加 `_` 后缀并移入 `private`（`buffer_`/`ptr_`/`size_`/`next_`），原版为 struct 全 public；`align` 降为 private 静态
  - **前置升级**：`Inherit::create` 由无参变更为变参转发（与 VSG 原版一致），支持 `ScratchMemory::create(size)` 带参工厂
  - `new[]`/`delete[]` 仅用于原始字节内存，非对象分配，不属于"业务裸 new"禁区（已在文件头注释说明）
- `Inherit`：`create()` 由无参变更为变参转发（与 VSG 原版 `Inherit::create` 一致），现有无参调用（如 `Group::create()`）不受影响
- `Auxiliary`：结构（独立引用计数 + 宿主关联 + user_objects_ 元数据容器）照搬 VSG。差异点：
  - **命名整改**：方法去 `get_` 前缀（`getMutex`→`mutex`、`getConnectedObject`→`connected_object`、`getObject`→`object`、`getRefObject`→`ref_object`、`getSizeOf`→`size_of`、`getOrCreateAuxiliary`→`or_create_auxiliary`、`getAuxiliary`→`auxiliary`）；`signalConnectedObjectToBeDeleted`→`signal_connected_object_to_be_deleted`；成员加 `_` 后缀（`ref_count_`/`mutex_`/`connected_object_`/`user_objects_`），`userObjects` 由 public 移入 private 并补 `remove_object`（原版直接操作公有 map）
  - **compare 简化**：保留三态字典序比较，但值比较退化为指针值比较（PLS compare.h 为 bool 相等语义、无三态 compare_pointer；待 Object::compare 就绪后升级）
  - **Object 联动（本轮一并完成）**：`unref()` 归零改走 `_attempt_delete()` 虚函数（断链协商后删除，补齐 Object 缺项的"删除钩子"）；新增 `auxiliary_` 成员与 `or_create_auxiliary`/`auxiliary`/`set_auxiliary`；元数据转发 `set_object`/`object`/`ref_object`/`remove_object`（`set_value`/`get_value` 依赖 Value<T>，留待数据家族）
- `observer_ptr`：纯 header 模板，机制（持 ref_ptr<Auxiliary> + 裸指针、valid() 依赖断链、operator ref_ptr<T> 锁 mutex 转强引用）照搬 VSG。差异点：
  - **命名整改**：成员 `_ptr`/`_auxiliary` → `ptr_`/`auxiliary_`；对 Auxiliary 的调用改用 PLS 整改名（`or_create_auxiliary`/`auxiliary`/`connected_object`/`mutex`）
  - **生态特殊个例**：类名 `observer_ptr` 与 `valid()`/`get()`/`ref_ptr()` 方法名沿用 VSG 生态命名（同 `ref_ptr` 处理，不整改为 PascalCase）
  - `_auxiliary.valid()` → `auxiliary_ != nullptr`（PLS ref_ptr 无 valid() 方法，用 operator bool 语义）
- `CopyOp`/`Duplicate`：VSG 1.1.16 中两者**内联定义在 Object.h**（无独立 CopyOp.h 文件），PLS 拆出独立 `copy_op.h`（避免 object.h 依赖 map/完整 CopyOp 定义）。结构照搬 VSG。差异点：
  - **命名整改**：成员加 `_` 后缀（`duplicate`→`duplicate_`、`duplicates`→`duplicates_`）；`find`/`begin`/`end`/`size`/`contains`/`insert`/`clear`/`reset`/`operator[]` 方法名本就 snake_case/PascalCase 合规无需整改
  - `duplicates`/`duplicate` 为**公共数据成员保持 public**（与 VSG 生态一致，使用方直接操作映射表），仅做命名整改
  - **Object 联动（本轮一并完成）**：新增拷贝构造（登记克隆映射 + 复制元数据）、`Object& operator=(const Object&)`（仅复制元数据）、`virtual ref_ptr<Object> clone(const CopyOp&) const` + 便捷重载 `clone()`；原 `= delete` 拷贝构造/赋值移除
  - **默认参数拆分（VSG `= {}` → PLS 重载）**：VSG 中 CopyOp 定义在 Object.h 内，`Object(const Object&, const CopyOp& = {})` 等默认实参可用；PLS 将 CopyOp 拆到独立头后 object.h 仅有前向声明（MSVC 拒绝不完整类型的 `{}` 默认实参），故改为：拷贝构造拆为 `Object(const Object&)`（浅拷贝，委托 `Object(rhs, CopyOp{})`）+ `Object(const Object&, const CopyOp&)`；clone 拆为虚 `clone(const CopyOp&)` + 非虚便捷 `clone()`（内部调 `clone(CopyOp{})`，虚分派仍生效）
  - **operator() 是"查表按需克隆"而非无条件克隆**：与 VSG 语义一致——表内无条目时返回原指针（浅拷贝）；空条目（`insert(first, {})` 预登记或 `operator[]`）才会触发 `ptr->clone(*this)` 并填充登记。真正的克隆动作由派生类 `clone()` 覆写（`new Derived(*this, copyop)`）完成，拷贝构造仅在被克隆对象已登记时回填 `itr->second = this`
  - **insert 签名与 VSG 一致**：`void insert(const Object* first, ref_ptr<Object> second = {})`（双参数，second 缺省即预登记空条目；初版误用 `key_type` 触发 C2665 已修正）
  - **ref_ptr 语义适配**：`itr->second = this`（VSG 合法，ref_ptr 有 operator=(T*)）改为 `itr->second = ref_ptr<Object>{this}`（PLS ref_ptr 无 operator=(T*)，临时构造 +1 再 move）；`duplicate.valid()` → `duplicate_ != nullptr`
  - `Duplicate::reset()` 语义与 VSG 一致：`itr.second.reset()` 无参调用 = unref + 置空（PLS ref_ptr::reset() 无参即此语义）
  - `ObjectPath`/`RefObjectPath` 别名与 `clone(key, container)` 模板暂缓（依赖数据家族 Value/元数据模板，留待 traverse 体系定稿）；`Inherit` 的 clone 覆写同样留待 nodes 定稿（当前 Node/Group 拷贝构造为 `= delete`）
- `type_name`（**已实现，但有降级隐患，见下**）：
  - ✅ 与 VSG 的机制差异：VSG 主模板直接返回 `typeid(T).name()`（GCC/Clang 下为 mangled 名），依赖 `VSG_type_name(T)` 宏给**每个类**做特化才能得到稳定可读串（如 `"vsg::Group"`）；PLS 主模板**自动** demangle + 去掉 `pls::` 限定，任意类型开箱即用（如 `type_name<Group>()` → `"Group"`），**无需逐类宏特化**。
  - ⬜ **待补（demangle 失败静默降级，`type_name.h:68-77`）**：`__cxa_demangle` 返回非零状态时**回退到原始 mangled 名**。若把 `type_name<T>()` 的结果用作序列化文件的类型 key（如 `ObjectFactory` 注册表），mangled 名会导致**跨平台/跨编译器写出的文件无法读回**，且同平台无异常、极难定位。
  - **缓解方案（待落地）**：在 `ObjectFactory::add<T>()` 等写入注册表处加断言，校验 key 非 mangled 名（判据：不含 `_N`/`St` 前缀特征、非数字开头）。若将来要求「Linux 写的文件 Windows 能读」，需重新评估改用 `VSG_type_name` 式宏特化（那时只给**参与序列化**的类加，不必全量）。
  - **取舍结论（已定）**：当前 PLS 以 MSVC 为主（`typeid` 名直接可读），宏特化的「漏写即静默降级」比它解决的问题更危险，故**不引入宏**，改用断言保护。
