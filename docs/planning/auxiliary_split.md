# `Auxiliary` 职责拆分设计草案（元数据容器 × 断链钩子）

> **状态（2026-09-18）：设计稿 —— ✅ A1 / A2 均已定（用户拍板）；**M1 可开工**。本文不含实现代码。**
>
> **⚠️ 下次从这里读（结论速览）**：
> - ✅ **A1 已定（2026-09-17）**：走 **B（两对象）** ＋ **`Metadata` 自带锁**（A1-b；语义边界写死）
>   ＋ 裸指针成员 ＋ 复用 `Object` 自带计数 ＋ 改名 `ObserverHook` 放 M3 ＋ 两条防踩点（§2 / §3.1）。
>   —— 注：A1 的论据**不含"省锁"**（保留锁后该论据作废，见 §3 依据 1 的更正）。
> - ✅ **A2 已定（2026-09-18）**：**收窄为只 `Value`** —— 目的是**对应 glTF `extras` 的可序列化值域**。
>   其前置动作定档为 **删除 `MipmapLayout` 全链路**（用户口径："**没有消费者就干掉，等以后碰见了再补上**"，
>   加强于原建议的"仅冻结挂载接口"）：类型 / 序列化 / `ObjectFactory` 注册 / 测试 / `Data`·`Array*` 挂载接口。
> - A3~A8 均有建议（§5）；A1/A2 已定后**不阻塞开工**（A5 的 `kind` 粒度留到 M5 拍）。
> - **旁路已封**：全量 std 智能指针**已否决**（`decisions.md` **D91**，2026-09-18）⇒ 本文件的职责拆分
>   是**唯一路径**（不再有"用 `weak_ptr` 取代断链钩子一举消除 A1/A2"这条捷径）。
> - ✅ **S1 已完成（2026-09-18）**：`MipmapLayout` 全链路已删除（类型 + 序列化 + `ObjectFactory` 注册 + 测试 + `Data`/`Array*` 挂载参数 + 两个消费分支；3 个文件删除、11 处改动），验收 `ctest -LE gpu` **5/5**。
> - ✅ **M1 已完成（2026-09-18）**：新增 `Metadata` 类型 + `Object::metadata_`（**+8B/对象**）+ `get_or_create_metadata()`（**惰性**）+ **可遍历类型注册**（`apply(Metadata&)` / `apply(const Metadata&)` 双向）；**旧转发不切、仍走 `Auxiliary` ⇒ 零行为变化**。验收 `ctest -LE gpu` **5/5**、`[metadata]` **45 断言 / 6 用例**；新增 `tests/core/metadata_test.cpp`。
> - ✅ **M2 已完成（2026-09-18）**：**元数据转发全部切到 `Metadata`**（`set_object` / `object` / `ref_object` / `remove_object` / `compare` / 拷贝构造 / 拷贝赋值）；新增 `Metadata::snapshot()` / `assign()`（持锁整表，取代拆分前"绕过锁直读 `user_objects_`"）；`Data::_clear()` **连带**改清 `metadata()`；`IoOptions` 改预建 `Metadata` ⇒ **解耦成立**（`metadata() != nullptr` 且 `auxiliary() == nullptr`）。验收 `ctest -LE gpu` **5/5**、`[metadata]` **77 断言 / 10 用例**；新增 `tests/io/io_options_test.cpp`。
> - ✅ **M3 已完成（2026-09-18）**：`Auxiliary` **删元数据职责**（`user_objects_` + 6 个方法）**并改名 `ObserverHook`**（`core/observer_hook.h`/`.cpp`，旧 `auxiliary.h`/`.cpp` 删除；`Object::observer_hook()` / `get_or_create_observer_hook()` / `set_observer_hook()`、成员 `observer_hook_`）。验收 `ctest -LE gpu` **5/5**、`[observer_ptr],[metadata]` **98 断言 / 12 用例**。⚠️ **验收措辞更正**：本节 §6 原写 M3 "`observer_ptr_test` 绿（含竞态用例）"—— **该竞态用例不存在**（见 §6 M3 行更正）。
> - ✅ **M3.5 已完成（2026-09-18）**：修 `Metadata` 两处**锁纪律漏洞**（H1 `ref_object` 的 `+1` 移到临界区内 / H2 四条删值路径改"锁内摘旧值 → 出锁再析构"）+ 补 2 个用例（**确定性**的锁内析构回归 + 并发）。验收 `[metadata]` **91 断言 / 12 用例**连跑 5 次稳定。详见 `CHANGELOG.md` M3.5 节。
> - ✅ **M4 已完成（2026-09-18）**：**值域收窄为只 `Value`**（判据 = `Data` 派生 ∧ `value_kind() != nullptr`；域外拒绝且**不建容器**）+ **`kind` 标签**（`ValueKindTraits` ⇒ `SCALAR/INT32` / `VEC3/FLOAT32`…，**扩展槽** `"JSON"`）+ **内容比较**（修 **TF8**）+ **extras 落盘通道**（`Metadata::read/write`，`kind` 显式写入并读回校验；`ObjectFactory` 默认注册 `Metadata` + 值域全集 19）。验收 `ctest -LE gpu` **5/5**、`[metadata]` **153 断言 / 17 用例**。⚠️ 实测踩到**遮蔽陷阱**（`Metadata` 是 `Object` ⇒ `get_value` 走宿主语义、静默 false）⇒ 已登记头注释 + 用例钉桩，去留归 **M5 / A8**。
> - ⏸ **A4 已拍板推迟**：`External` 正式字段暂不加（理由见 §5 A4 行 / `core_different.md` 族 7）。
> - ✅ **M5 已完成（2026-09-18）**：删 `Object::object<T>` / `ref_object<T>`（不可用 + 零调用点）+ **D93 落地**（`Metadata` 去 `Object` 化 / 新增 `Asset` 基类 / 挂载点下移 / 显式容器 API）。验收 `ctest -LE gpu` **5/5**、`[metadata]` **180 断言 / 12 用例** + `[footprint]` 台账；新增 `tests/core/footprint_test.cpp`。**⚠️ 本步推翻了 §3.1 的 A3（`Metadata : Object`）**，且实测数字见 §3.1 体积账条。
> - **M1~M5 全部完成**（S1 删 `MipmapLayout` → M5 公开面收口）。
>
> **性质**：规划 / 设计 ③ —— 本文件回答"拆成什么样、代价是什么、怎么迁"，**不回答"现在做到哪"**
> （状态看 `CHANGELOG.md`）。
>
> **前置结论（已论证，不再重复）**：
> - 提案 1（`target_format_mapping.md` §16.2.1）：元数据**只挂 `Value`**（JSON 原生类型可无损映射）⇒
>   **无 Object 引用 ⇒ 环源消失、无需 ID 表**；
> - 两职责**必须拆开**：元数据可落盘、断链钩子留运行时（同节「⚠️ 不得伤到的既有职责」）；
> - 拆分**本身不解决环** —— 环靠"值域收窄"解决 ⇒ **两件事必须一起定**（§4）；
> - 上游触发：glTF 2.1 `extras` 落盘（`extras` 是**唯一无标准落点的元数据出口**）。
>
> **本文件不做什么**：不写实现；不重开"是否拆"（已定必拆）；**不动断链竞态协商**（§8）。

