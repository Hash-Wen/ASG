#pragma once

// ===========================================================================
// Asset —— 「可写出到 glTF 的资产对象」基类（D93，2026-09-18）
//
// 判据（用户拍板）：**会不会作为 glTF 实体被写出**。它决定"谁需要 extras 载体"：
//   需要：`Node` 系（Group/Geometry/MatrixTransform/Camera/**Light 及 4 派生**）
//         + `Material` / `Image` / `Sampler`；
//   不需要：`Value<T>`（它是 extras 的**内容**）· `Array*`（顶点数据载体）· `Objects` /
//           `External`（容器与机制）· `IoOptions` / `Window` / `Viewer` / `View` / ui 事件
//           （**运行时与宿主语义，明文"不进 glTF"**，见 `target_format_mapping.md` §16.2）。
//
// 为什么不挂在 `Object` 上（推翻"VSG 那样挂根上"的做法）：
//   ① **glTF 语义不要求**：extras 只对"会被写出的类型"有意义；挂根上会让所有对象
//      （尤其**每个 `Value<T>` 元数据值、每个 `Array<T>` 数据对象**）白付 8B；
//   ② **写路径收紧**：`Object` 上只留**虚只读** `metadata()` ⇒ 通过 `Object*` 只能
//      **读** extras，要**写**必须拿到 `Asset*`（写 extras 本来就该知道对象是什么）；
//   ③ **"忘加成员"这个失败模式**由继承习惯 + 清单测试兜住（比 8B 便宜，见
//      `tests/core/metadata_test.cpp` 的清单用例）。
//   ⚠️ 与 VSG 的有意偏离：VSG 把 `Auxiliary*` 挂在 `Object` 上（无 `Asset` 概念）。
//
// 持有方式：`std::unique_ptr<Metadata>`（宿主**独占**，8B）——
//   - 独占性由**类型系统**保证（`unique_ptr` 不可拷贝、`Metadata` 亦不可拷贝）
//     ⇒ 此前"拷贝构造不得复制容器指针，否则双 unref ⇒ 双释放"这条**危险约束消失**；
//   - 析构自动 ⇒ 各子类零样板；
//   - 惰性：不写元数据就不分配（`get_or_create_metadata()` 首次调用才建）。
//
// ⚠️ 头文件只前置声明 `Metadata`：`unique_ptr<Metadata>` 的析构需要完整类型
//    ⇒ **本类析构必须 out-of-line**（声明在头、`= default` 在 asset.cpp，经典 pimpl 惯例
//     —— 仓库既有先例：`Object::~Object`）。
// ===========================================================================

#include <asg/core/data.h> // `block128`：稳定身份（`uuid_`）的 16 B 载体
#include <asg/core/inherit.h>
#include <asg/core/object.h>

#include <memory>
#include <string>

namespace asg
{

class Metadata;

// ---------------------------------------------------------------------------
// Asset
//
// 需要携带元数据（glTF `extras`）的资产对象基类。派生方式：
//     class ASG_API Node : public Inherit<Asset, Node> { ... };
// `metadata()` 覆写 `Object` 的虚只读访问器；`get_or_create_metadata()` 是**非虚**
// 写路径（要写就得知道具体类型，见上 ②）。
// ---------------------------------------------------------------------------
class ASG_API Asset : public Inherit<Object, Asset>
{
public:
    // ⚠️ 默认构造**必须 out-of-line**（同析构）：头内 `= default` 会让**每个包含本头的
    //    TU** 都实例化 `unique_ptr<Metadata>` 的析构（构造失败时的成员清理路径）⇒ 在那里
    //    `Metadata` 尚不完整 ⇒ 实测 `error C2338: can't delete an incomplete type`
    //    （先例即经典 pimpl 约束；`Object::~Object` 同款）。
    Asset();

    // 拷贝构造：**深拷贝**元数据内容（容器不共享）。经基类 `Object(rhs, copyop)`
    // 登记克隆映射后，取源表快照 → 交 `copyop` 处理值对象（保持图内共享）→ assign。
    Asset(const Asset& rhs, const CopyOp& copyop);

    // 拷贝赋值：整表替换（与拆分前 `Object::operator=` 的元数据语义一致）。
    Asset& operator=(const Asset& rhs);

    // 元数据容器（只读；未创建时为 nullptr ⇒ 落盘端据它判断"要不要写 extras"）。
    const Metadata* metadata() const noexcept override { return metadata_.get(); }

    // 写路径：获取或创建（**惰性**，非虚 —— 见文件头 ②）。
    Metadata* get_or_create_metadata();

    // `metadata() != nullptr` 的可读别名。
    bool has_metadata() const noexcept { return metadata_.get() != nullptr; }

    // --- 稳定身份（D95 §7.1：「`Asset` 成员（16 B，复用现成 `block128`），落盘走 extras」）----
    // 为什么挂在 `Asset` 而非 `Object`：uuid 的用途只有两个 —— ①「**同一资产的多份拷贝映射到
    // 同一个 glTF 实体**」（导出时去重 ⇒ 提案 2 的零成本共享层）、② 跨会话稳定身份。两件事都
    // 只对**会被写出的实体**有意义 ⇒ 与 `Metadata` 同一条判据（见文件头），数据载体不付这 16B。
    // ⚠️ **绝不自动生成**（D95 §7.1）：导出时自动生成 ⇒ 每次产物不同 ⇒ 破坏逐字节对拍；
    //    生成必须由上层显式调用（编辑器 / 导入器）。
    // ⚠️ 落盘形态：2.1 draft **没有 `uid` 字段**（已核七处 schema + 对象模型全文）⇒ 只能进
    //    `extras` 的**保留键**（`_asg_uuid`，base64url 无补齐 = 22 字符）；`Compat`（2.0）档不写。
    bool has_uuid() const noexcept; // 全 0 = 未设置（v7 的版本半字节非 0 ⇒ 不会与真实 uuid 撞车）
    const block128& uuid() const noexcept; // 未设置时返回全 0
    void set_uuid(const block128& id) noexcept;
    // 从 `uuid_text()` 的文本形态还原（读侧用；与写入构成往返）。非法输入 ⇒ false 且**不改动**
    //（fail-closed：宁可没身份，不要错身份）。
    bool set_uuid_text(const std::string& text);
    void clear_uuid() noexcept;   // 置全 0
    void generate_uuid();         // **version 7**（时间有序 + 随机；`thread_local` 生成器）
    std::string uuid_text() const; // base64url 无补齐 = **22 字符**（extras / 日志；`uuid()` 才是本体）

protected:
    // 析构 out-of-line：`unique_ptr<Metadata>` 需要完整类型（见文件头）。
    // 与 `Object` 同约定（protected）：生命周期只能经引用计数归零后的协商删除。
    ~Asset() override;

private:
    std::unique_ptr<Metadata> metadata_;
    // 稳定身份（D95 §7.1）；**全 0 = 未设置**（v7 的版本半字节非 0 ⇒ 全 0 不可能撞车）。
    block128 uuid_{};
};

} // namespace asg
