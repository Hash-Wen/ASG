# core/ —— 基础设施

VSG `core` 模块 → asg `core` 域的迁移档案。记录命名整改、bug 修复、设计差异。

> **逐项审计导览（2026-09-03）**：以 VSG 1.1.16 为基准的逐文件/逐族审计产出在 **`docs/audit/core/`**（`core_mapping.md` 总清单、`core_different.md` 差异明细 + 全局 G-1 RTTI 发现、`core_todo_list.md` 待办、`core_test.md` 测试盘点）。本文件为历史迁移记录，审计新发现不回填本表（避免双维护），以 `docs/audit/core/` 为准。

## 文件清单

| h 文件 | cpp 文件 | 职责 | asg 状态 |
|--------|---------|------|:--------:|
| Allocator.h | Allocator.cpp | 全局内存分配器单例 | ✅已实现 |
| Array.h | | 一维数据数组（GPU 数据抽象）| ✅已实现（差异记录于 08_io_mapping.md「Data 体系」段）|
| Array2D.h | | 二维数据数组 | ✅已实现（roadmap_v2.md C5；差异同 Array 约定，见 array2d.h 头注释）|
| Array3D.h | | 三维数据数组 | ✅已实现（array3d.h，2026-09「完整 core」第三项，见 roadmap_v2.md §9.4）|
| Auxiliary.h | Auxiliary.cpp | Object 的附加元数据容器 | ✅已实现（auxiliary.h/auxiliary.cpp，对照说明见下）|
| compare.h | | 对象比较工具 | ✅已实现（compare_value/compare_pointer/compare_objects，内容比较随 Object 扩展）|
| ConstVisitor.h | ConstVisitor.cpp | 常量访问者基类（双重派发）| ✅已实现（const_visitor.h）|
| contains.h | | 容器包含判断工具 | ✅已实现（contains.h，对照说明见下）|
| Data.h | Data.cpp | 数据抽象基类（format/stride）| |
| Exception.h | | 异常类型定义（{message,result}）| ✅已实现（改为 Status/StatusCategory/Result，见对照说明「Status/Result」）|
| Export.h | | 动态库导出宏 | ✅已实现（export.h，单库单宏 PLS_API）|
| External.h | External.cpp | 外部对象加载容器（序列化外链，跨 scene 共享资源）| ✅已实现（external.h/external.cpp，2026-09「完整 core」第四项，见 roadmap_v2.md §9.5）|
| Inherit.h | | CRTP 派生模板（create/RTTI/accept）| ✅已实现（inherit.h，create 已支持带参）|
| IntrusiveAllocator.h | IntrusiveAllocator.cpp | 侵入式块分配器（Allocator 默认实现）| ✅已实现 |
| Mask.h | Mask.cpp | 位掩码类型 | ✅已实现（mask.h，对照说明见下）|
| MemorySlots.h | MemorySlots.cpp | 内存槽位管理 | ✅已实现（memory_slots.h/memory_slots.cpp，2026-09「完整 core」第五项，见 roadmap_v2.md §9.6）|
| MipmapLayout.h | MipmapLayout.cpp | 纹理 mipmap 布局 | ❌ **已删除（2026-09-18，`decisions.md` D92）** —— v0.1 曾整件迁移（含序列化 + `ObjectFactory` 注册 + 测试），但**全仓零消费者**（`MipmapLayout::create` 仅出现在 tests；生产代码无人挂、两个消费分支永不执行）⇒ **连类型一起删**。属**与 VSG 的有意偏离**（VSG 真在用：`TransferTask` 读它算各级偏移）；重引入触发条件见 `planning/auxiliary_split.md` §4.3（采用"**预生成 mip 的压缩资产**"时按届时需求重建）|
| Object.h | Object.cpp | 根类：引用计数/RTTI/accept/元数据 | 🔶部分实现（object.h/object.cpp，元数据模板已补；缺序列化/自定义 new/delete/类外工具等，待补清单见下）|
| Objects.h | Objects.cpp | Object 集合容器（vector 子对象列表）| ✅已实现（objects.h/objects.cpp，2026-09「完整 core」第六项收尾，见 roadmap_v2.md §9.7）|
| observer_ptr.h | | 弱引用智能指针（防循环引用）| ✅已实现（observer_ptr.h，对照说明见下）|
| ref_ptr.h | | 侵入式引用计数智能指针 | ✅已实现（ref_ptr.h）。**⚠️ 2026-09-18 拍板：全量保持侵入式，不做 `std::shared_ptr`/`weak_ptr` 替换**（`decisions.md` **D91**：四条硬障碍 = protected 析构 × 删除器 / 无法从裸指针恢复所有权 / 丢失删除协商 / 亲和分配与体积）|
| ScratchMemory.h | ScratchMemory.cpp | 临时内存（arena）| ✅已实现（scratch_memory.h，对照说明见下）|
| type_name.h | | 编译期类型名 | ✅已实现（type_name.h，MSVC 直裁 / GCC/Clang __cxa_demangle）|
| Value.h | Value.cpp | 单值封装（vec3Value/mat4Value 等）| ✅已实现（value.h，header-only，2026-09「完整 core」第二项，见对照说明「Value 数据家族」）|
| visit.h | | 类型派发访问工具 | ✅已实现（visit.h，对照说明见下）|
| Visitor.h | Visitor.cpp | 访问者基类（双重派发）| ✅已实现（visitor.h）|