---

## 1. 现状（事实，逐条带位置）

**两职责合一**（`auxiliary.h-25` 自述）：

| 职责 | 载体 | 性质 |
|---|---|---|
| ① 元数据容器 | `std::map<std::string, ref_ptr<Object>> user_objects_` | **要落盘**（将来成 `extras`） |
| ② 观察者断链钩子 | `Object* connected_object_` + `signal_connected_object_to_be_deleted()` | **纯运行时**，不可落盘 |

**持有协议（今天的真源，拆分必须原样保住）**：

```
get_or_create_auxiliary()  object.cpp-175   new Auxiliary(this) + ref()      ← 宿主持 1 份
~Object()              object.cpp-44     auxiliary_->unref()              ← 宿主释放
_attempt_delete()      object.cpp-163   先断链（connected_object_ = nullptr）再 delete this
observer_ptr           observer_ptr.h   ref_ptr<Auxiliary> auxiliary_    ← 观察者各持 1 份
                    ⇒ Auxiliary 活得比宿主久 —— 弱引用能工作的全部原因
```

**共享状态**：**一把 `mutex_` 同时保护**两职责（`auxiliary.cpp / 67 / 84 / 90 / 98 / 109`）
⇒ **读元数据会阻塞 `observer_ptr` 转强引用**（`observer_ptr.h` 锁同一把）。

**调用面（已全量核对）**：

| 接触点 | 位置 | 职责 |
|---|---|---|
| `observer_ptr` | `ui/window_event.h`（**每个 UI 事件一个**） | ② |
| `_attempt_delete` | `object.cpp-163` | ② |
| `Object` 拷贝构造 | `object.cpp-77` | ① **（判据借用了 ②，见 §7）** |
| `Object::operator=` | `object.cpp-91` | ① |
| `Object::compare` | `object.cpp-132` | ① |
| ~~`Data::set/get_mipmap_layout`~~ | ~~`data.cpp-122`；被 `array.h` / `array2d.h` / `array3d.h` 调用~~ —— **已随 `MipmapLayout` 删除（S1，2026-09-18）** | ① |
| `IoOptions` 构造 | `io_options.cpp,42`（**无条件建容器**） | ① |
| `External` | **asg 侧零调用点**（仅 `external.h` 抄来的 VSG 原注释）；VSG 侧属文档化用法 | ① |

