#pragma once

// ---------------------------------------------------------------------------
// Settings —— 配置机制本体（`decisions.md` **D106**；设计页
// `docs/planning/config_options.md`）
//
// 三层结构：
//   `Configuration`（原始输入：CLI / JSON / env，**不认识业务块**）
//     → **`Settings`（本类：可派生上下文，零业务字段）**
//     → 对象（被配置者，统一三入口 `apply_options` / `update_options` / `capture_options`）
//
// 关键性质：
//   - **零业务字段**：本类不知道任何具体配置项。各功能声明自己的**配置块**
//     （纯值类型 struct + `k_options_name` + 成员 `read`/`write`），登记于
//     `config/block_names.h` 的集中名字表；
//   - **链式继承**：`find_block_text` 由近及远（本层 → 父层 → …）⇒
//     "**优先级 = 链的深度**"：`默认 → env → 文件 → CLI` 各挂一层，
//     「配置文件 > 环境变量 > 默认值」**零判定代码**；
//   - **`derive()` 派生一层**（`parent = this`）：覆盖只写子层，**绝不污染父层**；
//   - **不引入任何基类**（配置块侧）：块是纯值类型，本机制不要求它继承任何东西
//     （用户明确否掉"胖基类"形态）。
//
// 存储（设计页 §3.3 `X3` 候选 a）：容器只存"**每段的 JSON 文本**" ⇒ 零类型擦除 /
// 零 RTTI / 块保值类型身份；`set<T>` / `find<T>` 的模板接口**不暴露存储形态** ⇒
// 随时可后切（`std::any` / 自研槽），故本项不是结构性拍板。
//
// 落地进度：`C1` = 链 + 文本层 + 名字表 + 编译期把关；**`C2` = JSON 后端（`io` 域的
// `JsonOutput` / `JsonInput`，与 ascii / binary 并列）+ 类型化接口 `set<T>` / `find<T>`**
// （块经 `HasReadWrite` 自动分发 ⇒ 零新抽象、零继承）。
//
// ⚠️ **`find<T>` 是"逐键合并"而非"整段取最近层"**（`C2` 的一处语义细化）：
//    链上各层的段**浅合并**（近层覆盖远层的**同名键**），再按块内默认值补缺。
//    若按整段取最近层，"文件层设 A、CLI 层设 B"会**互相丢掉对方未提及的键** ——
//    那不是"继续继承之前的配置"（用户原话），与"优先级 = 链的深度"也不自洽。
// ---------------------------------------------------------------------------

#include <asg/config/block_names.h>
#include <asg/core/object.h>
#include <asg/core/ref_ptr.h>
#include <asg/io/json_input.h>
#include <asg/io/json_output.h>
#include <asg/io/logger.h>

#include <algorithm>
#include <cstddef>
#include <functional>
#include <map>
#include <optional>
#include <string>
#include <string_view>
#include <typeinfo>
#include <utility>
#include <vector>

namespace asg
{

// ---------------------------------------------------------------------------
// Settings：可派生配置上下文（**零业务字段**）。
//
// 生命周期：经 `create()` / `derive()` 构造，由 `ref_ptr` 管理（侵入式引用计数）。
// 父子方向**单向**：子层持父层引用（`ref_ptr<const Settings>`），**父层绝不反持子层**
// ⇒ 链不会成环，也不会因派生而延长父层寿命之外的东西。
// ---------------------------------------------------------------------------
class ASG_API Settings : public Object
{
public:
    // 受控构造点（裸 new 仅允许出现在 `ref_ptr` 构造点，与 `Object::create` 同款）。
    // `parent` 为空 ⇒ 本层即链根（= "默认层"）。
    static ref_ptr<Settings> create(ref_ptr<const Settings> parent = {});

    Settings() = default;
    explicit Settings(ref_ptr<const Settings> parent);

    const char* class_name() const noexcept override;
    const std::type_info& type_info() const noexcept override { return typeid(Settings); }
    bool is_compatible(const std::type_info& type) const noexcept override { return typeid(Settings) == type; }
    std::size_t sizeof_object() const noexcept override { return sizeof(Settings); }

    // --- 链 ------------------------------------------------------------------
    // 派生一层：新层的 `parent = this`。
    // ⚠️ **不复制本层的块** —— 派生后新层"读到"的父层值经 `find` 上溯取得，
    //    显式覆盖只落在新层 ⇒ 天然满足"覆盖而不污染父层"（判据 3）。
    [[nodiscard]] ref_ptr<Settings> derive() const;

