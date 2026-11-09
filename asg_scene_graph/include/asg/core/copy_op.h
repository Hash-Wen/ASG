#pragma once

#include <map>
#include <utility>

#include <asg/core/object.h>
#include <asg/core/ref_ptr.h>

#include <asg/export.h>

namespace asg
{

// ---------------------------------------------------------------------------
// Duplicate
//
// 克隆映射表，参考 vsg::Duplicate 设计：记录「原对象 -> 克隆对象」的对应关系，
// 使整棵对象图（场景图、元数据等）在复制时共享同一份克隆，避免同源对象被
// 复制成多份。使用方式：
//     dup->insert(object);                   // 预登记空条目：该对象需要克隆
//     auto copy = copyop(object);            // 命中空条目 -> 触发 clone() 并登记
//     auto itr = dup->find(object);          // 查询映射
//     dup->clear(); / dup->reset();          // 清空 / 释放全部克隆引用
//
// 映射表作为公共数据成员直接暴露（与 VSG 生态一致），仅做命名整改
// （duplicates -> duplicates_）。
// ---------------------------------------------------------------------------
class ASG_API Duplicate : public Object
{
public:
    using DuplicateMap = std::map<const Object*, ref_ptr<Object>>;
    using iterator = DuplicateMap::iterator;
    using key_type = DuplicateMap::key_type;
    using mapped_type = DuplicateMap::mapped_type;

    Duplicate() = default;
    ~Duplicate() override = default;

    // 克隆映射表：原对象指针 -> 克隆对象（公共数据成员，与 VSG 生态一致）。
    DuplicateMap duplicates_;

    // 查找原对象对应的克隆条目。
    iterator find(const Object* object) noexcept { return duplicates_.find(object); }
    iterator begin() noexcept { return duplicates_.begin(); }
    iterator end() noexcept { return duplicates_.end(); }

    std::size_t size() const noexcept { return duplicates_.size(); }

    // 下标访问：原对象不在表中时插入空条目（配合 clone 时登记结果）。
    mapped_type& operator[](const Object* object) { return duplicates_[object]; }

    bool contains(const Object* object) const noexcept { return duplicates_.count(object) != 0; }

    // 登记映射：原对象 -> 克隆对象（second 缺省时插入空条目）。
    void insert(const Object* first, ref_ptr<Object> second = {}) { duplicates_[first] = second; }

    // 清空全部条目（不释放条目内对象的引用计数，仅释放容器内存）。
    void clear() noexcept { duplicates_.clear(); }

    // 释放全部克隆对象的引用（unref），与 clear 搭配完成完整清理。
    void reset() noexcept
    {
        for (auto& itr : duplicates_)
        {
            itr.second.reset();
        }
    }

    const char* class_name() const noexcept override { return "asg::Duplicate"; }
};

// ---------------------------------------------------------------------------
// CopyOp
//
// 克隆操作参数，参考 vsg::CopyOp 设计。默认是"不克隆"（duplicate_ 为空），
// 使用方显式创建 Duplicate 映射表并赋值后，clone() 才会真正复制对象：
//     CopyOp copyop;
//     copyop.duplicate_ = ref_ptr<Duplicate>(new Duplicate); // Duplicate 非 Inherit ⇒ 无 create
//     auto copy = original->clone(copyop);
//
// operator() 为克隆动作本身：对 ref_ptr<T> 返回克隆（或原对象），对容器
// （vector<ref_ptr<T>> 等）逐元素克隆。对象图内共享引用经 Duplicate 表登记，
// 保证同源对象只克隆一次。
// ---------------------------------------------------------------------------
class CopyOp
{
public:
    CopyOp() = default;
    ~CopyOp() = default;

    // 克隆映射表（公共数据成员，与 VSG 生态一致）。为空时 operator() 直接
    // 返回原对象、clone() 返回自身，即"浅拷贝"语义。
    ref_ptr<Duplicate> duplicate_;

    // 克隆单个对象：查映射表，命中空条目时调用 clone() 创建并填充登记；
    // 表内无条目时返回原指针（浅拷贝，需用 insert/operator[] 预登记才会克隆）。
    template<class T>
    ref_ptr<T> operator()(ref_ptr<T> ptr) const;

    // 克隆容器（vector<ref_ptr<T>> 等）：逐元素克隆，保持容器类型与顺序。
    template<class C>
    C operator()(const C& src) const;

    // 是否持有克隆映射表（非空时执行真正的克隆）。
    explicit operator bool() const noexcept { return duplicate_ != nullptr; }
};

template<class T>
ref_ptr<T> CopyOp::operator()(ref_ptr<T> ptr) const
{
    if (ptr && duplicate_)
    {
        if (auto itr = duplicate_->find(ptr.get()); itr != duplicate_->end())
        {
            // 空条目：尚未克隆过，调用对象的 clone 生成并登记
            if (!itr->second)
            {
                itr->second = ptr->clone(*this);
            }
            if (itr->second)
            {
                return itr->second.template cast<T>();
            }
        }
    }
    return ptr;
}

template<class C>
C CopyOp::operator()(const C& src) const
{
    if (!duplicate_)
    {
        return src;
    }
    C dest;
    dest.reserve(src.size());
    for (const auto& ptr : src)
    {
        dest.push_back(operator()(ptr));
    }
    return dest;
}

// 自由克隆函数：克隆 const 引用并向下转型为 T（参考 vsg::clone）。
// 返回空 ref_ptr<T> 表示克隆失败（如类型不兼容）。
template<class T>
ref_ptr<T> clone(ref_ptr<const T> object)
{
    if (!object)
    {
        return ref_ptr<T>{};
    }
    auto new_object = object->clone();
    return new_object.template cast<T>();
}

} // namespace asg