---

## 2. 硬约束：两半的持有方式**不能相同**

| 半 | 持有方式 | 理由 |
|---|---|---|
| **断链钩子** | **必须**保持「裸指针 + 手工 refcount」 | 它**要活得比宿主久**（宿主死后观察者仍要读"断链了"这一状态） |
| **元数据容器** | 可用 `ref_ptr` 成员（与宿主同生共死） | 宿主死了元数据无意义 |

> ⚠️ **最容易犯的错**：把钩子也改成 `ref_ptr` 成员 ⇒ 宿主一死钩子立刻销毁 ⇒
> `observer_ptr::valid()` **永久恒 `false`**，弱引用机制当场失效。
>
> ⚠️ **第二个易踩点**：`Object` 的**拷贝构造/拷贝赋值不得复制 `metadata_` / `auxiliary_` 指针本身**
> （否则新宿主与旧宿主**共享**同一容器、双双 `unref` ⇒ 双释放）。现状 `object.cpp-77` 已是
> "新建容器 + 复制内容"，拆分时必须**保持**这一形态。

---

## 3. 拍板点 A1：拆分形态

| | **A · 同实例拆接口** | **B · 拆两个对象（建议）** |
|---|---|---|
| 做法 | `Auxiliary` 保留，内部拆出 `Metadata` 子结构 | `Object` 加 `Metadata* metadata_`；`Auxiliary` 只剩职责 ② |
| `Object` 体积 | **不变** | **+8B/对象**（多一个指针成员；`Object` 现为 `atomic`8 + `Auxiliary*`8，含 vptr 计 24B → 32B） |
| 谁还背 `mutex_` + `map` | 两职责合在一处 ⇒ **一起背** | 各归各的对象；⚠️ **A1-b 定为"保留锁"后本条不再有"省锁"收益**（见下方依据 1 的更正） |
| 职责耦合 | **保留**（"有观察者 ⇒ 元数据容器必存在"） | **消除** |
| 锁粒度 | 仍一把 | **天然两把**（读元数据不再阻塞弱引用转强） |
| `Object::auxiliary()` 语义 | 仍混 | **变纯**（只谈观察者） |
| 改动面 | 小（`Auxiliary` 内部 + 转发） | 中（`Object` 成员 + 全部转发点） |

**建议 B**，依据两条：

1. **解耦是与并发取舍无关的硬需求**：A 下"只要有观察者就必然有元数据容器" ⇒ 落盘时**无法用"有没有元数据"判断要不要写 extras**（正是 §4 要治的病）；B 下两类对象各自独立存在。

   > **更正（2026-09-17）**：本条初稿以"**省锁**"为主要论据（"只有元数据的对象不必再背 `mutex_`"）。
   > **A1-b 定为「保留锁」（见 §3.1）后该论据作废** —— B 的正当性改由三条承担，**且三条都与锁无关**：
   > **职责解耦**（上）＋ **锁分离**（读元数据不再阻塞弱引用转强）＋ **`metadata()` 可直接判 extras**。
   >
   > 另：体积账（`Object` +8B vs 省下的锁/容器字节）**本文件不写死** —— `sizeof(std::mutex)` /
   > `std::map` 平台相关，**实现前用 `sizeof` 实测**（MSVC x64 与 glibc 各一次）并把数字写进验收。
   > ✅ **实测（2026-09-18，MSVC x64 Debug，`tests/core/footprint_test.cpp` 常驻台账；glibc 侧待补）**：
   > `Object=24B` · **`Asset=32B`（+8B = 一个指针）** · `Node=32B` · `Group=64B` · `Material=168B` ·
   > **`Value<int>=56B`（不变）** · `Vec3Array=72B` · **`Metadata=104B`（`map` 24B + **`std::mutex` 80B**）**。
   > ⚠️ **v8 C3（2026-10-29）更新**：观察者钩子已从 `Object` 下移到 `ObservableObject` ⇒ `Object` **24→16B**；
   > 且上述 `Asset=32B` 是 D95（uuid）之前的旧数。现测：`Asset=40B` · `Node=48B` · `Group=96B` · `Material=416B`。
   > ⇒ **"内嵌容器"的真实代价 = +104B × 每个对象**（含每个元数据值 ⇒ `Value<int>` 会 56→160B，**+186%**），
   > **比本文件早先估算（+24B）高 4 倍** ⇒ D93"挂载点下移"由实测强力支持（差 **13 倍**）。
