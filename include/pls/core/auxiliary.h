#pragma once

#include <atomic>
#include <cstddef>
#include <map>
#include <mutex>
#include <string>

#include <pls/core/object.h>
#include <pls/core/ref_ptr.h>
#include <pls/export.h>

namespace pls
{

// ---------------------------------------------------------------------------
// Auxiliary
//
// Object 的附加数据容器，参考 vsg::Auxiliary 设计：宿主 Object 的"侧面扩展"，
// 承担两件事：
//   1. 元数据容器：user_objects_ 以 key 存放任意 ref_ptr<Object> 附加数据
//      （图元信息、调试标注等），避免宿主对象体内塞满可选字段。
//   2. 观察者断链钩子：宿主引用计数归零时（见 object.cpp _attempt_delete）
//      先经 signal_connected_object_to_be_deleted() 协商，观察者（observer_ptr
//      依赖此机制获知宿主销毁）可据此清理失效引用。
//
// 自身使用独立的侵入式引用计数（ref/unref），由宿主 Object 持有初始引用；
// 与 Object 同样允许 `delete this`（引用计数归零时）。
// ---------------------------------------------------------------------------
class PLS_API Auxiliary
{
public:
    // 附加数据访问的互斥锁（并发读写元数据、观察者协商时使用）。
    std::mutex& mutex() const { return mutex_; }

    // 关联的宿主对象。宿主销毁协商通过后置为 nullptr（观察者可凭此失效）。
    Object* connected_object() { return connected_object_; }
    const Object* connected_object() const { return connected_object_; }

    // 对象占用字节数（内存统计用）。
    virtual std::size_t size_of() const { return sizeof(Auxiliary); }

    // --- 侵入式引用计数（同 Object 风格：relaxed 递增 / acq_rel 递减）---
    void ref() const;
    void unref() const;
    void unref_nodelete() const noexcept;
    std::size_t reference_count() const noexcept { return ref_count_.load(std::memory_order_relaxed); }

    // 按 key 字典序比较附加数据，三态语义（-1/0/1）。
    // 值比较暂退化为指针值比较，后续可升级为调用 Object::compare 递归比较。
    virtual int compare(const Auxiliary& rhs) const;

    // --- 元数据容器访问 ---
    void set_object(const std::string& key, const ref_ptr<Object>& object);
    Object* object(const std::string& key);
    const Object* object(const std::string& key) const;
    ref_ptr<Object> ref_object(const std::string& key);
    ref_ptr<const Object> ref_object(const std::string& key) const;
    void remove_object(const std::string& key);
    void clear() noexcept;

protected:
    // 仅允许宿主 Object 创建（friend class Object）。
    explicit Auxiliary(Object* object);
    virtual ~Auxiliary();

    // 宿主引用计数归零时由 Object::_attempt_delete 调用：若竞态下宿主引用
    // 被重新拉起（reference_count() > 0）则返回 false 放弃删除，否则断开
    // 宿主关联并返回 true 允许删除。
    bool signal_connected_object_to_be_deleted();
    // 断开宿主关联（供观察者清除失效引用）。
    void reset_connected_object();

    friend class Object;

private:
    mutable std::atomic<std::size_t> ref_count_{0};
    mutable std::mutex mutex_;
    Object* connected_object_;
    std::map<std::string, ref_ptr<Object>> user_objects_;
};

} // namespace pls
