#pragma once

// ===========================================================================
// Metadata —— 宿主（Asset）独占的键值元数据容器
//
// 定位（D93，2026-09-18 —— 推翻 D92 的 A3）：**它是一个基础部件，不是 Object**。
//   它不是场景图对象、不参与遍历、不被 `ref_ptr` 管、不需要引用计数 —— 由宿主
//   `Asset` 用 `std::unique_ptr<Metadata>` **独占**持有（8B，独占性由类型系统保证）。
//   三项依据：
//     ① **去 vptr / 去计数 / 去"元数据自己背一份元数据"**：此前 `Metadata : Object`
//        会白背一个 `metadata_` 成员（且可无限嵌套）＋ 一套恒为 1 的原子计数
//       （`get_or_create` 里 ref 一次、宿主析构里 unref 一次，中间无人 ref ⇒ 空转）；
//     ② **消除"遮蔽陷阱"**：作为 `Object` 时它与宿主 API 同名成员互相遮蔽，导致
//        `md->get_value()` 走"宿主语义"静默返回 false（M4 实测踩到）。不再是 Object
//        ⇒ 该陷阱连同"基类 `object` 是否该 virtual"的两难一起消失；
//     ③ **语义诚实**：表是"侧表"，就不该以 `Object` 身份出现在对象图里（能被
//        `write_object` 引用、被工厂造、被 traverse）。
//   ⚠️ 与 VSG 的有意偏离：VSG 的元数据是 `Auxiliary::userObjects`（容器本身是 Object
//      `Auxiliary` 的成员，且由 `Object::read/write` 序列化全表 ⇒ "真图边"）。
//
// 持有方式：宿主 **独占**、从不共享 ⇒ 本类**不可拷贝**（`= delete`；想共享都做不到）。
//   宿主拷贝语义（`Asset` 的拷贝构造）走 `snapshot()` + `assign()` **深拷贝**内容。
//
// 锁的语义边界（A1-b 已定）：`mutex_` 保护的是「**已持强引用**前提下表的完整性」
//   —— 多线程同时 add/set/remove 不会破坏容器。它**不是生命周期锁**：值对象的生存期
//   由调用方持有的 `ref_ptr` 决定。
//   **四条派生纪律（M3.5 定，本类沿用）**：
//   ① **唯一"锁内取强引用"的入口 = `ref_entry()`**（查找与 `+1` 在同一临界区）；
//      `entry()` 返回**裸指针**，出锁即失效 ⇒ 跨线程要拿值必须走 `ref_entry()`。
//      （写成 `ref_ptr{entry(key)}` 是错的：出锁到 `ref()` 之间存在 UAF 窗口。）
//   ② **不在持锁期间跑析构**：`add_entry`（覆写）/ `set_entry` / `remove` / `clear` /
//      `assign` 一律"锁内摘出旧值 → **出锁后**再析构"（值的析构可能回调本容器 ⇒
//      非递归 `std::mutex` 自死锁；实测更坏：重入改 `map` 会破坏结构）。
//   ③ `compare` 是**唯一**同时持两把锁的路径（`std::scoped_lock` 防死锁算法，且期间
//      **不做任何引用计数增减**）。
//   ④ 锁只保护容器；值的生存期由调用方持有的 `ref_ptr` 决定。
//
// 值域（M4，D92 的 A2）：**只接受 `Value<T>` 家族**（= 自带显式类型标签的 `Data`，
//   见 `Data::value_kind()`）。域外一律拒绝（fail-closed + `warn`）。三条依据见
//   `planning/target_format_mapping.md` §16.2.1 提案 1（可 JSON 化 / 环源消失 / 显式 kind）。
//
// 公开面（A8 收口，用户拍板"元数据操作必须显式"）：**所有元数据操作都经宿主拿到本类**
//   （`asset->metadata()` 只读 / `asset->get_or_create_metadata()` 写路径），宿主上不再有
//   任何元数据转发入口。逐条 API：
//     枚举 `keys()` / 判存 `has_key()` / 计数 `size()` / `empty()`
//     读   `entry()`（裸指针）· `ref_entry()`（锁内强引用）· `kind()` · `get_entry<T>()`
//     写   `add_entry()`（**仅新增**）· `set_entry()`（**upsert**）· `remove(key)` ·
//          `remove(keys)`（批量，返回删除数）· `clear()`
//     整表 `snapshot()` / `assign()`（宿主拷贝语义与落盘端）
//     落盘 `write()` / `read()`（**非虚普通方法** —— 本类已不是 Object）
//   **`add_entry` 与 `set_entry` 的分工**（避免"覆盖了不该覆盖的"）：
//     - `add_entry`：键**已存在**则返回 false 且**不动原值**（`std::map::insert` 语义）；
//     - `set_entry`：存在则覆写、不存在则新建（upsert，`insert_or_assign` 语义）。
//     只想"改已存在的"就写 `if (md->has_key(k)) md->set_entry(k, v);`。
// ===========================================================================

#include <pls/core/ref_ptr.h>
#include <pls/export.h>

#include <cstddef>
#include <map>
#include <mutex>
#include <string>
#include <vector>

namespace pls
{

class Data;
class Input;
class Output;

class PLS_API Metadata
{
public:
    // ⚠️ 默认构造与析构**都必须 out-of-line**：成员含 `ref_ptr<Data>`，而本头只能前置
    // 声明 `Data` ⇒ 头内定义会让**每个包含本头的 TU** 实例化「构造失败时的成员清理」路径
    //（即 `std::map<..., ref_ptr<Data>>` 的析构）⇒ 在那里 `Data` 不完整 ⇒ 实测
    // `static_assert 'ref_ptr<T> requires T : ref()/unref()'` + `C2027 使用了未定义类型`。
    //（与 `Asset` 的 `unique_ptr` 是同一类约束，见 asset.h。）
    Metadata();
    ~Metadata();