2. **A 留着一个必然再犯的坑**：只要观察者存在就必然存在元数据容器 ⇒ 落盘时**无法用"有没有元数据对象"判断"要不要写 extras"**，正是 §4 要治的病。

### 3.1 形态 B 的成员级草案（A1 拍板后可直接实现）

| 项 | 决定 | 理由 |
|---|---|---|
| `Metadata` 类型 | `class ASG_API Metadata : public Inherit<Object, Metadata>`（`core/metadata.h`） | **它是要落盘的数据对象**：需 `read/write` + `ObjectFactory` 注册 + 可被 `ref_ptr` 持有 ⇒ 必须 `Object` 派生（**A3 = 是**）。与 `Auxiliary`（不派生 `Object`，纯生命周期工具）**不对称是合理的** |
| `Object` 成员 | `Metadata* metadata_{nullptr};`（**裸指针**；`object.h` 前向声明即可） | 与 `auxiliary_` **同构**；且**每宿主独占自己的 Metadata**（从不共享）⇒ `ref_ptr` 的自动 ref/unref **无语义可用**，反而引入"不完整类型的 `ref_ptr` 成员"这一需要额外解释的细节 |
| 计数与释放 | 直接用 `Object` 自带的 `ref()/unref()`；`~Object()` 里 `metadata_->unref()` ⇒ 归零时 `_attempt_delete()` 自删 | **零新机制**（`Metadata` 继承 `Object` 即得），不需要 `Auxiliary` 那套手写计数 |
| 创建点 | `Object::get_or_create_metadata()`（约 6 行，镜像 `get_or_create_auxiliary`，同样在注释里声明"受控裸 new 点"） | **惰性**：不写元数据就不分配 |
| 访问器 | `Metadata* metadata()` / `const Metadata* metadata() const`（可能返回 `nullptr`） | 落盘时可**用"有无 metadata"直接判断要不要写 extras** —— 这正是 B 相对 A 的核心收益 |
| `Object` 公开面 | `set_object/object/ref_object/remove_object/set_value/get_value` **转发到 `metadata_`**；`compare` 改为比 metadata | 使用方签名不变 ⇒ **零迁移成本** |
| **并发（A1-b，已定）** | **`Metadata` 自带一把锁**（`mutable std::mutex`，逐访问加锁 —— 与现状 `Auxiliary` 对 `user_objects_` 的做法一致），**锁封装在 `Metadata` 内部** | 采"现在就加锁"：**不引入新契约**（不必宣布"元数据只在主线程访问"），行为与今天**一致 ⇒ 零回归**；锁在内部 ⇒ **可逆**（将来确认单线程后删它是局部改动，不动外部 API）。⚠️ **必须标注语义边界**：它保护的是「**已持强引用**前提下 `objects_` 的完整性」，**不是生命周期锁** —— 宿主仍可能在别处被销毁，那必须靠 `observer_ptr`（"有锁就线程安全"是假安全感，写进 `metadata.h` 头注释）。✅ **无死锁**：拆分后**不存在"同时持两把锁"的路径**（逐路径核对：`observer_ptr::operator ref_ptr` 只锁断链锁；元数据访问只锁 `Metadata` 锁；删除协商只读宿主 refcount，与元数据无关）。⚠️ **更正（M3.5，2026-09-18）**：本结论**已过期** —— M2 的 `Metadata::compare` 就是**同时持两把锁**的路径（用 `std::scoped_lock` 的**防死锁算法**、且期间不做任何引用计数增减 ⇒ **安全**，但"不存在"这个判断不再成立）。且 M3.5 查出**第四条纪律**：**不在持锁期间跑析构**（`set_object` 覆写 / `remove_object` / `clear` / `assign` 一律"锁内摘旧值 → **出锁**再析构"）—— 违反它不止会自死锁，实测会**破坏 `std::map` 结构**。现行口径 = `include/asg/core/metadata.h` 头注释「四条派生纪律」 |
| 命名 | `Auxiliary` 在 **M3**（元数据迁出后）改名 `ObserverHook`，`Object::auxiliary()` → `observer_hook()` | 拆分的目的就是"名字不再混指两件事"；**改名放 M3**，避免与行为改动混在同一次提交 |

**验收断言（分步落位 —— 2026-09-18 开工时校正）**：

