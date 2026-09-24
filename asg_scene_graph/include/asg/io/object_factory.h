#pragma once

// ---------------------------------------------------------------------------
// ObjectFactory：按类名字符串创建 Object 派生对象的注册表 + 工厂。
//
// 注册表方案（映射文档 08_io_mapping.md 阶段 4 / 决策 D-2）：
//   **显式集中注册**（VSG 1.1.16 实际做法）。VSG 旧版
//   RegisterWithObjectFactoryProxy 的隐式静态注册已弃用——头文件保留但
//   全库零使用点。隐式机制依赖静态初始化顺序，且链接器 /OPT:REF 可能
//   裁剪未引用的翻译单元，跨 DLL 场景不稳。显式注册是普通函数调用，
//   无初始化顺序与裁剪问题：未来 asg_data_bridge 独立 DLL 注册新类型时，
//   在其初始化路径直接 instance()->add<T>() 即可。
//
// 与 VSG 原版的关键差异：
//   - 注册表 key 用 asg::type_name<T>()——去除 "asg::" 前缀的可读名
//     （"Group"/"Object"），VSG 是完整 "vsg::Group"。序列化端与注册端
//     用同一 type_name 生成类名，round-trip 天然一致。
//   - create() 未命中返回空 ref_ptr 并输出 warn（VSG 同款，不抛异常，
//     与 PLS 禁用异常策略一致）；调用方用 Object::cast<T>() 显式转型。
// ---------------------------------------------------------------------------

#include <asg/core/object.h>
#include <asg/core/ref_ptr.h>
#include <asg/core/type_name.h>
#include <asg/io/logger.h>

#include <functional>
#include <map>
#include <string>
#include <utility>

namespace asg
{

// 工厂函数类型：无参创建 Object 派生对象（注册时按 T::create() 封装）。
using CreateFunction = std::function<ref_ptr<Object>()>;

// 类型名 → 工厂函数 注册表（类型名见 type_name<T>()，如 "Group"）。
using CreateMap = std::map<std::string, CreateFunction>;

// 按类名创建对象的注册表 + 工厂单例。
class ASG_API ObjectFactory : public Object
{
public:
    // 全局单例：函数内 static（C++11 起首次调用线程安全初始化），与
    // Logger::instance() 同款。构造函数集中注册库内置类型（见 .cpp）。
    static ref_ptr<ObjectFactory>& instance();

    // 注册类型 T：key 为 type_name<T>()，工厂为 T::create()。
    // 要求 T 继承 Object 且存在静态 create()（Inherit 派生类天然满足）。
    template<typename T>
    void add()
    {
        add(type_name<T>(), []() -> ref_ptr<Object> { return T::create(); });
    }

    // 显式 key + 工厂注册：供扩展方（如未来 asg_data_bridge）注册自定义类型。
    void add(const std::string& class_name, CreateFunction function);

    // 按类名创建对象；未注册返回空 ref_ptr 并输出 warn（不抛异常）。
    ref_ptr<Object> create(const std::string& class_name);

    // 注册表只读访问（调试/测试用）。
    const CreateMap& create_map() const { return create_map_; }

    // 清空注册表（测试隔离用）。
    void clear() { create_map_.clear(); }

protected:
    // 受控构造：仅 instance() 内可创建（裸 new 为侵入式体系受控构造点）。
    ObjectFactory();

    // 注册表：key 为类型名（type_name<T>()），value 为无参工厂闭包。
    CreateMap create_map_;
};

} // namespace asg