    // 宿主独占 ⇒ **不可拷贝/赋值**（深拷贝走 snapshot()+assign()，见 Asset 拷贝构造）。
    Metadata(const Metadata&) = delete;
    Metadata& operator=(const Metadata&) = delete;

    // --- 枚举 / 判存 -------------------------------------------------------
    // 全部键，**字典序**（底层 `map` 有序 ⇒ 次序确定，便于落盘与断言）。
    std::vector<std::string> keys() const;
    bool has_key(const std::string& key) const;
    // 条目数（0 = 空容器）。落盘端可据此跳过写 `extras`。
    std::size_t size() const;
    bool empty() const;

    // --- 读 -----------------------------------------------------------------
    // ⚠️ 裸指针，**出锁即失效**（锁纪律①）。跨线程/需长期持有时用 `ref_entry()`。
    const Data* entry(const std::string& key) const;
    // 锁内取强引用（查找与 `+1` 在同一临界区）—— 唯一跨线程安全的取值入口。
    ref_ptr<Data> ref_entry(const std::string& key) const;
    // 条目的**类型标签**（EXT_structural_metadata 风格，如 "VEC3/FLOAT32"）；键不存在
    // 返回 nullptr，值域外的值返回 nullptr。⚠️ 返回 `ValueKindTraits` 里的**静态字面量**
    // ⇒ 出锁后依然有效（不指向值对象）。
    const char* kind(const std::string& key) const;
    // 类型化读回：键不存在、或动态类型非 `Value<T>` 时返回 false 且不改动 value。
    // 想区分"键不存在"与"类型不符"：`has_key()` + `kind()`。定义见 value.h。
    template<typename T>
    bool get_entry(const std::string& key, T& value) const;

    // --- 写 -----------------------------------------------------------------
    // 仅新增：键已存在 ⇒ false 且**不动原值**；值域外/空 ⇒ false + warn。
    bool add_entry(const std::string& key, const ref_ptr<Data>& value);
    // upsert：存在则覆写、不存在则新建；值域外/空 ⇒ false + warn。
    bool set_entry(const std::string& key, const ref_ptr<Data>& value);
    // 裸值便利重载（内部 `Value<T>::create`）：`add_entry("k", 42)`。定义见 value.h。
    // ⚠️ `requires (!is_ref_ptr_v<T>)` **必须**：否则传 `ref_ptr<Value<int>>` 时模板会以
    //    `T = ref_ptr<Value<int>>` 精确匹配、盖过上面需要派生→基类转换的重载 ⇒ 模板体内
    //    又构造 `ref_ptr<Value<ref_ptr<...>>>` 调回自己 ⇒ 无限实例化（实测 C1202）。
    //    ⇒ **`ref_ptr` 实参一律走上面的重载**；`T` 无 `ValueKindTraits` 时运行期被
    //    `checked_value()` 拒绝（`false` + warn，fail-closed）。
    template<typename T>
        requires(!is_ref_ptr_v<T>)
    bool add_entry(const std::string& key, const T& value);
    template<typename T>
        requires(!is_ref_ptr_v<T>)
    bool set_entry(const std::string& key, const T& value);
    // `const char*` 便捷重载：按 `Value<std::string>` 存入（模板 `T` 若推导为
    // `const char[N]` / `const char*` 不匹配 string 语义，故需专门重载）。
    // 定义在 metadata.cpp（`Metadata` 类级 PLS_API 下 out-of-class inline 不会在 DLL emit）。
    bool add_entry(const std::string& key, const char* value);
    bool set_entry(const std::string& key, const char* value);
    // 删除单条：返回"是否真的删掉了"。
    bool remove(const std::string& key);
    // 批量删除：返回**实际删除数**。
    std::size_t remove(const std::vector<std::string>& keys);
    void clear() noexcept;

    // --- 值域 / 整表 --------------------------------------------------------
    // 该值能否入表（**无断言**的纯查询：`Value` 家族 = `Data` 派生 + `value_kind()` 非空）。
    static bool is_supported_value(const ref_ptr<Data>& value);
    // 整表副本（**持锁**拷贝）⇒ 调用方遍历期间不受并发增删影响。
    std::map<std::string, ref_ptr<Data>> snapshot() const;
    // 整表替换（持锁清空后写入）：目标侧原有键一并消失（宿主拷贝赋值语义）。
    // ⚠️ 入参同样过值域校验：域外/空条目**被剔除**（fail-closed）。
    void assign(std::map<std::string, ref_ptr<Data>> entries);

    // --- 序列化（`extras` 落盘通道；**非虚** —— 本类已不是 Object）------------
    // 表结构 = `entry_count` + 逐条 `{key, kind, value}`（三元组）。**`kind` 显式写入**
    // （而非从值的类名推断）⇒ 流**自描述**，且读回时与值的 `value_kind()` 做一致性校验
    // （不符则丢弃该条 + warn）。
    void write(Output& output) const;
    void read(Input& input);

    // 三态比较：先比 key 字典序，再比 **kind**，最后比**值内容**（`Data::compare_value`，
    // 修 TF8）⇒ 可直接用于 round-trip 断言（`compare() == 0`）。
    int compare(const Metadata& rhs) const;

private:
    // 值域校验 + 归一化：域外/空 ⇒ 返回 nullptr（已 warn）。
    Data* checked_value(const ref_ptr<Data>& value) const;

    // 元数据表（键 → 值，值域 = `Value` 家族）。
    std::map<std::string, ref_ptr<Data>> entries_;
    // 见头注释「锁的语义边界」：保护 `entries_` 的完整性，**不是**生命周期锁。
    mutable std::mutex mutex_;
};

} // namespace pls
