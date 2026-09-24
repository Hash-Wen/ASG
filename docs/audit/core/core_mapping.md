# core ↔ VSG 对照总清单（审计快照 v1）

- **基线**：VSG **1.1.16**（本地基准 `F:\03_WORKSPACE\Clion\.github_codes\VulkanSceneGraph`）；asg master @ `0439e53`；日期 2026-09-03。
- **范围**：core 域全部头/源，以 VSG 文件为单位逐项对照。本表只列清单与粗状态（存在性/形态）；继承/功能/缺失/优化/规范/C++20 细节由各族审计产出（链接 `core_different.md`），处置项进 `core_todo_list.md`。
- **状态图例**：✅ 完整对应（族审计完成）· 🟡 对应但形态/内容有差异（见 core_different）· ➖ 无对应（有意：替代/合并/裁剪）。
- **族编号**：2=Object 族 · 3=数据族 · 4=内存族 · 5=派发族 · 6=工具与引用族 · 7=容器/错误族。
- **族审计进度**：2–7 全部 ✅ 完成（2026-09-03）；**全局发现 G-1（P0，RTTI 虚接口未覆写）见 core_different.md「全局发现」**。
- 旧迁移档案 `docs/reference/vsg_migration/01_core_mapping.md` 已记录的差异不在此重述（引用其「对照说明」段；两文档关系见该文件顶部导览）。

## 1. 总清单（VSG 文件 → asg 对应）

| VSG 文件 | VSG cpp | asg 头 | asg cpp | 存在性/形态 | 族 | 状态 |
|---|---|---|---|:---:|:---:|:---:|
| Allocator.h | Allocator.cpp | allocator.h | allocator.cpp | ✅ 直接对应 | 4 | ✅ 已审 |
| Array.h | — | array.h | —（header-only） | ✅ | 3 | ✅ 已审 |
| Array2D.h | — | array2d.h | — | ✅ | 3 | ✅ 已审 |
| Array3D.h | — | array3d.h | — | ✅ | 3 | ✅ 已审 |
| Auxiliary.h | Auxiliary.cpp | ~~auxiliary.h~~ → **observer_hook.h** | ~~auxiliary.cpp~~ → **observer_hook.cpp** | ⚠️ **不再同构（2026-09-18，D92/M3）**：VSG 是**一个**类型兼任两职（元数据容器 + 断链钩子）；asg 拆为 **`metadata.h`（容器，见 §2）+ `observer_hook.h`（钩子，原名 `Auxiliary`）** 两个类型。详见 `core_different.md` 族 2「偏离-拆分」条 | 2 | ✅ 已审（差异已重记） |
| compare.h | — | compare.h | — | ✅ | 6 | ✅ 已审 |
| ConstVisitor.h | ConstVisitor.cpp | const_visitor.h | — | 🟡 header-only（VSG 有 .cpp，asg apply 头内空实现合并） | 5 | ✅ 已审 |
| contains.h | — | contains.h | — | ✅ | 6 | ✅ 已审 |
| Data.h | Data.cpp | data.h | data.cpp | ✅ | 3 | ✅ 已审 |
| Exception.h | — | （无） | status.h/.cpp + result.h | ➖ 有意替代（禁用异常 → 值类型错误体系） | 7 | 有意 |
| Export.h | — | export.h | — | ✅ 单宏 PLS_API（跨平台）；**位置为顶层 `asg/export.h`**——导出宏属构建配置而非 core 功能域，故不随 VSG 放 `vsg/core/`（有意差异）；历史残留的空壳 `asg/core/export.h`（0 字节、零引用）已于 2026-09-04 删除 | 6 | ✅ 已审 |
| External.h | External.cpp | external.h | external.cpp | ✅ | 7 | ✅ 已审 |
| Inherit.h | — | inherit.h | — | ✅ | 5 | ✅ 已审 |
| IntrusiveAllocator.h | IntrusiveAllocator.cpp | intrusive_allocator.h | intrusive_allocator.cpp | ✅ | 4 | ✅ 已审 |
| Mask.h | — | mask.h | — | ✅（VSG 亦无 cpp） | 6 | ✅ 已审 |
| MemorySlots.h | MemorySlots.cpp | memory_slots.h | memory_slots.cpp | ✅ | 4 | ✅ 已审 |
| MipmapLayout.h | MipmapLayout.cpp | ~~mipmap_layout.h~~ | ~~mipmap_layout.cpp~~ | ❌ **已删除（2026-09-18，D92：零消费者）** | 3 | ✅ 已审（差异作废 → `core_different.md` §3.2 末条） |
| Object.h | Object.cpp | object.h | object.cpp | ✅（VSG 的 CopyOp/Duplicate 内联在 Object.h；asg 拆独立 copy_op.h，见「asg 扩展」） | 2 | ✅ 已审 |
| Objects.h | Objects.cpp | objects.h | objects.cpp | ✅ | 7 | ✅ 已审 |
| observer_ptr.h | — | observer_ptr.h | — | ✅ | 2 | ✅ 已审 |
| ref_ptr.h | — | ref_ptr.h | — | ✅ | 6 | ✅ 已审 |
| ScratchMemory.h | — | scratch_memory.h | — | ✅ | 4 | ✅ 已审 |
| type_name.h | — | type_name.h | — | ✅（机制不同：asg 自动 demangle / VSG 宏特化，已记录） | 6 | ✅ 已审 |
| Value.h | — | value.h | — | ✅（asg 另承载 Object 元数据模板定义） | 3 | ✅ 已审 |
| visit.h | — | visit.h | — | ✅ | 5 | ✅ 已审 |
| Visitor.h | Visitor.cpp | visitor.h | — | 🟡 header-only（VSG 有 .cpp，asg apply 头内默认空） | 5 | ✅ 已审 |
| Version.cpp / Version.h.in | （构建生成版本头） | — | — | ➖ 无对应（asg 无版本文件模块，构建期不需要；若要版本标识另议） | — | 不适用 |