## 对照说明

- `Status` / `StatusCategory` / `Result`（**替代 VSG `Exception.h`，2026-09「完整 core」目标第一项落地**）：
  - VSG 的 `Exception` 是 `{std::string message, int result}` 纯结构体（不 throw 也能作错误载体）；asg 按「禁用异常」约定将其升级为**错误处理值类型体系**（与 Object/ref_ptr 侵入式引用计数**平行**，不继承 Object）：
    - `StatusCategory`（`status.h`，抽象基类，**继承点**）~ `std::status_category`：虚 `name()`/`message(int)`/`equivalent(int,int)`；核心域 `asg::status_category()` 静态单例。
    - `Status`（`status.h`，值类型）~ `std::error_code`：持 `int code + const StatusCategory* + std::string message`，默认构造 = Success（category=nullptr、code=0）；`code==0` 恒表示成功（与 category 无关）；`to_string()` 输出 `"[域名] 码名: 消息"`。
    - `Result<T>`（`result.h`，header-only）~ `absl::StatusOr`/`std::expected`：以 `status_.is_ok()` 为**唯一状态源**（无独立 has_value_，避免双源错位），`Result<void>` 特化。
  - **扩展性（关键决策）**：`Status` 用 `int code + StatusCategory*` 而非纯 enum——扩展工程（如未来地球引擎）继承 `StatusCategory` 定义自己的错误域与任意 int 码（如 HTTP 状态码），不必侵入 asg 头文件；这正是「枚举封闭无法跨工程扩展」的标准解。
  - `StatusCode`（18 个）：Success/Unknown/Cancelled/InvalidArgument/NotFound/AlreadyExists/PermissionDenied/ResourceExhausted/FailedPrecondition/OutOfRange/Unimplemented/Internal/Unavailable/DeadlineExceeded/DataLoss/NotSupported/FileError/ParseError，语义对齐 `absl::StatusCode` + asg 领域特化（NotSupported 供 read 分发、FileError/ParseError 供资源加载）。
  - 文件：`core/status.h` + `core/status.cpp`、`core/result.h`（header-only）。注意 `StatusCategory` 必须静态存储期（Status 持裸指针，禁止栈上临时 category 被持有）；状态码序列化为英文（码名/数值，稳定标识），中文靠 message。

