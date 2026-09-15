// ---------------------------------------------------------------------------
// PLS 消费方模板的最小可运行程序
//
// 作用：验证消费方三关 —— ① 头文件可读（#include <pls/...>）
//                          ② 链接通过（pls.dll 的导入库 / 导出符号）
//                          ③ 运行通过（pls.dll 及其依赖在运行目录就位）
// 只用 core / nodes / io 三个零图形依赖的域，避免把窗口与后端拉进来。
// ---------------------------------------------------------------------------

#include <pls/core/ref_ptr.h>
#include <pls/io/logger.h>
#include <pls/nodes/group.h>

int main()
{
    pls::info("pls consumer template: linked OK");

    // 侵入式引用计数：对象只在堆上建，由 ref_ptr 管理生命周期。
    pls::ref_ptr<pls::Group> root(new pls::Group());

    // 子节点用 ref_ptr<Node> 承载（避免依赖 ref_ptr 的派生类转换构造）。
    pls::ref_ptr<pls::Node> child(new pls::Group());
    root->add_child(child);

    pls::info("root children = {}", root->children().size());
    return 0;
}