1. **M1**：`Object::create()` 后 `metadata() == nullptr` —— **惰性**：不写元数据不分配；
2. **M2 / M3**（**不是 M1**：M1 期间旧路径不动，`IoOptions` 仍走 `get_or_create_auxiliary()`）：
   **`IoOptions` 这类"只有元数据"的对象：`metadata() != nullptr` 且 `observer_hook() == nullptr`**
   —— 职责**不再互相绑定**（现状下 `IoOptions` 必然同时持有一个含 `mutex_` 与空 `map` 的 `Auxiliary`）：
   这是形态 B 的**核心价值证明**；
3. **M1 附带（开工时发现）**：`Metadata` 是**新增可遍历类型** ⇒ 必须同步注册
   `visitor.h` / `const_visitor.h` 的 `apply(Metadata&)` / `apply(const Metadata&)`，并在 `visitor.cpp`
   补降级转调（`visitor.h-67` 明文约定：**不注册则该类型无法被派发**）。

---

## 4. 拍板点 A2：元数据值域

| | 现状 | 收窄（提案 1） |
|---|---|---|
| 值域 | 任意 `ref_ptr<Object>` | **只 `Value<T>`**（+ 显式 `kind` 标签） |
| 环 | **可成环**：`set_object("self", host)` ⇒ 宿主→容器→宿主 | **结构上不可能** |
| 落盘 | 无法 JSON 化（任意对象图） | **可无损映射**（`Value` 家族 = JSON 原生类型） |
| 附带 | `Auxiliary::compare` 退化为**指针比较**（`auxiliary.cpp` 注释自认） | 可升级为**内容比较** ⇒ round-trip 断言可写（**TF8**） |

**前置动作（2026-09-17，两次更正后的结论）**：全仓 `set_object(` 调用点已穷举 —— **唯一真实消费者是
`Data::set_mipmap_layout`（`data.cpp`，挂 `MipmapLayout`）**；`External` 在 asg 侧**零调用点**
（`external.h` 是抄自 VSG 的注释），`IoOptions` 只 `get_or_create_auxiliary()`、不存任何东西。

⇒ 收窄的**真前置 = 删除 `MipmapLayout` 全链路**（**A4' 定档版**，见 **§4.3**），而**不是**
"给 `MipmapLayout` 升为 `Data` 成员"（那会把 VSG 故意避开的 **+8B × 每个 `Data`** 拿回来）。

> ⚠️ **更正说明**：本文件与 `target_format_mapping.md` §16.2.1 此前把 `External` 记为"唯一真实
> 消费者"——那是**沿用旧说法、未核调用点**。更正依据：全仓 `set_object(` 命中仅 3 处 ——
> `object.cpp`（定义）、`value.h`（`set_value` 转发）、**`data.cpp`（唯一真调用）**。

### 4.1 「元数据边」在 VSG 是图边，在 asg 只是侧表（**半搬态**，2026-09-17 查证）

| | VSG | asg |
|---|---|---|
| `Object::write` | **序列化 `userObjects` 表**（`vsg/core/Object.cpp-170`：写 `userObjects` 计数 + 逐条 `key`/对象） | **空实现**（`object.h-119`）⇒ 元数据**完全不落盘** |
| `Object::read` | **读回该表**（`vsg/core/Object.cpp-151`）⇒ 走 `object_id` 共享去重 ⇒ **是真图边** | 同空 ✓ |
| `traverse` | 不遍历 | 不遍历（`Object::traverse` 空；`Group::traverse` 只走 `children()`） |

⇒ **结论**：VSG 的元数据容器**是图的一部分**（可序列化、可共享、是边）；**asg 不是**（既不入档也不被遍历）。
asg 目前处于**"能建边、但建了白建"的半搬态** —— 这才是"元数据这块乱"的真正根源。

### 4.2 元数据边的**实际作用**：asg 侧为零（休眠件），VSG 侧只有两处

**VSG（读侧查证：全仓仅 2 个 `getObject<` 读者）**：

| 作用形态 | 位置 | 体现在哪个功能 |
|---|---|---|
| ① **跨阶段状态传递**（visitor 产出 → 挂场景 → 后阶段取回） | `vsg/vk/ResourceRequirements.cpp` | **3D Tiles 分页的 GPU 资源预分配**（`ResourceHints` 由 `CollectResourceRequirements` 产出，`io/tile.cpp` 挂上） |
| ② **通用持久化通道**（挂上去即入档） | `vsg/core/Object.cpp-170` 遍历全表 | **任何**挂在元数据里的对象都跨文件保留；`External` 正靠这条（**它不需要被"读"**：自身 `read` 即加载外链文件） |
| （附带真读者） | `vsg/core/Data.cpp` → `TransferTask.cpp` | **GPU 上传**时算各级 mip / 压缩块尺寸与偏移 |

**asg（三条证据 ⇒ 作用 = 0）**：