- `Object`（根类，**未完全对照重写，以下为待补问题清单**；因引用计数/元数据/序列化等依赖库尚未重写，当前 object.h/.cpp 为阶段性实现）：
  - ✅ **析构可见性（已修复）**：`~Object()` 已由 public 移到 **protected**（与 VSG 一致，与 `_attempt_delete`/`set_auxiliary` 同区），从编译期封死「栈上声明 `Object obj` / 裸 `delete`」的误用。此前 public 析构导致栈对象被 `ref_ptr` 接管后归零触发 `delete this` 时崩溃（`_CrtIsValidHeapPointer` 事故根因），现已杜绝。
  - ✅ **RTTI（② 已完成）**：`virtual const std::type_info& type_info() const`、`virtual bool is_compatible(const std::type_info&) const`、`virtual std::size_t sizeof_object() const`、成员模板 `template<class T> T* cast()` / `const T* cast()` 均已补齐（头内联，对齐 VSG）。类外 cast 已对齐 VSG 签名：`cast<T>(R*)` 置于 object.h、`cast<T>(const ref_ptr<R>&)` 置于 ref_ptr.h（依赖 ref_ptr 完整定义，规避头文件循环依赖）。
  - ✅ **工厂（① 已完成）**：`static ref_ptr<Object> create()`、`static ref_ptr<Object> create_if(bool)`（实现于 object.cpp；因 object.h 不能 include ref_ptr.h 以规避循环依赖，故与 VSG 头内联不同，声明于头、实现于 cpp）。
  - ✅ **比较（已补）**：`virtual int compare(const Object&) const` 已实现（object.cpp，对齐 VSG 三态比较：同对象返回 0，否则按动态类型 `std::type_index` 字典序，类型相同再比较附加数据 `Auxiliary::compare`，无附加数据一方视为较小）。
  - 🔶 **遍历**：`virtual void traverse(Visitor&)`、`virtual void traverse(ConstVisitor&) const` 已补（空实现 `{}`，与 VSG 一致）；`accept(RecordTraversal&)` / `traverse(RecordTraversal&)` 依赖 RecordTraversal（app 层，未实现，暂缓）。
  - ✅ **元数据模板（③ 已完成，2026-09「完整 core」第二项，随 Value 数据家族一并落地）**：`set_value<T>(key, v)`（等价 `set_object(key, Value<T>::create(v))`，以 `Value<T>` Data 承载）、`get_value<T>(key, v)`（键缺或动态类型非 `Value<T>` 时返回 false 且不动 v）、`set_value(key, const char*)`（按 string 存入 `Value<std::string>`）。三者**声明于 object.h、定义于 value.h**（需 `Value<T>` 完整定义，对齐 VSG Object.h 声明 / Value.h 定义同构；使用 TU 需同时含 value.h，否则模板实例化/链接报错）。`object<T>(key)`（dynamic_cast 版 getObject<T>，等价 `object(key)->cast<T>()`）与 `ref_object<T>(key)`（getRefObject<T>，含 const 版返回 `ref_ptr<const T>`）纯 dynamic_cast 不依赖 Value，内联于 object.h。⚠️ **更正（M5，2026-09-18）**：`object<T>` / `ref_object<T>` **已删除** —— ① 它们与同名非模板重载构成重载集 ⇒ MSVC 把 `obj->object<T>(key)` 解析成 `(obj->object) < T > (key)`（C3867 / C2275）⇒ **入口实际不可用**；② 全仓**零调用点**。等价替代 = `get_value<T>`（值域 M4 已收窄为只 `Value`）/ `object(key)->cast<T>()`。**故 VSG 的 `getObject<T>` / `getRefObject<T>` 在 asg 侧无对应入口**（以 **`Metadata::get_entry<T>`** 覆盖主用途）。⚠️ **再更正（D93，同日）**：**asg 的元数据面整体从 `Object` 撤出** —— `set_object` / `object` / `ref_object` / `remove_object` / `set_value<T>` / `get_value<T>` 全部删除；元数据只挂在**新增的 `Asset` 基类**（= 会被写出到 glTF 的资产对象：`Node` 系含 `Light` + `Material`/`Image`/`Sampler`）上，操作**显式**经容器（`asset->get_or_create_metadata()->add_entry/set_entry/...`、`asset->metadata()->get_entry<T>/keys()/entry()/kind()`）。同批：`Metadata` **不再是 `Object`**（宿主 `unique_ptr` 独占的基础部件）⇒ 与 VSG 的 `Auxiliary::userObjects` **不同构**（详见 `audit/core/core_mapping.md` 的 `metadata.h` / `asset.h` 两行与 `core_different.md` 族 2 的 D93 条）。
  - ⬜ **序列化（依赖 io，暂缓）**：缺 `virtual void read(Input&)`、`virtual void write(Output&) const`。
  - ⬜ **自定义内存分配（依赖 Allocator，暂缓）**：缺 `static void* operator new(std::size_t)` / `static void operator delete(void*)`（VSG 走 `vsg::allocate(ALLOCATOR_AFFINITY_OBJECTS)`）。
  - ⬜ **类外工具**：缺 `has_read_write<T>()` 模板（含 Object 特化 `true`）、`RefObjectPath`/`ObjectPath` 别名、`clone<T>(key, container)` 模板。
  - 🟡 **内存序/类型差异（需确认）**：`unref()` 归零判断 VSG 用 `fetch_sub(1, seq_cst) <= 1`（防御性），asg 用 `fetch_sub(1, acq_rel) == 1`（更严格）；`ref()` VSG 用 `fetch_add(1, relaxed)`，asg 用 `++ref_count_`（默认 seq_cst）；`reference_count()` 返回 VSG `unsigned int`，asg `std::size_t`。语义等价但需对齐定稿。