    // 父层（链根为 nullptr）。
    [[nodiscard]] ref_ptr<const Settings> parent() const noexcept { return parent_; }

    // --- 文本层：机制的最小存储（每段一段 JSON 文本）---------------------------
    // 写本层：同名再写即覆盖**本层**值（父层不受影响）。
    void set_block_text(std::string_view name, std::string text);

    // 读：**本层 → 父层 → …**（这就是"继承"）；整条链都没有 ⇒ `std::nullopt`。
    [[nodiscard]] std::optional<std::string> find_block_text(std::string_view name) const;

    // 仅本层是否有该段（不查父层）——"覆盖语义"与"继承语义"的判别点。
    [[nodiscard]] bool has_block(std::string_view name) const noexcept;

    // 仅清掉**本层**该段（父层不动）；清掉后 `find` 会重新看到父层的值。
    void clear_block(std::string_view name);

    // 本层已设段数（不含父层）。
    [[nodiscard]] std::size_t block_count() const noexcept { return blocks_.size(); }

    // 段名是否为**已登记**的合法块名（`config/block_names.h` 的集中名字表）。
    // 这是判据 4（fail-closed）"未知段名"的现成判别依据：不在表里 ⇒ 导入时须 warn + 不生效。
    [[nodiscard]] static bool is_block_name_known(std::string_view name) noexcept;

    // --- 类型化接口（`C2`；块由 `SettingBlock` 约束，编解码走 JSON 后端）--------
    // 写入本层：**整段替换**本层的该段（`T::k_options_name` = 段名）。父层不受影响。
    template<SettingBlock T>
    void set(const T& block)
    {
        JsonOutput out;
        block.write(out);
        set_block_text(T::k_options_name, out.text());
    }

    // 读取：**逐键合并**整条链（根 → 本层，近层覆盖远层的同名键）后反序列化。
    //   - 整条链都没有该段 ⇒ `std::nullopt`（**不静默回落到默认值** —— 判据 3 的元断言）；
    //   - 某键在任何层都没出现 ⇒ 保持 `T` 的成员默认值（值约定 §4.2 第 3 条）；
    //   - 段里出现**块不认识的键** ⇒ `warn`（判据 4 第三支，见下方注释）。
    template<SettingBlock T>
    [[nodiscard]] std::optional<T> find() const
    {
        // 本层 → 根的收集（只收"显式设过"的层）。
        std::vector<std::string> texts;
        for (const Settings* layer = this; layer != nullptr; layer = layer->parent_.get())
        {
            if (auto it = layer->blocks_.find(T::k_options_name); it != layer->blocks_.end())
            {
                texts.push_back(it->second);
            }
        }
        if (texts.empty())
        {
            return std::nullopt;
        }

        std::reverse(texts.begin(), texts.end()); // JsonInput 约定 = 根 → 本层
        T block{};
        JsonInput input{std::move(texts)};
        block.read(input);

        // 判据 4（fail-closed）第三支：**段内键未知** ⇒ `warn`（该键不生效）。细则 §9.3-C7 的
        // "尚未自动 warn" 在此收口 —— 本行也是 `JsonInput::unconsumed_keys()` 的**唯一消费者**。
        // ⚠️ 牙齿在这里：值约定是"键缺失 = 保持块内默认值"⇒ `{"sampl_count":4}` 这种**拼错**
        //    与"根本没写这个键"在运行时**长得一模一样**（都是默认值）；而"零扰动"又让一切都
        //    看起来正常 ⇒ 没有这条告警，拼错的键会**静默**失效（正是"不静默"要防的那件事）。
        // ⚠️ 显式 `null` 不算未知键（`JsonInput` 已把它记入已认领集合并单独 warn，见那边注释）。
        for (const std::string& key : input.unconsumed_keys())
        {
            warn("[config] 段 [{}] 里的键 [{}] 未被块识别 ⇒ 忽略（该键不生效）", T::k_options_name, key);
        }
        return block;
    }

private:
    ref_ptr<const Settings> parent_;

    // 段名 → 该段的 JSON 文本（**唯一存储**；块类型信息不在此，靠 `k_options_name` 复现）。
    // `std::less<>` = 透明比较器 ⇒ `string_view` 可直接查找（零临时 `std::string`）。
    std::map<std::string, std::string, std::less<>> blocks_;

protected:
    ~Settings() override;
};

} // namespace asg
