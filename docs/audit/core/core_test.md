# core 测试盘点（族审计产出）

- **测试工程**：Catch2 v3，`tests/core/` 按被测文件分 `*_test.cpp`（tag/命名规范见 `tests/README.md`）；`ctest -R pls_core` 跑 core 组。
- **现状**：族审计补测已铺开，当前 41 用例 / 453 断言（pls_core 组全绿）；族 5/6 全覆盖，族 2/3/4/7 主要缺口已补，仅剩少量需特殊环境的面（并发、外链文件）。
- **盘点更新规则**：族审计时对照被测文件逐面核对覆盖，缺失面标注于下方「差距」并同步 todo（P1 测试补齐通常不阻塞功能）。

## 现有用例（tests/core/）

| 测试文件 | 用例 | tag | 断言 | 覆盖面 |
|---|---|---|---|---|
| value_test.cpp | core/value.h Value 元数据往返 | [core][value][metadata] | ~10 | set_value/get_value 往返、键缺/类型错 false、const char*、object(key) 转型 |
| array3d_test.cpp | core/array3d.h 3D 访问/拷贝/比较 | [core][array3d][data][compare] | ~14 | 构造/3D 访问/填充/拷贝/clone/compare |
| external_test.cpp | core/external.h 容器基本行为 | [core][external] | ~8 | 三种构造/add/entries/RTTI/traverse |
| memory_slots_test.cpp | core/memory_slots.h 槽位合并与不变量 | [core][memory_slots] | ~34 | 对齐切分/空隙/合并/非法归还/CheckActions |
| objects_test.cpp | core/objects.h Object 集合容器 | [core][objects] | ~10 | 预分配/add_child/traverse 计数/RTTI |
| rtti_test.cpp | core/inherit.h RTTI 三件套（G-1 修复配套，2026-09-03 新） | [core][rtti][inherit] | 20 | type_info/is_compatible/sizeof_object：单层 Inherit + Group→Node 多层链 + Data 家族不受影响 |
| ~~mipmap_layout_test.cpp~~ | ~~core/mipmap_layout.h read/write~~（P1-1 补全配套，2026-09-04 新）| — | ~~10~~ | **已删除（2026-09-18，D92：`MipmapLayout` 连类型一起删，零消费者）**；原覆盖 = ascii 流式 round-trip（mipmap_count + 逐级 x/y/z）+ class_name 写盘与 ObjectFactory 读回 |
| visitor_test.cpp | core/visitor.h + const_visitor.h 降级转调链（P1-V 配套，2026-09-04 新） | [core][visitor][dispatch] | 28 | Node 域链（覆写 Node& 收 Group/Geometry/Camera/View、精确优先不重复）、LookAt→ViewMatrix、Data 兜底（Value accept → apply(Data&) → Object&）、ui 事件域 12 类型→apply(WindowEvent&)、ConstVisitor 对称 |
| ref_ptr_test.cpp | core/ref_ptr.h 赋值/reset/转移语义（P1-3 配套，2026-09-04 新） | [core][ref_ptr][reference_count] | 20 | operator=(T*) 持有+1/换绑释放/=nullptr 清空、同址 guard（自赋值与 upcast 二次赋值计数不变）、无参 reset()、move 转移计数守恒 |
| type_name_test.cpp | core/type_name.h 类型名归一（族 6 补测，2026-09-04 新） | [core][type_name] | 13 | 内置名（无空格原生名保留 + cstdint 别名回写）、pls 去前缀、嵌套模板 `> >` 归一；**顺带修复 signed/unsigned char 替换顺序 bug（曾输出 unint8_t）** |
| status_test.cpp | core/status.h（族 7 回补，2026-09-04 新） | [core][status] | 77 | 默认成功态/OK 常量、17 错误静态工厂+码值、相等语义（同码同域忽略消息）、核心域 category 单例、自定义 StatusCategory 域（name/message/status 工厂/跨域不等） |
| result_test.cpp | core/result.h（族 7 回补，2026-09-04 新） | [core][result] | 24 | Result\<T\> 状态机（optional 有值=成功）/ok/error 工厂/value·*·->·value_or、不可默认构造与 move-only T、Result\<void\> 成功/失败 |
| contains_test.cpp | core/contains.h（族 6 补测，2026-09-04 新） | [core][contains] | 9 | set/vector/参数包三重载的命中与未命中 |
| mask_test.cpp | core/mask.h（族 6 补测，2026-09-04 新） | [core][mask] | 7 | Mask=uint64_t、mask_off/mask_all、互补/吸收律、置位清位 |
| compare_test.cpp | core/compare.h（族 6 补测，2026-09-04 新） | [core][compare] | 22 | compare_value（float epsilon 容差/整数精确/vector 逐元素）、compare_pointer（同址/双空/异址等值）、compare_objects（Object 裸指针与 ref_ptr 转发） |
| visit_test.cpp | core/visit.h（族 5 补测，2026-09-04 新） | [core][visit][dispatch] | 12 | 构造新 visitor 五重载（区间/单对象 ref_ptr/裸指针/常量与非常量容器）+ 复用 visitor 五重载（&返回==&传入、跨调用累加）+ 空指针/空容器安全路径 |
| observer_ptr_test.cpp | core/observer_ptr.h（族 2 补测，2026-09-04 新） | [core][observer_ptr][reference_count] | 21 | 弱引用不计数、valid/bool、与 ref_ptr/裸指针比较、转强引用临时 +1、宿主销毁后断链失效（valid=false / 转强返回空 ref_ptr / reset 与空观察者等价） |
| copy_op_test.cpp | core/copy_op.h（族 2 补测，2026-09-04 新） | [core][copy_op][reference_count] | 15 | 无映射表浅拷贝（operator() 返回原对象）、Duplicate 表 insert/find/contains/operator[]/clear/reset、图共享克隆（登记克隆集后同源子节点只克隆一份且两处共享同一克隆） |
| inherit_test.cpp | core/inherit.h（族 5 补测，2026-09-04 新） | [core][inherit][dispatch] | 12 | 自定义 Inherit 派生：create 变参透传（默认/带参）、RTTI 三件套以 Derived 为准且沿 Base 兼容、accept(Visitor&/ConstVisitor&) 双重派发入口（未注册类型的祖先兜底路径） |
| array_test.cpp | core/array.h Array\<T\> 一维（族 3 补测，2026-09-04 新） | [core][array][data][compare] | 13 | initializer_list 构造与元数据、operator[]/at、范围迭代、拷贝/clone 一致、compare 逐元素差异 |
| array2d_test.cpp | core/array2d.h Array2D\<T\> 二维（族 3 补测，2026-09-04 新） | [core][array2d][data][compare] | 18 | 宽高构造与元数据、行主序 index、set/operator()/at（2D 与线性）、范围迭代、拷贝/clone 一致、compare 差异（测试显式清零避免未初始化读取） |
| scratch_memory_test.cpp | core/scratch_memory.h（族 4 补测，2026-09-04 新） | [core][scratch_memory][memory] | 13 | num==0→nullptr、基本分配可写、release 复位 buffer 起点复用、跨块链式增长、按 sizeof(void*) 对齐 |
| allocator_test.cpp | core/allocator.h + intrusive_allocator.h（族 4 补测，2026-09-04 新） | [core][allocator][memory] | 17 | IntrusiveAllocator 块分配基本路径/validate/report、超大分配退回对齐 new、进程级单例与自由 allocate/deallocate、affinity 适配器供 std::vector 分池 |
| data_test.cpp | core/data.h（族 3 收尾补测，2026-09-04 新） | [core][data][compare] | 17 | Properties 三态 compare 与 operator= 整表复制、stride 保留语义（rhs.stride==0 不覆盖目标）、Data 便捷访问器（stride 回退/contiguous/dynamic 随 data_variance） |
| objects_round_trip_test.cpp | core/objects.h + nodes/group.h 序列化（族 7 收尾，2026-09-04 新） | [core][objects][serialize][round_trip] | 9 | Objects 容器经 ObjectFactory ascii 流式 round-trip：子对象类型/计数、Group 递归子图（含 Geometry 叶子）完整恢复 |