- `Value` 数据家族（**value.h，2026-09「完整 core」第二项落地，与 Object 元数据模板绑定交付**）：`template<typename T> class Value : public Data`，单值封装（标量/字符串/vec/mat 元数据载体）。结构与 Array<T> 同构（手动 create/create_if，不继承 Inherit）。差异点：
  - **accept**：类内定义，`visitor.apply(*this)` 派发到 `Visitor::apply(Data&)` 兜底——**不迁移** VSG 的逐 Value 具体类型模板 apply（`Visitor.h` 中 `apply(vec3Value&)` 等 20+ 重载），同 Array 决策（元素类型不参与双重派发，数据访问者以 Data 基类统一处理），记录于 08_io_mapping.md。
  - **class_name**：函数内 static 缓存 `type_name<Value<T>>()`（运行时 demangle 返回临时 string，不能直接 `c_str()`），同 Array。
  - **std::string 不做特化**：`value_size()`/`data_size()` 返回 `sizeof(T)` 而非 VSG 按内容字节上报。asg 无数据上传消费者且与 StringArray（`Array<std::string>`）语义一致；若将来纹理上传需要，再补特化。
  - **data_release() 返回 nullptr**：值内嵌存储、无独立分配内存，不可移交（VSG 同）。
  - **不覆写 compare()**：单值内容无三态比较需求，沿 `Object::compare`（附加数据比较）；VSG 亦未覆写。
  - **不迁移** `explicit Value(Input&)` 构造与逐类型便捷工厂（读回统一走 `read()`）；clone 无默认参数（clang-tidy 惯例）。
  - **read/write**：`Data::read/write` 后经 `input.read("value", _value)` / `output.write("value", _value)` 属性匹配通道（string/数值/vec3 原生通道，其余 POD 字节通道，同 Array 写盘路径）。
  - **别名（18 个）**：String/Bool/Byte/UByte/Short/UShort/Int/UInt/Int64/UInt64/Float/Double/Quat/Vec2/Vec3/Vec4/Mat4/Block64/Block128。裁 VSG 的 pathValue（会拉入 io/Path 破坏 core 零依赖）、dbox 等 asg 无对应类型变体；`BoolValue` 为 asg 扩展（bool 经 int8 通道读写）。
- `Allocator`：接口与 VSG 原版一致（`AllocatorType`/`AllocatorAffinity` 枚举、双构造、`instance()`、`allocate`/`deallocate`/`delete_empty_memory_blocks`/`total_available_size`/`total_reserved_size`/`total_memory_size`/`set_block_size`/`report`、`nested_allocator_`、`allocator_affinity_adapter` 模板）。差异点：
  - 枚举改为 `enum class` + PascalCase 值（VSG 为无作用域枚举）
  - **命名整改**：VSG 原版 camelCase 方法名（`deleteEmptyMemoryBlocks`/`totalAvailableSize` 等）全部改为 snake_case；参数去掉 VSG 的 `in_` 前缀；成员变量统一加 `_` 后缀并移入 `protected`（`default_alignment_`/`nested_allocator_`/`mutex_`/`allocator_type_`）
  - 构造函数/统计函数补 `noexcept`/`[[nodiscard]]`，虚析构 `= default`
  - `instance()` 默认实现与 VSG 一致：使用 `IntrusiveAllocator`（块池），可通过返回的引用替换
  - 删除 asg 旧版自创的 `get_global_allocator`/`set_global_allocator`（VSG 无此接口，用 `Allocator::instance()` 替换）