## 2. asg 扩展 / 形态差异（无 VSG 直接对应）

| asg 文件 | 说明 | 来源 |
|---|---|---|
| copy_op.h | VSG 的 CopyOp/Duplicate 内联在 Object.h；asg 拆独立头（避免 object.h 依赖 map/完整 CopyOp，见 docs/reference/vsg_migration/01_core_mapping「CopyOp/Duplicate」） | 设计拆分 |
| status.h / status.cpp / result.h | 替代 VSG Exception.h（异常禁用 → Status/Result 值类型错误体系） | 设计替代 |
| visitor.h / const_visitor.h + visitor.cpp | VSG apply 重载 out-of-line（.cpp）；asg 原 header-only 类内空实现（截断语义）→ **✅ P1-V（2026-09-04）**：apply 改纯声明、新建 `src/core/visitor.cpp` 实现 26（Visitor）+ 13（ConstVisitor）条逐级降级转调对齐 VSG（见 core_different 族 5 / core_todo_list P1-V） | 族 5 已审 → ✅ |
| **metadata.h / metadata.cpp** | **asg 扩展（无 VSG 对应类型）**：`Metadata : Inherit<Object, Metadata>` —— 元数据容器，从 `Auxiliary` 拆出（`decisions.md` **D92**）。VSG 的元数据是 `Auxiliary::userObjects`（**与断链钩子同处一个对象、共用一把锁**，且由 `Object::read/write` **序列化全表** ⇒ 那边是"真图边"）。**拆出理由**：元数据要落盘（glTF `extras`）、断链钩子不可落盘 ⇒ 两职责必须分开。**状态：M1~M5 已落地（2026-09-18；M5 = `decisions.md` D93）** —— 新类型 + `Object::metadata_`（+8B/对象）+ 可遍历类型注册（`get_or_create_metadata` 惰性，`Options` 为**唯一例外**预建）；**元数据转发已全部切到本类**（`set_object`/`object`/`ref_object`/`remove_object`/`compare`/拷贝语义），并新增 asg 独有的整表接口 **`snapshot()` / `assign()`**（VSG 侧 `userObjects` 为 public、无需此接口）。**M4 追加**：**值域收窄为只 `Value`**（判据 = `Data` 派生 ∧ `Data::value_kind() != nullptr`；域外拒绝且**不建容器**）+ **`kind` 标签**（`ValueKindTraits` ⇒ EXT_structural_metadata 风格 `SCALAR/INT32` / `VEC3/FLOAT32`…，含 `"JSON"` 扩展槽）+ **内容比较**（修 TF8）+ **`read/write` 落盘通道**（`kind` 显式写入并读回校验）+ `ObjectFactory` 默认注册 `Metadata` 与值域全集 19。`Auxiliary` 瘦身（M3）已随改名 `ObserverHook` 完成。**M5（D93）追加**：本类**不再是 `Object`**（宿主 `Asset` 用 `std::unique_ptr<Metadata>` 独占；进工厂/可遍历/自带计数/自带 `metadata_` 全部取消），API 改为用户清单（`keys`/`has_key`/`add_entry` 仅新增/`set_entry` upsert/`remove(key\|keys)`/`clear`）+ 读侧（`entry`/`ref_entry`/`kind`/`get_entry<T>`）+ 整表（`snapshot`/`assign`）+ 落盘（`write`/`read` **非虚**） | 设计拆分（M1~M5 落地） |
| **asset.h / asset.cpp** | **asg 扩展（无 VSG 对应类型）**：`Asset : Inherit<Object, Asset>` —— **「会被写出到 glTF 的资产对象」基类**（`decisions.md` **D93**）：持 `unique_ptr<Metadata>`（8B）+ 覆写虚只读 `metadata()` + **非虚**写路径 `get_or_create_metadata()`/`has_metadata()`。派生者 = `Node`（⇒ Group/Geometry/MatrixTransform/Camera/**Light 及 4 派生**）+ `Material`/`Image`/`Sampler`；**不派生**者 = `Value<T>`（extras 的内容）/`Array*`/`Data`/`Objects`/`External`/`Options`/`Window`/`Viewer`（运行时宿主，明文不进 glTF）。覆盖率由 `tests/core/footprint_test.cpp` 的 `static_assert(is_base_of_v<Asset, T>)` 钉进类型系统。**为何不挂 `Object`**：实测内嵌容器 = +104B/对象（`std::mutex` 独占 80B），而挂 `Asset` 只 +8B，且 `Value<int>` 等数据载体零成本 | 设计偏离（D93 有意） |

## 3. 族审计状态

| 族 | 范围 | 审计状态 |
|---|---|---|
| 2 Object 族 | Object / Auxiliary / observer_ptr / CopyOp(copy_op.h) | ✅ 已审（差异见 core_different.md 族 2） |
| 3 数据族 | Data / ~~MipmapLayout~~（**已删除 2026-09-18**）/ Array / Array2D / Array3D / Value | ✅ 已审（差异见 core_different.md 族 3） |
| 4 内存族 | Allocator / IntrusiveAllocator / ScratchMemory / MemorySlots | ✅ 已审（差异见 core_different.md 族 4） |
| 5 派发族 | Visitor / ConstVisitor / Inherit / visit | ✅ 已审（差异见 core_different.md 族 5） |
| 6 工具与引用族 | ref_ptr / type_name / Export / Mask / compare / contains | ✅ 已审（差异见 core_different.md 族 6） |
| 7 容器与错误族 | External / Objects / Status / Result | ✅ 已审（差异见 core_different.md 族 7 + 全局 G-1） |
