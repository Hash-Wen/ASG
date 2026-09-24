// ---------------------------------------------------------------------------
// asg 消费方模板的最小可运行程序
//
// 作用：验证消费方三关 —— ① 头文件可读（#include <asg/...>）
//                          ② 链接通过（asg.dll 的导入库 / 导出符号）
//                          ③ 运行通过（asg.dll 及其依赖在运行目录就位）
// 只用 core / nodes / io 三个零图形依赖的域，避免把窗口与后端拉进来。
// ---------------------------------------------------------------------------

#include <asg/core/ref_ptr.h>
#include <asg/io/logger.h>
#include <asg/nodes/group.h>

int main()
{
    asg::info("asg consumer template: linked OK");

    // 侵入式引用计数：对象只在堆上建，由 ref_ptr 管理生命周期。
    asg::ref_ptr<asg::Group> root(new asg::Group());

    // 子节点用 ref_ptr<Node> 承载（避免依赖 ref_ptr 的派生类转换构造）。
    asg::ref_ptr<asg::Node> child(new asg::Group());
    root->add_child(child);

    asg::info("root children = {}", root->children().size());
    return 0;
}