- `IntrusiveAllocator`：结构（`Element` 位域 union、`FreeList`、`MemoryBlock`/`MemoryBlocks` 池、大分配退回对齐 new/delete）与算法照搬 VSG。差异点：
  - **命名整改**：方法名/位域成员/局部变量全部 snake_case（`within`→`is_within`、`SlotTester::slot`→`record_slot`）；成员加 `_` 后缀（`memory_`/`free_lists_`/`memory_blocks_` 等），嵌套类型移入 `protected`/`private`
  - 禁用异常：`throw "..."` → `assert(...)`
  - `vsg::make_string` → `std::to_string`；不依赖 `Exception.h`/`Logger.h`/`FileSystem.h`
  - 修复 VSG 原版越界 bug：`allocatorAffinity > AllocatorAffinity::Last` 改为 `>=`
  - 拼写修正：`computeMaxiumAllocationSize` → `compute_maximum_allocation_size`、`freeSlotsAvaible` → `free_slots_available`（均为 VSG 原拼写笔误）；后按 bool 谓词规范再更名为 `has_free_slots`
  - `DEBUG_ALLOCATOR` 调试输出精简；`validate()` 保留
- `MemorySlots`（2026-09「完整 core」第五项，对齐 VSG core/MemorySlots.h）：CPU/GPU 连续内存块内子分配的空闲槽位管理器（非 Object 独立工具类，无消费者——backend 内存由 Diligent 自管）。核心算法照搬 VSG：`reserve(size, alignment)` 对 `multimap<size→offset>` 做 first-fit 查找、对齐切分并回插前/后空隙；`release(offset, size)` 归还并按地址表（`offset_sizes_`）与相邻空闲槽合并。差异点：
  - **命名整改**：`MemoryTracking` 枚举值由全大写宏风格改 PascalCase（`NoChecks`/`ReportActions`/`CheckActions`，数值 0/1/2 不变）；方法 `maximumAvailableSpace`→`maximum_available_space`、`totalAvailableSize`→`total_available_size` 等；protected 成员加 `_` 后缀（`available_memory_`/`offset_sizes_`/`reserved_memory_`）。
  - **report(LogOutput&) 裁剪**：asg 无 `LogOutput`（08_io_mapping Logger 阶段 3 已裁）；`ReportActions` 枚举值保留以对齐 API 但不产生输出（无 logger 依赖，实现零 io 引用）。
  - **check() 静默**：自检失败仅返回 false，不输出 warn/report 明细（VSG 会 warn + report）。
  - 类标 `PLS_API`（构造/析构/reserve/release 等 out-of-line 跨 DLL 导出）。
- `Objects`（2026-09「完整 core」第六项收尾，对齐 VSG core/Objects.h）：**Object 集合容器**——`Objects : Inherit<Object, Objects>` 持 `std::vector<ref_ptr<Object>> children`（无类型约束，比 Group 的 Node 列表通用，可承载任意 Object 派生对象）。差异点：
  - **序列化用显式循环**：`readObjects`/`writeObjects` 容器模板 asg io 阶段 6 已裁（08_io_mapping.md），read/write 改 `child_count`/`child` 逐条读写（与 `Group::read/write` 同构）；child 为任意 `ref_ptr<Object>`（`read_object<Object>`）。
  - **不提供 `traverse(RecordTraversal&)`**：同 External 决策（asg backend RecordTraversal 非 Visitor 体系）。
  - `addChild` 改 snake_case `add_child`；`class_name()` 返回完整名 `"asg::Objects"`；children 为公共数据成员（VSG 生态风格直接读写）。
  - visitor.h/const_visitor.h 同步补 `apply(Objects&)`/`apply(const Objects&)`；ObjectFactory 集中注册 `add<Objects>()`。