共 41 用例 / 453 断言（pls_core 组全绿）。

## 差距（按族待补）

| 族 | 未覆盖面（候选） | 状态 |
|---|---|---|
| 2 Object 族 | 族 2 审计后确认**仍无测试**。建议增补：ref/unref 计数语义与并发、compare 三态/type_index 全序、clone + Duplicate 图共享（同源对象克隆唯一）、Auxiliary 元数据锁并发、observer_ptr 宿主销毁后转空 ref_ptr | **部分 ✅（2026-09-04）**：`observer_ptr_test.cpp`（弱引用/断链失效）与 `copy_op_test.cpp`（浅拷贝/表操作/图共享克隆唯一）已覆盖；ref_ptr 计数见 `ref_ptr_test.cpp`、type_index 见 `rtti_test.cpp`；compare 三态与并发路径（Auxiliary 锁竞态）仍 ⬜（并发面需多线程环境）。**⚠️ 2026-09-18 更正（D92/M3）**：① "`Auxiliary` 元数据锁并发"现属 **`Metadata`**（类型已拆：容器 → `Metadata`、断链钩子 → `ObserverHook`）；② **该"锁竞态"用例至今不存在** —— 全仓 `thread|竞态|race|atomic` **零命中**，`observer_ptr` 断链协商的**竞态分支**（`signal_...` 返回 false）同样无测试，目前仅靠"逐行不动"的纪律保证（`planning/auxiliary_split.md` §6 M3 行的措辞已更正）。**③ M3.5（2026-09-18）已补一手**：`metadata_test.cpp` 新增**并发用例**（`ref_object` 与覆写/删除互不撕裂，2000 轮）+ **确定性**回归用例（"锁内析构"⇒ 值析构回调本容器，旧实现下进程异常终止）；⚠️ 补的是**容器锁**这一面，**`observer_ptr` 断链协商的竞态分支仍 ⬜**（两者是两件事） |
| 3 数据族 | 族 3 审计后：现有 array3d_test（3D）、value_test（元数据）、~~mipmap_layout_test~~（round-trip，P1-1 后已补；**2026-09-18 随类型删除**）。建议增补：Data Properties/compare、Array/Array2D 访问迭代与 compare、Array3D storage 子区间/data_release、数据族通用序列化 round-trip 基建（helpers） | **部分 ✅（2026-09-04）**：`array_test.cpp` / `array2d_test.cpp`（访问迭代 compare）与 `data_test.cpp`（Properties/stride 保留/便捷访问器）已覆盖（见现有用例表）；Array3D storage 子区间 / data_release 仍 ⬜ |
| 4 内存族 | 族 4 审计后：仅 memory_slots_test 有。建议增补：Allocator instance/替换（nested）、affinity adapter、IntrusiveAllocator 块分配/归还/delete_empty/report（Debug 下 validate）、超大分配退回、ScratchMemory arena 链式与 release 复用 | **部分 ✅（2026-09-04）**：`scratch_memory_test.cpp`（arena/链式/release/对齐）与 `allocator_test.cpp`（块分配/超大退回/单例/adapter）已覆盖（见现有用例表）；instance 替换（nested 构造）与 delete_empty 精化记账仍未专项 ⬜ |
| 5 派发族 | 族 5 审计后：仅 objects_test 的 CountingVisitor 间接用。建议增补：Visitor apply 双重派发覆盖矩阵（各类型→正确 apply）、Inherit accept/构造透传、visit 两族 10 重载、ConstVisitor 对称 | **✅ 全覆盖（2026-09-04）**：`visitor_test.cpp`（降级转调矩阵/ConstVisitor/Data 兜底）、`visit_test.cpp`（两族 10 重载）、`inherit_test.cpp`（create 透传/RTTI/accept）均已落地（见现有用例表） |
| 6 工具与引用族 | 族 6 审计后：无专项测试。建议增补：ref_ptr ref/unref/计数/转换/比较/cast、compare_value/pointer/objects、contains 三重载、type_name（内置/pls 类型/模板/const 修饰）、Mask 常量 | **✅ 全覆盖（2026-09-04）**：`ref_ptr_test.cpp`（赋值/reset/转移/计数）、`type_name_test.cpp`（内置/pls/嵌套模板，含修 bug）、`contains_test.cpp`、`mask_test.cpp`、`compare_test.cpp` 均已落地（见现有用例表） |
| 7 容器错误族 | 族 7 审计后：**Status/Result 旧用例已随 test_main 删除丢失**，External/Objects 序列化 round-trip 无测试。建议增补：Status 18 码/静态工厂/to_string/比较与自定义域、Result\<T\>/Result\<void\> 状态机、External 三种构造 + 序列化 round-trip（helpers 注册 Options+格式）、Objects 容器 + 序列化 round-trip | **部分 ✅（2026-09-04 回补）**：`status_test.cpp`、`result_test.cpp`、`objects_round_trip_test.cpp`（Objects/Group 对象图 ascii round-trip）已覆盖（见现有用例表）；External 序列化 round-trip 需外链文件系统环境，仍 ⬜ |

> **审计总结（2026-09-04 更新，取代 09-03 版）**：族 2–7 审计完成；补测后现状 **41 用例 / 453 断言**（pls_core 组全绿）：族 5（visitor/visit/inherit）与族 6（ref_ptr/type_name/contains/mask/compare）**全覆盖**；族 2（observer_ptr 断链 / CopyOp 克隆图共享）、族 3（array/array2d/data + 原 value/array3d/mipmap）、族 4（scratch_memory/allocator + 原 memory_slots）、族 7（status/result + objects 对象图 round-trip）主要缺口已补齐。Type_name 补测顺带修复既存替换顺序 bug。**仅剩留档项**：族 2 Auxiliary 锁并发竞态、族 3 Array3D storage/data_release、族 4 instance 替换 nested、族 7 External round-trip（需外链文件系统）——均 ⬜ 待对应环境出现。**⚠️ 2026-09-18（D92/M3）**：留档项之一随职责拆分改为 **`Metadata` 锁并发**；并**更正**原表述（易被读成"已有并发覆盖"）——**该竞态用例并不存在**，属"待补"而非"待跑"（详见族 2 行）。
