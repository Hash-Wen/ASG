#include <pls/io/object_factory.h>

#include <pls/core/array.h>
#include <pls/core/external.h>
#include <pls/core/mipmap_layout.h>
#include <pls/core/objects.h>
#include <pls/nodes/geometry.h>
#include <pls/nodes/group.h>

namespace pls
{

ref_ptr<ObjectFactory>& ObjectFactory::instance()
{
    // 函数内 static：C++11 起首次调用线程安全初始化，无需显式同步。
    static ref_ptr<ObjectFactory> object_factory(new ObjectFactory);
    return object_factory;
}

ObjectFactory::ObjectFactory()
{
    // 显式集中注册库内置可序列化类型。阶段 4 先注册 Object 冒烟验证链路，
    // 阶段 9 补公共节点类型（Group/Geometry）与数据数组（Vec3Array，树级
    // round-trip 的基础）；io 内部类（Options）由消费方按需注册（测试自足
    // 注册，见 test_main.cpp register_io_round_trip_types）。
    // key 统一由 type_name<T>() 生成（如 "Group"），与序列化端写出的类名一致。
    //
    // "nullptr" 占位与 VSG 原版一致：为将来「序列化中可选空引用」场景预留。
    add("nullptr", []() { return ref_ptr<Object>(); });
    add<Object>();
    add<Group>();
    add<Geometry>();
    add<External>();
    add<MipmapLayout>();
    add<Objects>();
    add<Vec3Array>();
}

void ObjectFactory::add(const std::string& class_name, CreateFunction function)
{
    // 防 mangled key（旧档 P0 候选，2026-09-04 实施）：GCC/Clang 下
    // __cxa_demangle 失败时 type_name<T>() 会回退返回 mangled 名（Itanium
    // ABI 以 "_Z" 开头，如 "_ZN3pls5GroupE"；MSVC mangled 以 "?" 开头）。
    // mangled key 会使同类型在各平台的注册 key 不一致，破坏跨平台序列化
    // round-trip，故在此统一入口拒绝（宁可 create 未命中 warn，也不污染注册表）。
    const bool is_mangled =
        class_name.rfind("_Z", 0) == 0 || (!class_name.empty() && class_name.front() == '?');
    if (is_mangled)
    {
        error("ObjectFactory::add: mangled class_name '{}' rejected (type_name demangle failed?)",
              class_name);
        return;
    }
    create_map_[class_name] = std::move(function);
}

ref_ptr<Object> ObjectFactory::create(const std::string& class_name)
{
    if (auto it = create_map_.find(class_name); it != create_map_.end())
    {
        return it->second();
    }

    // 序列化写端写出 class_name() 完整名（如 "pls::Options"，见 Object::class_name），
    // 而注册 key 是 type_name<T>() 去前缀名（"Options"）——未命中时剥离 "pls::" 前缀
    // 再查一次（阶段 8 格式实现引入的兼容查找，见 08_io_mapping.md）。
    if (class_name.compare(0, 5, "pls::") == 0)
    {
        if (auto it = create_map_.find(class_name.substr(5)); it != create_map_.end())
        {
            return it->second();
        }
    }

    warn("ObjectFactory::create: unknown type '{}'", class_name);
    return {};
}

} // namespace pls