- `Mask`：结构与 VSG 原版一致（`Mask = uint64_t` + 全 0/全 1 两常量），纯 header、零依赖。差异点：
  - **命名整改**：constexpr 常量按 asg 规范（constexpr 用 snake_case）由 `MASK_OFF`/`MASK_ALL` 改为 `mask_off`/`mask_all`；类型名 `Mask` 不变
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
  - ⚠️ **命名更正（2026-09-18）**：上条"去 `get_` 前缀"整改**对 `getOrCreate` 类不适用** —— 去掉 `get` 后**动词也一起没了、只剩连词**，`or_create_auxiliary` 读作句子碎片（对照：`getAuxiliary`→`auxiliary`、`getObject`→`object` 去掉后**还剩名词** ⇒ 成立）。⇒ **回改**为 **`get_or_create_auxiliary`**（与 VSG 原版 `getOrCreateAuxiliary` 同名，迁移对照零翻译）。**本节下方"Object 联动"与"observer_ptr"两条中的 `or_create_auxiliary` 均以此新名为准**（原文未改，留痕）。同批新增的元数据容器创建点亦按本例外命名：**`Object::get_or_create_metadata()`**（`Metadata`，`decisions.md` D92）。**推论（供后续命名参考）**：凡是"动词短语 → snake_case"的映射（`getOrCreate` / `findOrCreate` / `tryGet`…），**不得**机械删动词；只有"`get` + 纯名词"才适用去 `get_`。
  - **compare 简化**：保留三态字典序比较，但值比较退化为指针值比较（asg compare.h 为 bool 相等语义、无三态 compare_pointer；待 Object::compare 就绪后升级）
  - ⚠️ **拆分更正（2026-09-18，`decisions.md` D92 / M1~M3）**：**asg 已把 `Auxiliary` 一分为二** —— 元数据容器（`userObjects`/`user_objects_` + `set_object`/`object`/`ref_object`/`remove_object`/`clear`/`compare`）**迁入新类型 `Metadata`**（`core/metadata.h`，另加 `snapshot`/`assign`），本类**只剩断链钩子**并改名 **`ObserverHook`**（`core/observer_hook.h`；旧 `auxiliary.h`/`.cpp` **已删除**）。⇒ **本段以下所有对 `Auxiliary` 的描述中，凡涉及元数据容器的部分现属 `Metadata`**（含"compare 简化"一条 → `Metadata::compare`）；"命名整改"里的 `or_create_auxiliary`→`get_or_create_auxiliary` 亦随 `Object` 侧改名为 `get_or_create_observer_hook`。⚠️ **与 VSG 的同构关系到此终结**：VSG 一个类型兼任两职、且 `Object::read/write` 序列化全表（真图边）；asg 是两个类型、元数据在 `read/write` 落地前是**侧表**。差异已重记于 `audit/core/core_different.md` 族 2「偏离-拆分」条。
  - **Object 联动（本轮一并完成）**：`unref()` 归零改走 `_attempt_delete()` 虚函数（断链协商后删除，补齐 Object 缺项的"删除钩子"）；新增 `auxiliary_` 成员与 `or_create_auxiliary`/`auxiliary`/`set_auxiliary`；元数据转发 `set_object`/`object`/`ref_object`/`remove_object`（`set_value`/`get_value` 已随 2026-09「完整 core」第二项 Value 数据家族补齐，见「Value 数据家族」段）
- `observer_ptr`：纯 header 模板，机制（持 ref_ptr<Auxiliary> + 裸指针、valid() 依赖断链、operator ref_ptr<T> 锁 mutex 转强引用）照搬 VSG。差异点：
  - **命名整改**：成员 `_ptr`/`_auxiliary` → `ptr_`/`auxiliary_`；对 Auxiliary 的调用改用 asg 整改名（`or_create_auxiliary`/`auxiliary`/`connected_object`/`mutex`）
  - **生态特殊个例**：类名 `observer_ptr` 与 `valid()`/`get()`/`ref_ptr()` 方法名沿用 VSG 生态命名（同 `ref_ptr` 处理，不整改为 PascalCase）
  - `_auxiliary.valid()` → `auxiliary_ != nullptr`（asg ref_ptr 无 valid() 方法，用 operator bool 语义）
