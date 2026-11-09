#include <asg/io/object_factory.h>

#include <asg/core/array.h>
#include <asg/core/external.h>
#include <asg/core/objects.h>
#include <asg/core/value.h>
#include <asg/nodes/geometry.h>
#include <asg/nodes/group.h>
#include <asg/nodes/instancing_node.h>
#include <asg/nodes/matrix_transform.h>
#include <asg/nodes/morph.h>
#include <asg/nodes/lod.h>
#include <asg/nodes/mesh.h>
#include <asg/nodes/paged_lod.h>
#include <asg/nodes/shape.h>

namespace asg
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
    // round-trip 的基础）；io 内部类（IoOptions）由消费方按需注册（测试自足
    // 注册，见 test_main.cpp register_io_round_trip_types）。
    // key 统一由 type_name<T>() 生成（如 "Group"），与序列化端写出的类名一致。
    //
    // "nullptr" 占位与 VSG 原版一致：为将来「序列化中可选空引用」场景预留。
    add("nullptr", []() { return ref_ptr<Object>(); });
    add<Object>();
    add<Group>();
    add<Geometry>();
    add<Mesh>();
    add<External>();
    add<Objects>();
    add<Vec3Array>();
    // `Vec4Array`（逐实例 `ROTATION`）与 `Vec3Array` 同属"公共数据面"：v6 `V6.5` 步 2 的
    // `InstancingNode` 要序列化它 ⇒ 默认注册（否则消费方每次都要自己注册）。
    add<Vec4Array>();
    // 变换 / 实例化节点（v6 `V6.5` 步 2 补齐）：**公共节点类型**必须能按类名从流里重建，
    // 否则「写出→读回」在遇到变换/实例节点时直接失败（注释 23 行所称"阶段 9 补公共节点类型"
    // 只补了 Group/Geometry，`MatrixTransform` 一直是个洞）。
    add<MatrixTransform>();
    add<InstancingNode>();
    // v7 `V7.5`：morph 数据（`Geometry::morph`）也要能按类名从流里重建（否则
    // ascii/binary round-trip 遇到 morph 直接失败）。
    add<MorphData>();
    // v8 B.3：分页 LOD（PagedLOD 派生自 LOD）也要能按类名从流里重建。
    add<LOD>();
    add<PagedLOD>();
    // 形状参数（2026-10-31 mesh_design：Shape 拆成 Asset 纯参数 ⇒ 参与 io round-trip，
    // 必须按类名重建，否则 Geometry::shape 读回失败）。
    add<BoxShape>();
    add<SphereShape>();
    add<CapsuleShape>();
    add<CylinderShape>();
    add<PlaneShape>();

    // 元数据值域（D92 / M4）：**值域全集**（`Value` 家族）。与 `Vec3Array` 同理属
    // "公共数据面" ⇒ 默认注册，避免每个消费方各自注册 19 个值类型（那是陷阱不是自由）。
    // 值域是**闭集**（`ValueKindTraits` 决定），故可一次注册全。
    // ⚠️ D93：`Metadata` **自身不再注册** —— 它已不是 `Object`（宿主独占的普通部件，
    //    由 `Asset` 用 `unique_ptr` 持有），故不进对象图、不经工厂创建。
    add<StringValue>();
    add<BoolValue>();
    add<ByteValue>();
    add<UByteValue>();
    add<ShortValue>();
    add<UShortValue>();
    add<IntValue>();
    add<UIntValue>();
    add<Int64Value>();
    add<UInt64Value>();
    add<FloatValue>();
    add<DoubleValue>();
    add<QuatValue>();
    add<Vec2Value>();
    add<Vec3Value>();
    add<Vec4Value>();
    add<Mat4Value>();
    add<Block64Value>();
    add<Block128Value>();
}

void ObjectFactory::add(const std::string& class_name, CreateFunction function)
{
    // 防 mangled key（旧档 P0 候选，2026-09-04 实施）：GCC/Clang 下
    // __cxa_demangle 失败时 type_name<T>() 会回退返回 mangled 名（Itanium
    // ABI 以 "_Z" 开头，如 "_ZN3asg5GroupE"；MSVC mangled 以 "?" 开头）。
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

    // 序列化写端写出 class_name() 完整名（如 "asg::IoOptions"，见 Object::class_name），
    // 而注册 key 是 type_name<T>() 去前缀名（"IoOptions"）——未命中时剥离 "asg::" 前缀
    // 再查一次（阶段 8 格式实现引入的兼容查找，见 08_io_mapping.md）。
    if (class_name.compare(0, 5, "asg::") == 0)
    {
        if (auto it = create_map_.find(class_name.substr(5)); it != create_map_.end())
        {
            return it->second();
        }
    }

    warn("ObjectFactory::create: unknown type '{}'", class_name);
    return {};
}

} // namespace asg