| 环节 | 证据 | 结论 |
|---|---|---|
| 生产者 | `MipmapLayout::create` 全仓**仅 2 处、都在 `tests/`** | **生产代码里无人能造出 layout** ⇒ 无人挂 |
| 消费者 | `data.cpp` / `:195` 两个 `if` | 永远读到 `nullptr` ⇒ **分支永不执行** |
| 持久化 | `Object::read/write` 空（`object.h-119`） | 即使挂了也不落盘 |

⇒ **这条边在 asg 一次都没生效过**；`MipmapLayout` + 元数据通道 = **半搬件**（照 VSG 形态搬入、
消费者从未到达），与 `audit/core` 的"无消费者不补"口径吻合。

⚠️ **措辞更正**：上一版把"`MipmapLayout` 序列化丢失"写成"**已发生**的实际危害" —— **应为潜在缺陷
（latent）**：因为**没有任何数据走过该路径**（生产者为零）。一旦真有人用才会**静默**丢。

### 4.3 A4' 定档：**删除**（2026-09-18 用户拍板）

| | 做法 | 收益 | 代价 | 判定 |
|---|---|---|---|---|
| a | 升为 `Data` 正式成员 | 可落盘、类型安全 | **+8B × 每个 `Data`**（全库数量最多的类型）—— **正是 VSG 故意避开的账** | ✗ |
| b | 仅**冻结**挂载接口、保留类型 | 零风险 | 留下"有类型无入口"的休眠件（仍要养它的序列化与测试） | ✗（曾为建议） |
| **c（✅ 已定）** | **删除 `MipmapLayout` 全链路**：类型（`core/mipmap_layout.h`/`.cpp）+ 序列化 + `ObjectFactory` 注册 + 测试（`mipmap_layout_test.cpp`；`rtti_test.cpp` 的断言）+ `Data`（`set/get_mipmap_layout`）+ `Array`/`Array2D`/`Array3D` 的挂载参数 + 两个消费点的 layout 分支 | 代码最干净；那条边与 latent 缺陷**一起消失** | 将来需要时**要重建**（形状很可能不同 —— 届时是"尺寸 + 字节偏移 + 编码"） | ✅ **用户口径**："没有消费者就干掉，等以后碰见了再补上" |

⚠️ **删除须登记为"与 VSG 的有意偏离"**（`core_different.md`）—— VSG 有 `MipmapLayout` 且**真在用**
（`TransferTask` 读它算各级偏移）；asg 删的理由是**零消费者**，不是"这个能力不需要"。

**触发条件（明文，非永久否决）**：

> 若采用「**预生成 mip 的压缩纹理资产**」（KTX2 / DDS 的**用法 B**：搬运压缩态 + 文件内已含各级尺寸）
> ⇒ **重新引入每级布局表**；形状按届时格式的真实需求定（很可能 = **尺寸 + 字节偏移 + 编码**，
> **不是**现在这个 `MipmapLayout`）。
>
> 关联既决：`decisions/architecture.md:184`（`DiligentTools::TextureLoader` 触发路径写的是"改用
> DDS/KTX2 + **让 DG 生成 mip 链**"）与 2026-09-15 实测（**DG 的 GL 后端不提供 `GenerateMips`**
> ⇒ 自写 `mipmap_util.h`，且**必须自生成才能四端一致**，`texture_cache.h-11`）**存在张力**
> ⇒ 将来接 KTX2 时"**mip 从哪来**"需**重新拍板**（文件搬 / 自生成 / DG 生成）。

**三条必须补的约束**（§16.2.1）：① 类型显式带 `kind` 标签；② `External` 升为正式属性；
③ 留 `kind="json"` 扩展位（自定义 `T` 自己 `to_json/from_json`）。

---

## 5. 决策表（拍板点汇总）

| # | 事项 | 建议 | 阻塞什么 |
|---|---|---|---|
| **A1** | 拆分形态：A 同实例 / **B 两对象** | **B** | 全部后续步骤 |
| ✅ **A2** | 元数据值域：**收窄为只 `Value`** / 维持任意 `Object` | ✅ **已定（2026-09-18）并已落地（M4）**：收窄为只 `Value`（目的 = 对应 `extras` 的可序列化值域）。**实施判据** = 「`Data` 派生」∧「`value_kind() != nullptr`」 | —— 已解阻 |
| ⛔ **A3（已被 D93 推翻）** | `Metadata` 是否 `Object` 派生 | ⛔ **原定"是"（M1 落地），2026-09-18 由 `decisions.md` D93 推翻**：**改为否** —— 它是宿主独占的基础部件（`std::unique_ptr<Metadata>`），不派生 `Object`。理由（用户提出「**元数据自己也要背一份元数据，这没必要吧?**」）：派生会白背一个 `metadata_` 成员（可无限嵌套）＋ 一套**恒为 1** 的空转计数，并且正是"宿主 API 与容器 API 同名遮蔽"陷阱（`md->get_value` 静默 false）的**根因**。落盘改由非虚普通方法 `write/read` 承担（值对象仍是 `Object` ⇒ io 通道不变） | —— 已解阻（按"否"落地） |
| **A4'（已定）** | ~~升为 `Data` 成员~~ / ~~仅冻结挂载接口~~ → **删除 `MipmapLayout` 全链路** | ✅ **已定（2026-09-18）**：零消费者（§4.2 三条证据）⇒ **干掉**；将来真需要时**按届时需求重建**（§4.3 触发条件）。⚠️ 须登记为"与 VSG 的有意偏离" | **A2 落地的第一步** |
| ⏸ **A4（建议推迟）** | `External` 的新家 | ⏸ **建议推迟到 D90 档 A**（不改 `Object` 布局）。值域收窄**确实断了它的挂载路**（VSG 用法 = `scene->set_object("external", external)` —— 就挂在元数据上），但：① asg 侧**零消费者**（"零消费者不补" —— D92 删 `MipmapLayout` 用的正是这条）；② `External` = **glTF 2.1 External Assets / 顶层 `files` 数组**的 asg 侧对应物（`target_format_mapping.md` §11.3），而 asg 现形态（主文件写**区间** + 外文件写本体）与 2.1 形态（**顶层 `files` 数组 + 引用**）**未必一致** ⇒ 很可能**重写**而非"加字段即可"。作用 / 现状 / 形态差异详见 `audit/core/core_different.md` 族 7 新增两条 | 不阻塞 A2（**维持挂起**） |
| ✅ **A5** | `kind` 标签粒度 | ✅ **已定并已落地（M4）**：照 `EXT_structural_metadata` 的 **`type/componentType`**（`SCALAR/INT32`、`VEC3/FLOAT32`、`STRING`、`MATRIX`…），**不照搬其存储形态**；实现 = `ValueKindTraits<T>`（`value.h`），**自定义 T 特化即入域**（扩展槽 `"JSON"`） | —— 已解阻 |
| ✅ **A6** | ~~`Auxiliary::compare`~~ → **`Metadata::compare`** 语义（**TF8**） | ✅ **已落地（M4）**：升级为**内容比较**（先 kind 序，再 `Data::compare_value`；`std::string` 走字典序）⇒ round-trip 可断言 `compare() == 0`（已在用例中生效） | —— 已解阻 |
| ✅ **A7** | 元数据枚举 / 快照接口（**TF9**） | ✅ **部分已落（M2）**：`Metadata::snapshot()` / `assign()`（**持锁**整表）；**公开枚举面**（A8）留 M5 | M5 落盘遍历 |
| ✅ **A8** | `Object::set_object/object/ref_object/remove_object` 公开面 | ✅ **已定并已落地（M5 / D93）**：**全部撤出 `Object`** —— 用户拍板「**对 metadata 的操作必须显式**（`node->metadata()->xxx`）」⇒ 容器 API 落为其清单（`keys` / `has_key` / `add_entry` **仅新增** / `set_entry` upsert / `remove(key\|keys)`）+ 读侧（`entry` / `ref_entry` / `kind` / `get_entry<T>`）+ 整表（`snapshot` / `assign`）。**无迁移成本**：`set_object` 等已无消费者（两个候选消费点 `External` 零调用点、`MipmapLayout` 已删） | —— 已解阻 |

---

## 6. 迁移步骤（每步独立可验收，不改行为）

| 步 | 内容 | 验收 |
|---|---|---|
| ✅ **M1** | 新增 `Metadata` 类型 + `Object::metadata_` 成员 + **可遍历类型注册**（转发**不切**）；**旧 `Auxiliary` 两职责不动** | ✅ **已完成（2026-09-18）**：`ctest -LE gpu` **5/5** + `[metadata]` 45 断言 / 6 用例 |
| ✅ **M2** | 元数据 API 转发切到 `Metadata`；`IoOptions` 改预建 Metadata | ✅ **已完成（2026-09-18）**：`ctest -LE gpu` **5/5**（含 `value_test` / `copy_op_test` / `data_test` / `objects_*` / `observer_ptr_test`）+ `[metadata]` 77 断言 / 10 用例；「`IoOptions` 解耦断言」已落地（`tests/io/io_options_test.cpp`） |
| ✅ **M3** | `Auxiliary` **移除**元数据职责（`user_objects_` 移出）**并改名 `ObserverHook`** | ✅ **已完成（2026-09-18）**：`ctest -LE gpu` **5/5** + `[observer_ptr],[metadata]` 98 断言 / 12 用例。⚠️ **验收措辞更正**：原写"`observer_ptr_test` 绿（**含竞态用例**）"—— **该竞态用例并不存在**：全仓测试 `thread\|竞态\|race\|atomic` **零命中**，该文件只有 2 个**顺序**用例（`core_test.md` 亦自记"锁并发竞态 ⬜ 待多线程环境"）⇒ **删除协商的竞态分支（`signal_...` 返回 false 那条）至今无测试守**，改由"**逐行不动**"这条纪律保证。连带：`decisions.md` **D91** 论据 ③ 对此的引用已追加更正 |
| ✅ **M4** | 值域收窄（禁 Object 值）+ `kind` 标签 + ~~`External` 正式字段~~（**A4 改推迟**） | ✅ **已完成（2026-09-18）**：`ctest -LE gpu` **5/5** + `[metadata]` **153 断言 / 17 用例**；extras round-trip 用例已落（ascii 往返 + kind 校验 + 类型化读回 + 整表 `compare()==0`）。⚠️ 实测发现**遮蔽陷阱**（`Metadata` 是 `Object` ⇒ `get_value` 走宿主语义）⇒ 登记 + 钉桩，归 **M5** |
| ✅ **M5** | 公开面收口（A8）+ 文档回写 | ✅ **已完成（2026-09-18）**：删 `Object::object<T>` / `ref_object<T>`；**D93 落地** —— ① `Metadata` 不再是 `Object`（宿主 `unique_ptr` 独占 ⇒ 遮蔽陷阱与 A8 三选项一并消失）② 新增 **`Asset`** 基类（判据 = 会不会作为 glTF 实体被写出）③ `Object` 只留虚只读 `metadata()`、`Asset` 持容器 + 非虚写路径 ④ 撤销 `Object` 上全部元数据转发，落用户清单 API（`keys`/`has_key`/`add_entry` 仅新增/`set_entry` upsert/`remove(key|keys)`/`ref_entry`…）。验收 `ctest -LE gpu` **5/5** + `[metadata]` 180 断言 / 12 用例 + `[footprint]` 台账 |

⚠️ **M1~M5 全程不得触碰** `_attempt_delete` / `signal_connected_object_to_be_deleted` 的**竞态协商逻辑**
（`core_different.md` 记录它"与 VSG 一致"且有既存测试）。

---

## 7. 影响 ↔ 既有测试对照（"敢动"的依据）

| 影响点 | 位置 | 拆分后 | 覆盖它的测试 |
|---|---|---|---|
| 拷贝构造判据借用 ② | `object.cpp-77` 用 `connected_object() == &rhs` 判"元数据是否独有" | **必须重写**为判 metadata | `copy_op_test` / `objects_test` / `objects_round_trip_test` |
| `Object::compare` | `object.cpp-132` | 改为比 metadata | `compare_test` / `rtti_test` |
| 元数据往返 | `set_value/get_value` | 行为不变（A2 后值域收窄） | `value_test` |
| 断链 / 竞态 | `observer_ptr` | **语义不变** | `observer_ptr_test` |
| `Data` mipmap 元数据 | `data.cpp-122` | 条件可简化为 metadata 存在性 | `data_test` / `mipmap_layout_test` |
| UI 事件路径（每帧） | `ui/window_event.h` | **零改动** | `visitor_test`（事件构造）/ GPU 组 |

---

## 8. 风险

| # | 风险 | 处置 |
|---|---|---|
| 1 | **API/ABI 变更**：`Auxiliary` 是 `ASG_API` 导出类、`Object::auxiliary()` 是 public | **现在最便宜**（G5 未拆仓）；拆仓后按 MD4 须 bump minor + 更新总集 pin |
| 2 | 断链竞态被"顺手改坏" | 明文禁止（§6 尾注）；`observer_ptr_test` 是闸 |
| 3 | `compare` 语义不定 ⇒ round-trip 断言写不出 | A6 必拍（**TF8**） |
| 4 | 元数据"独立分配"带来的额外一次分配 | 与 A1 的体积账一起用 `sizeof` 实测判定，不靠估计 |
| 5 | 与 `Auxiliary` 现有"元数据 + 观察者"语义混淆 | A8 收口 + `core_different.md` 记一行差异 |
| 6 | `Metadata` 的锁被误读为**生命周期锁** ⇒ 假安全感 | `metadata.h` 头注释写明"保护什么 / 不保护什么"（A1-b 已定） |