- `CopyOp`/`Duplicate`：VSG 1.1.16 中两者**内联定义在 Object.h**（无独立 CopyOp.h 文件），asg 拆出独立 `copy_op.h`（避免 object.h 依赖 map/完整 CopyOp 定义）。结构照搬 VSG。差异点：
  - **命名整改**：成员加 `_` 后缀（`duplicate`→`duplicate_`、`duplicates`→`duplicates_`）；`find`/`begin`/`end`/`size`/`contains`/`insert`/`clear`/`reset`/`operator[]` 方法名本就 snake_case/PascalCase 合规无需整改
  - `duplicates`/`duplicate` 为**公共数据成员保持 public**（与 VSG 生态一致，使用方直接操作映射表），仅做命名整改
  - **Object 联动（本轮一并完成）**：新增拷贝构造（登记克隆映射 + 复制元数据）、`Object& operator=(const Object&)`（仅复制元数据）、`virtual ref_ptr<Object> clone(const CopyOp&) const` + 便捷重载 `clone()`；原 `= delete` 拷贝构造/赋值移除
  - **默认参数拆分（VSG `= {}` → asg 重载）**：VSG 中 CopyOp 定义在 Object.h 内，`Object(const Object&, const CopyOp& = {})` 等默认实参可用；asg 将 CopyOp 拆到独立头后 object.h 仅有前向声明（MSVC 拒绝不完整类型的 `{}` 默认实参），故改为：拷贝构造拆为 `Object(const Object&)`（浅拷贝，委托 `Object(rhs, CopyOp{})`）+ `Object(const Object&, const CopyOp&)`；clone 拆为虚 `clone(const CopyOp&)` + 非虚便捷 `clone()`（内部调 `clone(CopyOp{})`，虚分派仍生效）
  - **operator() 是"查表按需克隆"而非无条件克隆**：与 VSG 语义一致——表内无条目时返回原指针（浅拷贝）；空条目（`insert(first, {})` 预登记或 `operator[]`）才会触发 `ptr->clone(*this)` 并填充登记。真正的克隆动作由派生类 `clone()` 覆写（`new Derived(*this, copyop)`）完成，拷贝构造仅在被克隆对象已登记时回填 `itr->second = this`
  - **insert 签名与 VSG 一致**：`void insert(const Object* first, ref_ptr<Object> second = {})`（双参数，second 缺省即预登记空条目；初版误用 `key_type` 触发 C2665 已修正）
  - **ref_ptr 语义适配**：`itr->second = this`（VSG 合法，ref_ptr 有 operator=(T*)）改为 `itr->second = ref_ptr<Object>{this}`（asg ref_ptr 无 operator=(T*)，临时构造 +1 再 move）；`duplicate.valid()` → `duplicate_ != nullptr`
  - `Duplicate::reset()` 语义与 VSG 一致：`itr.second.reset()` 无参调用 = unref + 置空（asg ref_ptr::reset() 无参即此语义）
  - `ObjectPath`/`RefObjectPath` 别名与 `clone(key, container)` 模板暂缓（依赖数据家族 Value/元数据模板，留待 traverse 体系定稿）；`Inherit` 的 clone 覆写同样留待 nodes 定稿（当前 Node/Group 拷贝构造为 `= delete`）
- `type_name`（**已实现，但有降级隐患，见下**）：
  - ✅ 与 VSG 的机制差异：VSG 主模板直接返回 `typeid(T).name()`（GCC/Clang 下为 mangled 名），依赖 `VSG_type_name(T)` 宏给**每个类**做特化才能得到稳定可读串（如 `"vsg::Group"`）；asg 主模板**自动** demangle + 去掉 `asg::` 限定，任意类型开箱即用（如 `type_name<Group>()` → `"Group"`），**无需逐类宏特化**。
  - ⬜ **待补（demangle 失败静默降级，`type_name.h:68-77`）**：`__cxa_demangle` 返回非零状态时**回退到原始 mangled 名**。若把 `type_name<T>()` 的结果用作序列化文件的类型 key（如 `ObjectFactory` 注册表），mangled 名会导致**跨平台/跨编译器写出的文件无法读回**，且同平台无异常、极难定位。
  - **缓解方案（待落地）**：在 `ObjectFactory::add<T>()` 等写入注册表处加断言，校验 key 非 mangled 名（判据：不含 `_N`/`St` 前缀特征、非数字开头）。若将来要求「Linux 写的文件 Windows 能读」，需重新评估改用 `VSG_type_name` 式宏特化（那时只给**参与序列化**的类加，不必全量）。
  - **取舍结论（已定）**：当前 asg 以 MSVC 为主（`typeid` 名直接可读），宏特化的「漏写即静默降级」比它解决的问题更危险，故**不引入宏**，改用断言保护。
