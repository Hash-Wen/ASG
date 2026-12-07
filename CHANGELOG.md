# 变更日志 / Changelog

> 本文档按里程碑记录 **ASG** 项目的重要变更，**每节 ≤30 行**（`AGENTS.md` §9「工作方式收敛」/ `decisions.md` D84）。
> 每节只保留：变更要点 + 验收结论 + **指向权威文档的链接**；实现细节、推演过程、审查记录在 `docs/` 里。
>
> **细节去哪了**：
> - 对拍 / 验收数据表 → `docs/verification/backends_diff.md`
> - 性能（并行录制 / 槽位通道吞吐）→ `docs/verification/perf_slot_channel.md`
> - 自定义 uniform 成本与判据边界 → `docs/verification/uniform_cost.md`
> - DG 资源数组支持度 → `docs/verification/dg_resource_arrays.md`
> - 后端踩坑 / 能力边界（含历史归档 §8.11）→ `docs/troubleshooting/gl_backend.md`
> - 决策（D 编号）/ 未排期项 → `docs/decisions/decisions.md`、`docs/decisions/backlog.md`
> - shader 契约 → `docs/reference/shader_contract.md`；里程碑状态 → `docs/planning/roadmap_v8.md`（**现行**）+ `roadmap_v6.md`/`roadmap_v5.md`（已收官）

---

## [v9 C1] 构建入口统一（Diligent 来源 `auto`）+ Debug 门禁修复

**日期**：2026-12-07 ｜ **性质**：构建 / 验证 ｜ **验证**：非 GPU **24/24**；gpu **141 条全绿**（Debug）。

- **`ASG_DILIGENT_MODE` 默认 `auto`**：给了 `-DDILIGENT_INSTALL_DIR=<path>` 就消费预编译产物，没给就
  `FetchContent` 拉 fork 源码 ⇒ **clone 即构建**，本地/CI 同一条路径。**不再读环境变量**（路径写
  `CMakeUserPresets.json` 或 `-D`），也不再内置"仓根相邻布局"默认值。
- **`asg_verification` 探针不再硬绑 install 布局**：有 DG target 就用 target，独立构建才要求路径。
- **`ci.yml` / `bootstrap.ps1` / 文档**：`--preset default`（不存在）→ `msvc` / `debug`；CI 的 Diligent
  路径改由**仓库变量** `DILIGENT_INSTALL_DIR` 注入。
- **数据桥** `generic_osgb` 由 `master` 改钉 commit（构建可复现）。
- **Debug 下首次跑通 gpu 组**，修三个 Debug-only 缺陷：per-draw 槽改绑 **512 B 窗口视图**
  （DG `VerifyDynamicBufferOffset` 断言）、BRDF LUT 重建先 `Release()` SRB、资产文件名大小写。
- **删除 6 条失效门禁**（`gpu_unlit_*` / `gpu_sheen_*`）：其诊断环境变量已于 `5282ffc` 移除 ⇒ 恒红。
  覆盖缺口与补法见 `docs/decisions/backlog.md` 2026-12-07 条。

**细节** → `backlog.md` 2026-12-07 条。

---

## [v8 C9] 材质着色线：specular / ior / clearcoat + 5 张材质贴图

**要点**：`KHR_materials_specular` / `ior` / `clearcoat` 的**着色层**落地（此前只有数据层）。

- **F0 收敛**：新增 `asg_material.hlsli`（`asg_f0` / `asg_f0_default`），6 处硬编码统一 → `t1`/`t1mr` 仍 `max=0`
- **清漆层**：`asg_clearcoat_spec`（独立镜面层）；`clearcoat` 走 `g_ior_block.yz`（**零布局成本**）
- **ABI 演进**：新增 `asg_pbr_full(albedo, n, pos, mr, specular, ior, clearcoat)`；`AsgFragmentIn` 加 3 个数据成员（`asg_pbr` 与既有签名**一字未改**，见 `decisions.md` **D141**）
- **5 张材质贴图**：`clearcoatTexture`(R) / `clearcoatRoughnessTexture`(G) / `clearcoatNormalTexture`(独立法线) / `specularTexture`(A) / `specularColorTexture`(RGB, sRGB)

**验收**：`scene_diff --scene t1` / `t1mr` 三端 **max=0**；`toycar × 3` PASSED；单测 216/15636。

**细节** → `backlog.md` 2026-12-01 条、`docs/reference/shader_contract.md` §2.1 与函数别名表。


## [v8 C8] glTF 2.1 材质侧：`KHR_materials_clearcoat` / `ior` / `specular`（**数据层**）

**日期**：2026-11-05 ｜ **性质**：**数据 / io**（`state/Material` + glTF 读写）｜ **验证**：✅ 全量 **669 / 165 / 2313 / 95 / 180**；新增往返用例（默认不写 / 非默认写出 + `extensionsUsed` / 读回数值一致）。

- **新增字段**（`state/material.h`）：`clearcoat_factor` / `clearcoat_roughness_factor` + 3 张贴图 + 3 个 `TextureTransform`；`ior`（**规范默认 1.5**）；`specular_factor` / `specular_color_factor` + 2 张贴图 + 2 个 `TextureTransform`。
- **`.asg` 序列化**：**一律末尾追加**，格式零破坏 —— `Input::read(name, ...)` 是 `if (!match_property_name(name)) return;`，旧文件读不到新键时字段保持默认值 ⇒ **不需要版本号**。
- **glTF 读侧**（`gltf_read.cpp`）：三个扩展进 `kSupportedExtensions` 白名单（不登记的话，声明 `extensionsRequired` 的资产会被**整份拒读**），并按规范解析（含 `read_transform` 的 UV 变换）。
- **glTF 写侧**（`gltf_builder_assets.cpp`）：**全默认不写**（规范默认 = 无效果，写了只会污染产物）；进 `extensionsUsed` 时**按字母序**（`clearcoat` < `emissive_strength` < `ior` < `sheen` < `specular` < `unlit`）。
- **⚠️ 着色层未接**（与 `sheen` 同档）：本批只保证「读得回来 + 往返无损」，**画面逐位不变**。
- **顺手修的两处「测试前提失效」**：
  1. `gltf_test.cpp` 的 fail-closed 用例原本拿 `KHR_materials_clearcoat` 当「不支持的扩展」反例 —— 它进白名单后该断言变成**恒假**（测试红）⇒ 换成仍未实现的 `KHR_materials_transmission`，并加注释：「换例子前先查 `kSupportedExtensions`」。
  2. `animation_drive_test.cpp` 用 `asg::read` 依赖**全局 ReaderWriter 注册**，单独跑 `[app]` 组时无人注册 ⇒ 读失败（`[animation]` 组能过是因为同文件别的用例先注册了）⇒ 改用 `read_gltf` 直接调，**不依赖注册状态**。
- **细节**：`docs/decisions/backlog.md` 2026-11-05 条目。

---

## [v8 C7] 包围体统一（`Bound` 体系）+ CPU 视锥剔除 + 诊断基建

**日期**：2026-11-04 ｜ **性质**：**架构 + 性能 + 工程**（`nodes` 公共接口 / `backend` 收集链路 / 示例诊断面）｜ **验证**：✅ 全量 **669 / 165 / 2284 / 84**；OSGB 整景 57 瓦片 **9180 帧无崩溃**；四端对拍 GL vs VK `max=1 / mean=0.000`（`mean rgb` 逐位相同）。

- **包围体统一**：新增 `nodes/bound.h` —— `Bound : Object`（**球视图在基类**，`center`/`radius`，对齐 OSG 的 `BoundingVolume`）+ `SphereBound` / `BoxBound`；`LOD::bound` 从 `dsphere`（值）迁到 `ref_ptr<Bound>`。`maths/` 的 `dsphere`/`dbox`/`dplane` **保留为计算原语**（`SphereBound` 内部就用 `dsphere`），`Shape` 保持「只做 glTF 往返」⇒ 三者分工写死在 `bound.h` 头注释。
- **序列化零变更**：`LOD::read/write` 仍是 `bound_center_x/y/z` + `bound_radius` 四个标量，`read` 时材料化 `SphereBound`（`radius < 0` ⇒ `nullptr`）⇒ 既有 `.asg` 与 golden 全部通过。
- **CPU 视锥剔除**：新增 `maths/frustum.h` —— `dfrustum::from_view_proj()` 写死 **Reverse-Z + NDC z∈[0,1]**（近平面 `r2`、远平面 `r3-r2`，**不是**教科书的 `r3+r2`）；`modern_path` 的 GPU 剔除改为复用同一份提取（删除本地副本，两边不会分叉）；`scene_collect` 的 `LOD` 分支**先剔除再 `select_child`**（省一次 `std::tan`），`Bound` 是局部空间 ⇒ 用 `parent_world` 变换（球心点变换 + 半径乘最大轴缩放）。
- **诊断基建**：① 崩溃转储 `crash_dump.{h,cpp}`（SEH / `std::terminate` / purecall / CRT 参数错误四类 → `.dmp`，`--dump-dir` / `--no-dump` / `--crash-test`）；② `Viewer::set_frame_callback` + `QuickstartOptions::per_frame`；③ `osgb_probe --stats [N]` / `--dump-cull` / `--dump-order`（**对外只有命令行**，DLL 侧开关由 `_putenv_s` 桥接）。
- **`Viewer::run` 支持每帧动画**（§B.0 D-1）：`AnimationManager` **绑定一次** + 每帧 `tick(dt)`，位置在 `render_frame` **之前** —— 收集期 `collect_transform_worlds` 累乘的就是 `MatrixTransform::matrix`，所以**蒙皮关节与 TRS 天然同源**；`QuickstartOptions::play_animations` 可关（对拍/截图要固定时间点）。**无 `AnimationGroup` 的场景（OSGB 等）零影响**（建不出轨 ⇒ 每帧直接跳过；实测 12 s 短跑 `paged`/`items` 与接入前一致）。判据 = `tests/app/animation_drive_test.cpp`（固定时间点姿态必须不同 / `tick` 建轨并持续推进）。
  ⚠️ **纠正一条外部审计的误判**：2026-10-31 审计称「`apply_animation` 零处被调用」——不准确，`model_viewer/main.cpp:344` **每帧都在 tick**（v7 V7.5 起可播）。真实缺口只是 `Viewer::run`（`asg::show` 路径）不解 tick，本次补上。
- **测试编排**：`gpu` 组加 CTest `RESOURCE_LOCK asg_gpu_device`（处置 K-2 的 GPU 争用偶发红）；`-DASG_GPU_TESTS_PARALLEL=ON` 可恢复并行。
- **闭环的旧账**：`open_issues` §1-5（`loading_` 裸指针 key 的 UAF）随分页线程池重构消除；§1-4（GL 与三端色差）实测 `max=1 / mean=0.000` 且 `mean rgb` 逐位相同 ⇒ 关闭；K-1 / K-2 在 `roadmap_v8` 标为已闭环。
- **⚠️ 踩过的坑（必须记住）**：`nodes/*.h` 的**成员类型或顺序**变更后，增量构建**不可靠**（内联函数里折进了成员偏移）⇒ 表现为「编译过、回归绿、运行 14 秒必崩」，dump 显示 `Bound*` 被写成 double。**改布局一律 `--clean-first` 重编。**
- **细节**：`docs/decisions/backlog.md` 2026-11-04 三条（Bound 分层 / clean 重编 / **OSGB 深化清单**）。

---

## [v8 C6] OSGB 倾斜摄影全链路打通 + `DatabasePager` 线程池化

**日期**：2026-11-04 ｜ **性质**：**功能 + 性能**（`asg_data_bridge` 解析层落地；`app` 分页调度重构）｜ **验证**：✅ 全量 **669 / 165 / 2284 / 84**（`[core]` / `[nodes]` / `[io]` / `[app]`）；两份 OSGB（高李庄 `Tile_+001_+001`、黄陵 `Tile_+005_+018`）实测画面与 `osgviewer` 基本一致。

- **解析层（`asg_data_bridge`）**：`.osgb` → generic-osgb 的 IR → `osgb.cpp::AsgSceneBuilder` → asg 场景图。几何/法线/UV/索引、内嵌 JPEG 贴图、材质（每 Geometry 独立副本）、`PagedLOD` 分页全部打通。
- **关键数据结构**（用 `osgconv` 的 `.osgt` 定死，此前靠猜）：`ranges = [[0,R],[R,1e30]]`、`children = [本地几何, nullptr]`、`RangeDataList = ["", "L16.osgb"]`、`RangeMode = PIXEL_SIZE_ON_SCREEN`。**不需要拆级**——数据本来就是标准两级（旧「拆级」代码已删）。
- **`generic-osgb` 两处偏差（已兜底）**：`RangeMode` 解析成 0（强制 `PixelSizeOnScreen`）；`RangeDataList` 空项需按 `IRArg::UINT` 索引严格存储。
- **贴图**：图集 padding（实测 59% 纯黑）做 **edge-extend**，避免 mip 链把黑平均进有效纹素（原「黑三角」根因）。
- **`DatabasePager` 线程池化**：`std::async`（每次新建线程）→ **固定 `std::jthread` 池** + `deque<LoadTask>` + `condition_variable_any`（C++20 `stop_token` 版 `wait`）+ `deque<LoadResult>`。新增 `set_num_threads()` / `set_max_in_flight()` / `in_flight()`。
- **取消 / 暂停（解耦）**：`cancel_request(s)` / `cancel_all()` 只标记在途任务（结果丢弃，不碰场景图）；`set_paused()` 停止加载与卸载但保持已有节点、仍刷新计时。
- **验收**：拉近逐级细化到最细层、拉远退回粗模、无黑三角、无「卸载→重载」抖动（此前 114→1→43 抖动导致 200→10 FPS）。
- **细节**：`docs/decisions/backlog.md` 2026-11-02/04 条目；`docs/planning/paged_lod.md`。

---

## [v8 C5] 树结构对齐 glTF 2.1 —— `Shape` 拆 `Asset` 纯参数 + 引入 `Mesh` 层

**日期**：2026-11-01 ｜ **性质**：**架构改造** ｜ **验证**：✅ 全量 **213 用例 / 15596 断言**（`[nodes]` 165 / `[io]` 2284 / `[core]` 669；`asg_data_bridge` 编译通过）。

- **动机**：旧 `Shape : Inherit<Geometry, Shape>` 把"包围体参数"和"渲染几何"混在一个类里，偏离 glTF 2.1（`shapes[]` 只服务 `boundingVolume`，node 无 `shape` 字段）；且无"物体层"，多材质 OBJ/glTF 读入被按材质拆散（用户痛点）。
- **核心改动**（7 步，见 `docs/planning/mesh_design.md` + `decisions.md` **D110**）：
  1. **`Shape` 拆成 `Asset` 纯参数**（五派生只留参数 + 覆写 `read/write/compare` 参与 io round-trip）；
  2. **`Geometry` 保持 `Node`**（符合 OSG/VSG 惯例）+ 加 `ref_ptr<Shape> shape` 字段；
  3. **新增 `Mesh` 层**（`Inherit<Node, Mesh>`，含多个 primitive）—— 对齐 glTF `mesh` 多 primitive + Unity/UE/Godot/assimp；
  4. **写器**：`build_mesh` 抽 `build_primitive` 支持多 primitive；`build_shape` 从 `geometry->shape` 读；`node_local_box`/`build_node` 下钻 Mesh；
  5. **读器**：多 primitive → `Mesh`；读 `shapes[]`/`boundingVolume` 重建 `Geometry::shape`；`subtree_has_custom_shader` 下钻 Mesh；
  6. **数据桥**：`model.cpp` 递归 `aiNode`，一个 aiNode 的多 aiMesh → 一个 `Mesh`；
  7. **`compute_bounds`** 按 shape 参数算盒（优先于顶点 AABB）；`apply_morph_weights` 下钻 Mesh。
- **关键编译坑**：`ref_ptr<Shape>` 前向声明不够——`Geometry` 的默认构造/`operator=` 需 out-of-line（否则 `C2338/C2027`）。
- **测试**：`shape_test` 重写；新增 `mesh_test`（2 用例）；`gltf_test` 加多 primitive round-trip + shape round-trip（2 用例）。

---

## [v8 C4] 路径词法工具补齐 —— `filename` / `is_remote` / `is_relative` / `is_valid`

**日期**：2026-10-31 ｜ **性质**：**API 补充**（纯词法，不访问文件系统）｜ **验证**：✅ 已通过（`asg_tests "[io][path]"`，49 断言；含 `is_valid` 盘符判定 + 保留名主名两处修正）。

- **动机**：`asg::Path` 已有 `file_path`/`file_extension`/`simple_filename`/`remove_extension`/`lexically_normal`/`type`，
  但缺三个"这一类问题"必需的谓词 + 一个 basename：
  1. **`filename`**：`simple_filename` 返回的是 **stem**（不含扩展名），缺"含扩展名的 basename"；
  2. **`is_remote`**：`PagedLOD.database_path` 可能是 `http(s)://`/`file://`，此前无判定入口；
  3. **`is_relative`**：区分"相对路径"/"盘符/根/UNC"（资源查找、子瓦片相对解析要用）；
  4. **`is_valid`**：空路径、控制字符、Windows 非法字符、保留设备名——此前全靠调用点各自 `if`。
- **实现要点（`src/io/path.cpp`）**：
  - `is_remote` 只认 **RFC 3986 scheme + `://`**（scheme 限 `alnum`/`+`/`-`/`.`）⇒ `C:/x`、`a:b` 不会被误判；
    先 `find_first_of(':')` 粗筛，避免每次为 `Path` 做 UTF-8 转换（`Path` 未暴露 `find(char)`）。
  - `is_valid`：远程路径只查"非空 + 无控制字符"（URL 的 `?`/`:` 合法）；Windows 本地路径再查
    `< > " | ? *`、`:` 仅允许盘符位（下标 1 且下标 0 是字母）、保留设备名（`CON`/`con.txt`/`COM1`…）。
    **不检查长度**（现代 Windows 支持长路径，按 260 硬判会误伤）。
- **测试**：新增 `tests/io/path_test.cpp`（4 个 TEST_CASE：`filename` / `is_remote` / `is_relative` / `is_valid`；
  含中文 UTF-8 字节序列、`CONSOLE`/`COM10` 反向用例）。
- **未做（有意）**：不建 `asg/util` 域——评估结论是"先把 `Path` 工具补齐，域等第二个工具族出现再谈"。

---

## [v8 C3] D93 第二例 —— 观察者能力从 `Object` 下移到 `ObservableObject`（`Object` 24→16B）

**日期**：2026-10-29 ｜ **性质**：**架构改造**（门禁：`[core][observer_ptr]` 21 断言 / `[core][footprint]` `Object=16B` / `[core]` 669 断言 / `[nodes]` 149 断言）。

- **解决了什么**（这是改造的动机）：
  1. **每个 `Object` 都背一个 8B 的 `ObserverHook*`**，但 45 个派生类型里**只有 `Window`** 有消费者（`observer_ptr`）⇒ 其余 44 个白付；
  2. **"谁能被观察"没有类型表达**：能力在根类 ⇒ 误观察 `Data`/`Value`/`Geometry` 会**静默 new 一个 hook**（含 `std::mutex`，约 80B + 堆分配），不报错；
  3. **"惰性创建"自相矛盾**：`window_event.h` 构造即建 hook ⇒ 惰性对唯一真实消费者从未兑现；
  4. **死 API `set_observer_hook`**：零调用，且只换指针不改 `connected_object_`（"能编、能跑、语义错"）。
- **做法（D93 同款"挂载点下移"，`Asset` 之后的第二例）**：新增 `core/observable.h`/`.cpp` 的
  `ObservableObject : Inherit<Object, ObservableObject>`，把 `get_or_create_observer_hook` / `_attempt_delete`
  （协商逐行不动）/ `~ObservableObject` 原样搬过去；`Object` 删成员 + 3 访问器 + `set_observer_hook`；
  `Window : Inherit<ObservableObject, Window>`；`observer_hook.h` 的 `friend` 改指 `ObservableObject`。
- **⚠️ 拷贝构造**：`observer_hook_{nullptr}`（**绝不复制**，否则 clone 双 unref、双释放），注释钉住。
- **体积账（实测）**：`Object=16B`（-8B/-33%）· `Asset=40` · `Node=48` · `Group=96` · `Material=416`。
- **测试**：`observer_ptr_test` 宿主改 `ObservableObject` + **负向契约**（`!is_base_of_v<ObservableObject, Geometry>`；
  MSVC 下 `requires` 对"成员不存在"是硬错误，不能直接探测）；`footprint_test` 加 `REQUIRE(sizeof(Object) == 2*sizeof(void*))`。

---

## [v8 C2] `V8.B.3` 机制层 —— `LOD` / `PagedLOD` / `DatabasePager`（OSGB 对接前置）

**日期**：2026-10-29 ｜ **性质**：**功能（机制层）**（门禁：`[nodes][lod]` 5 断言 / `[nodes][paged_lod]` 6 断言；全量 `[nodes]` 149 断言）。

- **背景**：用户拍板"`PagedLOD`/`External` 现在要实现，下一步对接 OSGB"。参考 `osg::LOD`/`osg::PagedLOD`/
  `osgDB::DatabasePager`（OSGB 原生体系），**不抄 VSG 的 2 级简化**（OSGB 是多级瓦片树）。
- **`nodes/lod.h`**：多级 `[min,max] range` + `bound(dsphere)` + `CenterMode`/`RangeMode`（距离 / 屏幕像素），
  `select_child()` 选至多一个（收集期调用）。`Group` 派生。
- **`nodes/paged_lod.h`**：`LOD` 派生 + 每级 `filename`（与 children/ranges 并行）+ `database_path` +
  `children_that_cannot_expire` + 帧号超时卸载 + 运行时状态（`request_status`/`pending`）。
- **`app/database_pager.{h,cpp}`**：每帧收集 `PagedLOD` → 选级 → **异步** `asg::read` 加载（`std::async`）→
  合并/超时卸载（主线程）。
- **配套**：`Group::set_child`（原"暂缓项"，PagedLOD 回填需要）；`ObjectFactory` 注册 `LOD`/`PagedLOD`；
  `collect_draw_children` 接 **LOD 选级**（`LodContext` 从 `record_traversal` 传，按相机距离只收选中子节点；
  传 nullptr 时退化遍历全部 ⇒ 既有场景逐位不变）；`asg_examples/lod_viewer` 演示（滚轮缩放观察高/低分辨率切换）。
- **设计**：`planning/paged_lod.md`。**下一步**：OSGB ReaderWriter（`asg::read("x.osgb")`，OSG 二进制解析）。

---

## [v8 C1] `V8.B.1` L1 —— 内置形状 `Shapes` 补全（`Shape` 继承 `Geometry`）+ `Geometry` 丢成员修复

**日期**：2026-10-28 ｜ **性质**：**功能（L1）+ 缺陷修复**（门禁：`[nodes][shape]` 40 断言 / `[nodes][geometry]` 19 断言 / `[io][gltf][shape]` 31 断言）。

- **机制（用户拍板）**：新增 `Shape : Inherit<Geometry, Shape>`（抽象）+ 五派生
  `BoxShape`/`SphereShape`/`CapsuleShape`/`CylinderShape`/`PlaneShape`，参数对齐 glTF 2.1 字段
  （`capsule`/`cylinder` = `height + 双端半径`，`plane` = `sizeX/sizeZ`）。`Shape` 是 `Geometry` 派生 ⇒
  **可渲染、backend 零改动**。详见 `docs/planning/shapes.md`。
- **`create_*`**：`create_sphere`（经纬球）/`create_capsule`（双半球 + 圆柱）/`create_cylinder`（侧面 + 顶底盘）/
  `create_plane`（4 顶点），均产 `Shape` 派生（`nodes/geometry_builder`）。
- **写器**：`build_shape`（`{Native,*}`）按 `dynamic_cast<const Shape*>` 落**精确** `boundingVolume`
  （sphere 落 sphere，而非一律 AABB→box；平面无体积也能落 `plane`）；`build_box_shape` 去重键泛化为 `ShapeKey`。
- **⚠️ 口径修正（联网核实）**：glTF 2.1 的 `shapes[]` **只服务 `boundingVolume`**（node 无 `shape` 字段，不能作
  渲染几何）⇒ 旧表述"几何侧收敛成 shapes[]"作废，渲染 mesh 仍走 `node.mesh`。
- **缺陷修复（同一根因：v7 新成员未同步特殊成员函数）**：
  `Geometry` 的**拷贝构造 / `compare` / `read` / `write`** 漏 `joints_array`/`weights_array`/`morph`/
  `receive_shadow` ⇒ `clone` 静默丢蒙皮/morph/阴影、ascii/binary 往返丢数据。已全部补齐；
  `MorphData` 补 `clone`（深拷贝）/`compare`/`read`/`write` + `ObjectFactory` 注册（新建 `src/nodes/morph.cpp`）。
- **验收**：`[nodes][shape]`、`[nodes][geometry]`、`[io][gltf][shape]` 全过；全量 `[nodes]` 138 / `[io]` 2222 /
  `[core]` 668 断言全绿（无回归）。

---

## [v7 C15] `V7.2` 步 5（一）—— GPU 剔除预热段 + 示例开关（**已知问题：启用后 segfault**）

**日期**：2026-10-19 ｜ **性质**：**功能（未完成）**（默认关闭；门禁条数不变 = **117**）。

- **`ModernPath::prepare_gpu_cull`**（阶段 1e，立即 context）：按 `InstancingNode*` 建/复用
  实例 SSBO（`build_instance_gpu_data`）+ 可见缓冲（N+8）+ args 缓冲 + 两个 `ComputePass`；
  每帧算 6 个视锥平面（Reverse-Z：`-w≤x≤w` / `-w≤y≤w` / `0≤z≤w`）→ dispatch cull → dispatch args。
- **开关**：`ASG_GPU_CULL=1`（临时口径，默认 **关** ⇒ 既有场景零扰动）；示例
  `asg_examples/instancing --gpu-cull`（GL 上 warn 并退回属性档）。
- **`ComputePass`** 补 `bind_uav_view` / `bind_srv_view`（外部 DG 视图）——避免 `bind_uav(Data)` 每次
  新建缓冲、导致 cull 写的和 VS 读的不是同一块内存。
- **prewarm**：SSBO 档 PSO 的 per-material SRB 也要预热（否则录制期未命中 ⇒ draw 被跳过）。
- **✅ 示例可跑**：`instancing --gpu-cull -m d3d12 --no-cull --instances 100000` 连跑 9 秒 **无任何
  DG 错误**（cull/args dispatch 与 `DrawIndexedIndirect` 都成功）。
- **崩溃根因（三个，全部修掉）**：
  1. `gpu_cull_of` 对 **null 条目**解引用（创建失败留空条目）；
  2. `draw_item` 里 `if` 已改成局部 `gpu_cull`，但**函数体仍在解引用 `item.gpu_cull`**（恒为空）⇒ 段错误；
  3. `DrawIndexedIndirectAttribs` **漏设 `IndexType`**（DG 只接受 `VT_UINT16/VT_UINT32`）。
  另修：args 缓冲**不能**同时挂 `BIND_UNORDERED_ACCESS` + `BIND_INDIRECT_DRAW_ARGS`（D3D11 建不出来）
  ⇒ 拆成两块（UAV 写 + INDIRECT 读）+ 每帧 `CopyBuffer`。
- **✅ 验收（GPU 剔除开启）**：`gpu_instancing` **7/7 全过**（含四端逐像素对拍 `gpu_instancing_diff`
  / `_meta` / `_gl`）⇒ 剔除后画面与现代/GL 各端一致；示例 `instancing -m d3d12 --no-cull --instances 500000
  --gpu-cull` 连跑 10 秒无错误、进程存活。
- **开关**：`ASG_GPU_CULL` 默认不设（零扰动）；示例 `--gpu-cull` 打开（GL 上 warn 并回退属性档）。

---

## [v7 C14] `V7.2` 步 4（二）—— 录制端：SSBO 绑定 + `DrawIndexedIndirect`

**日期**：2026-10-19 ｜ **性质**：**功能**（默认无效；门禁条数不变 = **117**）。

- 新增 `backend/gpu_cull.h`：`GpuCullData`（`g_instances` SRV / `g_visible` SRV / args 缓冲 / 实例数），
  挂在 `DrawGeometry::gpu_cull`（观察指针，生命周期归 `ModernPath` 的每帧缓存）。
- `ModernPath::draw_item` 三条分支接线：
  1. **PSO**：`gpu_cull` 非空 ⇒ `pso_instanced_ssbo`（不绑槽 1 实例缓冲）；否则走原 `pso_instanced`；
  2. **绑定**：在 `CommitShaderResources` 之前设 `g_instances` / `g_visible` 两个 **DYNAMIC** 变量；
  3. **绘制**：`gpu_cull` 非空 ⇒ `DrawIndexedIndirect`（`DrawCount=1`，可见实例数由 GPU 的 args 决定）。
- **默认关闭 / 零扰动**：`gpu_cull` 恒为空 ⇒ 三条分支都不进（`gpu_instancing` 7/7 画面不变）。
- **形态 A**（已定）：cull / args / draw **同一（立即）context** ⇒ 无跨 context 同步、无 fence 停顿；
  代价 = 这些 draw 不并行录制（1 个 `InstancingNode` 本就 1 次 draw，收益≈0）。
- **验收**：`asg_tests` **154/154**；`gpu_instancing` **7/7** + `doc`/`audit` = **11/11**。
- **下一步**：步 5 = 预热段产出 `gpu_cull`（建缓冲 + dispatch cull/args）+ 示例 `--gpu-cull` + 判据。

---

## [v7 C13] `V7.2` 步 4（一）—— 现代端 **SSBO 驱动实例化 PSO** 建档

**日期**：2026-10-19 ｜ **性质**：**功能**（门禁条数不变 = **117**）。

- `ModernPipeline` 新增 **`pso_instanced_ssbo(double_sided, transparent)`**（4 份，同 [双面][透明] 两维）：
  VS = `record_vs_ssbo_instanced.hlsl`，**输入布局只有槽 0 的 4 个逐顶点元素**（无 `ATTRIB4~7`）。
- 资源布局：基础表 + **`g_instances` / `g_visible`** 两个 `SHADER_TYPE_VERTEX` **DYNAMIC** 变量
  （DYNAMIC ⇒ 每 draw 可换缓冲，不必重建 SRB）。不能并进基础表——基础表里若有不存在的变量，DG 建 PSO 报错。
- **失败即 fail-closed**：SSBO 着色器加载/建 PSO 失败 ⇒ `create()` 返回 false（而不是静默走错路径）。
- **验收**：`gpu_instancing` **7/7**（含对拍 `gpu_instancing_diff` / `_meta` / `_gl`，四端画面不变）；
  `asg_tests` **154/154**；`doc`/`audit` **4/4**。
- **踩坑记录**：新增 shader 后必须**重编 `scene_diff`**（POST_BUILD 才 `copy_directory` 部署）——只编 `asg` 库
  不会触发部署，门禁会报"无法读取 shader 文件"。
- **下一步**：步 4（二）= `modern_path` 的 cull dispatch + `DrawIndexedIndirect` + 实例数据缓冲接线。

---

## [v7 C12] `V7.2` 步 3（二）—— 间接参数 CS + **SSBO 驱动 VS**

**日期**：2026-10-19 ｜ **性质**：**功能（shader 层）**（门禁条数不变 = **117**）。

- **`asg_indirect_args_cs.hlsl`**（1 线程）：读 cull 的计数槽（`g_count[N]`）→ 写 `g_out[0..4]` 的
  `DrawIndexedIndirect` 参数（IndexCount / InstanceCount / StartIndex / BaseVertex / StartInstance）。
  之所以单独一趟：cull 是多线程派发，**compute 无跨组同步**，必须第二趟收口。
- **`record_vs_ssbo_instanced.hlsl`**：与 `record_instanced.hlsl` 逐字同源，**只换 VS 段**——
  去掉 `ATTRIB4~7`，改读 `g_instances`（实例 SSBO，每实例 3×vec4）+ `g_visible`（cull 输出的可见索引），
  `SV_InstanceID` → `g_visible[id]` → `g_instances[idx*3+k]`。**PS 段逐字不变**（画面必须像素级可比）。
- **GL 不使用**：DG GL 不按 draw 重放 SRV/UAV 绑定 ⇒ GL 继续走 `record_vs_gl_instanced.hlsl` 的逐实例属性路径。
- **已知差异**：逐实例颜色（`inst_c`）暂不在 SSBO 布局里 ⇒ 该路径恒用「顶点色 × 材质主色」。
- **验收**：契约（`Stage::compute` 必含 `g_out` / VS 需 `SceneAttribs`+`DrawItem` / PS 禁 `DrawItem`）静态核对通过；
  运行时验证并入步 4~5（需要 `modern_pipeline` 的新分支）。

---

## [v7 C11] `V7.2` 步 3（一）—— 视锥剔除 CS（`asg_cull_cs.hlsl`）

**日期**：2026-10-19 ｜ **性质**：**功能**（门禁条数不变 = **117**）。

- 新增 `resources/shaders/asg_cull_cs.hlsl`：`g_params`（6 个视锥平面 + 实例数）/ `g_in`（实例 SSBO）/
  `g_out`（可见索引 + 计数，**同一个 UAV** —— `ComputePass` 只暴露一个 `g_out`，故计数槽放在 `[N]`）。
- 剔除口径 = **保守包围球**（球心 T、半径 = 单位立方体半对角线 × 最大缩放），任一平面 `dot(n,c)+d < -r` ⇒ 剔除。
- `[numthreads(64,1,1)]` ⇒ dispatch = `ceil(N/64)` 组。
- **验收**：待步 3（二）的 VS 变体 + 探针一起验证。
- **下一步**：步 3（二）= 间接参数 CS（`[N] → args`）+ SSBO 驱动 VS 变体。

---

## [v7 C10] `V7.2` 步 2（二）—— 实例数据 GPU 打包（`instance_data`）

**日期**：2026-10-19 ｜ **性质**：**功能**（门禁条数不变 = **117**）。

- 新增 `src/backend/instance_data.{h,cpp}`（backend 私有）：
  - `build_instance_gpu_data(InstancingNode)` → `Array<vec4>`（**3N**：`[T.xyz, radius]` / `[quat]` / `[S.xyz, 0]`）；
    半径 = 单位立方体半对角线（≈0.866）× 最大缩放（保守包围球，供 cull 用）；
  - `create_visible_indices(N)` / `create_instance_counter()` → `Array<uint32_t>`（cull 输出 + 原子计数）。
- 缺省分量按单位值补齐（与 `scene_collect.h::instance_matrix` 同口径）；四元数**不归一化**（与读/写侧一致）。
- **验收**：库编译 0 error（`asgd.dll` 16:57）。
- **下一步**：步 3 = cull CS（视锥 + 写可见列表/计数）+ 新 VS 变体（`SV_InstanceID` 索引 SSBO）。

---

## [v7 C9] `V7.2` 步 2（一）—— `ComputePass::bind_uniform`（cull 参数 cbuffer）

**日期**：2026-10-19 ｜ **性质**：**功能**（门禁条数不变 = **117**）。

- `ComputePass` 新增 **`bind_uniform(data, size, name = "g_params")`**：cull 的 CS 需要 **视锥平面 + 实例总数**
  等参数，走 cbuffer（`BIND_UNIFORM_BUFFER`；⚠️ DG 里 cbuffer 的标志名是 `BIND_UNIFORM_BUFFER`，
  不是 `BIND_CONSTANT_BUFFER`，实测踩过）。
- SRB 构建 `build_srb()` 现在按 **UAV（必需）/ SRV / cbuffer（均可选）** 三项绑定。
- **验收**：库编译 0 error（`asgd.dll` 16:31）。
- **下一步**：步 2（二）= `InstancingNode` → `Array<vec4>`（3N）+ 可见索引/计数 `Array<uint32_t>`。

---

## [v7 C8] `V7.2` 步 1 —— `ComputePass::bind_srv`（compute 读结构化缓冲）

**日期**：2026-10-19 ｜ **性质**：**功能**（门禁条数不变 = **117**）。

- `ComputePass` 新增 **`bind_srv(const ref_ptr<const Data>&, name = "g_in")`**：UAV 之外的**输入**缓冲
  （GPU 剔除的 CS 读实例数据、写可见列表）。契约仍只**必含** `g_out` ⇒ 没声明 `g_in` 时不报错。
- SRB 构建收敛到 `Impl::build_srb()`：每次改绑重建（DG 禁覆盖 mutable 绑定），GL 的"每次重建 PSO"
  也统一在这里处理。
- **验收**：库编译 0 error（`asgd.dll` 16:08）。
- **下一步**：步 2 = 实例 SSBO（`InstancingNode` → `Data`）+ cull 参数。

---

## [v7 C7] `V7.1` 帧内 compute pass + `last_compute_dispatches()`

**日期**：2026-10-19 ｜ **性质**：**功能**（门禁条数不变 = **117**）。

- `RenderEngine::set_compute_passes(std::vector<ref_ptr<ComputePass>>)`：`render_frame` 在 **graphics 录制之前**
  按序 `dispatch()`（不占用渲染靶；传空 = 清空）。
- `ComputePass::set_dispatch_size(x, y, z)` + **无参 `dispatch()` 重载**（帧内自动派发用它）。
- `RenderEngine::last_compute_dispatches()`：本帧**成功的** compute dispatch 数 —— 与 `last_draw_calls` 同款
  "能力存在性可判定"（画面正确性证明不了"这帧真的派发了 compute"）。
- **验收**：库编译 0 error；全量单测 **154/154、2726 断言**；`doc`/`audit` **4/4**。
- **未做**：`dispatch_indirect`（需 `BIND_INDIRECT_DRAW_ARGS` 缓冲，仅 `V7.2` GPU 剔除需要）+ 端到端 GPU 判据
  （需 GPU 测试载体，留待 `V7.2` 一并做）。

---

## [v7 C6] `V7.1` `S2` —— `ComputePass`（库内 compute 子域最小面）

**日期**：2026-10-19 ｜ **性质**：**功能**（新增公共 `asg::ComputePass`；门禁条数不变 = **117**）。

- **公共 API**：`include/asg/backend/compute_pass.h` —— `ComputePass`（PIMPL，不暴露 DG 类型）：
  `bind_uav(Data)` / `dispatch(x,y,z)`；创建入口 = `RenderEngine::create_compute_pass(shader_file)`。
- **实现**（`src/backend/compute_pass.cpp`）：compute PSO + SRB + UAV 视图 + `DispatchCompute`。三处按 `S0`
  实测结论处理：**UAV 必须绑 `IBufferView`**；每次 `bind_uav` **重建 SRB**（DG 禁覆盖 mutable 绑定）；
  **GL 每次 `bind_uav` 重建 PSO**（GL 不重放同 PSO 的 UAV 换绑）。
- **资源承载**：UAV = 现有 **`Data` / `Array<T>`**（不新增公共缓冲类型）。
- **验收**：库编译 0 error；全量单测 **154/154、2726 断言**（无回归）。
- **未做**：帧内插入点（`set_compute_passes`）+ `last_compute_dispatches()` + indirect dispatch。

---

## [v7 C5] `V7.1` `S1` —— shader 契约 `Stage::compute` + `load_compute_shader`

**日期**：2026-10-19 ｜ **性质**：**功能（契约 / 加载层）**（门禁条数不变 = **117**）。

- `shader_contract.h`：`Stage` 新增 **`compute`**；新增固定资源名 **`k_compute_out = "g_out"`** / `k_compute_in = "g_in"`。
- `validate_contract`：compute 档 = **必含 `g_out`**、**禁含材质面**（`DrawItem` / `SceneAttribs` / 光照 / 贴图采样器）
  —— 与 sky 档同理单列，免得被材质 required 名单误伤。
- `shader_loader`：新增 **`load_compute_shader(file, platform)`**（单入口、无 VS/PS 拆分；复用既有 include
  展开 + 契约校验）。
- **验收**：库编译 0 error；全量单测 **154/154、2726 断言**（`Stage` 扩展无回归）。
- **下一步**：`S2` = `ComputePass`（PSO + SRB + `dispatch()`）+ 帧内插入点 + `last_compute_dispatches()`。

---

## [v7 C4] `V7.1` `S0` 探针 —— compute 四端可用；**GL 的"同 PSO 不重放"也覆盖 UAV 换绑**

**日期**：2026-10-19 ｜ **性质**：**探针**（新增 `asg_verification/compute_probe`；门禁条数不变 = **117**）。

- **P1（compute PSO + `DispatchCompute` + UAV 读回）**：vk / d3d12 / d3d11 / **gl（OpenGL 4.4）四端全过**
  ⇒ compute 的技术前提成立。
- **P2（同 PSO 连续 dispatch、只换 UAV）**：现代三端 ✅；**GL ❌**（第二次仍写第一个缓冲）⇒
  `gl_backend.md` §8.3 的"同 PSO 不重放"**确实覆盖 UAV/SRB 换绑**，不限于纹理 / UBO offset。
- **DG 两坑（探针里闭环）**：UAV 必须绑 `IBufferView`（绑裸 `IBuffer` 报 "buffer view is expected"）；
  mutable 变量**不能覆盖绑定**（每 draw 一份 SRB）。
- **GL 专项**：CS 必须 `UseCombinedTextureSamplers = True`（否则 HLSL→GLSL 直接失败）。
- **对设计的影响**：GL 侧 compute 按"**每次 dispatch 前重设 PSO**"实现（成本可接受：pass 数远少于 draw）。

**回写**：`planning/compute.md` §10（S0 结果表 + 结论）。

---

## [v7 C3] `V7.8` 静态分析 —— `.clang-tidy` 配置（profiler markers 待做）

**日期**：2026-10-19 ｜ **性质**：**质量基建**（不改运行时；门禁条数不变 = **117**）。

- **`.clang-tidy`**：只开"抓真 bug"的组（`bugprone-*` / `performance-*` / `modernize-use-nullptr|override|equals-*`），
  风格类（`readability-*`）默认关（风格由 clang-format / `AGENTS.md` 管）；`HeaderFilterRegex` 限定 `asg`。
- **跑法**（无 `compile_commands.json` 时按单文件给 flags；`nodes` / `core` 域不依赖 DG）：
  `clang-tidy <file>.cpp -- -std=c++20 -I asg_scene_graph/include -I asg_scene_graph/src`
- **实测**：`asg_scene_graph/src/nodes/*.cpp` 全域 **0 warning**（当前干净）。
- **待做**：**profiler markers**（DG `BeginDebugGroup` / `InsertDebugLabel`）—— 触热路径且需 RenderDoc
  目视验证，留待有 GPU 抓帧环境时做。

---

## [v7 C2] `V7.7` glTF reader fuzzing —— 便携变异驱动（`gltf_fuzz`），门禁 116 → **117**

**日期**：2026-10-19 ｜ **性质**：**质量基建**（新增 1 条非 GPU 门禁）。

- **为什么不是 libFuzzer**：本项目主用 MSVC（libFuzzer 仅 clang），且读器只需 CPU ⇒ 用"种子 + 随机变异 +
  反复读入"的**便携驱动**，任何崩溃 / UB 由进程异常退出暴露。
- **`asg_verification/gltf_fuzz`**：种子 = 写出器程序化产一个**合法** glTF（box）+ 同目录 `.bin`；变异只动
  `.gltf` 的 JSON 文本（位翻转 / 随机字节 / 截断 / 插入 / 删除 / 重复片段）→ `read_gltf`；读不动就返回 nullptr。
- **判据**：`ctest -R gltf_fuzz`（300 次迭代，≈0.3 s）；建议配合 ASAN 构建（`-DASG_SANITIZE=address`）跑。
- **实测**：普通构建 **2000 次迭代无崩溃**（133 次仍可解析）；门禁 **116 → 117**。

---

## [v7 M4+M5] GL 的 GPU 剔除**收口**：示例去掉回退 + 注释/门禁说明对齐

**日期**：2026-10-20 ｜ **性质**：**收口（行为 + 文档）**（门禁条数不变 = **123**）。

- **`instancing --gpu-cull` 在 GL 上不再回退**：删除"GL 不可用 ⇒ `gpu_cull = false` + warn"那段
  （其依据「DG GL 不重放 SRV/UAV 绑定」已推翻）；用法注释改成"**四端**"。
- **把因这次变更而变成错话的注释全部改掉**（都是"决策依据"级别，不能留）：
  - `RenderSettings::gpu_cull`：「GL 路径不生效」→ **四端都生效**；
  - `DgContext::gpu_cull`：消费方增列 `GlCompatPath`；
  - `DgContext::legacy_gl`：说明**分叉仍在但不再是技术必需**（原理由已推翻）；
  - `gpu_cull.h`：载荷"GL 不产"→ GL 自 `M3` 起也产；
  - `asg_verification/CMakeLists.txt`：`gpu_cull_diff` 的说明由"现代三端 vs GL 属性档"
    改为"**四端剔除结果一致性**"。
- **`gl_unify.md` 第一档标"已完成"**，并记下那份**有死期**的 `asg_cull_cs_gl.hlsl`（`M6` 后删除）。
- **验收**：全量 **123/123**；`instancing` 重编通过。

---

## [v7 M6-b 收尾] **GL 属性 13 → 4**（两个 slice 也进 `DrawItem`）—— 属性债还清

**日期**：2026-10-20 ｜ **性质**：**功能**（门禁条数不变 = **124**）。

- `record_vs_gl.hlsl` / `record_vs_gl_instanced_ssbo.hlsl`：**删掉 ATTRIB4/5**，
  `ps_output.slice` / `emissive_slice` 改从 `g_tex_slices.x/.y` 读。
  ⇒ **属性 6 → 4**（pos / uv / color / normal），**PS 一行未改**（仍读 `AsgPSInput` 的同名成员）。
- `ScenePipeline` 输入布局只剩 4 个元素（显式 `offset 0/12/20/32`、`stride 120`）。
- `GlCompatPath` 的槽数据补 `base_slice` / `emissive_slice`（`fill_draw_item` 原本不填这两个）。
- **判据**：`gpu_instancing*` / `gpu_materials*` / `gpu_two_textures` / `gpu_cull*` **10/10**、
  全量 **124/124** —— 画面逐像素不变。
- **产能对照**：GL 属性占用 **16 → 13（M2）→ 6（M6-b）→ 4（本步）**，与三端持平；
  蒙皮（+2）/ morph（+1~4）从此有额度。
- ⚠️ **没有**直接改用现代 `record.hlsl`：两者 ABI 不同（现代 `AsgPSInput.occlusion` 是 `float`、
  GL 版是 `float2` 且带 slice 成员；现代 VS 还依赖 `g_world`/`g_normal` 做世界变换）⇒
  真正合并要动 `AsgPSInput`，属 `M7` 的范围，不在本步。

---

## [v7 M6-b 完成] **GL 属性 13 → 6**（逐几何常量改走 `DrawItem` cbuffer）+ **BOM 崩溃根因**

**日期**：2026-10-20 ｜ **性质**：**功能**（门禁条数不变 = **124**）。

- **属性 13 → 6**：`slice` / `emissive_slice` 仍走 ATTRIB4/5，其余 7 组（emissive / params /
  pbr / alpha / occlusion / normal / 三个 texture-array slice）改从 **`DrawItem` cbuffer** 读。
  - 输入布局：显式 `offset + stride=120`（**顶点缓冲不变**，`GeometryCache` 打包器无需改）；
  - `ScenePipeline`：`DrawItem` 声明为 **DYNAMIC**（VS）；
  - `GlCompatPath`：每帧用共享件 `DrawItemSlots` 写槽，录制时按 draw 序号绑动态偏移；
  - `shader_loader`：GL 的 **VS 允许** `DrawItem`，PS 仍禁止（走甲）。
- 🔴 **真正的阻塞点：UTF-8 BOM**。`CreateShader` 在 DG 的 GL 着色器编译器里**直接崩**
  （无任何日志、`exit=3`），而**只要 shader 文件带 BOM 就会崩**。本轮排查一度归因于
  "DG 不支持 GL VS 用第二个 cbuffer"（已证伪：去掉 BOM 后同样的 shader 正常编译）。
  ⇒ **纪律：改 shader 文件不得写 BOM**（PowerShell 的 `Set-Content -Encoding UTF8` 会写，
  必须用 `[IO.File]::WriteAllBytes` + `UTF8Encoding($false)`）。已写进 `record_vs_gl.hlsl` 头注释。
- **判据**：`vk vs gl` `two_quad` max=7 / `instanced` max=1，replica 两视角 **max=0**；
  全量 **124/124**（`gpu_upload_d3d12`/`gpu_upload_vk` 首轮偶发失败，复跑全过）。

---

## [v7 M6-b 步②] `pack_draw_item` 提为共享 inline + 槽写入改为**逐项落位**（修一个真 bug）

**日期**：2026-10-20 ｜ **性质**：**缺陷修复 + 重构**（门禁条数不变 = **124**）。

- **根因**：`DrawItemSlots::write_block` 早期实现是 `memcpy(items, count * 256)` ——
  直接把 `DrawItemData` **结构体**搬进槽。但**结构体布局 ≠ cbuffer 的 float4 槽位**
  （`base_slice` / `emissive_slice` 两个独立 float 在 cbuffer 里挤在**同一个 float4**）。
  ⇒ shader 按 cbuffer 偏移读，读到的全是错位/0。
- **修法**：把 `pack_draw_item`（原本藏在 `modern_pipeline.cpp` 的匿名命名空间）
  **提成 `draw_item.h` 的 inline**（现代端与 GL 共用**唯一实现**）；
  `write_block` 改为**逐项 `pack_draw_item` 后拷贝**。
- **为什么值得单列**：这条 bug 会让"槽通道"整体失效，且**表现为"绑了但读不到"**——
  实测排查路径：塌缩探针（|cbuffer−属性|>ε 就把几何塌到原点）看到画面体积骤降 ⇒ 确认值不一致；
  再对比 `prepare`/`bind` 日志确认流程都执行 ⇒ 只剩"数据格式"。
- **验收**：`gpu_instancing` / `gpu_materials` / `gpu_cull` **9/9**（现代端零回归）。
- **下一步**：把 GL 的 cbuffer 通路接回来（`M6-b` 主体），此时槽内容才是对的。

---

## [v7 M6-b 步①] `DrawItem` 补 3 个 GL slice —— **零成本扩容**（payload 240 → 256，槽不变）

**日期**：2026-10-20 ｜ **性质**：**功能（ABI 追加）**（门禁条数不变 = **124**）。

- `DrawItemData` 追加 `mr_slice` / `occlusion_slice` / `normal_slice`（GL 走 `Texture2DArray` 才需要，
  现代端恒 0）；`k_draw_item_gl_slices_offset = 60`（float 偏移）。
- **关键：这不是"扩容量"**——槽本来就是 256B（64 float），payload 只用到 60 个 ⇒ 最后一格 16B
  **一直是空的**。payload 240 → 256 正好填满 ⇒ **槽尺寸、块容量（16384 draw/路径）、显存全都不变**。
- **ABI**：字段**追加在尾部**，既有偏移不变 ⇒ 现有 shader 无需改（它们不读）。`pack_draw_item`
  里补三行（现代端写 0）。`static_assert` 同步更新为 `gl_slices_offset + 4 == payload/4`。
- **验收**：全量 **124/124**（现代端逐像素不变）。
- **下一步**：GL 侧改 Vertex 打包（去掉 6 组折入）+ `ScenePipeline` 加 `DrawItem`(DYNAMIC) +
  `GlCompatPath` 接 `DrawItemSlots`（共享件已在 `M2` 前抽好）。

---

## [v7 M6 安全带] 新增 `--scene instanced_nested` + 门禁 `gpu_instancing_nested_gl`（123 → **124**）

**日期**：2026-10-20 ｜ **性质**：**质量基建**（补一个"没有它就会漏"的场景）。

- **场景**：`build_instanced(..., nested=true)` —— `InstancingNode` 挂在
  **父级 `MatrixTransform`**（平移 + 绕 Y 旋转 + **非均匀缩放** `1.30/0.80/1.10`）之下。
- **为什么必须单独有**：GL 目前把父级 `world` **烘进实例矩阵**；`M6-b` 要改成走 per-draw
  cbuffer —— 那是**全新路径**。而根节点下的 `instanced`（父级 = 单位阵）对它**毫无判别力**
  （乘不乘一个单位阵，画面完全一样）。
- **门禁**：`gpu_instancing_nested_gl`（`--backends vk,gl --views 2`）⇒ **Passed 4.6s**
  （`max=21 / maxblob 0.0123%`，在容差内 ⇒ 现有"父级烘焙"路径在 GL 上是对的）。
- **验收**：全量 **124/124**。

---

## [v7 M3 完成] **GL 也有 GPU 剔除了** —— cull → args → `DrawIndexedIndirect`

**日期**：2026-10-20 ｜ **性质**：**功能**（门禁条数不变 = **123**）。

- **`GlCompatPath::prepare_gpu_cull`**：录制前——算 6 个视锥平面 → `dispatch` cull（`asg_cull_cs_gl.hlsl`）
  → `dispatch` args（`asg_indirect_args_cs.hlsl`，**复用现代版**）→ `CopyBuffer`（args 的 UAV →
  `INDIRECT_DRAW_ARGS`，**必须两块缓冲**）。
- **绘制**：`cull_of(instancing)` 命中 ⇒ `DrawIndexedIndirect`（`IndexType` 必设），否则维持原
  `DrawIndexed`（恒等表）。**开关 = `RenderSettings::gpu_cull`**（关 ⇒ `prepare` 直接返回，零开销）。
- **每实例组资源**：可见表（UAV+SRV，N+8）、args×2、两个 `ComputePass`（`legacy_gl=true`）。
- **验收**：`gpu_cull_diff` **Passed** —— 现在 GL 与 vk/d3d12/d3d11 **四端都在真剔除**后逐像素对拍；
  `gpu_instancing` **7/7**（默认关，零扰动）；`doc`/`audit` 全绿。
- **实证**：`scene_diff --scene instanced --backends gl --gpu-cull` **无任何 `[gl][gpu_cull]` 回退日志**
  ⇒ 走的是 cull→args→indirect 真链路，不是静默降级。
- **踩坑**：新增 shader 必须拷到运行目录 `shaders/`（否则 `ComputePass::create_internal` 失败 ⇒ 静默回退）；
  `ComputePass` 的命名空间是 `asg::`（不是 `asg::backend::`）。

---

## [v7 M3 步③] GL 实例数据补 `(radius, color)` + **GL 版 cull CS**（有意的、有死期的分叉）

**日期**：2026-10-20 ｜ **性质**：**功能（地基）**（门禁条数不变 = **123**）。

- **实例缓冲 3 → 4 个 float4**（stride 48 → 64）：`[0..2]` 仍是矩阵 3 行（VS 读，父级已烘焙），
  `[3] = (radius, color.rgb)`。半径口径 = 3×3 行长的最大值 × `√3/2`（与世界端同口径，含父级缩放）。
- **新 shader `asg_cull_cs_gl.hlsl`**：与 `asg_cull_cs.hlsl` **只差"怎么取 center/radius"**
  （GL：`center` 取三行的 `w`、`radius` 取第 4 个 vec4 的 `x`）；剔除公式/写可见表/原子计数逐字相同。
- **为什么分叉**：GL 没有 `DrawItem` cbuffer ⇒ 父级 `world` 只能烘进矩阵 ⇒ 实例数据里没有独立的 `T`。
  若强行改成现代端 T/quat/S，**嵌套 `InstancingNode`（父级非单位阵）会画错，且门禁抓不到**
  （`instanced` 场景挂在根节点下）。
- **死期**：`M6`（GL 接入 `DrawItem`）完成后实例布局统一 ⇒ **删除本文件**，GL 改用现代版 cull CS。
- **VS 同步**：`record_vs_gl_instanced_ssbo.hlsl` 的单实例步长 `×3` → `×4`（只读前 3 个）。
- **验收**：`gpu_instancing` **7/7**（四端逐像素对拍不变）。
- **下一步**：`GlCompatPath` 加"每帧 prepare"（两次 dispatch + `CopyBuffer`）+ `DrawIndexedIndirect`。

---

## [v7 M3 步②] GL 的可见表改为 **UAV 可写**（cull CS 的地基）

**日期**：2026-10-20 ｜ **性质**：**功能（地基）**（门禁条数不变 = **123**）。

- `GlCompatPath::visible_table_for`：缓冲由 `USAGE_IMMUTABLE + SRV` 改为
  **`USAGE_DEFAULT + BIND_SHADER_RESOURCE | BIND_UNORDERED_ACCESS`**，容量 **N + 8**
  （末尾留给"计数 / indirect args"，cull CS 就写那里）；内容仍由 CPU 每帧 `UpdateBuffer` 写**恒等表**。
- **这一步的价值 = 拆风险**：把"GL 上 UAV 缓冲能不能建、`UpdateBuffer` 能不能每帧改、SRV/UAV 能否同挂"
  三个未知先证掉（实测全通过）。否则下一步要同时面对"绑定 + 计算 + indirect"三类问题，无法二分。
- **验收**：`gpu_instancing` **7/7**（四端逐像素对拍不变）、全量 **123/123**。
- **下一步（M3 步③）**：加 `asg_cull_cs.hlsl`（把命中视锥的实例下标压进可见表，写 `[N]` 计数）
  + `asg_indirect_args_cs.hlsl`（写 args，**UAV 与 INDIRECT_DRAW_ARGS 必须两块缓冲 + `CopyBuffer`**，
  同 `V7.2` 步 4 的实测结论）+ 绘制改 `DrawIndexedIndirect`。

---

## [v7 M3 步①] GL 实例化接上**间接索引**（`g_visible`，恒等表）

**日期**：2026-10-20 ｜ **性质**：**功能（地基）**（门禁条数不变 = **123**）。

- **shader**：`record_vs_gl_instanced_ssbo.hlsl` 新增 `StructuredBuffer<uint> g_visible`，
  索引改为 `g_instances[g_visible[SV_InstanceID] * 3]`（与 `record_vs_ssbo_instanced.hlsl` 同口径）。
- **`ScenePipeline`**：资源布局新增 `g_visible`（**DYNAMIC**，VS）。
- **`GlCompatPath`**：新增 `VisibleTable`（键 = `InstancingNode*`，`count` 变则重建），
  现阶段写**恒等表** 0..N-1，在 `CommitShaderResources` 前与 `g_instances` 一起绑。
- **验收**：`gpu_instancing` **7/7**（含四端逐像素对拍 —— 恒等表 ⇒ 画面必须**完全不变**）、全量 **123/123**。
- **为什么先做这一步**：接 compute 剔除时，"可见表绑在哪、谁重建、何时提交"必须先定；
  先跑通**间接索引**链路（画面零变化），cull CS 只需把表内容换掉 + args 交给 GPU，
  否则改动面会同时包含"索引口径"和"绑定生命周期"两个变量，出问题无法二分。

---

## [v7 M2] GL 实例化改走 **SSBO** —— 属性占用 16 → 13（不再顶格）

**日期**：2026-10-20 ｜ **性质**：**功能**（门禁条数不变 = **123**）。

- **新 shader** `record_vs_gl_instanced_ssbo.hlsl`：逐实例矩阵从 `StructuredBuffer<float4> g_instances`
  读（每实例 3 个 vec4，stride 48），不再走顶点属性。硬约束照旧：不出现"由向量构造的矩阵"
  （DG 的 HLSL→GLSL 会转置），法线仍用伴随矩阵逐分量点积。
- **`GeometryCache`**：逐实例缓冲由 `BIND_VERTEX_BUFFER` 改为 **`BIND_SHADER_RESOURCE` +
  `BUFFER_MODE_STRUCTURED`**（同一份打包数据，只是换个"身份"）。
- **`ScenePipeline`**：输入布局**删除 ATTRIB13/14/15**（矩阵整槽）；资源布局新增
  `g_instances`（**DYNAMIC**，VS）；实例化 VS 换 SSBO 版。
- **⚠️ 专属 SRB（本轮最大的坑）**：实例化 PSO 的签名多了 `g_instances` ⇒ **不能复用主 `srbs_`**，
  否则 GL 在 `CommitShaderResources` 断言 `DvpVerifySRBCompatibility`。新增 `instanced_srbs_`
  （按 PSO 指针索引，`pso_instanced()` 创建 PSO 时用 `build_srbs_for_pso` 顺带建好；`srb()` 优先命中）。
- **`GlCompatPath`**：`CommitShaderResources` **之前**绑 `g_instances`；`SetVertexBuffers` 只设槽 0。
- **验收**：`gpu_instancing` **7/7**（含 `_diff` / `_diff_gl` 四端逐像素对拍 ⇒ 画面不变）；
  全量 **123/123**（`gpu_upload_d3d12` 首轮偶发失败，重跑 27/27 全过）。
- **收益**：GL 属性 **16/16 顶格 → 13/16**，为蒙皮（+2）/morph 腾出额度；且这是"GL 走 SSBO"的
  第一条通路 ⇒ `M3`（indirect + cull）可直接复用同一缓冲。

---

## [v7 C30] 删除误判遗留代码（第二批）：`record_ps_gl_cull.hlsl` + `ComputePass` 的 GL 重建 PSO

**日期**：2026-10-20 ｜ **性质**：**清理**（门禁条数不变 = **123**）。

- **删 `record_ps_gl_cull.hlsl`**（含 `ps_cull` 加载与成员）：单面时"`discard` 背面"的 PS 变体。
  剔除已由 `RasterizerDesc.CullMode` 承担（GL 后端会应用，旧 §8.10 已推翻）⇒ 死代码。
- **删 `ComputePass::build_srb()` 里的 `legacy_gl → create_pso()`**：原为"GL 不重放同 PSO 的
  UAV/SRB 换绑"而每次改绑重建整个 compute PSO；P4 已证**换绑正常**（四端）⇒ 纯开销。
  保留的 `srb.Release() + CreateShaderResourceBinding()` 是**另一条真约束**（DG 不允许覆盖 mutable 绑定）。
- **验证**：`doc`/`audit` + 全量 **123/123** 逐项通过（GL 画面逐像素不变）。
- ⚠️ **覆盖度说明**：`ComputePass` 目前只有 GPU 剔除（现代三端）在用，**GL 侧无调用者**
  ⇒ 这次删除今天无可观测影响；其正确性将在 `M2/M3`（GL 接入 GPU 剔除）时由 `gpu_cull_diff` 覆盖。
- **遗留（归 T1 收口）**：`asg_ps_gl_cull.hlsl`（T1 契约轨的剔除变体包装源）仍在用，
  理由同样已过时，但换掉要动包装源选择 + 契约测试 ⇒ 不在本次改动范围。

---

## [v7 C28] 删掉 GL 的 `discard` 剔除保险（`ps_cull`）—— 又一处误判遗留

**日期**：2026-10-20 ｜ **性质**：**清理**（门禁条数不变 = **123**）。

- **背景**：GL 的 PSO **本来就在设** `RasterizerDesc.CullMode`（`scene_pipeline.cpp:431`：
  `two_sided ? NONE : BACK`）；当年因误信「GL 不认 CullMode」（§8.10，**已推翻**）又叠了一层保险 ——
  单面时切到 `record_ps_gl_cull.hlsl`（**首行 `discard` 背面**）。
- **改动**：两处 `pPS` 一律用 `record_ps_gl.hlsl`；剔除交给 `CullMode`。
- **收益**：少一个 PSO 变体、少一次每像素 `discard`；GL 的剔除方式与三端一致。
- **判据**：`gpu_instancing* / gpu_two_textures / gpu_materials*` **8/8**、全量 **123/123** ——
  画面**逐像素不变** ⇒ 旧保险本就是冗余。
- **遗留**：`record_ps_gl_cull.hlsl` 与 `ps_cull` 成员仍在（已无人使用），随 S5 合并删除。

---

## [v7 C26] `test_2quad` 入仓 + 新门禁 `gpu_two_textures`（§8.3 复现场景变回归资产）

**日期**：2026-10-20 ｜ **性质**：**质量基建**（门禁 122 → **123**）。

- **资产入仓**：`asg_verification/assets/test_2quad/`（两张 quad / 两张不同贴图，约 50KB）
  —— 正是 `gl_backend.md` §8.3 当年"同 PSO 换贴图不生效"的最小复现，2026-09-07 被删，
  从 `43795a5^` 用 `git archive` **字节级**恢复（⚠️ PowerShell `>` 会写成 UTF-16，会毁掉二进制）。
- **新场景 `--scene two_quad`**：走**数据桥**（OBJ / assimp）⇒ 同时回归"桥 → 渲染"整条链路；
  `--model` 未给时自动用 exe 旁 `test_2quad/`（CMake POST_BUILD 部署）。
- **两层判据**：
  1. **元断言（构建期）**：两个 quad 必须挂到 **≥2 张不同 `Image`**；退化成一张即失败
     （覆盖"四端都一致但都错"的盲区）；
  2. **渲染期**：`vk vs gl` 逐像素对拍（实测 `max=7`，PASS）。
- **新门禁 `gpu_two_textures`**：`--scene two_quad --backends vk,gl --views 2` ⇒ **Passed 5.5s**。
- **验收**：全量 **123/123**（其中 `asset_tracking_audit` 要求资产先 `git add`）。

---

## [v7 C25] 数据桥重启 —— OBJ 导入（assimp）+ 三个必踩的坑

**日期**：2026-10-20 ｜ **性质**：**功能（新仓能力）**（门禁条数不变）。

- **`asg_data_bridge` 从占位变真库**：**独立动态库**（对齐 `vsgXchange`），`ASG_DB_API` 导出宏；
  ASG 主线不依赖它。根 `vcpkg.json` 加回 `assimp`（缓存已在，配置 0.3s）。
- **职责边界**：格式解析归桥（assimp）· **图像解码归 ASG**（新增公共 `asg::read_image_file`，
  复用库内唯一的 stb/WebP/KTX 实例化点）；`.gltf/.glb` **不走桥**。
- **`asg::db::read_model(path, flip_uv, only_mesh)`**：产物 = `Group` + 每网格一个 `Geometry`（挂 `Material`），
  与 glTF 读器同构。`model_viewer` 按扩展名分派（`.obj` → 桥）。
- **三个坑（全部实测）**：① **必须给 `Material::sampler`** —— 缺失时按 ClampToEdge 采样，而 OBJ 常用
  **平铺 UV** ⇒ 整片纯色（"头发没贴图"的真因）；② `double_sided = true` —— 薄壳几何在 D3D/VK 会打洞；
  ③ **缺 `vt` 的副本网格**（assimp 返回 ±100 垃圾 UV）⇒ 按顶点位置**从兄弟网格继承 UV**。
- **教训**：先按"跳过网格 / 不绑贴图"打补丁都是错的（造成破面、光滑壳）；真正修好的是 **sampler**。
  **不要用 UV 数值范围判合法性**（平铺合法、垃圾也可能是有限数）⇒ 判据用"跨网格一致性"。
- **验收**：`model_viewer -m d3d11/d3d12/gl/vk` 四端加载 `female02.obj` **画面正确**（用户确认）。

---

## [v7 C22] `V7.4` `S0` 探针 —— **DG per-draw 重放在 GL 上是好的**（旧结论被推翻）

**日期**：2026-10-19 ｜ **性质**：**探针 + 质量基建**（新增 4 条门禁；117 → **121**，另加 C19 的 1 条 = **122**）。

- 新增 `asg_verification/dg_gl_replay_probe`（DG 直链、四端）：`R32_FLOAT` 4×4 靶 + 全屏三角形，
  逐项实测"同 PSO / 换 PSO / 换纹理"三种 per-draw 变更是否被重放。
- **实测结果（四端全 ok）**：

| 判据 | vk | d3d12 | d3d11 | **gl** |
|---|---|---|---|---|
| **P1** 同 PSO、只改 per-draw cbuffer **offset**（0 → 256） | ✅ | ✅ | ✅ | ✅ |
| **P2** 两次 draw **切换 PSO**（A→B） | ✅ | ✅ | ✅ | ✅ |
| **P3** 同 PSO、**换绑纹理**（两个 SRB，white→black） | ✅ | ✅ | ✅ | ✅ |
| **P4** **compute**：同 PSO 两次 dispatch、只换 UAV（两 SRB + 每次 `SetPipelineState`） | ✅ | ✅ | ✅ | ✅ |

- **结论（推翻 `gl_backend.md` §8.3 的旧口径）**：**四端在 graphics 与 compute 上都会正确重放
  逐 draw / 逐 dispatch 的资源绑定**。GL 没有任何"不重放"问题。
- **⚠️ 重要更正**：先前 `compute_probe` 的 P2（"GL 换两次 UAV 第二次不生效"）是**探针自身的 bug**——
  它在 `CopyBuffer` 到 staging 后**没有 `WaitForIdle` 就 `MapBuffer`**，D3D12/VK 上读回的是 dispatch
  之前的内容。本次 P4 加上同步后，**四端全绿**。
  （P4 的中间结果还留下一个反证：未加同步时**d3d11/gl 过、vk/d3d12 挂** —— 恰好说明问题在读回时序，
  而不是绑定重放。）
- **对 `V7.4` 的影响**：**"改 DG 源码修 per-draw 重放"整条前提不成立** ⇒ `V7.4`（DG patch）
  **可以关闭**。GL 侧真正待验证的只剩 **indirect draw 是否可用**（那是 `V7.2` 补 GL 的前置，另测）。
- **踩坑**：`CopyTexture` 读回会把 RT 转成 `COPY_SOURCE` 并结束 render pass ⇒ 后续再画必须重设
  `SetRenderTargets`（否则 VK 断言）；`TextureData` 收**子资源指针**（`&sub`）；读回前必须 `WaitForIdle`。
- **验收**：新门禁 `gpu_dg_replay_{d3d11,d3d12,gl,vk}` **4/4 Passed**。
- **P5（indirect draw）诊断项，暂不进判据**：`d3d11/gl` ✅，`vk/d3d12` ❌（画 0 个索引；已排除清屏与读回同步）。
  但 asg 自身 `vk/d3d12` 走 `DrawIndexedIndirect` 是好的（`gpu_cull_diff` 通过）⇒ 更像探针写法，待收口。

---

## [v7 C21] 最后一个运行期 env 退场 —— `ASG_SHADER_PATH` → 显式 API `asg::set_shader_root()`

**日期**：2026-10-19 ｜ **性质**：**功能（公共 API + 行为）**（门禁条数不变 = **118**）。

- **删掉 `ASG_SHADER_PATH`**（库本体不再读任何运行期环境变量）。新增公共头
  **`include/asg/io/shader_path.h`**：`asg::set_shader_root(std::string)` / `asg::shader_root()`。
- **语义变更（有意）**：传的是**直接含 `.hlsl` 的目录**（原 env 是"含 `shaders/` 的父目录"）。
- **入口**：`RenderEngine::initialize` / `initialize_offscreen` 各加一个尾参
  `std::string shader_dir = {}`（空 = 不改动，保持内置查找顺序）——源码兼容，既有调用方零改动。
- **为什么不做成配置块**（决策记录）：shader 加载是**全局过程**（`shader_loader` 是自由函数、
  调用点散在 `ModernPipeline` / `ScenePipeline` / `ComputePass`，且**早于**任何引擎实例）⇒
  per-engine 配置块在加载期拿不到值；进程级单例只是把 env 换个存放处。参照 VSG 的
  `vsg::Options::paths` 显式注入思路 ⇒ **显式 API + 进程级语义**。
- **`docs/reference/env_variables.md` 重写**：现在库里只剩 **1 个** env（`ASG_TEST_OUTPUT_DIR`，
  **只被测试读**）+ 配置机制的 `ASG_SETTINGS_*` 前缀；并列出三个已删变量及其替代。
- **验收**：全量门禁 **118/118**；`asg_tests` **154/154、2726 断言**。
- ⚠️ **ABI 破坏**：`initialize*` 签名变更 ⇒ 所有下游目标需**全量重编**（否则 `0xC0000139`
  找不到入口点）——本次已全量重建验证。

---

## [v7 C20] 环境变量清理 —— `ASG_BENCH` / `ASG_DG_INFO` 收进 `RenderSettings`

**日期**：2026-10-19 ｜ **性质**：**功能（配置面收敛）**（门禁条数不变 = **118**）。

- **`RenderSettings` 新增两键**：`bench`（每帧提交耗时统计）· `dg_info`（DG INFO 日志提级），均默认 `false`。
  下发链路同 `gpu_cull`：`RenderSettings` → `Impl::bench_` / 文件静态 `g_dg_info_verbose` → `DgContext::bench` → 各路径。
- **删掉的 env**：`ASG_BENCH`（`modern_path` / `gl_compat_path` 各一处）· `ASG_DG_INFO`（`render_engine` 回调）。
- **⚠️ 配置层没有 `bool`**（实测落盘是 `0`/`1`，与 `trackball` 的 `supports_throw` 同款）⇒ 一律用
  `int8_t` 0/1 中转（`input.read` / `output.write_value<std::int8_t>`），否则读侧语义不清。
- **保留的 env（有意）**：`ASG_SHADER_PATH`（部署路径，像 `PATH`，加载期就要用）·
  `ASG_TEST_OUTPUT_DIR`（只在 tests）· `ASG_SETTINGS_*`（**本身就是配置机制的 env 前缀**）。
- **验收**：`asg_tests` **154/154、2726 断言**；`doc`/`audit`/`gpu_cull_diff`/`gpu_instancing` = **12/12**。

---

## [v7 C19] `V7.2` 收口 —— GPU 剔除改成 `RenderSettings::gpu_cull` + 新门禁 `gpu_cull_diff`（117 → **118**）

**日期**：2026-10-19 ｜ **性质**：**功能 + 质量基建**。

- **删掉环境变量**：`ASG_GPU_CULL` 彻底移除（不该用环境变量做功能开关）。
- **正规开关**：`RenderSettings::gpu_cull`（配置块 `"render"` 段，键 `gpu_cull`，默认 `false` = 零扰动）⇒
  经 `DgContext::gpu_cull` 下发到 `ModernPath`（与 `upload_budget_per_frame` 同一条链路）。
- **示例**：`instancing --gpu-cull` 改走 `WindowTraits::render_settings`（与 `--msaa` 同款），不再 `_putenv_s`。
- **`scene_diff --gpu-cull`**：把开关透传给离屏引擎（GL 自动走属性档 ⇒ **"现代端 GPU 剔除 vs GL 属性档"
  的跨实现对拍正是该能力的判据**）。
- **新门禁 `gpu_cull_diff`**：`--scene instanced --backends vk,d3d12,d3d11,gl --expect-draws 1 --views 3
  --gpu-cull` ⇒ **Passed（9.1s）**；与既有 `gpu_instancing_diff`（不开开关 = 属性档）互补。
- **相机手感**（`instancing` 示例）：`zoom_scale 3.0`（每格 ×0.7）+ `zoom_min_distance_ratio 0.001`
  —— 大场景（启动距离 ≈720）原来要滚 44 格才贴近，现在约 13 格。

---

## [v7 C1] `V7.6` Sanitizers（ASAN）—— CMake 开关 `ASG_SANITIZE` + 实测两个必踩的坑

**日期**：2026-10-19 ｜ **性质**：**构建基建**（不改运行时行为；门禁条数不变 = **116**）。

- **开关**：根 `CMakeLists.txt` 新增 `-DASG_SANITIZE=address`（MSVC）/ `address,undefined` · `thread`（clang）。
  **必须独立构建目录**（改编译 / 链接选项，不能与普通构建混用）。
- **实测坑 1（链接）**：预编译的 `DiligentCore.lib` / `SPIRV-Tools.lib` 未插桩 ⇒ `annotate_vector` /
  `annotate_string` 为 0，而 ASAN 默认设 1 ⇒ **LNK2038 928 处不匹配**。修法 = asg 侧加
  `/D_DISABLE_VECTOR_ANNOTATION /D_DISABLE_STRING_ANNOTATION`（ASAN 主功能不受影响）。
- **实测坑 2（运行）**：`clang_rt.asan_dynamic-x86_64.dll` 不在 PATH ⇒ `0xC0000135`。需从 MSVC
  `bin/Hostx64/x64/` 拷到输出目录（或加 PATH）。
- **验收**：`.build-asan` 全量单测 **154/154、2726 断言** 通过，无 ASAN 报告。
- **边界**：ASAN 覆盖 **asg 自身代码**；DG 预编译未插桩 ⇒ 不覆盖 DG 内部。

**说明**：MSVC 仅支持 ASAN；UBSAN / TSAN 需 clang 工具链（未配置，留待需要时）。

---

## [v6 收官] **条件收官（2026-10-19）—— 活跃剩余 = 0**（剩余项全部按需 / 暂缓 / 待触发）

**日期**：2026-10-19 ｜ **性质**：**文档**（不改代码；门禁条数不变 = **116** = `gpu` **93** + 非 GPU **23**）。

**已达成的（v6 主体）**：`V6.1` 半透明 · `V6.2` 法线 + AO（余切线按需）· `V6.3` 多线程上行 · `V6.4` MSAA ·
`V6.5` 实例化（端到端闭环：`C104` → `C106` → `C107` → `C108`）· `V6.6` 剔除·绕序 · `V6.8` 合规必需三件 ·
`V6.9` normal/occlusion 落盘 · `V6.11` 读侧主体 + `KHR_texture_transform`（`C110`）· `V6.13` Viewport ·
`V6.15` IoOptions · `V6.16` 配置机制（`C91`~`C99`）。

**剩余（全部按需 / 暂缓 / 待触发，无欠账）**：

- `V6.6` 阴影 = **暂缓**（`D105`，延后到「动画 / 蒙皮」之后）；`V6.7` 位通道接线 = **随阴影延后**（无消费者）；
- `V6.2` 切线 = 按需；`V6.8` quantization 写侧 = 无消费者；`V6.10` External Assets / Packaged / GLB v3 =
  先有消费者；`V6.11` 余项（`HALF_FLOAT` / 64 位整型等）= 无消费者；
- `V6.12` ④ 指针捕获 = 跨平台未验；`V6.14` `double_sided_policy` = 待重新触发；
- `B.4`（G3 / G4 / `io`·`nodes` 真迁移）= 移交、不排期。

⇒ **v6 活跃剩余 = 0**（同 v5 的"条件收官"口径）。后续 = **`V7`**（compute / GPU 剔除 demo / 分层·多 bin /
场景数据库候选；见 `backlog.md` 2026-10-17 / 2026-10-19 条）。

---

## [v6 C110] `KHR_texture_transform` 读侧补全（折进唯一 UV，`TT1` = A 路线）

**日期**：2026-10-19 ｜ **性质**：**功能**（`V6.11` 读侧补强 G3；门禁条数不变 = **116**）。

- **现状**：`Material` 的逐通道 `TextureTransform`（7 个通道）此前**已读入**（2026-10-13 P2 审计），但渲染侧
  **未消费** ⇒ 贴图只铺一格。本次把它**折进几何 UV**（唯一一条 UV）。
- **折入口径**（`gltf_read.cpp::effective_uv_transform` / `apply_material_uv_transform`）：只在**实际存在的
  贴图**（该通道有 `image`）之间变换**完全一致**且 `texCoord == 0` 时折入：
  `uv' = offset + R(rotation)·(scale ⊙ uv)`（绕原点逆时针）；**新建 UV 数组**（不改共享源、新指针天然让顶点
  缓存键区分）。不一致 / 多 UV 集 ⇒ **warn + 不折**（UV 与原样逐位相同 = 构造性零扰动）。
- **降级验证**：ToyCar `Fabric` 的 base/normal `[3,3]` 与 occlusion `[1,1]` **不一致** ⇒ 按 `TT3` 不折
  ⇒ 画面与今日逐位相同（`gpu_rg_toycar_*` / `gpu_msaa_diff_toycar` 全绿）。
- **验收**：`asg_tests` **153/153**；`toycar` + `gltf_external_validate` **16/16**。

**收尾已完成**：`TT2` = `decisions.md` **`D107`** + `asg_abi.hlsli` / `asg_abi_gl.hlsli` / `asg_psinput.hlsli`
三处 `uv` 语义注释同步；**Draco primitive** 路径同样折入；**正向单测** `io/gltf.h KHR_texture_transform：
一致变换折进 UV`（`scale (2,1)` ⇒ 断言 UV == scale ⊙ 原 UV，精确乘法）；写侧不产（`TT4` 只读）。

---

## [v6 C109] 逐实例颜色 + `asg_examples/instancing`（百万实例演示 + CPU 分块剔除）

**日期**：2026-10-19 ｜ **性质**：**功能**（`V6.5` 后的能力面；门禁条数不变 = **116**）。

- **逐实例颜色**（`InstancingNode.colors` 可选 `Vec3Array`）：现代三端逐实例属性 `ATTRIB7`，实例缓冲
  stride **40 → 52**（T/R/S + 颜色 12B）；`colors` 空 ⇒ 打包 `(1,1,1)` ⇒ 着色器乘 1 **逐位不变**
  （`scene_diff --scene instanced` 四端 `max=0` 不变）。⚠️ GL 端 16 属性顶格 ⇒ **忽略** `colors`（降级单色）。
- **`asg_examples/instancing`**（程序化，无模型路径）：百万实例 2D 网格立方体场，逐实例 位置/大小/颜色
  各异；**CPU 分块视锥剔除**（tile + `Node::mask`，`--no-cull` 可 A/B）；`-m` 四端 / `--instances N` /
  `--threads N` / `--msaa 4` / `--env`（HDR）+ 标题栏实时 FPS（Viewer 内建）；近平面取小常量修复大场景
  裁剪（`near` 不再随场地尺度放大）。
- **验收**：`gpu_instancing` 7/7（含 `--expect-draws 1`）；`scene_diff --scene instanced` 四端 `max=0`；
  `asg_tests` 全量；示例 `-m vk/gl` 冒烟出窗。

**回写**：`nodes/instancing_node.h`（`colors` 口径）· `backend/vertex_layout.h` / `modern_pipeline.cpp`
（stride + `ATTRIB7`）· `resources/shaders/record_instanced.hlsl`（`inst_c`）· `asg_examples/CMakeLists.txt`。

---

## [v6 C108] `V6.5` 余项：**读侧产 `InstancingNode`（双轨）** —— 实例化资产进主路径拿"一次提交"收益

**日期**：2026-10-19 ｜ **性质**：**功能**（`V6.5` 端到端收口；门禁条数不变 = **116**）。

- **双轨读法**（`gltf_read.cpp`）：`EXT_mesh_gpu_instancing` 不再**一律展开**成 N 个 `MatrixTransform` ——
  **单 `Geometry` 且无自定义 shader** ⇒ 产**一个 `InstancingNode`**（四端一次提交画 N 实例，拿绘制收益）；
  其余（多 primitive 的 `Group` / 带自定义 shader）⇒ 展开兜底（`I3`：逐实例属性只喂内置 VS）。
- **只落原始数组**：`read_instance_attributes` 返回 T/R/S 三数组（不合成矩阵、不归一化四元数），渲染侧
  在用的时候归一/合成、写出侧原样落盘 ⇒ **round-trip 保真**。
- **写出**（`gltf.cpp::build_node`）：`InstancingNode` ⇒ 直接写 `mesh` + `attributes` 三 accessor（缺省
  分量按单位值补齐），跳过 children（mesh 已由扩展引用）；无法无损写出 ⇒ 退回普通组。
- **包围盒**（`nodes/compute_bounds.cpp` + `scene_diff` / `model_viewer` 的 `collect_bounds_rec`）：逐实例
  `T·R·S` 都计入（否则实例铺开的范围会漏掉、相机取景过窄）。
- **验收**：`asg_tests` **153/153**（`io/gltf.h 实例化` 用例改为断言"读回一个 `InstancingNode` + 逐实例
  T/R/S 合成一致"）；`gltf_external_validate_instancing`（官方校验器）**通过**；`gpu_instancing` **7/7**
  （四端 `max=0` 不变）。

**回写**：`reference/gltf_support.md`（§2/§3.1 读侧口径）· `planning/instancing.md`（§10 读侧项收口）·
`planning/roadmap_v6.md`（`V6.5` 余项）· `decisions/backlog.md`（对应条目转已落地）。

---

## [v6 C107] `V6.5` 步 3（路线 A）**GL 端**：不折入世界矩阵的实例化旁路（`V6.5` 实例化**四端齐**）

**日期**：2026-10-17 ｜ **性质**：**功能（步 3 收口）+ 排障**（门禁条数不变：**116** = `gpu` **93** + 非 GPU **23**）。

- **实例化版 GL VS**（`record_vs_gl_instanced.hlsl`，新）：顶点属性**局部**（不折入 world，N 个实例才能
  共享同一份缓冲）+ 3 个**逐实例率** `float4`（槽 1，stride 48，`ATTRIB13/14/15`）承载 `W_i = parent·T·R·S`
  的 4×3 部分（CPU 预乘）。GL 没 per-draw uniform 通道（不重放）⇒ 父级 `world` 无处可传、属性又只剩 3
  余量（现 13 / 上限 16）⇒ **只能**整槽传矩阵。布局顶格 16 = `verification/instancing.md` P7 实测依据。
- **实例矩阵缓冲**（`geometry_cache.h/.cpp`）：`ensure_instance_matrices` 逐实例打 `W_i` 4×3 行主序
  （48 B/实例）；键含**父级 world 位模式**（与顶点缓冲的区别：合成结果含父级 ⇒ 父级变了要重打）；
  脏检查 = 三 `ModifiedCount` + 实例数。
- **绘制接线**（`scene_pipeline.cpp` / `gl_compat_path.cpp`）：惰性实例化 PSO 变体（多三个逐实例元素 +
  另一支 VS）+ 槽 1 绑定 + `DrawIndexed(NumInstances = N)`；fail-closed（带自定义 shader 的几何 / 实例
  缓冲未建 / PSO 建失败 ⇒ 跳过该 draw）。`GlCompatPath::supports_instancing()` ⇒ **`true`**。
- **⚠️ 根因排障（本步最大坑）**：DG GL 后端的 HLSL→GLSL 转译（`HLSL2GLSLConverterImpl`）**不重写矩阵
  构造器** ⇒ HLSL `float3x3(v0,v1,v2)` 按行填 vs GLSL `mat3x3` 按列填 ⇒ 转译后矩阵被**转置**、
  `mul(a,p)` 算成 `aᵀ·p`（实例化档位置/法线全错、DG 零报错）。修复 = 该 VS 彻底去掉矩阵：world 逐分量
  点积、法线走伴随矩阵点积。见 `troubleshooting/gl_backend.md` §8.18。
- **验收**：`scene_diff --scene instanced --backends vk,d3d12,d3d11,gl` ⇒ 四端 `[replica] expanded vs
  instanced` **`max=0` 逐像素相同**（强于 §7-② 预留的 ≤1 档）、`[cross-impl] vk vs gl max=1` ⇒ **PASSED**；
  `ctest -R gpu_instancing` **7/7**（`gpu_instancing_diff` 现含 GL、`--expect-draws 1`；`gpu_instancing_diff_gl`
  从"GL 展开档"升级为"GL 实例化档"）。回归：非实例化几何不碰新 VS ⇒ 既有 GL 画面零扰动。

**回写**：`verification/instancing.md`（补 P6 规模档 / P7 矩阵整槽实测）· `troubleshooting/gl_backend.md`
（§8.18 转置根因）· `planning/instancing.md`（§10 步 3 收口）· `planning/roadmap_v6.md`（`V6.5` 行）。

**下一步**：`V6.5` 实例化四端齐 —— 余项按 `roadmap_v6.md` §C 批次 4 顺序（`V6.6` → `V6.7`）。

---

## [v6 C106] `V6.5` 步 2（路线 A）**阶段 C/D**：现代三端实例化接线落地（`V6.5` 步 2 完成）

**日期**：2026-10-16 ｜ **性质**：**功能（步 2 收口）+ 门禁**（条数：**116** = `gpu` **93** + 非 GPU **23**）。

- **实例缓冲**（`geometry_cache_modern.h/.cpp`）：逐实例 `T/R/S` 由 CPU 打包成**交错 40 B**（偏移 0/12/28）⇒
  `USAGE_IMMUTABLE` 顶点缓冲，纳入几何缓存既有三件套（键 = 三数组数据指针 / 脏检查 = 三 `ModifiedCount`
  + 实例数 / 保活 = 条目持数组）。与顶点缓冲的**关键差异**：逐实例数据是**可动数据** ⇒ 变了就重建，
  **故意不进**分帧额度。新增 `find_instances`（**只查不建**）+ `InstanceProbe` 共用查询件（建/查同源算术）。
- **绘制接线**（`modern_path.cpp`）：阶段 1d 预热实例缓冲（主线程唯一创建点）+ 阶段 1b 额外预热实例化
  PSO 的 per-material SRB；`draw_item` 走实例化档时绑**槽 1**、用 `pso_instanced`、`NumInstances = N`；
  **fail-closed**：带自定义 shader 的几何 / 实例缓冲未预热 / 实例化 PSO 建失败 ⇒ 跳过该 draw（**不**退回
  普通档 —— 槽 1 无人读时重复画 N 遍）。`ModernPath::supports_instancing()` ⇒ **`true`**（GL 仍 `false`）。
- **透明排序键**（`scene_collect.h::sort_origin`）：实例化项用逐实例平移的**聚合 AABB 中心**（一个 draw
  覆盖 N 个位置 ⇒ 给它一个原点）；非实例化项**逐位不变**。非 VSG 的"包围球"（那需要应用提供 bound）。
- **判据 ① 的载体**：`RenderEngine::last_draw_calls()`（本帧**提交**的 `Draw`/`DrawIndexed` 次数；
  并行按 worker 分槽汇总）+ `scene_diff --expect-draws N`；无顶点几何改计入 `skipped_draws` 以保住
  "返回值 true ⇔ 恰好一次提交"的口径。
- **验收**：全量构建 0 error；**新增 3 条门禁** —— `gpu_instancing_diff`（现代三端，`--expect-draws 1`
  = 判据 ①；同端 replica = 判据 ②）、`gpu_instancing_diff_meta`（`WILL_FAIL` = 判据 ③ 元断言）、
  `gpu_instancing_diff_gl`（GL 展开档 vs VK 实例化档）。实测：**同端 `max = 0` 逐位相同**（强于
  §7-② 预留的 ≤1 档）；实例化档提交 **1** 次 vs 展开档 **8** 次（反例 `--expect-draws 8` 必判失败）。
  回归：`gpu_rg_{grid,materials}_t{0,4}`、`gpu_upload_stress_budget_meta`、`gpu_t1_params_identity` 全绿。

**回写**：`planning/instancing.md`（§7 判据落地 + §10 步 2 收口 + 新增 §10.2 落地口径真源）
· `planning/roadmap_v6.md`（`V6.5` 行）· `AGENTS.md` / `verification/README.md`（门禁条数 90→93 / 113→116）。

**下一步（步 3）**：GL 端不折入世界矩阵的实例化路径 + 实例化版 GL VS ⇒ 四端齐。

---

## [v6 C105] `V6.5` 步 2（路线 A）**阶段 A/B**：`asg::InstancingNode` + 收集层两种落法（绘制接线待续）

**日期**：2026-10-16 ｜ **性质**：**功能（半程）+ 单测**（门禁条数不变：**113** = `gpu` **90** + 非 GPU **23**）。

- **新节点类型**（`include/asg/nodes/instancing_node.h` + `src/nodes/instancing_node.cpp`）：
  `InstancingNode : Inherit<Group, InstancingNode>`，持逐实例 `translations`(Vec3Array) /
  `rotations`(Vec4Array) / `scales`(Vec3Array)（**均可空** = 该分量取单位值），
  `instance_count()` = 非空者取**最小**（≠0 才画）；含 `read/write/compare/clone/class_name`。
  不引入新 Visitor 重载（`Group` 派生 ⇒ 自动 `apply(Group&)` 降级派发）。
- **收集层**（`src/backend/scene_collect.h`）：`DrawGeometry` 增 `const InstancingNode* instancing`
  （非空 ⇒ 该项一次提交画 N 实例，`world` = 该实例组**父级**世界矩阵）；新增
  `collect_instancing` + `instance_matrix(i)`（`T·R·S`，**与读侧 `read_instance_matrices` 同口径**）。
  两种落法由**路径能力**决定：支持 ⇒ 收**一个**项带逐实例数据；不支持 ⇒ **展开**成 N 项
  （`world *= M_i`，GL 过渡桥，步 3 删）。
- **路径能力开关**（`render_path.h` / `record_traversal.cpp`）：`RenderPath::supports_instancing()`
  **默认 `false`（fail-closed）** —— ⚠️ **现代三端的槽位/PSO/VS 尚未接线（阶段 C/D），故四端当前
  一律走"展开"档：画面正确、零回归，但**没有**一次提交收益**。接线完成后再把 `ModernPath` 打开。
- **io 注册**：`ObjectFactory` 补 `Vec4Array`（`ROTATION` 的落点）+ **`MatrixTransform` / `InstancingNode`**
  （公共节点类型按类名重建 —— 前者一直是洞：写出含变换的场景后读不回来）。
- **判据**：新增 `[nodes][instancing]` 两用例（`tests/nodes/instancing_node_test.cpp`）——
  ① 实例数口径（三数组取最小 / 单数组 / **全空 = 0**）；② ascii round-trip（三数组逐元素 + 子节点
  完整恢复 + 双向 `compare == 0`）+ clone 两档（默认**浅拷贝**共享子对象；`Duplicate` 预登记后深拷贝）。
- **验收**：全量构建 0 error；单测 **153 用例 / 2675 断言**（+2 用例）；非 GPU **23/23**。
  `gpu` 组**未跑**（本阶段不动渲染路径 —— 见上条 `supports_instancing()` 默认 false）。

**回写**：`planning/instancing.md`（§10 步 2 标注进行中 + §14 命名条落地）· `planning/roadmap_v6.md`（`V6.5` 行）
· `reference/gltf_support.md`（实例化行）。

**下一步（步 2 剩余）**：`ModernPath` 实例率槽（`PER_INSTANCE` 顶点缓冲 + `NumInstances=N` + 单列实例化
PSO + `record_instanced.hlsl` 的内置 VS 合成）⇒ 再翻 `supports_instancing()`；随后步 3 = GL 旁路。

---

## [v6 C104] `V6.5` 步 1（路线 C）：实例化**数据侧**落地（读展开 / 写折叠 + 官校门禁）

**日期**：2026-10-16 ｜ **性质**：**功能 + 门禁**（新增 1 条 `external` 官校用例 ⇒ 全量 112 → **113**；`gpu` **90** 不变）。

- **读侧**（`src/io/gltf_read.cpp`）：`EXT_mesh_gpu_instancing` 进 `kSupportedExtensions` ⇒ **消掉"硬拒"**
  （此前真实资产 `DamagedHelmetGpuInstancing.gltf` 因把它写进 `extensionsRequired` 而**整份读不进来**）；
  逐实例 `TRANSLATION` / `ROTATION` / `SCALE`（含量化反量化、缺省 = 单位变换、`ROTATION` 为 `VEC4`）
  ⇒ **展开**成 N 个 `MatrixTransform`（各挂**同一份** mesh）—— **零渲染改动，今天就画得对**。
- **写侧**（`src/io/gltf.cpp`）：**反向折叠**（`fold_instancing`）—— 子节点是「**≥ 2 个** `MatrixTransform`、
  各自**恰好 1 个**子节点、且都指向**同一份** `Geometry` 对象」⇒ 折回扩展（该 node 写 `mesh` +
  `extensions.…attributes` 三个 accessor）+ 根级 `extensionsUsed`（字母序首项）。判据刻意收窄：
  出现**第二种几何** / 只有**一个**子节点 / 矩阵**镜像或退化**（行列式 ≤ 0、`decompose` 失败）**一律不折**。
  连带 `build_accessor` 补 `VEC4`（`ROTATION` 是四元数，四分量全要）。
- **判据**：① 官方校验器新用例 **`gltf_external_validate_instancing`**（`numErrors = 0`）；② **往返** +
  **折叠稳定**（读回 3 实例、逐实例矩阵一致（容差）；对**读回的树**再写一次仍是**一个** node 且逐字节确定）；
  ③ `extensionsRequired` 形态（真实资产写法）**不再拒读**；④ **零扰动**（不同几何 / 单子节点都不得误折）。
- **验收**：**全量构建 0 error**（库 + 测试 + 示例 + 验证工具）；单测 **151 用例 / 2646 断言**（+1 用例 / +61 断言）；
  **非 GPU 23/23**（`external` 13 条含新用例）；**`gpu` 90/90**（整组 **408.3 s**，2026-10-16，**全量重链接后**复跑）。
  门禁规模 **113** = `gpu` **90** + 非 GPU **23**。

**回写**：`planning/instancing.md`（§0 / §10 步 1 打 ✅）· `planning/roadmap_v6.md`（`V6.5` 行 + §E）·
`reference/gltf_support.md`（支持清单 **11 → 12** 个扩展）· `docs/verification/README.md` §6 ·
`AGENTS.md`（门禁数）· `asg_scene_graph/tests/README.md`。

**未做**：步 2 / 步 3（路线 A：新节点类型 `asg::InstancingNode` + 逐实例槽 + 实例化 GL VS）——
绘制收益（N 实例**一次提交**）；`I4` 仍待重拍（规范 `should` 要求写 `extensionsRequired`）。

**详见**：`docs/planning/instancing.md` §10。

---

## [v6 C103] `V6.5` 的 `I0` 探针跑通：实例化四端全绿（含 **GL 顶点缓冲按 draw 重放**）

**日期**：2026-10-16 ｜ **性质**：**探针 + 门禁**（新增 `instancing_probe`；+4 条 `gpu_instancing_*` ⇒ `gpu` 86 → **90**，全量 108 → **112**）。

- **新增** `asg_verification/instancing_probe/main.cpp`（**不经 asg 封装、直链 DG 四后端**，与 ddx / msaa /
  upload 探针同分类），5 条判据：`P1-instance-attrs`（**两个** `PER_INSTANCE` 槽 + `DrawIndexed(NumInstances=3)`，
  **像素级**校验）/ `P2-instance-rebind`（**同 PSO 连换实例缓冲**）/ `P3-instanced-pso-noninstanced` /
  `P4-dual-layout-pso` / `P5-normalized-instance-attr`。
- 注册门禁 `gpu_instancing_{d3d11,d3d12,gl,vk}` **4 条**（实测 ≈2.1 s，**四端全绿**）；事实表
  `docs/verification/instancing.md`（方法 / 数据 / 边界 / 复核触发条件）。

- ⭐ **同 PSO 连续两次实例化 draw、各自换实例缓冲 —— 四端都按 draw 生效（含 GL）** ⇒
  `troubleshooting/gl_backend.md` §8.3 的"不重放"限制**不含顶点缓冲** ⇒ **GL 旁路粒度不必退化为
  "每 draw 一 PSO"**（`I0`-② 的答案，直接决定 GL 侧实现形态）。
- 逐实例元素**属 PSO 维度**（换布局只多一份，**非**乘性膨胀）；带逐实例元素的 PSO 也能跑 `NumInstances=1`。
- 归一化整型（`VT_UINT8` + `IsNormalized`）逐实例属性四端传值正确（对应规范允许的 BYTE/SHORT normalized
  `ROTATION`）。
- **规范原文已核**（`extensions/2.0/Vendor/EXT_mesh_gpu_instancing/README.md`）：`WorldPosition =
  NodeWorldXform * InstanceXform * VertexPosition`；状态 = **Complete, Ratified**（虽在 `Vendor/` 目录）；
  `count` **必须**一致；⚠️ **规范用 should 要求把该扩展写进 `extensionsRequired`**（该扩展**无非实例化
  回退机制**）⇒ **`I4` 待重拍**。三方实现（three.js / Babylon）与原文一致。

**回写**：`planning/instancing.md`（§10 前置 / §11 逐条结果 / §14.2 原文已核 / §14.3 中 ⑥ 仍未做 /
§14.4 的 `I4` 待重拍 + `d` 已定）· `planning/roadmap_v6.md`（`V6.5` 行 + §E 交接）·
`docs/verification/README.md`（探针登记 + 条数）· `AGENTS.md`（门禁 90 / 112）。

**未做**：⑥ 官方校验器对实例化的校验强度（需一份带该扩展的资产；等写侧或手工造）。

**详见**：`docs/verification/instancing.md`。

---

## [v6 C102] `reference/gltf_support.md`：**glTF 支持清单**（核心 + 扩展 / 暂不支持 / 桥能补什么）

**日期**：2026-10-16 ｜ **性质**：**纯文档**（事实登记；**零代码改动、门禁数不变 = 108**）。

**变更**：

- **新建** `docs/reference/gltf_support.md`（事实速查）：① 核心规范逐项（容器 / buffer / accessor·几何 /
  图片·采样器·纹理 / 材质 / 场景图·相机）**分列读 vs 写**；② 扩展总表 —— **已支持 11 个**
  （`KHR_lights_punctual` · `KHR_materials_emissive_strength` · `KHR_node_visibility` · `EXT_texture_webp` ·
  `KHR_texture_basisu` · `KHR_draco_mesh_compression` · `EXT_meshopt_compression` · `KHR_mesh_quantization` ·
  `KHR_texture_transform` · `KHR_materials_unlit` · `KHR_materials_sheen`），并标注其中哪些**已入库但着色层
  未消费**；③ 官方 **Ratified 里未支持**的 15 项 + Multi-Vendor / In-progress / Vendor 节 + 未注册的
  `EXT_texture_avif`；④ **「桥能补什么」= 只有非 glTF 格式**（`D102` 2026-10-16 修订后**扩展不归桥**；桥当前
  已摘除 ⇒ 现今为**空集**）；⑤ 依赖矩阵 + 门禁指针。
- **登记**：`docs/README.md`（§2 目录结构 + §3 文档清单）· `AGENTS.md` §3（`reference/` 行）。
- **口径**：本页**不承载细节**，逐项论证一律指针到 `planning/target_format_mapping.md` 与各评估页；快照日期
  2026-10-16（源码 `HEAD` + Khronos 注册表同日联网核）。

**判据**：读侧 11 个扩展 / 写侧 5 个扩展与 `src/io/gltf_read.cpp:138-148` 与 `src/io/gltf.cpp` 常量区一致
（页内逐条带 `文件:行` 证据）；「不读动画 / 蒙皮 / morph / `TANGENT`」与 `include/asg/io/gltf.h:222` 一致。

**详见**：`docs/reference/gltf_support.md`。

---

## [v6 C101] glTF 扩展**归属判据修订**：默认归**库本体**（`D102` 重定 / `V6.5` `I5` 收口）

**日期**：2026-10-16 ｜ **性质**：**决策 + 口径回写**（**零代码改动、零依赖变更、门禁数不变 = 108**）。

**变更**：

- **判据**（`decisions.md` **`D102`** 原地修订）：原「**是否 Khronos 注册（Ratified）的 glTF 扩展**」**作废**；
  现行 = 「**本体的 `nodes` / 贴图 / 几何等数据结构与渲染机制能否承载该扩展**」—— **能承载 ⇒ 库本体**
  （**默认值**，因目标是**全面支持 glTF**）；**实在承载不了**（需引入本体没有的领域概念 / 运行时求值·交互 /
  解析**非 glTF** 格式）⇒ 才考虑**桥 / assimp / 三方扩展**。「是否注册（Ratified）」「传递依赖脏」
  **降级为优先级 / 排期依据**。
- **归属随之更新**：① `EXT_mesh_gpu_instancing`（`Vendor/`）⇒ **库本体** = `V6.5` 的 `I5` **收口**（消解
  `C100` 点名的口径冲突）；② `EXT_texture_avif` 由**桥**改判**库本体**（**只改归属、不改排期** —— 仍按
  「无消费者不补」不做）；③ **非 glTF** 格式（obj / fbx / dae / 3ds / ply / stl）**进不了库** —— 多格式解析
  才是"本体承载不了"的一类 ⇒ 属 assimp / 桥的地盘（桥重启条件不变）。
- **用户原话**：「**GLTF扩展归属主体在 asg 中, 因为要全面支持 GLTF; 碰到实在无法用 asg 本体的 node/贴图等
  支持的技术, 才考虑用桥/assimp/三方扩展来处理**」。

**回写**：`decisions.md` `D102` · `backlog.md`（新条「2026-10-16：glTF 扩展归属判据修订」+ 旧条
「2026-10-13 图片容器类扩展的归属」就地标注作废）· `AGENTS.md` §4 判据句 · `planning/instancing.md`
（`I5` 收口）· `planning/roadmap_v6.md`（`V6.5` 行 + §E 交接）· `planning/texture_webp.md` ·
`texture_basisu.md` · `target_format_mapping.md` · 源码 / 测试注释（`src/io/geometry_codec.h`、
`src/io/gltf.cpp`、`src/io/gltf_read.cpp`、`include/asg/io/gltf.h`、`include/asg/io/io_options.h`、
`src/CMakeLists.txt`、`tests/io/gltf_test.cpp`）。

**判据**：`decisions.md` `D102` 与 `AGENTS.md` §4 表述一致；仓内「Ratified ⇒ 归库 / 未注册 ⇒ 归桥」的**旧
口径零残留**（`backlog.md` 历史条与 `texture_*.md` 的注册表 / 校验器核实证据按"历史证据"保留，已就地标注）。

**详见**：`docs/decisions/backlog.md`「2026-10-16：glTF 扩展归属判据修订」。

---

## [v6 C100] `V6.5` 评估页：实例化（`EXT_mesh_gpu_instancing`）—— 待拍板 `I1`~`I5`

**日期**：2026-10-16 ｜ **性质**：**纯文档**（评估页，**零代码改动** —— 依据 `roadmap_v6.md` §C.3 评估门槛：本条会改 PSO / 绘制维度）。新增 `planning/instancing.md`；门禁数**不变** = 108。

1. **两条决定性问题已定论（均带源码证据）**：① **四端 `InstanceDataStepRate` 全 ENABLED**（D3D11/D3D12 `EngineFactoryD3DBase.hpp:239`、GL `RenderDeviceGLImpl.cpp:823` + 真 `glVertexAttribDivisor` `VAOCache.cpp:327`、VK `EngineFactoryVk.cpp:1150`；仅 WebGPU 禁用）⇒ **没有"GL 结构性不可行"这一刀**（与 `V6.3` 相反）；② ⚠️ **GL"世界矩阵折入顶点"与实例化正面冲突** —— 顶点缓冲键**含世界矩阵的位模式**（`geometry_cache.h:62-73`）⇒ 今天"同几何挂不同 `MatrixTransform`"**已经各存一份完整顶点缓冲**（GL 是收益最大、改造也最大的一端）。
2. **现状是"硬拒"而非"跳过"**：真实资产 `DamagedHelmetGpuInstancing.gltf` 同时进 `extensionsUsed` + `extensionsRequired`，而本仓对 `extensionsRequired` 里的未支持扩展 `return nullptr`（`gltf_read.cpp:2585-2591`）⇒ **该资产今天整份读不进来**。写侧机制齐备（**节点级 `extensions` 合并 helper 已有** = `gltf.cpp:370-378`，先例 = `KHR_node_visibility` / `KHR_lights_punctual`），`extensionsRequired` 不写。
3. **参照实现**：**VSG 1.1.16 走的是"两个新节点类型 + 一条独立通道"**（`vsg::InstanceNode`：4 个逐实例 `BufferInfo` + 单 child、**自身不进矩阵栈**；配 `vsg::InstanceDraw` / `InstanceDrawIndexed`），其自述的**四条子树约束**（不得含 Transform / Culling / 嵌套实例节点 / 普通几何叶子）值得照抄。
4. **三条路线**：**A** 逐实例属性（四端可行，VSG 同款）/ **B** `SV_InstanceID` + GPU 缓冲（撞 `gl_backend.md` §8.3 的 per-draw 不重放 + 碰契约 ⇒ **建议不采用**）/ **C** 只做数据侧（读**展开**成 N 个 `MatrixTransform` / 写**反向折叠**，**零渲染改动**）⇒ 评估页**建议 `C` → `A` 分期**；契约面按 `V6.2` 同款降险（**只喂内置 VS ⇒ 不碰 T1**）。
5. **判据 5 条**（提交次数对照 / 与"展开场景"等价性 `max=0` / `WILL_FAIL` 元断言 / 校验器+往返 / 零扰动）+ **§11 探针 `I0` 5 项（未做）**。
6. **⚠️ 另点名一处口径冲突**（本页不擅改决策账本）：`EXT_mesh_gpu_instancing` 在 Khronos 仓的 **`Vendor/`** 目录，而 `D102` 的归属判据按字面是"**Ratified**"⇒ 会被判到**桥**，但**桥已摘除**（`C64`）⇒ 无处落 ⇒ 建议在 `D102` 上补注（= 拍板点 `I5`）。
7. **规范来源诚实标注**：本次**未联网核 Khronos 原文**（访问超时）⇒ 形态以 **Cesium Native schema + three.js 读写两侧 + 两份真实资产 + VSG** 四份本地参照交叉为准；**唯一未拿到原文依据的一条**（逐实例 TRS 与节点自身 TRS 的**合成次序**）已单列为探针 `I0`-④，未当已核结论。

8. **同日补档（用户口径「参考着来」+「整体看 DG 和 VSG，非必要不讨论」）**：`planning/instancing.md` **§3 补成 VSG 完整竖切档案**（接线点 8 处 / 三步机制 / **未完成痕迹 5 条** / "抄什么·不抄什么" —— ⚠️ VSG 的**"专用叶子命令"不抄**，asg 是数据式收集）；新增 **§14「仍不确定的清单」**；并修正一处口径 —— GL **属性预算**：不压缩的 `T/R/S` 三属性 = **13+3 = 16 顶格、零余量**（压成 `float4×2` ⇒ 15）。
9. **口径一次性落定（照 DG / VSG，不再逐条问）**：`I1` 路线 = **A**；`I2` 落点 = **新节点类型**；`I3` 契约面 = **只喂内置 VS**（VSG 把逐实例数组绑固定槽 6..9 + 需专用 ShaderSet ⇒ 实例化本就是专用管线）；`I4` 写侧 = **默认只进 `extensionsUsed`**（读侧必须认 `required` 写法）；命名 = **`include/asg/nodes/instancing_node.h` + `asg::InstancingNode`**（合 `C6` 的"文件随主类型名"）；**透明队列排序键 ⇒ 新增 §4.1 定论** —— ⚠️ **DG 根本不做深度排序**（`GLTF_PBR_Renderer.cpp:567-572` 只按 `OPAQUE→MASK→BLEND` 分组，留 `TODO: depth sorting`）、**VSG 用包围球中心**（`DepthSorted.h:21-35`，bound 由使用方提供）⇒ **非实例化 draw 键的取法不动**（保住 `V6.1` 逐位判据）、**实例化 draw 用"实例组聚合包围球中心"**、**不拆实例**；`DrawItemData.world` **语义不变**（= 实例组的父级世界矩阵，240 B 载荷零改动）；GL 粒度**默认只让实例化几何走旁路**（以 `I0`-② 探针为准）；逐实例包围体/剔除 **明确不做**。**唯一仍待用户一句话 = `I5`（`D102` 归属口径）**。

**详见**：`planning/instancing.md`；`planning/target_format_mapping.md` §2.6 / §5.2。

---

## [v6 C99] `V6.16` `C6` 落地：io 改名 `IoOptions`（类 + 文件 + 自由函数）

**日期**：2026-10-16 ｜ **性质**：**代码 + 文档**（纯机械改名，**零行为变化**）。门禁数**不变** = 108。依据 = `decisions.md` **`D106`** ① + 设计页 §8 `C6` / §9.3-C5（**边界①②已拍**）；承接 `C97` / `C98` ⇒ **`V6.16` 的 `C0`~`C6` 到此全部落地**。

1. **改名三件（用户拍板 = 边界①②）**：① 类型 `asg::Options` → **`asg::IoOptions`**；② **文件名一并改**（"文件随主类型名"合仓惯例，同 `gltf_reader_writer.h` / `render_settings.h`）—— `include/asg/io/options.h` → `io_options.h`、`src/io/options.cpp` → `io_options.cpp`、`tests/io/options_test.cpp` → `io_options_test.cpp`（测试 tag 第 2 层 = 文件面，随之改 `[io_options]`）；③ 自由函数 `prepend_path_to_options_if_required` → **`prepend_path_to_io_options_if_required`**。
2. **`class_name()` / ObjectFactory**：返回 **`"asg::IoOptions"`**（`io_options.cpp:41`）⇒ 剥前缀兜底 key 随之 = `"IoOptions"`；**无需改注册代码** —— key 由 `type_name<T>()` 生成、随类名自动跟随，且 `IoOptions` 本就**不由库默认注册**（消费方按需 `add<T>()`）。
3. **规模（实测）**：代码 **43 个文件**（库 39 + 示例 1 + 验证工具 2 + `src/CMakeLists.txt`）、文档 **12 个**。⚠️ 三处**有意不动**：验证工具 `scene_diff` / `upload_probe` / `upload_stress` 各自**本地的 `struct Options`**（工具 CLI 选项，与 io 无关，只改其中的 `asg::Options`）；`planning/archive/**` 与 `audit/**`（历史快照与审计工作区）；文档里的「**`Options` 机制**」草稿名与用户原话。
4. **VSG 对照口径**：与 VSG 的**逐字名对照至此断开**（VSG = `vsg::Options` / `prependPathToOptionsIfRequired`）—— 已在 `reference/vsg_migration/08_io_mapping.md`「Options → `IoOptions`（阶段 5）」**补一条「asg 改名」**（理由 / 代价 / 破坏面实测都记在那里）。
5. **破坏面 = 0（兑现 `P3`）**：类名只出现在代码与文档里，仓内**零**含该类名的已落盘序列化资产 ⇒ 不破坏任何产物。
6. **验收**：全量构建 **0 error**；单测 **150 用例 / 2585 断言**（与 `C98` 逐位相同 —— 只改名、未增删用例）；非 GPU **22/22**；**GPU 86/86**（368.7 s）。

**详见**：`planning/config_options.md` §3.1 / §8 `C6` 行 / §9.3-C5；`reference/vsg_migration/08_io_mapping.md`。

---

## [v6 C98] `V6.16` `C5` 落地：判据固化（对每个已登记块自动跑）+ 判据 4 第三支收口

**日期**：2026-10-16 ｜ **性质**：**代码 + 测试 + 文档**（`config` 域 `find<T>` 补一支 / `JsonInput` 修一处误报 / 新增判据固化套件）。门禁数**不变** = 108（新用例落在既有 `asg_config` 组内）。依据 = `decisions.md` **`D106`** + 设计页 §7 五条判据；承接 `C91`~`C97`。

1. **判据 4 第三支（段内键未知）收口**（设计页 §9.3-C7 的"尚未自动 warn"）：`Settings::find<T>` 读完块后遍历 `JsonInput::unconsumed_keys()` ⇒ `warn("段 [x] 里的键 [y] 未被块识别 ⇒ 忽略")`。**牙齿**：值约定是"键缺失 = 保持块内默认值"⇒ `{"sampl_count":4}` 这种**拼错**与"根本没写这个键"在运行时**长得一模一样**（都得到默认值），而"零扰动"又让一切看起来正常 ⇒ 没有这条告警，拼错的键会**静默**失效。
2. **顺带修一处真误报**：`JsonInput::match_property_name` 的 `null` 分支原先**不记已认领** ⇒ 显式 `null` 的**已知**键会落进 `unconsumed_keys()` ⇒ 同一个键报两遍，且第二遍说的是"未识别的键"（把"写了 null"与"拼错键名"混为一谈 —— 告警最容易被忽略的失效方式）。
3. **判据固化（`tests/config/block_judgement_test.cpp`）**：判据 1 / 4 / 5 从"每个块各写一遍断言"改为**按块跑的模板套件**（块只提供样本：非默认组 / 只改**一个**键的另一组 / 两类坏输入 / 段名错拼），并把**判据清单与 `k_block_names` 用 `static_assert` 锁死** ⇒ 新增配置块必须同时进两份清单，否则**编译失败**（固化要的不是"多一条断言"，是"**不许漏**"）。另补 4d：**已知键 + `null`** ⇒ 视为缺失且**不得**被误报成未知键。
4. **反证（判据自身的牙齿，本轮实测）**：① 注掉 `find<T>` 的告警 ⇒ 4b 红（两个块各 1 条断言）；② 注掉 `null` 的已认领记账 ⇒ 4d 红（同上）；两处还原后复绿。
5. **验收**：全量构建 **0 error**；单测 **150 用例 / 2585 断言**（+1 用例 / +46 断言）；非 GPU **22/22**；**GPU 86/86**（342.9 s）= 判据 5「零扰动（构造性）」的现场证据。

**详见**：`planning/config_options.md` §7 / §8 `C5` 行 / §9.3-C7；`asg/config/settings.h`（`find<T>` 的判据 4 注释）。

---

## [v6 C97] `V6.16` `C4` 落地：`io::Options` 砍 4 个孤儿字段 + Trackball 缩放下限护栏

**日期**：2026-10-16 ｜ **性质**：**代码**（`io` 域删字段 / `app` 域加护栏与配置键 / 清单回写）。门禁数**不变** = 108。依据 = `decisions.md` **`D106`** + `config_options.md` §12 两项**拍板**；承接 `C93` / `C94` / `C96`。

1. **`io::Options` 砍 4 个零消费者字段**（`V6.15`）：`file_cache` / `map_rgb_to_rgba_hint` / `scene_coordinate_convention` / `format_coordinate_conventions`（**两个坐标字段成对删**）—— 全仓只在构造 / 拷贝构造 / `compare` 里自引用；宿主是**多格式数据桥**（`C64` 已整体摘除）或从未落地。构造函数里的"各格式坐标系约定默认表"一并删除（`.obj`/`.dae`/`.stl` 这些键在本库已不可能出现）；顺手去掉 `options.h` 对 `<map>` 与 `maths/transform.h` 的依赖（头自足）。
2. **Trackball 缩放下限护栏**（`V6.12` ③）：VSG 原版 `zoom` **无下限** ⇒ 连续拉近让 eye **穿过** center（`center-eye` 反向 ⇒ look_at 退化；实测在 `model_viewer` 上拖几格就"画面翻过来/被近平面剖开"）。护栏 = 把**新距离**钳在**参考距离**的 `zoom_min_distance_ratio` 倍（默认 **1%**，`0` = 关 = 严格 VSG 行为）；`ratio > 1`（一步冲过 center）也一并钳住 —— 钳"距离"而非钳"ratio"，否则逐帧拉近的拖拽/惯性路径会随帧长漂。**参考距离**在每次"重新摆位"时刷新：构造 / `set_camera` / `set_viewpoint`（⇒ 换模型、切近景视点后下限跟着走）。
3. **配置通道**：`TrackballSettings` 补第 6 键 `zoom_min_distance_ratio`（默认 `0.01`，与 `Trackball` 成员默认值逐项一致 = 零扰动前提）+ `read`/`write` + `Trackball::{apply,capture}_options` 收放。
4. **验收**：全量构建通过；单测 **149 用例 / 2539 断言**（新增 `[zoom]` 4 段 —— 钳住 / 方向不翻 / 设 `0` 即关 / 参考距离随 `set_viewpoint` 刷新）；非 GPU **22/22**；**GPU 86/86**（347.8 s）。

**详见**：`planning/config_options.md` §8 `C4` 行 / §12；`asg/app/trackball.h` 差异表（+1 条）与 `trackball_settings.h`。

---

## [v6 C96] `V6.16` `C3` 余项收口：命令行样板收成一份（`config::CommandLine` + `asg::backend_from_name`）

**日期**：2026-10-16 ｜ **性质**：**代码**（`config` 域 +1 头 +1 源 +1 测试 TU；`backend` 域 +1 函数；三示例 + 四验证工具改道）。门禁数**不变** = 108（新用例归入既有 `asg_config` 组）。依据 = `decisions.md` **D106**；承接 `C93` / `C94`。

1. **`config::CommandLine`（新，消费式）**：`value()` / `has()` 命中即把该 token（及其值）**从 `argv` 就地移除** ⇒ `positionals()` = 读完全部选项后**剩下**的 token（= 位置参数，**同时是"没认出来的参数"**，旧 `find_option` 无从知道漏了什么）。落点 = `config` 域（纯 argv 解析，不认识任何业务字段）。
2. **`asg::backend_from_name`（新，`backend` 域）**：`-m d3d11|d3d12|gl|opengl|vk|vulkan` → 枚举的**唯一真源**，两个入口 —— 返 `std::optional` 的（认不出 ⇒ `nullopt`，供"硬参数"自己报错）与带 `fallback` 的（认不出 ⇒ `warn` + 回落）。⚠️ 旧实现把未知 token **静默**当某后端 ⇒ `-m vk2` 永远查不出来。
3. **改道（**6 份 `parse_backend` + 3 份 `find_option`** 一次清掉）**：示例 `viewer` / `checker_texture` / `model_viewer` + 工具 `scene_diff` / `upload_stress` / `mt_stress` / `material_diff` —— 删掉各自的 `parse_backend` / `find_option` / `parse_model` / `parse_threads` / `parse_msaa` / `parse_quad` / `k_value_options` 表（`scene_diff` 的 `parse_backend_name` 保留为**两行委托**）；`main` 开头**一次读完**所有选项。**默认后端、默认值、错误口径逐项不变**（示例宽容回落；`scene_diff` / `upload_stress` 的 `-m` 仍 fail-closed）。
4. ⚠️ **有意不迁**：`gl_minimal` 与 `*_probe`（**DG 直链的对照实现** —— 只链 glfw + DG，`Backend` 就是 DG 的枚举）⇒ 引 `CommandLine` 会破坏这条独立性；例外理由写在 `asg/config/command_line.h` 文件头与 `gl_minimal` 的 `parse_backend` 旁。
5. **两处实测抓到的坑**：① **flag 不能吃下一个 token**（`-q model.gltf` 会把模型路径吞掉 ⇒ `has()` / `value()` 分成两条消费宽度）；② **消费式 ⇒ 转发前必须快照**（`upload_stress --prep-bench` 要把 `argv` 原样转给子进程，消费后转发 = 什么都不转发 ⇒ 子进程缺 `-m` 直接打用法）。
6. **验收**：全量构建通过；非 GPU 组 **22/22**；**GPU 组 86/86** 全绿（分段实跑 36 + 22 + 28，合计 364.6 s）。`asset_tracking_audit` 本轮**首跑即报警**（三个新文件未入库）⇒ `git add` 后复绿 —— 判据如设计般有牙齿。

**详见**：`planning/config_options.md` §8 `C3` 行 / §12；`asg/config/command_line.h`（文件头 = 口径与踩坑）。

---

## [v6 C95] `V6.16` 补记：`WindowTraits` 其余字段**不入链**的判据与回来条件（不动代码）

**日期**：2026-10-16 ｜ **性质**：**文档**（`X6` 的边界留档）。依据 = `decisions.md` **D106**；承接 `C94`。

`C94` 把 `WindowTraits::render_settings` 改持配置链时，**刻意未**把 `WindowTraits` 的其余字段一并搬进链（问题来源 = "`width` / `height` / `vsync` / `num_worker_threads` 为何不并入 `Settings`？"），本条把判据与回来条件留档。

1. **入链判据** = 跨运行稳定 + 可由 env / 文件 / CLI 三层供给 + **与实例无关** + 可序列化成 JSON 值（块内禁止容器字段 ⇒ 运行时指针天然排除）；否则留作**本次创建的实参 / 实例标识**。
2. **逐字段结论**：`native_window_handle` **机制上排除**；`width` / `height` 属**实参**（同进程多窗口 / 多离屏靶，`mt_stress` 即 `traits.width/height = ...` 传参）⇒ 进链会造出"链里一个值、调用传另一个值"的**第二处真源**；`vsync` / `num_worker_threads` / `backend` = **候选但暂不搬**（当前各只有一处真源、无消费者；且键名进链即成**对外契约** = `D106` 口径 ⑥ 的唯一不可逆项）。
3. **搬之前必须先解决**：`num_worker_threads`（`E.1b` **录制**并行度）与 `RenderSettings::prep_workers`（`M3a` **准备**并行度）是**两个阶段** ⇒ 需先定键名（如 `record_workers`）与关系；`vsync` 是**呈现策略**而非靶属性（块注释要讲清）。
4. **回来条件**：出现"**必须由 env / 文件供给**"的消费者（部署环境统一关 vsync；CI 固定 `record_workers = 1` 做 A/B），或需"配置文件决定 `backend`"。

**详见**：`decisions/backlog.md`「2026-10-16」；`planning/config_options.md` §5「不入链的参数」行。

---

## [v6 C94] `V6.16` `C3` 后半（`X6`）：`WindowTraits::render_settings` 改持配置链 + `RenderSettings` 成为真配置块

**日期**：2026-10-16 ｜ **性质**：**代码**（`state` 域 +1 源；`app` / `backend` 公共签名换类型；三个示例 + 两个验证工具改道）。门禁数**不变** = 108（新用例归入既有 `asg_config` 组）。依据 = `decisions.md` **D106** 口径 ⑥（`X6`）。

1. **`RenderSettings` 补 `read`/`write` + `ASG_API`**（新 `src/state/render_settings.cpp`）：此前它只有 `k_options_name` —— `SettingBlock` concept 成立但**进不了链**（`set<T>` / `find<T>` 要调 `write` / `read`）⇒ 现在是**真配置块**（3 个键；键序字典序）。
2. **`WindowTraits::render_settings`：内嵌 `RenderSettings` 副本 → `ref_ptr<Settings>`**（`X6`）：**默认空** ⇒ 链上没有 `"render"` 段 ⇒ 引擎回块内**成员默认值**（1× / 自动 worker / 不限额度）⇒ **零扰动仍是构造性的**（与"恒定 `1`"同一种论证，不靠测）。⇒ 消掉"第二处真源"（"代码提供的默认值"只有块内那一份）。
3. **`RenderEngine::initialize*` 最后一个形参 → `ref_ptr<const Settings>`**：链在**构造期读一次**（`A2` 构造快照），解析出 `settings_block` 后按原路径使用（`prep_pool.set_workers` / `upload_budget_per_frame_` / `negotiate_sample_count`）—— **既有调用方一行不改也是原行为**（空链）。**不加** `apply_options` / `capture_options`：无消费者不补（设计页 §5「明确不做」），回来条件 = 出现运行期改配置或回读需求。
4. **改道的调用方**：`viewer` / `model_viewer`（两处）/ `scene_diff` / `upload_stress` —— 一律"建 `Settings` 链 → `set(RenderSettings{...})` → 交给引擎"；示例只在显式要 >1× 时才建链（零配置路径保持**空链**）。
5. **验收**：全量构建通过；非 GPU 组 **22/22**（含新增 `RenderSettings` 块往返 + 零扰动哨兵 + must-differ + 逐键合并）；GPU 子集 `gpu_rg_*` + `gpu_msaa_*`（含 `*_window`）**20/20**（79.5 s）。

⚠️ **`C3` 尚余**：示例主循环样板（三份 `parse_backend` 收成一份；落点待定）—— 之后是 `C4`（`V6.15` 孤儿字段 + `V6.12` ③ 缩放下限）/ `C5`（判据固化 + 文档回写）/ `C6`（io 改名 `IoOptions`）。

**详见**：`planning/config_options.md` §3 / §5 / §8；`decisions.md` **D106**。

---

## [v6 C93] `V6.16` 配置机制**首个真消费者**：`TrackballSettings` + Trackball 配置入口（`C3` 前一半）

**日期**：2026-10-15 ｜ **性质**：**代码**（`config` 名字表 +1 段；`app` 域新增块与两个配置入口；门禁数**不变** = 108，新用例归入既有 `asg_app` 组）。依据 = `decisions.md` **D106** 口径 ⑤。

1. **`app/trackball_settings.h` = 首个真实"消费者偏好"配置块**（段名 **`"trackball"` = 对外契约**）：纯值类型 struct（**无基类**）+ 5 项手感常量（`rotate`/`pan`/`zoom_button_mask` + `zoom_scale` + `supports_throw`）。⚠️ 其默认值**必须与 `Trackball` 的成员默认值逐项一致** —— 否则 `apply_options` 会在"链上没有该段"时改变既有行为。
2. **`Trackball::apply_options(const Settings&)` / `capture_options(Settings&)`**：`apply` 取链上块（**逐键合并**）写入对象，**链上没有该段 ⇒ 原样不动**；`capture` 把当前值写进目标层（机制的**输出端**）。`trackball.h` 只**前向声明** `Settings`（不拉入 `config` / `io` 头；完整类型在 .cpp 里引入）。
3. **两条实现口径（新增，供后续所有块遵守）**：① 块的 `read`/`write` 是"类内声明 + 自己 `.cpp` 定义"的 **out-of-line 符号** ⇒ 块**必须带 `ASG_API`**，否则使用方（示例 / 测试）**链接不到**（本轮实测 `LNK2019`）；② 块头若经 `ui/pointer_event.h` 间接拉进 `ui/window_event.h` 的 `observer_ptr<Window> window_`，其 **`.cpp` 须显式 include `app/window.h`**（同 `src/ui/keyboard.cpp:13` 的既有处理）。
4. **验收**：`tests/app/trackball_settings_test.cpp` —— 块往返（`ButtonMask` 数值通道 / `bool` 走 `int8` 通道）+ **must-differ** + `apply` 在"链上没有"时**不动** + `capture` 回读一致 + **判据 2 在消费者侧**（CLI 层只给一个键 ⇒ 该键生效、其余保持默认）；非 GPU 组 **22/22 全绿**。

⚠️ **`C3` 尚余**：`WindowTraits::render_settings` 改持 `ref_ptr<Settings>`（含 `Viewer` / `Window` / `RenderEngine::initialize*` 链路与示例改造）+ **示例主循环样板**（三份 `parse_backend` 收成一份）。⚠️ 另记：`Trackball` 的 **12 个键位**（`KeySymbol`）待**枚举字符串化**后并入本块（设计页 §5 的"17 项" ⇒ 本轮落地 **5 项**）。

**详见**：`planning/config_options.md` §3.3 / §5 / §8；`decisions.md` **D106**。

---

## [v6 C92] `V6.16` 配置 / `Settings` 机制：**JSON 后端 + 类型化接口 + 三层组链**（`C2` 落地）

**日期**：2026-10-15 ｜ **性质**：**代码**（io 域 +2 头 +2 源；`config` 域接上类型化接口；门禁数**不变** = 108，用例归入既有 `asg_io` 组）。依据 = `decisions.md` **D106** 的 `B3` 裁定（JSON 版 `Input`/`Output`）。

1. **io 域新增 JSON 格式后端**（与 ascii / binary **并列**）：`include/asg/io/{json_output,json_input}.h` + `src/io/{json_output,json_input}.cpp`。**实现走 PIMPL** ⇒ 公共头**零** `rapidjson::*` ⇒ `rapidjson` 敞口**未扩**（仍只经 `asg/io/extras.h` 可见，`X4` 约束保持）。
2. **`JsonOutput`**：把「属性名 + 值」累积成**一个 JSON 对象**；成员用 `std::map` 收集 ⇒ **键序字典序**是**实现自带**的（**不依赖块书写顺序**）；数值走 rapidjson `dtoa`（最短且往返无损）；`vec3` = number 数组；`Path` = UTF-8 字符串；⚠️ `bool` 经基类的 `int8_t` 通道 ⇒ JSON 里是**整数 `0`/`1`**（`Output` 无 bool 通道，VSG 同款 —— 已记入设计页 §4.1，要 `true`/`false` 请用枚举）。
3. **`JsonInput`**：**按键查**（块成员顺序无关）⇒ **字段缺失天然表现为 `match` 返回 false** = 保持块内默认值；**多层叠加构造**（文档顺序 = 链的**根 → 本层**，查找从**本层往前**）⇒ **逐键继承**；**fail-closed**：解析失败 / 类型不符 / 形状不符 ⇒ `warn` + **不改动目标**，`null` ⇒ `warn` + 视为缺失；`unconsumed_keys()` = 判据 4「段内键未知」的现成依据。
4. **对象图按 `warn + 不支持` 兜住**（`write(const Object*)` / `read()`）—— 配置块没有对象引用（已知裁剪，设计页 §9.3-C6）。
5. **`Settings::set<T>` / `find<T>` 落地**（`config/settings.h`）：`set` 写整段；**`find` = 逐键合并**（多层 `Document` 叠加）—— 设计页 **§4.3** 记录的 `C2` 语义细化：若"整段取最近层"，"文件层设 A、CLI 层设 B"会**互相丢掉对方未提及的键**。
6. **`config::Configuration` = 原始输入收集器**（三层的第一层，"**不认识业务块**"）：`add_from_environment` / `add_from_file` / `add_from_command_line` / `add_from_text`（按 `SettingsSource` 归层，同层后加入者覆盖同名段）⇒ `build()` 组链 **默认层（空）→ env → 文件 → CLI**，返回**链顶**；`io::split_json_sections`（顶层段名 → 段文本；PIMPL ⇒ 敞口未扩）承载拆段。
7. **输入语法（最简口径，设计页 §3.7）**：**文件** = 顶层对象 `{"render":{…}}`；**env** = `ASG_SETTINGS_<段名大写>` = 段 JSON 文本（**逐段查** ⇒ 跨平台无 `environ` hack、**天然 fail-closed**）；**CLI** = `--<段名>=<JSON>`（**只吃已登记段名**，其余**原样留给调用方** —— 命令行是共享命名空间，故**不** warn）。
8. **验收**：`tests/io/json_test.cpp`（往返**逐字节相等** + **must-differ 反向断言** + fail-closed + 多层叠加 + 未认领键）· `tests/config/settings_test.cpp`（类型化往返 + 逐键合并）· `tests/config/configuration_test.cpp`（**判据 2** 四层逐层压过 + 抽掉上层回落 + **零扰动**（链全空 ⇒ `nullopt`）+ **判据 4** 未知段名 + CLI 边界 + 拆段）；非 GPU 组 **22/22 全绿**（2026-10-15；门禁数**不变** = 108，新用例归入既有 `asg_io` / `asg_config` 组）。

**详见**：`planning/config_options.md` §4.3 / §8；`decisions.md` **D106**。

---

## [v6 C91] `V6.16` 配置 / `Settings` 机制**开工**：新 `config` 域（`C1` 落地）

**日期**：2026-10-15 ｜ **性质**：**代码**（新域 `config`；新增 1 条 CTest 组 ⇒ 非 GPU 21 → **22**、全量 107 → **108**）。依据 = `decisions.md` **D106** + `planning/config_options.md`（`C0` 的 `P1` 探针裁定 `B2` = 新开 `config` 域）。

1. **新开 `config` 域（第 9 个域）**：单向依赖 `config → io`（`io` 只做通道、**不认识** `Settings`，否则成环）；接入成本 = `src/CMakeLists.txt` 一行源登记（`install(DIRECTORY)` / `install(EXPORT)` 自动覆盖，**无需**动导出包）。
2. **`Settings`（机制本体，零业务字段）**：链（`derive()` = `parent = this`，**不复制**本层块）+ 文本层（`set_block_text` / `find_block_text`（本层→父层）/ `has_block` / `clear_block`）+ 段名合法性判定（`is_block_name_known` = 判据 4 的现成依据）。**不引入任何基类**（配置块侧，对齐用户"否掉胖基类"口径）。
3. **名字表 + 编译期双向把关**（`config/block_names.h`）：`consteval block_names_unique()` + `static_assert`（重名即编译失败）；`SettingBlock` concept（漏登记即编译失败）。⚠️ `block_registered` 用 `HasOptionsName` + `if constexpr` 保护 —— 否则对"根本没有名字"的类型（如 `int`）会在 concept 求值处**硬错**，`!SettingBlock<T>` 的反向断言就写不出来。
4. **第一个真实块接线**：`state::RenderSettings` 加 `static constexpr const char* k_options_name = "render"`（**段名 = 对外契约**：改类名不破配置）。
5. **判据 3 已钉住**（`tests/config/settings_test.cpp`，4 用例）：派生一层不污染父层 / 近层压过远层 / **整链缺失即失败**（不得静默回默认值）/ `has_block` 与 `clear_block` 只作用于本层。
6. **验收**：`asg_config` 组注册（`tests/CMakeLists.txt`），非 GPU 组 **22/22 全绿**（9.0 s，2026-10-15）；新文件已入库（`asset_tracking_audit` 过）。

⚠️ **本轮到 `C1` 为止**：`set<T>` / `find<T>` 的**类型化**接口**随 `C2` 的 JSON 后端**（io 域新写 JSON 版 `Input`/`Output`）落地 —— 其全部内容 = "编码 / 解码 + 调本层文本接口"，单独交付只会制造悬空符号。

**详见**：`planning/config_options.md`（§8 拆步）；`decisions.md` **D106**。

---

## [v6 C90] `V6.16` 配置 / Options 机制**设计要点页**（不动代码）：形态已定，三问待拍板

**日期**：2026-10-15 ｜ **性质**：**文档**（设计页 `planning/config_options.md`；无代码 / 无门禁变化）。

1. **性质澄清**：本项**不是"要不要做"**，是"**叫什么名、依赖怎么放、存储选哪个**" —— **纯决策阻塞、无技术未知**（唯一一处未知 = `std::any` 跨 DLL，已列为 `C0` 探针）。机制**形态早已定**（`C38` + `backlog` 2026-10-08 复访）：三层 `Configuration`/`Options`/对象 + **各功能自带配置块（明确否掉胖基类）** + 链式继承 + 对象侧三入口；**优先级 = 链的深度**（`默认 → env → 文件 → CLI`，`find()` 由近及远 ⇒ "配置文件 > 环境变量 > 默认值"**零判定代码**）。
2. **现状盘面（§1，逐条带行号）**：三套东西都不是它 —— ① `io::Options` = **IO 上下文**（`io/options.h:55`，无"层"的概念）；② 环境变量散落 `getenv`（`ASG_BENCH` / `ASG_DG_INFO` / `ASG_SHADER_PATH`）；③ **CLI 解析每示例抄一份**（`parse_backend` 三份：`viewer:36` / `model_viewer:148` / `checker_texture:80`）。另有：`RenderSettings` = **第一个真实配置块**但形态是值类型纯 struct（无稳定名 / 无链）；**无 `asg::Application`**（全库 0 命中）。
3. ⚠️ **本次核查修账（与账本不符）**：`io::Options` 的空转字段是 **4 个**，账本记 **3 个** —— 除 `file_cache` / 两个坐标系字段外，**`map_rgb_to_rgba_hint` 也是孤儿**（头注释写"bridge 消费"，而**桥已整体摘除** = `C64`）⇒ **`V6.15` 范围随之修订**（已回写 `roadmap_v6.md` `V6.15` 行）。
4. **三个待拍板点摆成 `X1`~`X6`（§3 / §8，含倾向）**：① **机制名**（当时倾向机制叫 `Settings`、io 保持 `Options` —— 理由"改名 A 与 VSG 语义相反、收益为负"；⚠️ **该倾向已被第 8 条推翻** —— 用户拍板 **io 也改名 `IoOptions`**，理由改以"名字更准确"为准）；② **键方案**（倾向字符串 + `k_options_name`，先例 = `ObjectFactory` 的字符串 key）；③ **存储**（倾向先 `std::any` + 探针，接口不变 ⇒ 可后切自研槽）；④ **JSON 落域**（`rapidjson` 是 PUBLIC 但**只经 `asg/io/extras.h` 一个头可见** ⇒ 落点决定依赖敞口）；⑤ 首个消费者范围；⑥ `WindowTraits` 内嵌 → 引用。
5. **落地范围**：首个真消费者 = **Trackball**（**17** 个 public 可调项）+ **顺带收 `V6.12` ③**（缩放下限，加即 asg 扩展 ⇒ 需同批拍板）**与 `V6.15`**（4 个孤儿字段：要么给消费者、要么删）。
6. **判据 5 条（§6）**：JSON 往返（确定性）/ **优先级逐层压过 + 回落** / **元断言防恒真** / **fail-closed**（未知键必须 warn + 不生效）/ **零扰动（构造性）**（不带配置 ⇒ 既有 107 条门禁逐位不变）。**拆步 `C0`~`C5`**（最小可用面 ≈ **3.5~4.5 天**）+ **§10 探针 3 项（未做）**。

7. **2026-10-15 对抗审查订正**（三角色独立子代理；HIGH×1 / MEDIUM×1 / LOW×4）：本页体裁=评估页合规、机制**形态与立项均早于本页**（`C38` + `backlog` 复访 + `roadmap_v6` `V6.16`）；**订正项 = HIGH-001** —— Trackball 可调项实为 **17** 个（`trackball.h:124-144` 逐行核实），原写"16"并已复制到 `CHANGELOG` / `docs/README.md` ⇒ **三处同步订正**；另补 **§8.1 范围闸门**（❌ `Application` 抽象 / ❌ 跨 DSO 配置分发 —— 无消费者不补）、**§8.2 回来条件**（三条触发，未触发前**排期降序**，同 `D83`/`D105` 处置）、**§9.1 `D106` 登记时机**（**本页不占 `D106`**：`X1`~`X6` 一票未拍时登记 = **空决策 / 类别错置**，留待拍板口径），并补锚点与回写清单（`backlog:313`→`314`、`C5` 增 `decisions.md` / `backlog.md:885`）。

8. **2026-10-15 拍板完成（= `decisions.md` `D106`）**：八条口径逐条拍定 —— ① 机制名 **`Settings`** + io 改名 **`IoOptions`**（影响面**实测**：**61 个文件**含 `\bOptions\b`、**仓内零已落盘产物被破坏** ⇒ 机械改名 **半天~1 天**）；② 键方案 = **短名 + 集中名字表 + 编译期双向把关**（`consteval` 查重 `static_assert` + concept 卡"漏登记" ⇒ 编译错误）；③ 存储 = **纯值类型块 + 容器只存"每段 JSON 文本"**（零类型擦除 / 零 RTTI / 块保值类型 ⇒ `initialize*`·`WindowTraits`·`Viewer` **形态不变**；**接口不变 ⇒ 可后切**）；④ JSON 落点 = **复用 io 通道**（⚠️ **`extras.h` 非通用桥** ⇒ 块序列化**新写**）；⑤ 首个消费者 = **Trackball（17 项）+ `V6.15` + `V6.12`③ 同批**；⑥ **`WindowTraits` 改持 `ref_ptr<Settings>`**（理由 = "第二处真源"随 `apply_options` 出现，与存储形态无关）；⑦ **「链在何时被读」= 构造快照**（改配置 = 重建对象或显式再调 `apply_options`）；⑧ **值约定** = 沿用 `D94` 的 `kind ↔ JSON` 表 + 5 条（枚举**一律字符串** / `Path` UTF-8 / 缺失=默认值·`null`=warn / **块内不允许容器字段** / 保留键 `_asg_`、**不写 `__type`**）。⚠️ **两处审查结论被回源推翻**（如实记账）：`extras.h` **非**通用 JSON 桥；io 改名**不破坏**已落盘产物。⚠️ **拍板 ≠ 排期**：仍按评估页 §9.2 三条**回来条件**决定何时动手（目前均未满足）。**同步回写**：`decisions.md`（`D106` + `:7` 编号上界 `D1~D100` → `D1~D106`）· `backlog.md:885`（3 → **4** 个孤儿字段）· `AGENTS.md:284`（门禁口径 48 → **107**）/ `:312`（编号上界）· `roadmap_v6.md` §B.3 `V6.16` 行 / §C.1 批次 5 · `docs/README.md` 状态列。

9. **2026-10-15 `C0` 探针完成（`P1` / `P3`；`P2` 不再需要）⇒ `B2` / `B3` 一并裁定；设计阶段结束（代码仍未动）**：**`P1`（机制落域 × `rapidjson` 敞口）推翻了原问题设定** —— 敞口由「**公共头是否暴露 `rapidjson::*`**」决定，**与落域无关**（`src/CMakeLists.txt:192-203`；`cmake/asg-config.cmake.in:14-20` 的 `find_dependency(RapidJSON)` **早已在包里**）⇒ **`B2` 改按语义/分层定 = 新开 `config` 域（第 9 个域，单向 `config → io`）**；同轮实测 **`HasReadWrite` 已支持"任意值类型 struct 逐成员序列化"**（`io/input.h:45-55` + `:98-109`）⇒ **`B3` = JSON 版 `Input`/`Output`**（属 io 域，与 `ascii`/`binary` 并列；⚠️ `io/extras.h` 是 `Metadata` 专用桥、**不可复用** ⇒ 须**新写** ≈250~400 行，B3 代价 = 全 31 个纯虚通道 + 对象图语义按 `warn` 裁剪）。**`P3`（io 改名影响面）**：`\bOptions\b` 命中 **61 个文件**、**仓内零含该类名的已落盘产物** ⇒ **破坏面 = 0**（机械改名 **半天~1 天**）。**`P2`** 因 `X3` 取候选 a（容器只存 JSON 文本 ⇒ **零类型擦除**）**不再需要**。⚠️ **工时订正（原第 6 条作废）**：`C2` 由 1.5 天 → **2~2.5 天** ⇒ **拆步 `C0`~`C6` 最小可用面 ≈ 5~7 天**（原写 `C0`~`C5` ≈ 3.5~4.5 天）。**同步回写**：`decisions.md` `D106` ③（`to_json`/`from_json` → 成员 `read(Input&)`/`write(Output&)`）· `roadmap_v6.md` §B.3 `V6.16` 行（工时 4.5~6.5 → **5~7 天**）· `backlog.md:906`（**3 → 4** 个孤儿字段）· `docs/README.md`（目录树「待拍板 `X1`~`X6`」→「✅ 已拍板 = `D106`」+ 状态列标题/工时）。

**详见**：`planning/config_options.md`；上游 = `CHANGELOG` **C38** / `backlog.md`「2026-10-08 复访」+「2026-10-13 `RenderSettings` 归属」/ `decisions.md` **P5**。

## [v6 C89] `V6.6` 阴影**落地评估页**（不动代码）：结论 = 暂缓（`D105`，排到「动画 / 蒙皮」之后）

**日期**：2026-10-14 ｜ **性质**：**文档**（评估页 `planning/shadows.md`；无代码 / 无门禁变化）；`roadmap_v6.md` §C.3 评估门槛适用项。

1. **结论**：**评估完成、建议暂缓**（`decisions.md` **D105**）—— ① 阴影**不在 glTF 核心规范内**（`target_format_mapping.md` §3.12 记"—"）⇒ 无"合规必需"压力；② 阴影**不产生任何落盘格式**（无读写 / 无往返 / 无官方校验器可判）⇒ 拿不到那类判据；③ 它与 `V6.3` 的 `M4`（驻留预算·回收）/ `M5`（worker 创建·deferred 搬运）动**同一条渲染主路径**（`FrameInput` / 靶 / record 序列）⇒ **错峰更省**；④ 用户口径「**阴影不属于 glTF 规范，甚至可以放在动画之后再去完成**」。
2. **关键结论（回来时直接复用，勿重新调研）**：风险**不在"阴影怎么做"** —— `DiligentFX` **现成有机制**（`ShadowMapManager`：级联分布 + PCF/VSM/EVSM2/EVSM4 + `ConvertToFilterable`；`Shadows.fxh` / `PCF.fxh` / `ShadowConversions.fx`；参考实现 `ShadowsSample.cpp`），且 **FX 已集成**（`D89`，IBL 在用）⇒ **零新增依赖**（只需把 `${DILIGENT_INSTALL_DIR}` 加进 include 路径）；风险在 **asg 缺"第二趟遍历"的基础设施**。
3. **asg 侧 12 条缺口（§3，逐条带 `文件:行`）**，核心三缺：① **无可采样的深度靶**（全工程深度纹理一律只 `BIND_DEPTH_STENCIL`）+ `FrameInput` **单靶单 `view_proj`** + 主路径**无多趟先例**（最大）；② **零 comparison sampler** + shader 侧阴影采样与**新 cbuffer**（中）；③ `Light` 无"是否投影"字段（最小）。
4. **两条有利事实**：① 阴影图 = **全帧唯一一张**纹理 ⇒ 天然走**帧级绑定** ⇒ **不吃 GL"per-draw 不重放"的亏**；② GL 端折入的是**世界矩阵** ⇒ 第二趟**不必重新折入顶点**。
5. ⚠️ **判据陷阱（本页最值钱的一条）**：封闭体 + 光源正对时"有/无阴影"**可能逐位相同**（同 `C88` 之前剔除判据的教训）⇒ **必须**构造性判别器（地板 + 悬空面片 A/B）+ **元断言**（两侧都关阴影 ⇒ `differ` 必判失败）+ **构造性零扰动档**（光平行于地板）+ 四端**只判阈值、不要求 `max=0`**（同 MSAA：GL 采样点布局不同）。
6. **拆解 `S0`~`S5`**（§7，最小可用面 ≈ **5~7 天**，含四端）+ **待拍板 `S1`~`S5`**（§8，本次不拍）+ **§10 动手前探针 4 项（未做）**；**触发条件 4 条**（§9）。

**详见**：`planning/shadows.md`；决策 = `decisions.md` **D105**；上游 = `target_format_mapping.md` §3.12 / `capability_plan.md` §5 / `backlog.md` P2-8。

## [v6 C88] `V6.6` 补齐「剔除确实生效」的判别用例（开放面片 A/B + 元断言）

**日期**：2026-10-14 ｜ **性质**：**新增判据**（`asg_verification/scene_diff` 新场景 `backface` / `backfacebase` + 2 条 `gpu` 门禁）。

1. **补的缺口**：`V6.6` 的「单面剔除 + 绕序确认」其实早已落地（v4 收官 + 2026-09-15 的 GL 单面变体 PS），但**"剔除确实生效"一直没有判别力** —— 封闭体上"背面被正面挡住" ⇒ 剔除前后**逐位相同**（2026-09-15 实测撞回来，`troubleshooting/gl_backend.md` §8.10）。缺口登记在 `backlog.md` P2-7「遗留（可选）」与 `planning/target_format_mapping.md` §3.12。
2. **判别器 = 两块水平开放面片**（一块正面朝上、一块背面朝上，只差索引顺序），着色法线都折成 +Y ⇒ 两侧受光一致，"差在哪"就只剩"哪一块被剔除"。轨道相机仰角恒为正、只绕世界 Y 轴转 ⇒ **三个视角始终在面片上方** ⇒ 背面那块**每个视角都被剔除**。
3. **判据对**（照 `t1_params_set` / `t1_params_identity` 的范式）：
   - `gpu_backface_diff`：主场景 `double_sided=false` / 基线 `true` ⇒ 四端 × 三视角**必须不同**（实测差区 **0.69~0.74%**、`max=37`）。
   - `gpu_backface_identity`（登记进 `_asg_will_fail`）：A/B 塌缩成"两侧都双面" ⇒ **必然逐位相同**（实测 `max=0`）⇒ `differ` **必须判失败** ⇒ 反证上面那条不是空转。
4. ⚠️ **它不可被四端一致性替代**：若剔除在四端**同时**静默失效（`CullMode` 被写回 `NONE` / GL 的 `SV_IsFrontFace` 变体选错 / PSO 变体键丢了 `double_sided` 维度），四端会一起退回"双面"画面 ⇒ 跨端照旧一致、**一条告警都没有**。

**验收**：两条新用例各自通过（元断言内部确实 `max=0` 判失败、`WILL_FAIL` 反转）；整组 `gpu` **86/86**（448.9 s）+ 非 `gpu` **21/21** = 全量 **107**（`asg_verification/CMakeLists.txt` 4 处 + `scene_diff/main.cpp` 6 处）。**剩余**：`V6.6` 只余 **阴影**（有向光起步）。

## [v6 C87] `M3a` 遗留收口：`--prep-bench` 的 GL `peak` 判据改为「交替多轮取中位」

**日期**：2026-10-14 ｜ **性质**：**判据加固（无产品行为变化）**（只改 `asg_verification/upload_stress` + 其 CMake 注释）。

1. **问题**：`gpu_upload_stress_prep_gl` 判的是 GL 的 `upload_ms` **peak** 比值，而 per-run peak 在 403~660 ms 之间摆动 —— `M3b` 落地当天实测 **4 次里 1 次偶发红**（0.961x，重跑 1.60~2.24x）。
2. **处置**（= `M3a` 当时写下的口径，"**不是**下调阈值"）：新增 `run_bench_child_pair` —— 两档**交替**各跑 N 轮、各取 p50 / peak 的**中位**。为什么**交错**而不只是"各跑 N 轮再比"：两档是**先后**测的，机器状态在测量窗口之间漂移（热降频 / 他进程）会**直接污染比值**；交错让漂移摊到两档上、再被中位吃掉。
3. **轮数按"判哪个统计量"定**：判 `peak`（GL）⇒ **3** 轮；判 `p50`（现代三端，抖动 ±3%）⇒ **1** 轮（不为此多付 2/3 的门禁时间）。判据键与阈值**一律未动**。
4. **实测**：改后 GL **5 次** = 1.245 / 1.295 / 1.401 / 1.403 / 1.538x（阈值 1.15，**零失败**；改前单轮 4 次里 1 次 0.961x）。⚠️ 余量仍不算宽（GL 一次跑只有 2~3 个重建帧 ⇒ `peak` 样本天生少）⇒ **升级路径 = 轮数 3 → 5**（CMake 注释已写明）；**不是**拉长 `--frames`（GL `TextureBank` 每帧整张重建 ⇒ 平方级代价，实测 120 帧把子进程跑死）。
5. **成本**：`upload_stress` 22 条 **≈46 → 93.9 s**（GL prep 一条 21 → 45.6 s）；**门禁条数不变**（`gpu` **84** + 非 `gpu` **21** = 全量 **105**）。

**验收**：`upload_stress` **22/22** 全绿；整组 `gpu` 连跑 **83/84** —— 唯一失败 `gpu_t2b` **单独重跑通过**（整组连跑偶发，与 `C84` 同款先例；本轮机器负载偏高，整组 595.9 s）。

## [v6 C86] `V6.3` `M3b` 跨帧摊开 + 分帧额度：无状态分帧 + 只查不建兜底 + GL 显式忽略

**日期**：2026-10-14 ｜ **性质**：**功能 + 性能**（`state` 公共配置 + `src/backend/` 预热/录制路径；新增 8 条 `gpu` 门禁）。

1. **公共配置**：`RenderSettings::upload_budget_per_frame`（`0` = 不限 = **默认** = 现状）—— `U4` 取 §12 候选 ⓵；不做"首帧豁免"（理由见 `planning/mt_upload.md` §12 末尾）。接线：`RenderEngine::Impl::upload_budget_per_frame_` → `DgContext` → 路径构造期抄一份（同 `prep_pool` / `sync_interval` 的做法）。
2. **无状态分帧**（本步最重要的发现）：额度只决定"这一帧收不收这个 job" —— 两个 `begin_*` 未命中时**不插缓存表** ⇒ 没被收的资源下一帧被**自然重新收集**。故**无待办队列、无跨帧可变状态**（`β` 阶段持有者因此仍不需要，§15 末尾）。截断点 = `ModernPath::render_frame` 阶段 1a'（贴图）/ 1c（几何）的收集循环，额度**先给贴图、再给几何**，索引缓冲不计数。`0` 用哨兵表示"不限"⇒ 零扰动是**构造性**的。
3. **兜底呈现（本轮新定口径）**：被挡住的资源在引入帧 —— 贴图 → **白纹理**（逐帧"长出来"）、几何 → **跳过该 draw**。实现 = 新增"只查不建"入口 `TextureCache::find_srv(_linear)` / `GeometryCacheModern::find_interleaved`，并把**阶段 1b 与录制期**都改走它们 ⇒ "**预热段是唯一创建点**"成为可执行事实（与 `Pass::Record` 同语义），顺带消掉"录制期在 worker 上建资源"的潜在竞争。SRB 不会被占位锁死（`MaterialKey` 含 5 个 SRV ⇒ 真纹理就绪后自然换新 SRB）。
4. **GL 端显式忽略**额度（不是遗漏）：贴图走整张 `Texture2DArray`、创建/搬运都在渲染线程 ⇒ 剪细分批只会让"重建整张"发生更多次（单次 peak 598~645 ms）。构造期记一条 `[gl_compat_path] upload budget N ignored …`；GL 侧剩余成本归 `M5`。
5. **载体与判据**（`upload_stress`，§13 的 `A`）：新增 `--budget N` 与 `--budget-bench`；`RenderEngine::last_deferred_uploads()` / `last_skipped_draws()` 两个逐帧读数（帧边界取走，同 `last_upload_ms()`）。判据键 `budget=ok` / `budget=ignored` / `deferred-at-least=N` / `budget-speedup=<下限>`；`--prep-bench` 的子进程套路抽象为 `run_bench_child`，两个 bench 共用（互相剔除对方的档位选项）。

**验收（实跑，非推断）**：构造性 —— `--stream 2 --budget 1`：`deferred_total=2415 / skipped_total=1610`，**d3d11 / d3d12 / vk 逐位一致**；GL `deferred_total=0`（忽略档）。收益 —— `--stream 20 --asset-tex 256 --budget 4 --budget-bench`：`upload_ms` p50 d3d11 **6.953 → 1.635 ms（4.25x）**、vk **8.654 → 1.411 ms（6.13x）**，阈值 2.0 有余量；⚠️ **peak 不可判**（同参数三次 1.515x / 2.754x / 6.223x，4 倍抖动 —— 与 `M3a` 对 p99 的结论同源）⇒ peak 只记录。新增 `gpu_upload_stress_budget_{d3d11,d3d12,vk,gl,meta}` + `gpu_upload_stress_budget_bench_{d3d11,vk,meta}` **8 条** ⇒ `gpu` **84** + 非 `gpu` **21** = 全量 **105**（整组实跑 **84/84** / **21/21**）。

**承接**：`M4`（预算 / 回收，卡 `U3`）/ `M5`（worker 创建 / deferred 搬运）按需；⚠️ `M3a` 遗留的 `--prep-bench` GL peak 偶发红（本轮 4 次里 1 次）建议单独收口（处置 = 多轮取中位，见 `planning/mt_upload.md` §16.5）。

## [v6 C85] `AGENTS.md` §7 增补第 13 条「构建纪律：改了公共头就必须全量构建」/ Build-Discipline Rule #13

**日期**：2026-10-14 ｜ **依据**：当日实测教训（`gpu` 组 **30/72** 假失败、排查被引向代码）。

**变更**：`AGENTS.md` **§7 新增第 13 条** —— `include/asg/**` 里的**值类型**（如 `RenderSettings`）是**跨 DLL 边界**的：使用方在自己的 TU 里**构造**它、库按**自己的布局**解读 ⇒ 只重建库目标（`--target asg`）会让各 exe 停在**旧布局**上，运行期按新布局读字段 = **越界读栈垃圾**。**症状极具迷惑性**：exe **静默以退出码 3 结束**（MSVC `abort()` 的退出码）、**一条日志都不打**（`abort` 不刷 stdio 缓冲）、Windows 事件日志**无崩溃记录**、回归网"大面积失败"而 `--output-on-failure` **什么都打不出来**。**规矩**：改 `include/asg/**`（尤其**增删值类型字段**）后一律跑 `cmake --build .build --config Debug`（ALL_BUILD ⇒ 全部目标）再跑门禁。**判据**：`gpu` 组大面积失败 **+ 无任何错误输出 + 退出码 3** ⇒ **先怀疑构建不一致，再怀疑代码**；最快验证 = **全量重建后重跑**（立刻全绿即为构建问题）。

**为什么值得立规矩**：`target_compile_features(asg PUBLIC cxx_std_20)` 只传播**编译器标准**、**不会**同步 exe 与 dll 的**结构体布局** ⇒ 这层一致性**没有 CMake 层面的保障**，只能靠人工纪律。

**判据**：`ctest --test-dir .build -C Debug -R "doc_|audit"` ⇒ **4/4 Passed**（`doc_links` 也扫 `AGENTS.md`，未新增悬空链接）；纯文档改动 ⇒ 无构建语义影响。

**边界**：只留"规矩 + 判据 + 根因"，当日排查过程不入库；`§7` 其余条款一字未动。

## [v6 C84] `V6.3` `M3a` CPU 准备上 worker：贴图 mip 链三段式（现代三端）+ `TextureBank` 逐层并行（GL）+ 小任务成本线 + 收益判据门禁

**日期**：2026-10-14 ｜ **性质**：**性能**（`src/backend/` 准备路径；新增 4 条 `gpu` 门禁）。

1. **贴图 CPU 准备三段式**（`TextureCache`，现代三端）：`begin_texture`（渲染线程查缓存）/ `prepare_texture`（纯数据 box filter，可上 worker）/ `commit_texture`（建纹理 + 插表 + 保活）；`create_texture` 收敛为"只做 GPU 创建"；`ensure_srv_impl` 改为**同步等价串联**（既有路径行为逐位不变）。`ModernPath` 新增**阶段 1a'**：按 `(image, 格式)` 去重收集未命中贴图 → 并行 mip 链 → 主线程逐张建纹理，**必须早于阶段 1b 的 SRB 预热**（否则 `ensure_srv` 又把 mip 算掉）。
2. **`TextureBank` 逐层并行**（GL）：`rebuild_bank` 的逐层 `bilinear_resize_rgba8` 与逐层 `build_mip_chain_rgba8` 上 worker（后者先并行产 `chains[i]`、再由本线程 move 拼接进扁平 `mips` —— 让 worker 直接 `push_back` 到共享容器才是竞争）。数据依据：`upload_stress --stream 20` 的重建峰值 **598~645 ms**，是 M3 最贵的"卡帧"来源。
3. **小任务成本线**（`planning/mt_upload.md` §9 ①）：`PrepPool::parallel_for` 增 `total_work_bytes` 参数 + `k_min_parallel_work_bytes = 1 MB`；`count < 2` 或总量低于成本线 ⇒ 调用线程串行（**不建池**）。依据 = 实测负收益：`--stream 2`（顶点 KB 级）时并行档 p50 稳定**劣化 +14%**（1.30 → 1.48 ms），派发/汇合开销吃掉了全部收益。
4. **收益判据门禁**（`upload_stress --prep-bench`）：本进程当调度器，顺序跑两次自身（`--prep-workers 1` / `0`）取**干净设备 + 空缓存**的两档样本，比较 `upload_ms` 的 **p50**（现代三端）或 **peak**（GL —— 它只在 dirty 时重建整个 array，p50 恒 1.7 ms、比值 0.80x 无意义）；判据键 `prep-speedup` / `prep-speedup-peak`。⚠️ p99 **不可用**（串行档自己就从 1.7 跳到 8.9 ms）。

**验收（实跑，非推断）**：`--stream 20 --asset-tex 256`，`upload_ms` 两档比 —— d3d11 p50 **1.51~1.61x**（12.70→7.90 / 12.48→8.28）、vk p50 **1.36~1.64x**（13.29→9.19 / 15.278→9.322）、gl peak **1.31~1.60x**（598.6→403.5 / 641.3→488.0）；GL 剩余 403 ms 平台期 = GPU `CreateTexture` 上传（主线程，属 `M5`）。小批次负收益已消除（`--stream 2`：1.33 vs 1.26 ms，持平）。**判据有牙齿**：`--expect prep-speedup=3.0` → 实测 1.581x ⇒ UNMATCHED + 退出码 2。门禁新增 `gpu_upload_stress_prep_{d3d11,vk,gl}` + 1 条 `WILL_FAIL` 元断言（`prep-speedup=100`）⇒ `gpu` 组 **76** 条（`-R upload_stress` 14/14）；整组实跑 75/76，唯一失败 `gpu_upload_d3d12` 单独重跑通过 = **整组连跑偶发**（同日 `gpu_rg_grid_t0` 同现象）。⚠️ **d3d12 不注册**本判据：注入 ≥4 张新贴图会撞 GPU 可见 sampler 描述符堆（既有缺陷，见 `backlog.md`）。

**承接**：`M3b`（跨帧摊开 + 分帧额度 `U4`）与 `β`（阶段持有者）；GL 端剩余 GPU 侧成本归 `M5`。

## [v6 C83] `V6.3` `M2` 生命周期契约：缓存持源对象保活 + 销毁顺序加固 + `Pass` 两态类型化 + `--release` 悬垂用例

**日期**：2026-10-14 ｜ **性质**：**加固 + 功能**（`src/backend/` 生命周期契约；新增 5 条 `gpu` 门禁）。

1. **缓存持源对象保活**（`planning/mt_upload.md` §4.2 / §10.2 `Q1`，对齐 VSG"持有者持 `ref_ptr`"范式）：四类缓存条目改为持上游源对象强引用 —— 几何 `GeometryCache` / `GeometryCacheModern` 的顶点条目持 `Geometry`（键的输入决定者全部由它派生）、索引条目持 `Data`；`TextureCache` 持 `Image`（**失败条目也持**，否则键失效后新对象复用同址会误命中）；`TextureBank` 五个 bank 持像素 `Data`；`IblCache::baked_from_` 由裸 `const Image*` 改 `ref_ptr<const Image>`。此前"键 = 裸指针 + 不持引用"⇒ 上游一 `release` 缓存即持悬垂键。**只允许单向引用**（场景对象绝不反向持缓存/SRB）已写进注释。
2. **销毁顺序加固**（§10.2 `Q3`）：`RenderEngine::Impl` 新增**显式析构**，函数体内按"先收 GPU 资源持有者（`traversal` → 固定靶观察指针 → 窗口 MSAA 靶 → 离屏靶 → 交换链 / deferred contexts）、后留 `device`"收口 ⇒ 顺序**不再依赖成员声明顺序**；末尾断言兜底防将来重排成员。此前"缓存先于 `device` 析构"只靠声明顺序、无任何断言。
3. **`Pass` 两态类型化**（§15 `α`）：新增 `backend::Pass { Prewarm, Record }` 取代跨 TU 手工传递的 `bool create_if_missing`（3 处签名 + 4 个调用点）；`pso_for` / `t1_pso_for` / `material_srb` 的**创建分支**加 `assert(pass == Pass::Prewarm)` —— 把"录制期不得创建 GPU 资源"（GL 上 worker 建资源必崩）从注释变成可执行断言。⚠️ `β`（阶段持有者）仍推到 `M3`（§15 结论不变）。
4. **悬垂用例进判据**：`upload_stress` 增 `--release`（上游 release 模式，需 `--stream >= 1`）—— 每帧渲染后丢掉注入资产的上游引用（`Group` 无 `remove_child` ⇒ 换新顶层场景），并抽查"渲染后几何引用计数**严格增大**" = 缓存确实拿住强引用；自判键 `keepalive=ok`（与 `zero-perturb` 同套路：**不带 `--release` 时必须 UNMATCHED**）。

**验收（实跑，非推断）**：**保活判据有牙齿**（反证实测）：临时停用 `GeometryCache` 的保活 ⇒ `-m gl --release` 逐帧 `保活不成立 (2 -> 2)`、`keepalive_failures=20/20`、退出码 **1**；恢复后四端 `--release --stream 2 --frames 40 --warmup 5` 全 `pass`（`keepalive_probes=40 failures=0`）+ M1 零扰动回归仍 `pass`。`gpu` 组 **72/72**（284.7 s；新增 `gpu_upload_stress_release_{d3d11,d3d12,vk,gl}` 4 条 + 元断言 1 条）+ 非 `gpu` **21/21** ⇒ 全量 **93**。

**承接**：`M3`（CPU 准备挪出主线程 + 分帧额度 `U4`）与 `β` 同源落地，见 `planning/mt_upload.md` §7 / §15。

---

## [v6 C82] `V6.3` `M1` 收口：`B` 载体实测否决并删除；`A` 增 `--model` / `--asset-tex`；`model_viewer` 近远平面按缩放范围预留

**日期**：2026-10-14 ｜ **性质**：**重构 + 修复**（示例 `model_viewer` 净减 ~130 行；验证工具 `upload_stress` 能力补齐；**库侧未动**）。

1. **`B` 载体废掉并删除** —— 用户原话："`--stream 60` 有什么意义呢？我指定了模型路径，它还是一个劲儿往上加 BOX"。三条硬伤：① **不产数字** ⇒ 对 §5.3 `4`（峰值下降）**零贡献**；② 注入资产刻意做小（64² 贴图 + 24 顶点盒）⇒ **窗口里根本看不出卡顿**，"肉眼"这条唯一理由也不成立；③ **语义超前** —— `M3` 的 worker 通道还没做，它演示的是**主线程同步注入**（即将被改掉的现状）。⇒ 删 `--stream` / `StreamInjector` / 专用 include，`model_viewer` 回归"只加载模型给人看"；`U5` 随之由 `A+B` 修订为 **`A` 单载体**（`planning/mt_upload.md` §6 / §13）。
2. **"具体场景 + 开关"改由 `A` 承担**（`upload_stress` 新增两个开关，都**默认关**）：`--model FILE.gltf` = 真实底场景（库内 glTF 读器；载入落在 `--warmup` 内 ⇒ **不破坏零扰动**）；`--asset-tex N` = 注入贴图边长（默认 64）。⇒ 好处是**能进门禁**（`A` 在验证仓）、且不污染示例。
3. **判据口径修正（本次真正的价值）**：默认 64² 的注入资产 `upload_ms` 只有 **p50=0.34 ms**（贴近计时噪声；mip 链短 ⇒ **CPU 准备那一半基本没被量到**）；`--asset-tex 256`（对齐 `upload_probe` 的上行探针口径）给出 **p50=1.30 ms / p99=33.5 ms** ⇒ 信号放大 ~4 倍，`M3` 的"p99/峰值下降"才是拿一把刻度对的尺子量。⚠️ 仍留一处口径差（探针几何是 **128KB 顶点缓冲**，本工具是 24 顶点盒）⇒ 两者**不可逐项对照**，已记 `backlog`。
4. **`model_viewer` 近远平面 bug 修复**：原 `near=(dist-radius)*5%` / `far=dist+2*radius` **只在"不缩放"时成立**（`Trackball::zoom` 只改 `eye`、**从不更新投影** —— 与 VSG 一致，VSG 把 near/far 完全交给消费方）⇒ 实测拉远约 **4~5 格滚轮**模型远端即被切、约 **9~10 格整个消失**；拉近约 **7 格** `eye` 进入模型内部被近平面剖开（看着像"翻过来"）。改为按"允许的缩放范围"预留（`near=radius*0.01` / `far=radius*1000`）—— 引擎走**反深度投影**（`GREATER` + 清 0.0）⇒ 大比值**不牺牲精度**。实测 `near=0.0087 far=866.0`（原 `0.047 / 3.53`）⇒ 拉远阈值从 ~5 格推到 ~65 格。⚠️ `Trackball` 的**缩放下限**（`V6.12` ③）仍**待拍板**，本次未动库。

**验收（实跑，非推断）**：`model_viewer -m d3d11` 正常（`near=0.0087 far=866.0`，stderr 干净）；`upload_stress -m d3d11 --model ToyCar.gltf --stream 0 --frames 60 --warmup 10 --expect clean=ok,zero-perturb=ok` ⇒ **pass**（逐帧 `upload_ms` 恒 0、时间线全 `.`）；`-m gl` 同项亦 pass；既有 5 条 `gpu_upload_stress_*` 仍 **5/5**（5.09 s）。

---

## [v6 C81] `V6.3` `M1` 载体 B 实跑暴露的两处**静默失败**：`--stream` 的值被当成模型路径 / 模型根非 `Group` 时只 warn 然后忽略

**日期**：2026-10-14 ｜ **性质**：**修复**（`asg_examples/model_viewer`；库侧未动）。缘起 = 照 `C80` 给的命令实跑 `model_viewer -m d3d11 --stream 60` **直接失败** ⇒ 两处都不是"功能没写"，而是"写了却静默没生效"。

1. **`--stream` 的值被当成模型路径**：`parse_model` 靠"逐个 `strcmp` 跳过带值选项"实现，新增的 `--stream` **漏登记** ⇒ `60` 被当成"最后一个非选项参数"= 模型路径 ⇒ `failed to load '60'`。同一坑此前已踩过一次（`--msaa`，`C78`）⇒ 本次**改成查表**（`k_value_options`），新增带值选项**只改一处**；`-q`/`--quad` 无值不在此列。
2. **模型根不是 `Group` 时 `--stream` 只 warn 然后忽略**：默认 `box.gltf` 是单 mesh ⇒ 读出来直接是 `Geometry`（不持有子节点）⇒ 注入器无处 `add_child`，只打一条 warn，画面上**什么都不会发生**（"看着像提醒、实际等于没做"）。改为：`--stream > 0` 且根非 `Group` 时**先包一层 `Group`**（`Group` 本身无渲染状态 ⇒ **不改画面**），随后用 `assert` 钉住"走到那里必是 `Group`"。

**验收（实跑，非推断）**：`model_viewer -m d3d11 --stream 5` ⇒ `model AABB center=(0,0,0) size=(1,1,1)`（模型正常加载）+ `--stream: 已注入 10/20/…/170 个新资产`（8 s 内持续注入），stderr 无 warn。
**教训**：像 `--stream` 这种"加完没实跑"的选项最容易**静默失效**；工具/载体改动必须按"用户会打的那条命令"跑一遍才算写完。

---

## [v6 C80] `V6.3` `M1`（可观测性先行）：`upload_stress` 载体 + 逐帧 `upload_ms` 记账 + 5 条 `gpu` 门禁

**日期**：2026-10-14 ｜ **性质**：**功能**（库侧**只加计时、不改渲染行为**；新增 `asg_verification/upload_stress`；`model_viewer --stream` 肉眼载体）。

**为何先做它**（`planning/mt_upload.md` §7 `M1`）：并行上传**没有画面差异**，收益是"消除卡帧" ⇒ **截图 / 像素对拍当不了判据**（§5.4 反面清单），判据只能是**时间线与记账**；没有"能出数的地方"，`M3` 的收益**无法验收**。

**改动**：
- **库侧（只计时）**：新增 `src/backend/upload_stats.h` —— `UploadScope` 作用域计时 + **进程级累加器**，覆盖 6 个上行点（几何交错打包 ×2 路径 / 索引 + 顶点缓冲创建 / 纹理创建 + mip / GL 纹理阵列重建）；新增 `RenderEngine::last_upload_ms()`（**帧边界取走累加器**，`render_frame` 与 `render_to_image` 口径逐字一致）。**缓存命中计 0** —— 没发生上行，计 0 才是口径本身。
- **载体 A（数字真源，`U5`）** = `asg_verification/upload_stress`：每帧注入 N 个全新资产 ⇒ 缓存必未命中；打 `upload_ms` / `frame_ms` 的 p50 / p99 / peak / mean + ASCII 时间线；自判 `clean=ok` / `injected=N` / `zero-perturb=ok`。
- **载体 B（肉眼，不产数字）** = `model_viewer --stream N`；与 `--quad` 互斥（GL 上多引擎常驻本就不受支持）。

**已认下的两处边界**：① 累加器是**进程级**（多引擎实例会混在一起），当前消费者只有单引擎的 `upload_stress`；② `--stream` 单位是**每帧 N 个**（离屏无 vsync，"每秒"不可复现 ⇒ 当不了判据）。

**门禁**：新增 `gpu_upload_stress_*` **5 条**（四端 `--stream 0` 零扰动口径 + 1 条 `WILL_FAIL` 元断言）⇒ `gpu` 组 **67/67** + 非 `gpu` **21/21**（全量 **88**）。`upload_ms` 的口径与边界见 `src/backend/upload_stats.h` 头注释。

---

## [v6 C79] `V6.3` 拍板进展：`U1`/`U2`/`U4`/`U5` 定向 + 已核坑点（VSG 缓存范式 / GL 释放线程约束）

**日期**：2026-10-13 ｜ **性质**：**文档**（`planning/mt_upload.md` 增 §9~§14 + `roadmap_v6.md` `V6.3` 状态列；**不动代码**）。

**用户定向**：`U1` = **优先三端现代化、GL 端独立考虑**；`U2` = **对齐 VSG**（并要求核坑点）；`U4` = 进 `RenderSettings` 可调值 + 默认给合适值；`U5` = **`A+B`**；`U3` **未定**。

**本次新增的两条已核事实（本来只是"怀疑"）**：

1. ⚠️ **VSG 没有 `ResourceCache`**（本地基准全仓 0 命中）—— 保活靠"**持有者持 `ref_ptr`**"（`utils/SharedObjects.h:80-81`），GPU 资源**挂对象自身的 per-device 槽**（`vk_buffer<T>`，`state/Image.h:90`）；其光追 BLAS 缓存恰是**裸指针 Key 不保活**的反面范式（`raytracing/BuildAccelerationStructureTraversal.h:53-54`）⇒ `U2` ① 与 VSG 同款，分叉只在"资源放哪"。
2. ⚠️ **GL 端创建与释放都必须在"持有 current context 的渲染线程"**：创建失败判据 = `GLObjectWrapper.hpp:93`；`~GLObjWrapper` → `glDelete*` **零 context / 线程保护**（`:96-103`）；GL **不支持 deferred / 多 immediate context**（`EngineFactoryOpenGL.cpp:216-226`）⇒ **淘汰建议四端统一走帧末延迟队列**（顺带得"释放路径零线程假设"）。

**已定形态**：三端走路线 `B`（准备 + 创建都并行 + deferred 搬运）、GL 走路线 `A`（准备并行 / 创建与淘汰串行）；"创建放哪"是**策略开关而非结构分叉**；记账单一真源；加速比门限**按后端分别定标**。缓存持 `ref_ptr` 保活且**单向（禁环）**；`RenderEngine` 销毁顺序加固（缓存 / 路径持 `ref_ptr<IRenderDevice>`）+ **停线程 → `deviceWaitIdle` → 析构**（对齐 `vsg::Viewer::~Viewer`，`app/Viewer.cpp:41-49`）。

**`U5` 分工（防"两套口径"）**：`upload_stress` = **唯一数字真源**（p99 / 峰值 / 门禁）；`model_viewer --stream` = **只做肉眼载体、不产数字**（定位由"压测"改"用法演示"，且仅单窗口路径生效）。

**下一步**：`M1`（`upload_stress` + 逐帧 `upload_ms` / `frame_ms` + ASCII 时间线，**不改库行为**）—— 不依赖 `U1`~`U4`，可立即开工。详见 `planning/mt_upload.md` §7 / §14。

---

## [v6 C78] 把 `--msaa` 补齐到 `model_viewer`（三例齐：`viewer` / `gl_minimal` / `model_viewer`）

**日期**：2026-10-13 ｜ **性质**：示例仓小改动（`asg_examples/model_viewer/main.cpp`）；`C75` 的**收尾补口** —— 那里只按 `roadmap` 原文给了 `viewer` / `gl_minimal` 两例，而**看模型边缘锯齿最直观的恰恰是 `model_viewer`**。

**改动**：`--msaa 4`（默认 1；只支持 1/4，其余按 1 处理）；`WindowTraits::render_settings.sample_count` 同时接入**单窗口路径**与 `--quad` 四宫格路径（四端同值、各自协商回落）；`parse_model` 一并跳过 `--msaa` 的值（否则它会被当成模型路径）。

**验收**：`model_viewer -m d3d12 --msaa 4` → `info: [render_engine] window msaa targets initialized 1280x720 (msaa 4x)`。⚠️ 使用提示已写进用法注释：**MSAA 修的是几何边缘锯齿** ⇒ 看效果盯**模型轮廓边**（斜边最明显），贴图内部摩尔纹不归它管。

---

## [v6 C77] `V6.3` 评估页（设计要点）：`planning/mt_upload.md`（**待拍板**）

**日期**：2026-10-13 ｜ **性质**：**文档**（评估页，不动代码）；`roadmap_v6.md` `V6.3` 行门槛为"无"，但本项有两处"第一次"（`src/backend/` 首次引入**同步**、首次引入**淘汰**）⇒ 按用户要求**先出要点再动手**。

**内容**：① 现状三条缺口（带 `文件:行` 证据）；② 能力边界（引 `C76` 实测）；③ 四个设计面向（**通道解耦 / 生命周期契约 / 驻留预算回收 / 四端差异**）；④ **判据与"怎么直观看到效果"**；⑤ 五个拍板点 `U1`~`U5`；⑥ 拆步 `M1`~`M5`。

**两条关键结论**：
1. ⚠️ **并行上传没有任何画面差异**（收益 = **消除卡帧**）⇒ **不许**用截图 / 四端像素对拍当判据，判据必须是**时间线与记账**；且 **`M1`（可视化载体）是硬前置** —— 没有它，收益无法验收。这是它和 `V6.4` MSAA 的根本区别。
2. **GL 只能走路线 A**（`C76` 实测）⇒ 设计上必须把「CPU 准备」与「GPU 创建」**解耦**，否则 GL 端无法实现，"平均加速比"会把不可实现的方案算成划算。

---

## [v6 C76] `V6.3` 的 `P0` 硬前置：资源上行**线程安全 / 成本**探针（`upload_probe`，四端实测）

**日期**：2026-10-13 ｜ **性质**：**验证资产**（`asg_verification` 新增探针 + `gpu` 门禁 5 条）；**不动库** —— 这是 `V6.3` 动手前的**唯一硬前置**：DG 的接口文档从不承诺资源创建线程安全（只保证 deferred context 用于命令录制）。

**工具**：`asg_verification/upload_probe/` —— 每次"上行" = 1 顶点缓冲（128 KB，`USAGE_IMMUTABLE` + 初始数据）+ 1 张 256² RGBA8 全 mip 链纹理（CPU 侧 box-filter 生成）；默认 4 线程 × 16 op。四问：P1 并发创建 / P2 **真读回**内容校验 / P3 路线 A、B 加速比 / P4 deferred context 搬运上传。

**实测结论（四端）**：
1. **D3D11 / D3D12 / Vulkan：并发创建可行** —— 64/64 句柄，且缓冲**逐字节** / 纹理**逐像素**读回内容正确（`IMMUTABLE` 与 `DEFAULT`+初始数据两档）⇒ **路线 B（连资源创建也放 worker）有三端实测依据**。⚠️ 这是**下限判据**，不是"DG 线程安全"的证明。
2. ⚠️ **GL 结构性不可行** —— GL 的 context 只对"**使它 current 的那个线程**"有效 ⇒ 工作线程创建 GL 对象无效，DG 的 GL 包装层断言 `Failed to initialize GL object`（4 条并发路径全中）⇒ **GL 只走路线 A**。这是一条**必须进设计的约束**，不是实现细节。
3. **加速比**：路线 A（准备并行 / 创建串行）**1.28~2.64x**（下限 1.2）、路线 B（准备 + 创建都并行）**1.75~3.68x**（下限 1.5，仅现代三端）；CPU 侧准备占串行成本 **40~91%**（D3D11 90.6 / D3D12 39.7 / VK 85.1 / GL 71.1%）。⚠️ **D3D12 是路线 A 收益最小的一端**（其创建本身占 ~60% 且**不被路线 A 并行化**）⇒ 选路线**不能只看 CPU 侧占比**。
4. **deferred context 可承担"数据搬运"** —— 三端录 `CopyBuffer`（staging → `DEFAULT`）→ `FinishCommandList` → immediate `ExecuteCommandLists`，读回正确。两个实测踩坑：deferred context 必须先 **`Begin(0)`**（不调则 VK 断言 `Queue type is UNKNOWN`；D3D11 原生 deferred 不调也能跑）、staging 缓冲只能 **`MAP_FLAG_NONE`**（`MAP_FLAG_DISCARD` 被 D3D11 断言拒绝）。

**门禁**：新增 `gpu_upload_*` **5** 条（四端 + 1 条 `WILL_FAIL` **元断言**，把加速比门限钉成"有牙齿"的判据；GL 的 `--expect` **不含**结构上不可行的四键 —— "缺失即跳过并打印原因"）⇒ `gpu` 组 **62/62**（276.87 s）+ 非 `gpu` **21/21**。方法与复核触发条件 → `docs/verification/upload_probe.md`。

---

## [v6 C75] `V6.4` `M1` 第二步收口：生产引擎**窗口路径** MSAA（自建多采样靶 + 帧内 resolve）+ `viewer` / `gl_minimal` 的 `--msaa`

**日期**：2026-10-13 ｜ **性质**：**库改动**（`backend` / `app` 两域）+ 两处示例（**不动 shader / 契约 / PSO 变体维度**）；`M1` 第二步的**生产落地块**（读回口径块 = `C73`）。

**改动**：
1. **引擎窗口路径**（`src/backend/render_engine.cpp`）：交换链图像是单采样（`SwapChainDesc` 无采样字段）⇒
   `sample_count > 1` 时**自建**多采样颜色 + 深度靶，`RecordTraversal` 经**固定靶**渲染、`render_frame`
   帧内 `ResolveTextureSubresource` 回后备缓冲；`resize` 就地重建（`fixed_target_` **只改内容、不换地址**）。
   靶建不出来 ⇒ **回落 1× 并告警**（PSO 与靶必须同采样数，不一致 DG 直接报错 ⇒ 回落是唯一能继续跑的选择）。
2. **recipe = `msaa_probe` 的 `P3`**（`verification/msaa.md` §4.1 两条硬约束照做）：D3D 端颜色靶建
   `TYPELESS` + **显式 sRGB 的 RTV 视图** + resolve 时**显式指定 sRGB 格式**（交换链图像本身不是 sRGB，
   `ResolveSubresource` 要求源/目标格式**精确相同或 typeless**）；VK / GL 直接按 sRGB 建。
3. **`--msaa N`**（只支持 `1` / `4`，对齐 `scene_diff`；非法值告警后按 1 处理）：`viewer` 走
   `WindowTraits::render_settings.sample_count`；`gl_minimal`（**直连 DG**，故按 `P3` 自建靶 + 显式 resolve）
   自带解析 + 回落告警。**实际生效值固定打印在启动日志**；`--msaa 1` 与不带该参数**零扰动是构造性的**（靶不建）。

**验收（实测）**：四端（D3D11 / D3D12 / Vulkan / OpenGL）`--msaa 4` 均报
`[render_engine] window msaa targets initialized 1280x720 (msaa 4x)` / gl_minimal `MSAA effective = 4×`，
进程无 DG 错误；非法档位（`8` / `2`）被拒并回落 1×。
⚠️ **窗口路径没有读回通道** ⇒ 给不出逐像素判据：其正确性由 `C73` 的 `gpu_msaa_*_window`（4 条，同一条
DG 路）+ **人眼落盘**守。这条**边界已写进文档**（`verification/msaa.md` §5.2），不假装有机器判据。

**结论**：`V6.4` `M1` 第二步代码完成 ⇒ **`V6.4` 整体收口**（`P0`~`P6` + `M1` 两步）。

**门禁**：`gpu` 组 **57/57**（275.29 s，**无新增用例** —— 窗口路径无读回，不做假判据）+ 非 `gpu` **21/21**（9.05 s）。
证据 → `docs/verification/msaa.md` §5.2。

---

## [v6 C74] 门禁瘦身：`scene_diff` 视角环 **6 → 3**（单点真源 `_sd_gate_views`）⇒ `gpu` 组 378 s → **271.8 s**

**日期**：2026-10-13 ｜ **性质**：**门禁配置**（不动 asg 库、不改任何判据语义）；回应"门禁条数不少、每次全跑伤"的第一步。

**改动**：`scene_diff` 门禁的**视角环分辨率**由 **6 降到 3**（3 方位 = 0°/120°/240°，仍是完整一环）。
单一真源 = `asg_verification/CMakeLists.txt` 的 **`_sd_gate_views`**（`gpu_case` 宏据它追加 `--views N`，
**只此一处**）；此前该值散在宏体里写死为 `--views 6`。同步修正 6 处文档 / 注释里的 `--views 6` 与陈旧条数。

**取舍依据（拿两次实测翻车反推，不是拍脑袋）**：
- "只在某个角度可见"的缺陷 —— **任一非正面方位**即可暴露：两次真实翻车（GL 背面不剔除 ⇒ 头发发黑、
  GL 侧 `t1mr` 的 T1 多轮偏移）都出现在 view 1..5 的**任意**侧后视角上，**不是某一个特定角度**；
- 6 方位的**边际收益递减**，而成本是**线性**的（每加一个方位 = 每一条门禁多跑一轮四端）；
- 真正的兜底是**人眼看落盘 PNG**（图名 `_vN` 与日志偏航角一一对应 + `--view-list i` 定向复查）——
  这本就是既定口径（`scene_diff` 默认 `--views 1` 就是"给人看"的）。

**验收（机器判据）**：`ctest -C Debug -L gpu` **57/57 全绿**，实测 **271.77 s**（改前 45 条 / 6 方位 = 378.03 s）
⇒ 条数 +12 的同时总耗时 **−106 s（−28%）**。视角数变少只可能**变松**、不会假红。

**想调回去**：改 `_sd_gate_views` **一个数**即全门禁同步 —— 6（原值）/ 4（0/90/180/270 正交四方位）/ 2（正面 + 背面）。

**下一个杠杆（本次实测暴露，重要）**：继续砍视角的**边际收益已经很小** —— 单条用例耗时 ≈ **固定开销
5~7 s**（建引擎 / 载资产 / IBL 烘焙，与视角数**无关**）+ **每个方位 ≈2.3 s**（四端各一轮）⇒ 再降到 2 方位
每条例只能再省 ~2 s。要再快得动**固定开销**（合并用例 / 复用引擎）或走 `-j` 并行（假红风险见 `tests/README.md`）。

---

## [v6 C73] `V6.4` 第二步（窗口路径）读回口径：`P4-window` 并入既有 4 条门禁（**不新增用例**）

**日期**：2026-10-13 ｜ **性质**：**验证基建 + 实测事实**（**不动 asg 库**）；`M1` 第二步（`D103` ①）的第一块证据。

**改动**：`msaa_probe --window` **复用 `P3` 已有的 1× 基线读回**，追加"`1×` 直渲读回 vs `4×` resolve 到
**交换链后备缓冲**后读回"的逐像素比对 ⇒ 新断言键 `P4-window-interior-identical` / `P4-window-edge-only`
（判据与离屏 `P4` 相同：差异只许落在几何边缘对角线两侧 ~2 px 内 + 占比 ≤ 2%）。前者**同时进自判**
（`exit 1`）—— 非边缘逐位相同是硬不变量，不依赖 `--expect` 也有人守。

**为什么不新增门禁用例**：新断言**复用同一次开窗运行** ⇒ **零额外渲染开销**；只把 2 个键加进既有的
`gpu_msaa_{d3d11,d3d12,gl,vk}_window` 的 `--expect` ⇒ `gpu` 组仍 **57** 条，4 条窗口用例合计 **≈2.3 s**
（对照：全量最慢的 15 条是 `scene_diff` 四端 × 6 视角类用例，单条 14~19 s ⇒ 成本不在 MSAA 这组）。

**实测（四端，`--msaa 4`，窗口 240×240 = 57600 px）**：`P3` 1× 基线中间值 **0**；`4×` 中间值 200（GL 280）/
均值 **188.00**（GL 182.00）；`P4-window` 差异 **200 = 0.35%**（GL **280 = 0.49%**）、**`out_of_band = 0`**、
最远距对角线 **0.20 px**（GL 0.29 px）⇒ **非边缘逐位相同、四端一致**（GL 差异数更多与它采样点布局不同同源，非偏差）。

**结论**：`§5`「resolve 只改边缘 ⇒ **既有对拍基线不必重建**」**在交换链后备缓冲这条路上同样成立**
（此前只在离屏纹理上证过）⇒ `M1` 第二步在**读回口径**上无额外风险；色彩空间属性仍由 `P3` 守。

数据表全文 ⇒ `docs/verification/msaa.md` **§4.2**。**门禁**：`ctest -C Debug -R _window`（4 条）。

---

## [v6 C72] `V6.4` MSAA **落地（`P1`~`P5`，离屏线）**：`RenderSettings` + 能力协商 · 离屏靶与 resolve · PSO 采样数同源 · 4 条新门禁

**日期**：2026-10-13 ｜ **性质**：**库改动**（`state` / `backend` / `app` 三域）+ 验证基建；按 `planning/msaa.md` §11 串行走完 `P1`~`P5`（`P6` = 本条），**窗口路径留 `M1` 第二步**（`D103` ①）。

**改动**：
- **基座**：新增 `asg::RenderSettings{sample_count}`（`include/asg/state/render_settings.h`）—— ⚠️ 落 **`state`** 域而非 `app`（它要出现在 `backend` 公共签名，而 `app` 依赖 `backend` ⇒ 放 `app` 方向倒置；`planning/msaa.md` §12）；载体 = `WindowTraits::render_settings` + `initialize_offscreen(..., settings)`；新增 `RenderEngine::sample_count()` 读"**实际生效值**"。
- **能力协商**：颜色 ∩ 深度 `SampleCounts`，优先 4 → 再 2 → 否则 1 并 `warn`（`M2`）；**单一真源 = `Impl::sample_count_`**。窗口入口传 `>1` 时**显式拒绝 + 告警**（不静默按 1 渲染）。
- **资源层（离屏）**：颜色 / 深度靶按 `N` 建；`N>1` 时新增**单采样 resolve 靶**，`render_to_image` 在 `CopyTexture` **之前**插 `ResolveTextureSubresource`（`Format` 显式钉 `RGBA8_UNORM_SRGB`）。
- **PSO 层**：`RenderTargetDesc::sample_count`（与靶**同源**）⇒ 四处建点设 `SmplDesc.Count`；⚠️ **变体键不加维度** —— 每引擎一个管线实例 ⇒ 采样数在实例内是常量，§5 `3` 的"变体数 ×2"不成立（§12）。
- **工具层**：`scene_diff --msaa N` + `--require-cross-over PCT`（下限判据；与 `--msaa 1` 同用会**快速失败**）；`viewer` / `gl_minimal` 随第二步。

**验收（机器判据，全绿）**：`gpu` 组 **57/57**、非 `gpu` 组 **21/21**。
- **零扰动**：`--msaa 1` 与不带该参数的 PNG **SHA256 完全相同**；`sample_count=1` 时四条路径全不进（构造性，不靠测）。
- **四端不劣化**：`--msaa 4` 互拍 `vk` vs `gl` 占比 **0.1341%**（toycar **0.1388%**）≤ 2%（跨实现档），`vk` vs `d3d12/d3d11` max=2。
- **MSAA 生效指纹**：新增 `gpu_msaa_resolve`（下限 `0.02%` ⇒ 余量 ≈6.7×）+ `gpu_msaa_resolve_floor_meta`（`WILL_FAIL` 元断言：证明下限判据有牙齿）。

⚠️ **口径修订（须读）**：`planning/msaa.md` §6 原判据"半黑白边界 → 中间值落线性侧"**在生产路径不可实现** —— 造不出 `0`/`255` 平台值（清屏色固定 + 天空盒无条件绘制），且**覆盖率 `t` 未知 ⇒ 线性/编码逐像素不可判别**。色彩空间属性仍由 DG 层 `P1`/`P3` 守（同一 DG API）。全文 = `planning/msaa.md` **§6.1**。

数据表 ⇒ `docs/verification/msaa.md` **§5.1**；命名待整体 OPT 机制 ⇒ `decisions/backlog.md`「2026-10-13：`RenderSettings` 的命名与归属」。

---

## [v6 C71] `V6.4` MSAA `P4` 探针：**resolve 只改边缘像素**（非边缘与 1× 逐位相同）⇒ **对拍基线不必重建**

**日期**：2026-10-13 ｜ **性质**：**验证基建 + 实测事实**（**不动 asg 库**）；`P0` 探针**收口**（`planning/msaa.md` §4 四问全部定论）。

**`P4` 探针（`msaa_probe -m <端> --msaa 4`，四端）**：同 `P1` 几何跑两遍 —— ① 1× **直接**渲到单采样
sRGB 靶 → 读回（= 今天的 `render_to_image`）；② 4× 渲到多采样靶 → **resolve 到同一靶** → 读回
（= 上 MSAA 后的 `render_to_image`）；**逐像素比对**。判据 = 差异必须**只**落在几何边缘（对角线两侧
~2 px 内）**且**占比 ≤2%。

**实测（四端完全一致）**：差异 **128 / 8192 = 1.56%**，**离对角线 >2 px 的差异 = 0**，最大距离
**0.18 px** ⇒ **非边缘区域与 1× 逐位相同**。

**结论（`V6.4` 落地口径的直接输入）**：`render_to_image` 插 resolve 后，`sample_count=1` 档零扰动是
**构造性**的；"上 MSAA 后既有对拍基线"也**不需要重建** ⇒ 对拍判据沿用 **1× 档逐位不变 + MSAA 档
四端互拍走"超限占比"**。原理：MSAA 未开 sample shading ⇒ 每像素仍只在**像素中心**着色一次，全覆盖
像素所有采样同值 ⇒ resolve 字节与 1× 一致；只有部分覆盖的边缘像素会与背景线性平均。

**门禁**：`gpu_msaa_{d3d11,d3d12,gl,vk}` 4 条**各加 P4 断言**（`P4-interior-identical` / `P4-edge-only`）
⇒ `gpu` 组仍 **53**（不新增用例，只加固断言）；8 条 `gpu_msaa` 全绿。

**`P0` 收口**：`P1`/`P2`/`P3`（`C69`）+ `P4`（本条）⇒ **无剩余未知**。**待拍板** `M1`~`M4`（`M0` = 默认
关闭、`M5` 随 `P1` 自动关闭）⇒ 剩余工作量 ≈2.5~3.5 天（见 `planning/msaa.md` §11）。

数据表全文 ⇒ `docs/verification/msaa.md` §5。

---

## [v6 C70] `V6.4` MSAA `P3` 探针：**窗口路径（默认 FBO）resolve 同为线性** + 逼出**两条实现硬约束**（`msaa_probe --window`）

**日期**：2026-10-13 ｜ **性质**：**验证基建 + 实测事实**（**不动 asg 库**）；为 `planning/msaa.md` §4 的 `P3` 定论。

**`P3` 探针（`msaa_probe --window`，四端）**：开真实窗口 + 交换链（`RGBA8_UNORM_SRGB`）→ 建 MSAA 4× 靶
→ resolve 到**交换链后备缓冲**（GL 端即**默认 FBO 0**）→ `CopyTexture(后备缓冲→staging)` → `Map` →
同 `P1` 判据；另跑 1× 基线守"窗口读回链"自身。

- **`P3` 四端 = 线性空间、与离屏 `P1` 一致**：D3D11/D3D12/VK 中间值**全为 `188`**；GL 出
  `137`/`188`/`225` 混合（均值 **182**，与 `P1` 的 181 同族）
  ⇒ DG 自认的"默认 FBO 的 sRGB 控制坏区"（issue **#124**）在这条路径上**未**表现为色彩空间错
  （GL 的 `glBlitFramebuffer` 不引入二次编码）⇒ `P3` 风险**解除**。
- 1× 基线四端均"无中间值" ⇒ **窗口读回链本身通**，结论可信（探针自我守门项）。

⚠️ **实测逼出两条实现硬约束**（生产实现必须照做，已写回 `planning/msaa.md` §5）：
- **① D3D 端**：交换链图像**本身不是 sRGB**（sRGB 只在 RTV 视图上），而 `ResolveSubresource` 要求
  源/目标格式**精确相同或 typeless** ⇒ 多采样颜色靶必须建 **`TYPELESS`** + 显式 sRGB RTV 视图，且
  resolve 时 **`ResolveTextureSubresourceAttribs::Format` 必须显式填 sRGB** —— 否则 DG 按目标的
  `RGBA8_UNORM` 解析 ⇒ **编码空间平均**（中间值变 `128`）。VK / GL 交换链图像本就 sRGB，无需 typeless。
- **② 读回**：staging 必须与**后备缓冲纹理**同格式（D3D = `RGBA8_UNORM`，GL / VK = `RGBA8_UNORM_SRGB`）。
（首版探针在 D3D11 上正是栽在 ① 的格式检查上 —— 报错原文见 `verification/msaa.md` §4.1。）

**门禁**：新增 `gpu_msaa_{d3d11,d3d12,gl,vk}_window` **4 条** ⇒ `gpu` 组 **49 → 53**；非 GPU 组 **21/21** 仍全绿。
**剩余**：`P4`（读回口径：`1×` vs `4×` 非边缘逐位一致）。**待拍板** `M1`~`M4`（`M0` 已给结论 = 默认关闭；`M5` 已随 `P1` 定论自动关闭）。

数据表全文 ⇒ `docs/verification/msaa.md` §4 / §4.1 与 §6。

---

## [v6 C69] `V6.4` MSAA `P0` 探针：sRGB resolve **四端线性一致** + 多采样深度靶四端可用（`msaa_probe`）

**日期**：2026-10-13 ｜ **性质**：**验证基建 + 实测事实**（**不动 asg 库**）；为 `planning/msaa.md` §4 的 `P1` / `P2` 定论。

**新增探针 `asg_verification/msaa_probe/`**（不经 asg 封装、直链 DG 四后端；`--msaa N` / `--expect`）：
- **`P1`**：清黑 + 只画"左下三角" ⇒ 斜边像素**部分覆盖** ⇒ resolve 必出中间值；判据**位置无关**
  （"非 `0`/`255` 像素的均值" vs 阈值 **158**：sRGB 是**凹函数** ⇒ `sRGB(mean) > mean(sRGB)`，Jensen 不等式）。
- **`P2`**：多采样颜色/深度靶 + DSV，同一**全屏**三角形**先近（红）后远（蓝）** ⇒ 深度生效应"全红"
  （⚠️ **顺序敏感正是判别力所在**）；另跑 1× 基线守探针自身。

**实测（四端，`--msaa 4`）**：
- **`P1` 四端全部 = 线性空间平均**（D3D11/D3D12/VK 中间值**全为 188**；GL 均值 **181**）
  ⇒ `planning/msaa.md` §3.5.5 **发现 A**（DG 的 GL 后端全局 `glEnable(GL_FRAMEBUFFER_SRGB)`、而 resolve 走的
  `glBlitFramebuffer` **不碰**该状态）**被实测确认** ⇒ `P1` 风险解除。
- ⚠️ **意外事实：GL 的 MSAA 采样点布局与 D3D/VK 不同**（GL 出 `1/4` 与 `3/4` 覆盖率 `137`/`225` 各 64 个；
  D3D/VK 只有 `1/2` 覆盖率 `188` 共 128 个）⇒ **MSAA 档四端逐像素对拍 `max=0` 在原理上不可能**
  （差异来自**采样点位置**这一后端属性，非几何/着色）⇒ 判据只能走"超限占比"阈值。
  此前只是**推测**（"MSAA 本就改边缘像素"），本条给出**量化证据**。
- **`P2` 四端 `msaa-depth-create` / `msaa-depth-occlusion` / 基线全 ok** ⇒ `D32_FLOAT` + `SampleCount=4` + DSV
  四端可用、MSAA 下深度测试**正确生效**、**深度无需 resolve**（与 §3.5.1 VSG、§3.5.2 DG 官方两条独立证据一致）
  ⇒ `P2` 风险解除，GL 的 FBO 完整性疑点消除。

**门禁**：新增 `gpu_msaa_{d3d11,d3d12,gl,vk}` **4 条**（把上表固化成断言）⇒ `gpu` 组 **45 → 49**；非 GPU 组 **21/21** 仍全绿。
**剩余最高风险**：`P3`（窗口路径 + **默认 FBO** 的 sRGB resolve；DG 自认坏区，issue **#124**）—— 落 `gl_minimal --msaa`，**未测**。

数据表全文（含探针自身 bug 的教训）见 `docs/verification/msaa.md`。

---

## [v6 C68] `V6.4` MSAA **落地评估页**（不动代码）：DG 交换链**无采样字段** + 读回口径待定

**日期**：2026-10-13 ｜ **依据**：`roadmap_v6.md` §C.3 评估门槛（碰 **PSO 维度** / 有已实测成本的项先出评估页）；批次 4 首项。

**结论（已核 DG 源码，非记忆）**：
- ⚠️ **`SwapChainDesc` 没有 `SampleDesc` / `SampleCount` 字段**（字段仅 `Width/Height/ColorBufferFormat/DepthBufferFormat/Usage/PreTransform/BufferCount/Default*Value/IsPrimary`）⇒ **交换链恒单采样、DG 不代劳 MSAA** ⇒ 窗口路径要 MSAA 必须**自建多采样靶 + resolve 回后备缓冲**。
- `TextureDesc::SampleCount`（只有 **2D / 2D array** 可多采样，且**多采样纹理只能 1 mip**）；`GraphicsPipelineDesc::SmplDesc` ⇒ **采样数是 PSO 的一个维度**（变体数 **×2**）；resolve = `ResolveTextureSubresource(src, dst, attribs)`（**src 多采样、dst 非多采样**）。
- 全仓 `SampleCount` / `SampleDesc` / `ResolveSubresource` 在库内 **0 命中**；唯一采样代码是 `ddx_probe`，但它是**单靶、无深度、`RGBA32_FLOAT`、无 sRGB** ⇒ 与生产路径（有深度 + `RGBA8_UNORM_SRGB` + 走库内 `render_to_image`）**不同构**，结论**不可直接外推**。

**头号风险 = 读回口径**：四端对拍全依赖 `render_to_image`（单采样 color → staging → `Map`）⇒ 上 MSAA 必须插 resolve；而 **`RGBA8_UNORM_SRGB` 上 resolve 的"平均空间"四端是否一致未实测** —— 探针 `P1` 给出**可判别**设计（线性平均 ⇒ ≈188 / 字节平均 ⇒ ≈128，两者差得远）。

**待拍板**：`M1` 范围（建议**两步走**：先离屏，再窗口）· `M2` 档位（建议 `1 / 4`）· `M3` `RenderSettings` 落 `app` 域 · `M4` 仅 `sample_count > 1` 进 resolve 分支（⇒ 零扰动是构造性的）· `M5` sRGB 四端不一致时的处置（**须 `P1` 实测后定**）。

**成本**：探针 `P1`~`P3` 1~1.5 天 + 落地 1.5~2 天 + 判据 / 回写 0.5~1 天。
**边界**：不做 FXAA / TAA / SMAA（属**消费方**）· 不动 IBL 的采样数 · 不引 DG `RenderPass`。

评估页 = `docs/planning/msaa.md`。

---

## [v6 C67] `KHR_texture_basisu` 落地（**读 + 写**）：库内 KTX2（UASTC + Zstd），**默认 PNG 零扰动**

**日期**：2026-10-13 ｜ **性质**：**io 域能力新增**（**零新增依赖**：`ktx` 已随 `D102` 批次接入；**默认行为不变**）。

**变更**：

- **读侧（无条件支持）**：`decode_image` 按 **KTX2 魔数**分流 libktx（`CHECK_GLTF_BASISU` **按该扩展规则**校验后加载 → `TranscodeBasis(RGBA32)`）；`gltf_read` 的第二源解析泛化为 `{KHR_texture_basisu, EXT_texture_webp}`（basisu 优先）并收编进 `kSupportedExtensions` —— 后者**必需**：`extensionsRequired` 含它而本侧不认 ⇒ 文件被**整份拒读**（该扩展允许"无回退"形态）。
- **写侧（显式开启）**：`GltfImageCodec` 增 `Ktx2`（**默认 `Png`**）；**同图双出**（PNG = 核心 `source` 回退 + KTX2 = 第二源）⇒ 只进 `extensionsUsed`、**不进** `extensionsRequired`；`mimeType = image/ktx2`、旁路后缀 `.ktx2`。
- **规范硬约束（写侧 fail-closed）**：宽高**必须是 4 的倍数**，不满足 ⇒ 该档**只留 PNG 回退**（实测：libktx 编得出，但按扩展规则校验的读器**读回即拒** ⇒ 这个 fail-closed 是必需的）。DFD 色彩空间按**材质槽**判定（色彩 ⇒ `BT709+SRGB`；非色彩 ⇒ `UNSPECIFIED+LINEAR`）⇒ `ImageKey` 去重键**增 `color_data`**（同一张图两种用途各占一条）。
- **默认零扰动**：不开选项 ⇒ 产物与改动前**同形**（不产 `.ktx2`、不带该扩展）。

**编码档 = UASTC + Zstd（有损）**：`threadCount=1` + 不开 RDO ⇒ 同输入产物**逐字节确定**；但**像素不保真**（4×4 样图往返逐通道最大偏差 1/255）⇒ 该档判据只能是"尺寸 + 容差"，**不能**沿用逐字节断言。

**判据（2026-10-13 实跑）**：

- `ctest -LE gpu` **21/21 全绿**。
- `[gltf]` 两个新用例（426 断言）：双出结构 / `color_data` 去重维度 / KTX2 魔数 / 只进 `extensionsUsed`；往返**容差 ≤2** + 读侧**偏好**与**回退**反证 + 尺寸 fail-closed + 默认档零扰动。
- ⚠️ **本档不进 `external` 门禁**：官方校验器对它只报 1 条 Info、Errors 0（**不真解码** KTX2）⇒ 合规自断言的代理 = 读侧 libktx 的 `CHECK_GLTF_BASISU`（规则来自 libktx，非自编）。

**未做 / 边界（诚实记录）**：mip 金字塔**不生成**（规范只 SHOULD，实测不被拒）；**无回退**形态不产（若要做，得先接上至今**从未被消费**的 `GltfWriteOptions::extensions_required`）；"体积悖论"沿用 `C66` 解法。

**修掉的问题**：① 读侧第二源循环对**缺失键**取 rapidjson `operator[]`（回退路径必 abort）⇒ 补 `HasMember`；② 测试起始清理用 `cleanup()`，而外部门禁设 `ASG_TEST_OUTPUT_DIR` 时它是**空操作** ⇒ 上一 SECTION 的 `.ktx2` 残留致"不产 `.ktx2`"断言假红（手动全绿、门禁全红）⇒ 改无条件 `remove`；③ **既有**编译错误：`ktxTexture_GetImageOffset(ktxTexture2*)` ⇒ `ktxTexture2_GetImageOffset`（该段此前从未编译通过）。

**评估页**：`docs/planning/texture_basisu.md`（含探针实测：mip 是否强制 / DFD 色彩空间 / 确定性）。

---

## [v6 C66] `EXT_texture_webp` 落地（**读 + 写**）：库内 WebP 编解码，**默认 PNG 零扰动**

**日期**：2026-10-13 ｜ **性质**：**io 域能力新增**（引入依赖 `libwebp`；**默认行为不变**）。

**变更**：

- **依赖**：`libwebp` 入根 / 库仓 manifest；`src/CMakeLists.txt` 链 `WebP::webp`（**PRIVATE**，运行时 DLL 由 `$<TARGET_RUNTIME_DLLS:asg>` 自动部署）。归属依据 = **D102**（`EXT_texture_webp` 在官方注册表 Ratified 节 ⇒ 归库本体）。
- **读侧（无条件支持）**：`decode_image` 按 `RIFF????WEBP` **魔数**分流 libwebp（stb 不认 WebP）；`gltf_read` 认 `texture.extensions.EXT_texture_webp.source` **优先**，解码失败**退回核心 `source`**（坏字节**不丢贴图**）。
- **写侧（显式开启）**：`GltfWriteOptions::image_codec`（新枚举 `GltfImageCodec`，**默认 `Png`**）；WebP 档**同图双出**（PNG = 核心 `source` 回退 + **无损** WebP = 第二源）⇒ 因此只进 `extensionsUsed`、**不进** `extensionsRequired`。
- **默认零扰动**：不开选项 ⇒ 产物与改动前**同形**（不产 `.webp`、不带该扩展、既有断言不退化）。

**修掉的真 bug（实测踩到）**：`build_image` 去重命中时返回**容器内下标**，而两种编码**交错**写进同一个 `images[]` ⇒ 容器下标 ≠ 全局下标 ⇒ **第二源的 `source` 会指向 PNG 条目**（位图仍在、语义错，且**第三方校验器不报** —— 它只查引用是否越界）。已改为记录**全局下标**。

**判据（2026-10-13 实跑）**：

- `ctest -LE gpu` **21/21 全绿**，含新增 **`gltf_external_validate_texture_webp`**：官方校验器 `numErrors=0`，且它会**真解码** WebP 载荷 ⇒ 这是"我们写出的 WebP 是**合法图片**"的常驻证据。
- `[gltf]` 两个新用例：同图双出 / 只进 `extensionsUsed` / 往返**逐位**；读侧**偏好**（破坏回退仍正确）、**回退**（破坏第二源仍正确）、**默认档零扰动**。
- ⚠️ 期间红过两次并已修：① 测试对**缺失键**取 `operator[]`（rapidjson assert/abort ⇒ 连带 11 个 external 档级联失败）；② 上述下标 bug。

**未做 / 边界（诚实记录）**：

- **有损 WebP 不做**（首期）：有损会让 `write→read` 回来的像素变化 ⇒ 判据只能退化成 PSNR / 容差。
- **`KHR_texture_basisu`（`ktx`）未做**：按 `D102` 同样**归库**，但仍是独立一项（`ktx.lib` 已含 Basis / UASTC 转码 ⇒ **不需要** `basisu` 端口）。
- **`EXT_texture_avif` 不做**：⚠️ 归属已于 2026-10-16 由 `C101` 改判**库本体**（本节原记"未注册 ⇒ 归桥"作废）；**"不做"的结论不变** —— 仍按「无消费者不补」等触发（`decisions/backlog.md`）。

---

## [v6 C65] glTF 扩展**归属判据**定案（`D102`）：图片容器类扩展 —— webp / basisu 归库、AVIF 家族归桥

**日期**：2026-10-13 ｜ **性质**：**决策 + 口径修正**（**无渲染行为变更、无依赖变更**）。

**变更**：

- **判据**（`decisions.md` **D102**）：归属看"**是不是 Khronos 注册（Ratified）的 glTF 扩展**"；"传递依赖脏 / 失败可降级"降级为**成本 / 排期**依据（不再担任归属依据）。
- **逐条归属**：`KHR_draco_mesh_compression` · `EXT_meshopt_compression` ⇒ **库**（已落地）；`EXT_texture_webp`（`libwebp`）· `KHR_texture_basisu`（`ktx`，**不需要 `basisu` 端口**）⇒ **库**（归属定、读侧待排期）；`EXT_texture_avif`（`libavif` + `aom`/`dav1d`/`libyuv`）⇒ **桥**。
- **口径修正**：`src/CMakeLists.txt` 与 `src/io/geometry_codec.h` 里"图片容器类扩展**一律**出库"的表述改为指向 `D102`（`avif` 未注册仍出库；`webp` / `basisu` 是 Ratified ⇒ 归库）。
- **回写**：`AGENTS.md` §4（桥的边界判据）、`planning/roadmap_v6.md` §B.2 `V6.8`、`planning/texture_webp.md` §3/§6/§8。

**判据（实测 2026-10-13，非记忆）**：

- **官方注册表** `KhronosGroup/glTF` → `extensions/README.md`：Ratified 节**含** `EXT_texture_webp` / `KHR_texture_basisu`；**五类清单全查 `EXT_texture_avif` 零命中**；`draft-2.1` 同表同样只有前两个。
- **官方校验器** `2.0.0-dev.3.10` 探针：`EXT_texture_webp` **零消息**；`KHR_texture_basisu` / `EXT_texture_avif` 各 **1 条 Info**（not supported）、**Errors = 0** ⇒ 后两者只能自断言，不进 `external` 门禁。
- **依赖离线性**：`libavif` / `aom` / `dav1d` / `libyuv` 源码包**已落 `.vcpkg/downloads`**，无代理重跑 **5/5 `Using cached`**（AVIF 侧随时可开工）。

✅ **已补记（2026-10-13 批次收口）= `C64b`**：几何压缩扩展（`draco` + `meshoptimizer`）的**代码落地**（`src/io/geometry_codec.*`、`src/CMakeLists.txt`）原缺 CHANGELOG 节，现已单列。

> ⚠️ **2026-10-16 修订**：本节的**判据已被取代**（`CHANGELOG` **`C101`** / `decisions.md` `D102`）—— 现行判据 = 「**本体能否承载**」，`EXT_texture_avif` 也随之改判**库本体**（**归属变、排期不变**）。本节其余内容（注册表核实 / 校验器探针 / 依赖离线性）**仍然有效**，作历史证据保留。

---

## [v6 C64b] 几何压缩解码进库本体：`KHR_draco_mesh_compression` + `EXT_meshopt_compression`（**读侧**）

**日期**：2026-10-13 ｜ **性质**：**io 域规范覆盖补齐**（依赖 `draco` / `meshoptimizer`，均 **PRIVATE**）。
⚠️ **编号说明**：代码 2026-10-13 10:03 落地 —— **晚于 `C64`、早于 `C65`** ⇒ 按落地时序插在此位（沿用 v5 `C3b` 后缀先例，**不动既有编号**）；本条 = `C65` 那条遗留的补记。

**动机**：素材库兼容性审计（真实资产批量过一遍）发现这两类扩展**不实现就整份文件读不出** —— 不是"少一张贴图"那种可降级项 ⇒ 属 io 域读 glTF 的**必要环节**，不是职责扩张。

**变更**：
- **新增 `src/io/geometry_codec.{h,cpp}`**（**库内部**、不进公共 API）：draco / meshopt 的头只在该 `.cpp` 出现（与 `io/image_codec.cpp` 隔离 stb 同一手法）。
- **两个接入点（挂载层级不同）**：`KHR_draco_mesh_compression` 挂 `primitive.extensions` ⇒ 属性 + 拓扑整条压进 Draco 流、对应 accessor **没有 `bufferView`** ⇒ 走 `decode_draco_primitive`（**不能**复用 `build_accessor`）；`EXT_meshopt_compression` 挂 `bufferViews[i].extensions` ⇒ 压单视图字节、在 `Reader::view_payload` **透明解压** ⇒ 对 `build_accessor` / `view_region` 无感（`decode_meshopt_view`）。
- **反量化口径与读器同源**：Draco 侧只补 `normalized` 那一步，公式与 `gltf_read.cpp` 的 `read_element_float` **完全一致**；**不做** min / max 线性重映射（与 three.js `GLTFLoader` 同口径）。
- **白名单收编**：`kSupportedExtensions` 加这两个名字 —— 否则 `extensionsRequired` 含它们 ⇒ 文件被**整份拒读**。
- **依赖**：`vcpkg.json` 加 `draco` / `meshoptimizer`；`src/CMakeLists.txt` PRIVATE 链 `draco::draco` / `meshoptimizer::meshoptimizer`（DLL 由 `$<TARGET_RUNTIME_DLLS:asg>` 自动部署）。**与 `C64` 不构成方向回退**：那次甩的是 assimp（多格式巨兽 + 一串传递依赖），这里是单编解码器、**零传递依赖**。

**判据（诚实记录）**：
- 单测**只验"声明不再触发拒绝"**（`[gltf]` 灯用例末的 `newly_supported_extensions` 循环，6 个扩展名逐个断言）—— ⚠️ 合成一条 Draco 流需要**编码器**，不适合塞进单测。
- **解码正确性靠真资产取证**（素材库兼容性审计，非单测）：10 个真实资产 ⇒ **4 OK / 4 PARTIAL / 2 REJECT**；PARTIAL 的唯一提示是 `minFilter` 的 mipmap 变体退化（**与几何无关**），2 个 REJECT 的原因是当时 `KHR_texture_basisu` 未支持（**已由 `C67` 消除**）；`duck` / `ferrari` / `gears` / `tennyson-bust` 读出合理 AABB。
- ⚠️ **缺口**：**无 `gpu` / `external` 门禁**（纯读侧、无产物可交第三方判卷）；坏流 / 未知 `mode`·`filter` 等 fail-closed 路径只有 warn，**未单测**。

**未做**：写侧（无压缩器消费者）；`morph` / 蒙皮变体的 Draco 路径（本引擎未落这些字段）。

---

## [v6 C64] 数据桥**整体摘除**（桥出局）：图片文件层迁入库内 + 桥仓留占位 + 下游收口

**日期**：2026-10-12 ｜ **动机**：C63 给出"整体摘掉"的开关后，用户拍板**现在摘**（不再长期挂开关）；glTF 已由库内原生读器承载，桥剩余价值 = 非 glTF 多格式，留待重构。

**变更**（总集 + 四仓；`asg_data_bridge` 由 14 文件缩到 2）：

- **库内补位**：`asg::read_hdr` / `asg::write_png` 进公共 API（`include/asg/io/image_file.h` + `src/io/image_file.cpp`），复用 `io/image_codec.cpp` 那份 stb 实例化 ⇒ **不新增依赖、不新增实例化点**。
- **桥仓**：删 `include/asg/db/*`、`src/*`（assimp 导入 / read·write image / 两份 stb 实例化）、包配置模板与自带的 `vcpkg.json`、`CMakePresets.json`；只留 `README.md` + 占位 `CMakeLists.txt`（**不产出 target**）。顶层 `ASG_BUILD_DATA_BRIDGE` 开关**删除**，`add_subdirectory` 改无条件。
- **下游收口**：`scene_diff` / `model_viewer` 去掉 assimp 插件与 `<asg/db/*>` ⇒ **只吃 glTF**；示例 `data_bridge_demo` 删除；`model_viewer` 默认资产换为**同仓新增** `assets/box.gltf`（24 顶点立方体 + 面法线 + 内嵌棋盘格贴图；由 `.ai_scratch/gen_box_gltf.ps1` 生成，官方 glTF 校验器 **0 error**）。
- **门禁**：`gpu_uv_tiled` **注销**（其唯一消费者，原资产 `female02` 是 `.obj`）⇒ `female02` 随之移出验证仓；判据与恢复条件写进 `asg_verification/CMakeLists.txt` 注释 + `backlog.md`。
- **依赖**：根 / `asg_examples` / `asg_verification` 三份 `vcpkg.json` 移除 `assimp`（`stb` **保留** —— 库本体 `io/image_codec.cpp` 需要）。

**判据（实测 2026-10-12）**：`scene_diff --scene toycar` ⇒ 加载 → 四端渲染 → 库内 `write_png` 落盘 → `PASSED`；新 `box.gltf` 经 `--model` 读入正常（AABB `radius=0.87` = √3/2 半对角线）且**内嵌贴图 + 法线**渲染正确（肉眼核对落盘 PNG）。

**取 / 舍**：**取** 30 条四端对拍门禁（ToyCar / FlightHelmet 均为 glTF ⇒ 走原生读器）；**舍** `gpu_uv_tiled` 1 条 + 非 glTF（obj / fbx / dae…）导入入口。

⚠️ **遗留**：`planning/normal_ao.md` 把 `female02`（头发 UV 110）当切线路线的"试金石"，该资产已移出 ⇒ 将来做切线需另备带**超大 UV 的 glTF** 资产（与 `gpu_uv_tiled` 同一恢复条件）。

---

## [v6 C63] 构建开关：`ASG_BUILD_DATA_BRIDGE` **全链生效** + `--preset core`（只聚焦库本体）

**日期**：2026-10-12 ｜ **动机**：数据桥**后续全部重构**（用户定）⇒ 先给一个"整体摘掉"的入口，期间专注 asg 库本体。

**变更**（**默认 ON ⇒ 对今天零行为变更**；原选项只挡了 `add_subdirectory(asg_data_bridge)`，**挡不住下游**）：

- **顶层**：`OFF` 时打印原因（原先只是静默不加子目录）；选项注释写清语义与代价。
- **`asg_examples` / `asg_verification`**：桥依赖块改为**开关驱动**——`OFF` 时**不再 `find_package`（否则 FATAL）**，改而跳过桥相关目标并打印原因：示例 `data_bridge_demo` / `model_viewer`；验证仓 `scene_diff` 及其名下**全部四端对拍用例**。ON 时桥不可得**依旧 FATAL**（要跳过必须显式改开关，不静默）。
- **`CMakePresets.json`**：新增 `core`（configure / build / test 三件 = `default` + 桥 / examples / verification 全关）；`default` **显式声明四个 `ASG_BUILD_*`**——否则 `--preset core` 之后回 `--preset default` 会**静默**停在关桥态（实测踩到）；`-D` 仍覆盖 preset（已验）。
- **`README.md`**：构建节新增"只聚焦库本体"用法 + 代价；顺带校正"进展"节过期计数与已做项。

**判据（实测 2026-10-12）**：

- `cmake --preset core` ⇒ 配置通过；`ctest --preset core` ⇒ **20/20**（库自带单测 5 组 + external 11 + audit 2 + doc 2）。
- `cmake --preset default -DASG_BUILD_DATA_BRIDGE=OFF` ⇒ 四条"跳过"信息齐出、**配置通过**，examples / verification 其余目标照建、构建 `EXIT=0`；用例数 **66 → 35**。
- `cmake --preset default` ⇒ 恢复 **66/66**（12 个 exe 全在；非 GPU 组 20/20）。
- 库本体（`tests/` + doc / audit / external 门禁）**全程未受影响**。

⚠️ **代价（写在开关注释里）**：`scene_diff` 依赖桥（模型加载 / PNG 落盘 / HDR 读入）⇒ 关桥会连带**不注册四端像素对拍那一整类 `gpu` 门禁**（`t1` / `t1mr` / `alpha*` / `ao*` / `normal` / `rg_*`）；探针门禁（`dgarrays` / `ibl` / `ddx`）不受影响。

**遗留**：`assimp` 仍是总集 manifest 的默认依赖（关桥后不再被引用）—— 想连安装也省掉需把它挪成 manifest feature，但那会让**默认构建缺依赖**，故不做（assimp 走 vcpkg 二进制缓存）。

⚠️ **现状（2026-10-12，同日）**：本节两项**均已撤销**——① `ASG_BUILD_DATA_BRIDGE` 开关随**桥整体摘除**而删除（`C64`）；② `--preset core` **不保留**，preset 收敛为**单套 `default`**（configure / build / test 同名），"只建库本体"改由命令行覆盖 `-DASG_BUILD_EXAMPLES=OFF -DASG_BUILD_VERIFICATION=OFF` 实现。`default` 仍**显式声明**那 3 个 `ASG_BUILD_*`（preset 不列的 cache 变量会残留旧值）。详见 `AGENTS.md` §5 / `README.md` 构建节。

---

## [v6 C62] 批次 3 步骤 2：`normalTexture`（法线贴图）**整链落地** —— `B` 路线 TBN + 零扰动 + 四端对拍

**日期**：2026-10-12 ｜ **依据**：`roadmap_v6.md` §C.1 **批次 3**（`V6.2` 步 2 → `V6.9` 后半）；评估页 `planning/normal_ao.md`；前置探针 `verification/ddx_convention.md`（`C61`）。

**变更**（**四段整链**；`N4` ① ⇒ **不碰 T1** —— 法线只喂内置材质，`asg_abi.hlsli` / `AsgFragmentIn` **一行不改**）：

- **`io`（读 + 写）**：`gltf_read.cpp` 读 `normalTexture`（`scale` **规范无下限** ⇒ **负值合法**，只拦 NaN —— 与 `occlusionStrength` 的 `minimum: 0` **不同**，勿照抄）；`gltf.cpp` **写** `normalTexture`（`scale` 只挂在贴图内部 ⇒ 无贴图则整键不写、默认 `1.0` 不写）= **`V6.9` 后半**。
- **`state`**：`Material::normal_image` + `normal_scale`（规范默认 1.0）；取值口 = `backend/material_util.h::effective_normal_scale()`（**无贴图 ⇒ 0**），两条路径共用（防双轨漂移）。
- **现代端**：per-material SRB 新变量 `g_normal_tex`（**线性**独立纹理，与 MR 同款 —— 非 sRGB）+ per-draw 槽 `g_surface.y`（**复用 spare 分量** ⇒ payload / 槽尺寸**零增长**，`240B` 不变）。
- **GL 端**：**第 5 条** `Texture2DArray`（`RGBA8_UNORM` 线性 + 白层兜底）+ slice / 有效强度**合并**为一个 `float2` 折进顶点（`ATTRIB12`，stride `112 → 120`，GL 属性 `12 → 13`，DG 上限 16 ⇒ 余 3；沿用 `N5` ① 合并口径）。
- **PS**：新增 `asg_tbn.hlsli`（屏幕导数 **`B` 路线** TBN 的**单点实现**，四份 PS 共用）—— `ASG_DDY(v)` 宏**分端定义**：现代三端 `ddy(v)`、**GL `-ddy(v)`**（`C61` 实测 GL 整体取反）；**零扰动是构造性的**：`scale == 0`（无贴图）⇒ **首行直接返回几何法线**（不进扰动算术）—— 不写成"乘 0 后再 `normalize`"（那会差 1 ulp，T1 逐位对拍会红）。

**判据**：

- `gpu_normal_diff`（`--scene normal --expect-replica differ`）：程序化**均匀**法线贴图（解包 ≈ 32° 扰动；⚠️ **不能**取 `(128,128,255)` —— 那是恒等变换 ⇒ 判据平凡失败）⇒ 与"不挂"基线**必须不同**（`--views 1` 实测 `max=126` / 超限 2.61%）—— **唯一能抓住"法线扰动在四端共同静默失效"的判据**（那种情况跨端依旧一致、既有场景全绿）。**同时是 GL `ddy` 的回归断言**：漏取反 ⇒ T/B 镜像 ⇒ 与其余三端像素不同。
- **真实资产档**：ToyCar 的 glTF **自带两张** `normalTexture`（1024² / 512²）⇒ GL 侧 `SceneNormalTextureArray (linear): 2 image(s)`，四端 6 视角一致（`vk vs gl max=8` / `modern max=1`）；由既有 `gpu_rg_toycar_t0/t4` **永久守住**（不另设重复用例）。
- **零扰动**：无 `normalTexture` 的全部既有场景（`materials` / `transform` / `grid` / `t1` / `t1mr` / 各 `alpha*` / `ao*`）**逐位不变**（由 `effective_normal_scale == 0` 构造保证）。
- **单测**：`[gltf]` **26 用例 / 871 断言**（新增"无贴图不写键 / 默认不写 `scale` / **负值照写** / 往返保真"与"读侧**负** `scale` 被接受"）、`[state]` 材质字段默认值 + 克隆 + `compare` 覆盖；**全量 117 用例 / 1831 断言**。
- **门禁**：**GPU 46/46**（新增 `gpu_normal_diff`）+ **非 GPU 20/20**（新增 `gltf_external_validate_normal`）。

**附带（同轮实测暴露，均为"静态默认"陷阱）**：① GL 端 `PsoSamplerTables` 的 immutable sampler 表按**材质阵列名逐条列出**（`k_material_arrays` `4 → 5`）—— 新 array **漏列 + 漏 MUTABLE 声明** ⇒ DG 把它当 **static** 变量，建 PSO 时直接报 `No resource is assigned to static shader variable 'g_normal_tex'`（GL 采样退化成**未绑定** ⇒ 与其余三端 2.83% 像素不符）。② `k_gl_attribute_count` 的"**数字旧**"随 `ATTRIB12` 更新为 `13`（`normal_ao.md` §1 顺带发现的另一半"**全 backend 无引用**"仍留）。

**未做**：步 3 切线（按需 —— `B` 路线在 ToyCar 上四端一致，无升级信号）· `female02` 头发硬边 / UV 110 的**人工目视**复核（`B` 路线瑕疵试金石，见 `normal_ao.md` §7-1）· 真实资产法线的 A/B（需"剥掉法线"的副本，记 `backlog`）。

---

## [v6 C61] 批次 3 步 2 前置：`ddx / ddy` 四端导数约定**实测**（GL 取反）—— 6 条新门禁

**日期**：2026-10-12 ｜ **依据**：`planning/normal_ao.md` §3（**`B` 路线动手前必做**）；`roadmap_v6.md` §E 默认下一动作。

**为什么必须先测**：`B` 路线的 TBN 基向量**完全由屏幕导数推出**，而四后端的着色器转译路径不同
（D3D11 = FXC、D3D12 = DXC（直吃 HLSL）；VK = glslang；**GL = glslang → SPIRV-Cross，`ddy` → `dFdy`**），
GL 的窗口 y 方向又与 D3D / VK 相反 ⇒ 若转译未做符号补偿，GL 的 T / B 会**同时反向**（切线空间扰动镜像）。

**工具**：新增 `asg_verification/ddx_probe/`（**直链 DG 四后端、不经 asg 封装**，同 `dg_array_probe`）。
全屏三角形 + 屏幕仿射顶点属性 ⇒ 导数有闭式解，CPU 用**同一组公式**算参考（"公式对不对"被消掉，
只剩符号 / 数值这一个变量）；5 个 mode 渲到 `RGBA32_FLOAT` 离屏靶回读 3 个内部像素；
`--msaa 4` 再跑一遍做逐值对照。用法：`ddx_probe -m d3d11|d3d12|gl|vk [--msaa 4] [--expect ...]`。

**事实（四端实测）**：`P0-ddx-world` / `P1-duvdx` **与解析值逐位相同（err = 0.000e+00）**（探针自证）；
**D3D11 / D3D12 / Vulkan：`ddy` 沿屏幕 y 向下**（`ddy(world).y = -0.03125`）；**OpenGL：整体取反（`+0.03125`）**
—— 旁证 = DG 自述的 `NDC.YtoVScale`（GL `+0.5` vs 其余 `-0.5`）。手性 `dot(cross(T,B),N)` 四端同为 `-1`
（T / B 同时变号 ⇒ 叉积不变）⇒ **手性相同 ≠ 基向量相同**。
**MSAA 4× 与 1× 四端逐值一致** ⇒ 上 MSAA（`V6.4`）不改变本结论（顺带证明 GL 端 2D MSAA 靶 + resolve 可用）。

**处置（步 2 必须做）**：GL 变体**对 `ddy` 取反** —— 共享 hlsli 只走一个 `ASG_DDY(v)` 宏
（非 GL = `ddy(v)`，GL = `-ddy(v)`）；⚠️ 它与 `gpu_ddx_gl` 的期望值是**一对**，改一处必须改另一处
（复核触发条件写在事实页 §3）。

**门禁**：新增 **6** 条 `gpu_ddx_*`（四端 + GL / VK 的 MSAA 4×，全部带 `--expect` 钉死实测事实）；
`gpu` 组 **39 → 45**。事实表 / 方法 / 判读见 **`docs/verification/ddx_convention.md`**。

---

## [v6 C60] 批次 3 步骤 1：`occlusionTexture`（AO）**整链落地** —— 零扰动 + 四端对拍 + 真实资产

**日期**：2026-10-12 ｜ **依据**：`roadmap_v6.md` §C.1 **批次 3**（`V6.2` 步 1 → `V6.9` 前半）；评估页 `planning/normal_ao.md`（`C59`）按 `N2` ① 分期开工。

**变更**（**四段整链**；`N4` ① ⇒ **不碰 T1** —— 遮蔽只喂内置材质，`asg_abi.hlsli` / `AsgFragmentIn` **一行不改**）：

- **`io`（读 + 写）**：`gltf_read.cpp` 读 `occlusionTexture`（`strength` 域校验：负数 / NaN ⇒ 不采用 + 提示一次，同 `emissiveStrength` 口径）；
  `gltf.cpp` **写** `occlusionTexture` —— `strength` 只挂在贴图内部 ⇒ **无贴图则整键不写**、默认 `1.0` 不写（逐字节确定 + 往返保真）= **`V6.9` 前半**。
- **`state`**：`Material::occlusion_image` + `occlusion_strength`（规范默认 1.0）；取值口 = `backend/material_util.h::occlusion_factor()`，两条路径共用（防双轨漂移）。
- **现代端**：per-material SRB 新变量 `g_occlusion_tex`（**线性**独立纹理，与 MR 同款 —— 非 sRGB）+ per-draw 槽 `g_occlusion.x`（强度，经 `AsgPSInput` **走甲**传 PS）。
- **GL 端**：**第 4 条** `Texture2DArray`（`RGBA8_UNORM` 线性 + 白层兜底）+ slice / 强度**合并**为一个 `float2` 折进顶点
  （`ATTRIB11`，stride `104 → 112`，GL 属性 `11 → 12`，DG 上限 16 ⇒ 余 4；按 `N5` ① 合并口径省一个属性位）。
- **PS**：**只乘环境 / 间接光项** `lerp(1, tex.r, strength)`（直接光不乘，glTF 语义）；无贴图 ⇒ 白层 `.r = 1` ⇒ **乘 1（浮点精确）**。

**判据**：

- `gpu_ao_diff`（`--scene ao --env-intensity 1 --expect-replica differ`）：程序化 `R = 0` 遮蔽图 ⇒ 与"不挂"基线**必须不同**
  （`--views 1` 实测 `max=106` / 超限 2.84%）—— **唯一能抓住"遮蔽在四端共同静默失效"的判据**（那种情况跨端依旧一致、既有场景全绿）。
- `gpu_ao_asset`：**FlightHelmet**（CC0，5 材质全带 AO，随验证仓自带）⇒ **真实资产端到端**（读入 → 材质 → 现代端独立纹理 / GL 第 4 条 array + `ATTRIB11` → PS 乘环境项），
  四端 6 视角一致；与程序化档分工互补（那边判"是否生效"，这边判"真资产四端一致"）。
- **零扰动**：无 AO 贴图的全部既有场景（`materials` / `transform` / `grid` / `toycar` / `t1` / `t1mr` / 各 `alpha*`）**逐位不变**（由"白层 ×1"构造保证）。
- **单测**：`[gltf]` **24 用例 / 835 断言**（含读写往返 + `strength` 非法值）、材质字段默认值；**全量 114 用例 / 1783 断言**通过。
- **门禁**：**GPU 39/39**（新增 `gpu_ao_diff` / `gpu_ao_asset`）+ **非 GPU 19/19**。

**附带修复（同轮实测暴露）**：ToyCar 的 glTF **自带** `occlusionTexture`（`ToyCar.gltf:526`）⇒ `--scene t1mr`（T1 复刻 × 真 MR 贴图）**四端同时**不逐位一致
（`max=72` / 1.82% / `maxblob` 0.67%，`gpu_t1mr` 全红）—— 根因 = **T1 不暴露遮蔽**（`N4` / `D82`）而内置 PS 乘、复刻不乘。
处置：`t1mr` 在**构建期中性化**该自由度（`build_t1mr` 统一入口 + `clear_occlusion_rec`）⇒ 逐位对拍只测 MR 真贴图那**一个**变量；污染点同步写进 `record.hlsl` 注释。
另：`model_viewer` 补 **exe 同目录**相对路径兜底（与 `scene_diff::build_toycar` 同手法）⇒ 任意工作目录启动不再报 `Unable to open file`。

**未做**：步 2 法线（`B` 路线 `ddx/ddy`）· 步 3 切线（按需）· `V6.9` 后半（`normalTexture` 落盘）· 真实资产 AO 的 A/B（需"剥掉遮蔽"的副本，记 `backlog`）。

---

## [v6 C59] 批次 3 步骤 0：`V6.2` 法线 / 切线 / AO **落地评估页**（不动代码）

**日期**：2026-10-12 ｜ **依据**：`roadmap_v6.md` §C.1 **批次 3**（`V6.2` → `V6.9`）+ `:111` 评估门槛；`state_gaps.md` **G-2/G-3**。

**新建 `planning/normal_ao.md`**（评估页；`docs/README.md` 文档地图已同步）：

- **范围收窄（关键降险）= 不碰 T1 冻结契约** —— `state_gaps.md:47` 的前提是"新增材质输入**若进** `asg_abi.hlsli`"，
  而实测**内置 PS 不 include ABI 头、不用 ABI 采样函数**（`record.hlsl` / `record_ps_gl*.hlsl` 自持 `g_*_tex` 声明；
  全仓仅 `user/t1_replica.hlsl:16` include ABI）⇒ **法线 / AO 只喂内置材质 ⇒ ABI 面零改动**（与 D82「额外纹理不做、扩展走 T2」同一结论）。
- **现状取证（glTF 侧五段全无 = 全新通道）**：⚠️ **读取侧只有原生 glTF 读器**（`GltfReaderWriter`）——
  **数据桥不读 glTF**（`k_extensions` 不含 glTF，`assimp_reader_writer.cpp:65-71`）⇒ **本项不动桥**。
  材质无字段（`material.h:45/51/82`）· 现代端 per-material SRB（`material_srb` `modern_pipeline.cpp:595`）·
  GL 端 3 条 array + slice 折顶点（`geometry_cache.cpp:240/243/245`、`vertex_layout.h:24/27/39`）·
  glTF 无 `normalTexture`/`occlusionTexture`（0 命中）、`TANGENT` 未落字段（`gltf_read.cpp:677`）。
- **成本对照**：TBN 路线 **A 显式 `TANGENT`**（现代 `44→56` / GL `104→116`，**两条路径各 +12 B/顶点**，另需读 glTF `TANGENT`=G11）
  vs **B `ddx/ddy` 兜底**（**零顶点带宽**）⇒ **建议先 B**（试金石 `female02` 硬边实测决定是否升 A）；
  GL 端**不增 PSO 维度**（新增贴图跟随材质采样器，仍 `2×3×2 = 12`）⇒ 成本只在**顶点 slice 属性**。

**待拍板 `N1`~`N6`**：TBN 路线（`A`/`B`）· 分期（AO 先 / 三件一起）· `normalScale`/`occlusionStrength` 是否落盘 ·
是否暴露 T1 · slice 属性合并 · `V6.9` 是否同期。**本步不动任何代码**。

---

## [v6 C58] glTF 原生读器批次 4：`mode` 5/6 精确三角面片化（取代 C54「非 4 全跳过」）+ G10 缺 `NORMAL` 补法线

**日期**：2026-10-10 ｜ **依据**：缺口清单 **G6 演进** / **G10**（`.ai_scratch/gltf_native/red_list.md`）；`roadmap_v6.md` §B.2 **V6.11**。

**变更**（`asg_scene_graph/src/io/gltf_read.cpp` / `include/asg/io/gltf.h`）：

- **G6 三角面片化**：`mode` = 5（TRIANGLE_STRIP）/ 6（TRIANGLE_FAN）**不再整块跳过** —— 按规范**精确展开**为
  三角形列表（STRIP 绕序逐面交替、FAN 恒 `(0, i+1, i+2)`；无索引 ⇒ 隐式序列 `0..n-1`；输出索引宽度自适应）。
  这是**无损拓扑规范化**（不是「猜拓扑」，也不是多边形三角化 —— glTF 无 n 边形 `mode`）⇒ 恢复 C54 误拦的合法资产。
  **无开关**：唯一正确行为是展开，原 `GltfReadOptions::triangulate_strip_fan`（默认开）**已删**（无消费者）。
  `0~3`（点 / 线）不是三角拓扑 ⇒ **仍跳过**（fail-closed）。
- **G10 补法线**：新增 `GltfReadOptions::missing_normal`（`None` 默认 / `Smooth` 顶点法线 / `Flat` 面法线）。
  `Flat` 需**拆点**（逐面一个法线 ⇒ 非索引几何）；退化面 / 孤立顶点按 `(0,0,1)` 占位 + 提示一次。

**判据**：

- 新增单测 `io/gltf.h 三角面片化（strip/fan）+ 缺 NORMAL 补法线`：STRIP / FAN / 隐式索引三种拓扑**逐索引**核对；
  `Smooth` 共享顶点 = 两面法线归一化之和、`Flat` **拆点** 6 顶点（位置 / UV / 法线逐面复制）。
- C54 的 G6 负例改用 `mode` = 1（LINES）⇒ **仍跳过**（原 `mode=5` 断言随开关删除而失效）。
- `[gltf]` **23 用例 / 812 断言**；非 GPU 全量 **112 用例 / 1750 断言**通过（**GPU 组未复跑** —— 本次仅读侧 + 单测改动）。

**取代**：C54 的 G6 口径（「非 4 = TRIANGLES ⇒ 该 mesh 跳过」）**已被本节的「5/6 精确三角化」取代**；点 / 线仍 fail-closed。

---

## [v6 C57] glTF 原生读器批次 3：accessor 分量通用（量化反量化）+ `sparse`

**日期**：2026-10-10 ｜ **依据**：缺口清单 **G8** / **G9**（`.ai_scratch/gltf_native/red_list.md`）；`roadmap_v6.md` §B.2 **V6.11**（与 V6.8 ③ 的量化）。

**变更**（`asg_scene_graph/src/io/gltf_read.cpp`）：

- **G8 accessor 分量通用**：原先只认 4 组组合（FLOAT VEC3 / FLOAT VEC2 / USHORT SCALAR / UINT SCALAR），
  其余一律 warn + 丢属性。现在按**元素布局**通用读取 —— `FLOAT` / `BYTE` / `UNSIGNED_BYTE` / `SHORT` /
  `UNSIGNED_SHORT` / `UNSIGNED_INT` × `SCALAR` / `VEC2` / `VEC3` / `VEC4`：
  - `normalized` 整数按规范**反量化**成 float（`max(c / (2^(b-1) − 1), −1)` / `c / (2^b − 1)`）——
    本引擎的顶点属性一律 float 数组，故量化在**读侧**只能"能读进来"（省内存的收益读侧拿不到）；
  - `UNSIGNED_BYTE` / `UNSIGNED_SHORT` 索引统一**拓宽**到 `uint16`（`UNSIGNED_INT` 仍走 `uint32`）；
  - `VEC4` 属性只取**前三分量**（`float3 color` 无处存放顶点色 alpha）⇒ 提示一次；
  - `SCALAR` 在本引擎只表索引 ⇒ **FLOAT / 归一化 SCALAR 直接拒绝**；`MAT2/3/4` 等类型拒绝（fail-closed）；
  - 越界判定抽成 `view_region()`（多 buffer + 两级检查，写法避免 `uint64` 加法回绕）。
- **G9 `sparse`**：accessor 的 `bufferView` 现在**可缺省**（规范允许 ⇒ 全零基底），再按 `sparse` 打补丁；
  `indices` / `values` 各自**紧凑**读取（无 stride），补丁索引越界 ⇒ **拒绝**（不静默越界）。

**判据**：

- 新增 2 条单测（`io/gltf.h 读侧缺口：accessor 分量类型…` / `…accessor sparse…`）：归一化 `UNSIGNED_BYTE`
  VEC4 ⇒ ÷255、归一化 `SHORT` VEC3 ⇒ ÷32767、`UNSIGNED_BYTE` 索引拓宽、`VEC4` 取前三、`MAT3` / FLOAT
  `SCALAR` ⇒ 拒绝；`sparse` 有基底（只改第 2 个顶点）/ **无基底**（全零 + 两点覆盖）/ 越界补丁 ⇒ nullptr。
- 门禁：`[gltf]` **22 用例 / 753 断言**；**全量 55/55**（非 GPU 18 + GPU 37）。

**未做（本批次余下，需拍板）**：**G10** 缺 `NORMAL` 的生成策略（生成 vs 明确拒绝）· **G11** `TANGENT` /
`TEXCOORD_1`（无对应字段 ⇒ 要动数据模型，与 G3 同批考虑）。

---

## [v6 C56] 读器 G4 相机 `aspectRatio` 可选（落地）+ G3 `KHR_texture_transform` 评估页

**日期**：2026-10-10 ｜ **依据**：缺口清单 **G4**（落地）与 **G3**（评估，不动代码）；`roadmap_v6.md` §B.2 **V6.11**。

**① G4 落地**（`asg_scene_graph/src/io/gltf_read.cpp`，`build_cameras`）：

- 规范里 `yfov` + `znear` **必填**，`aspectRatio` + `zfar` **可选**。此前本读器要求**四个全有**，缺任一就忽略
  整个相机 —— 实测真实资产 **ToyCar 的 8 个相机全缺 `aspectRatio`**（`yfov` 8 / `zfar` 8 / `aspectRatio` **0**），
  即它们**一个都没读回来**。
- 修：缺（或非正）`aspectRatio` ⇒ 用 **1.0 占位** + **提示一次**。这不是"猜" —— 规范明说该键缺省应由
  **视口**决定，而引擎已有对应机制：`Camera::set_aspect_ratio`（窗口 / View 绑定后按帧缓冲尺寸重算投影）。
- `zfar` **仍必填**：其缺省语义是**无限远平面**，而 `maths::perspective()` 表达不了（`z_far = ∞` 会算出 NaN，
  写出器还会把 `inf` 写进 JSON = 非法文件）⇒ 保持 fail-closed，不硬造远平面。
- 顺带加取值域守卫（规范：`yfov > 0`、`znear > 0`、`zfar > znear`）⇒ 越界忽略，避免静默产出退化投影矩阵。

**② G3 评估页**（`docs/planning/texture_transform.md`，**不动代码**）：规范形态**已联网核实**（Ratified）。
查证结论是该扩展**挂在每个 `textureInfo`** 上（base color / emissive / MR 各一份，`matrix = T·R·S`），而
**asg 只有一条 `f.uv`**、且契约注释（`asg_abi.hlsli:21`）把它定义为"**原始 UV**" ⇒ **三条路线全部碰 T1 冻结面
或两端语义**（A 折进顶点 = 改 `f.uv` 语义；B 现代端走 per-draw 槽 = 动 D82 冻结槽 + GL 仍须折入 ⇒ 双轨且
`t1_replica` 复刻轨分叉；C 不支持）。**推荐 A（两端打包期折进 UV）+ 只读不做写**；待拍板 `TT1`~`TT4`。

**判据**：新增单测（缺 `aspectRatio` ⇒ 相机读回且 `aspect_ratio() == 1.0`；缺 `zfar` / `zfar <= znear` ⇒ 忽略）；
门禁 **非 GPU 18/18 + GPU 37/37 = 全量 55/55**（ToyCar 多出 8 个相机节点后渲染门禁不回归）。

---

## [v6 C55] glTF 原生读器批次 2（部分）：多 `buffer` / 多 `primitive`

**日期**：2026-10-10 ｜ **依据**：缺口清单 **G7**（`.ai_scratch/gltf_native/red_list.md`）；`roadmap_v6.md` §B.2 **V6.11**。

**变更**（`asg_scene_graph/src/io/gltf_read.cpp`）：

- **多 `buffer`**：读器改持 `std::vector<std::vector<std::uint8_t>>`；`read_gltf` **逐 buffer** 解析载荷
  （Data URI / 外部文件 / GLB BIN chunk —— 后者按规范只允许 0 号），并逐个校验 `byteLength`；
  `accessors[].bufferView.buffer` 与 `images[].bufferView.buffer` 都按该索引取载荷（不再一律拒非 0）。
  越界 buffer 索引 ⇒ 该 accessor / 贴图跳过 + warn（fail-closed）。
- **多 `primitive`**：拆出 `build_primitive(mesh, primitive_index, mesh_index)`；`build_mesh` 现在读**全部**
  primitive —— **单 primitive 仍直接返回 `Geometry`**（写出器唯一形态 ⇒ 节点树与逐字节往返**一行不变**），
  多个则包一层 `Group`（`Geometry` 是叶子，挂不了兄弟）。部分 primitive 失败 ⇒ 跳过并继续；
  全失败才判该 mesh 失败。mesh `extras` 只在"1 mesh ↔ 1 geometry"时落盘（多 primitive 无 1:1 落点 ⇒ warn + 丢弃）。

**判据**：

- 新增单测 `io/gltf.h 读侧缺口：多 buffer / 多 primitive`（跨 buffer 的两个 primitive 取值互不串台 +
  单 primitive 仍是 `Geometry` + `buffer` 索引越界 ⇒ 整体 `nullptr`）。
- 门禁：`[gltf]` 单测 **19 用例 / 700 断言**全过；**全量 55/55**（非 GPU 18 + GPU 37）。

**未做（本批次余下，需拍板）**：**G3** `KHR_texture_transform`（须先定"per-texture 变换 vs 单 UV 属性"
的表达口径）· **G4** 相机 `aspectRatio` / `zfar` 可选性（须先定缺省语义）。

---

## [v6 C54] glTF 原生读器批次 1：`byteStride` / 非灯节点 TRS / `primitive.mode`

**日期**：2026-10-10 ｜ **依据**：原生读器接管 glTF 后的缺口清单 G1/G2/G6（`.ai_scratch/gltf_native/red_list.md`，按真实资产告警排序）；`roadmap_v6.md` §B.2 **V6.11**。

**变更**（`asg_scene_graph/src/io/gltf_read.cpp`）：

- **G1 `byteStride`**：视图有显式元素间距不再一律拒绝 —— 主流导出器给的就是"恰等于元素大小"的紧凑间距
  （ToyCar = 12 / 8，`bufferViewFloatVec3` / `bufferViewFloatVec2`）。缺省 / 0 = 紧凑（间距 = 元素大小）；
  非 0 = 按该间距递进（**支持交错属性**）；非 0 但小于元素大小 ⇒ fail-closed。
  越界判据同时修正为「末元素起点 + 元素大小 ≤ 视图尾 且 ≤ 缓冲尾」（旧式 `count × 元素大小` 对交错不成立）。
- **G2 非灯节点 TRS**：新增 `Reader::local_matrix`（`matrix` 与 TRS **二选一**；同时出现按 `matrix` + warn），
  按规范合成 **M = T · R · S**（列主序；非单位四元数先归一，否则 `rotate()` 会带进缩放）。
  几何节点 / 相机位姿 / 祖先世界变换累积**同一入口** ⇒ 三处口径不会漂移。
- **G6 `primitive.mode`**：缺省 = 4（TRIANGLES）；非 4（点 / 线 / strip / fan）⇒ **该 mesh 跳过**
  （fail-closed —— 原先会按三角形静默错连拓扑）。

**判据**：

- 新增单测 `io/gltf.h 读侧缺口：byteStride（紧凑 + 交错）/ 非灯 TRS / primitive.mode`：**34 断言**
  （紧凑 12/8 与交错 20 两种寻址逐元素取值 + `M = T·R·S` 的列与平移 + `mode=5` ⇒ 整体 `nullptr`）。
- 门禁：非 GPU **18/18**；GPU **37/37** —— 此前 3 条红（`gpu_t1mr` / `gpu_rg_toycar_t0` / `gpu_rg_toycar_t4`，
  均由 ToyCar 几何读不进来驱动）**全部回绿** ⇒ 全量 **55/55**。

---

## [v6 C53] V6.8 批次 2 步骤 2：`EXT_texture_webp` **落地评估页**（不动代码）

**日期**：2026-10-10 ｜ **依据**：`roadmap_v6.md` §B.2 **V6.8**；`target_format_mapping.md` §3.4 / §11.12。

**新建 `planning/texture_webp.md`**（评估页；规范形态**已联网核实** Khronos 官方 README —— 状态 **Ratified**）：

- **形态不是"换图片格式"，而是"texture 上的第二源"**：`texture.extensions.EXT_texture_webp.source` 指向 WebP image，
  原 `texture.source` 保留为 PNG/JPEG **回退**；有回退 ⇒ 只进 `extensionsUsed`（规范明说**不应**进 `extensionsRequired`），
  无回退 ⇒ 两者都进（不支持的客户端**必须拒绝整个文件**）。
- **依赖账（最反直觉的一条）**：`libwebp` **已在本机 installed 树**（**1.6.0**，含 encode/decode 头与 `.lib`/`.dll`），
  CMake 目标 `WebP::webp` / `WebP::webpdecoder`（已核实）⇒ 引入成本主要是"**写进 manifest + 链接 + 带走 DLL**"，
  不是"下载编译"。⚠️ **来源已查清：不是我们的依赖链** —— `assimp 6.0.4` port 不依赖 libwebp、`stb` 读也不支持 WebP
  （`stb_image.h` 里 `webp` 命中 0）；真凶是同工作区邻居项目 `rocky/source/vcpkg.json` 的 `gdal` `webp` 特性，
  共用同一个 vcpkg 根 ⇒ 本机只省了**编译时间**，换机器 / CI 会真编译。⚠️ 另：**无 header-only 替代**
  （WebP = VP8 + VP8L 两套编解码器 + RIFF 容器）⇔ 只能链 libwebp（读侧可只链 `webpdecoder`）。
  ⚠️ 它是 `AGENTS.md:116`（`io` 域零外部依赖）的**第二次破例**（第一次是 rapidjson）⇒ 需拍板并回写。
- **真正的难点是「体积悖论」**：带 PNG 回退 = 两份都落盘 ⇒ **体积不降反增**；不带回退才真省（−26%）却要进
  `extensionsRequired` ⇒ 不认识的 viewer 会**拒收整个文件**。规范自己只在"传输体积是瓶颈（GB~TB 级）"时推荐无回退。
- ⚠️ **读侧的隐藏成本（2026-10-10 追查）**：本仓有**两条读路径**，而 `model_viewer` 走的是**桥**
  （`model_viewer/main.cpp:377-379` → `asg_data_bridge/src/assimp_reader_writer.cpp:129/142`，两处都是 `stbi_load*`、**无格式分支**），
  库内读器是另一条（`io/gltf_read.cpp`）⇒ 只改一条的后果是"测试全绿、viewer 里贴图仍不显示"
  （同 `DamagedHelmet` 内嵌贴图漏支持 ⇒ **模型全白** 的历史坑，见桥 `:81-83` 注释）。
  桥侧另有一处**未实测**：assimp 是否肯把 WebP 图带进 `aiScene::mTextures`。⇒ 读侧成本上修为 **半天~1 天**。
- **读侧 / 写侧成本收益完全不对称**：读侧 ≈ 半天~1 天（可只链 `webpdecoder`、数据模型零改动、backend 零改动、失败回退 PNG ⇒ 风险低、
  收益是"外来 WebP 资产读不出来"的兼容性）；写侧 ≈ 1~2 天 + 拍板 + 依赖破例，而本项目**当前无消费者 ⇒ 收益 ≈ 0**。
- **判据与未实测项**：官方校验器（2.0.0-dev.3.10）对 `EXT_texture_webp` **是否报错未实测** ⇒ 动手前先跑 10 分钟探针；
  若不认则该档不进 `external` 门禁、且写侧必须带 PNG 回退。

**待拍板 `W1`~`W5`**（建议 **W1 接受破例 + W2 只做读侧**；写侧等真实需求）。**本条不改任何代码。**

---

## [v6 C52] V6.8 批次 2 步骤 1：自发光强度（`KHR_materials_emissive_strength`）

**日期**：2026-10-10 ｜ **依据**：`roadmap_v6.md` §B.2 **V6.8**（2.1「合规必需」三件之一）；`target_format_mapping.md` §3.3 / §11.10。

**变更**：
- **数据层**：`Material::emissive_strength`（float，**默认 1.0 = 规范默认**）；拷贝构造 / 序列化 read/write / `compare`（材质去重键）四处同步。
- **渲染层**：**零改动**——在两条路径**唯一的自发光取值口** `material_util.h::emissive_factor()` 里把强度**CPU 侧折进系数**（现代端 `draw_item.h` 与 GL 折入 `geometry_cache.cpp` 都调它）⇒ shader / 顶点布局 / per-draw 槽位 / 缓存键一行未动（GL 端每多折一个 float = +4 B/顶点，能省则省）。
- **glTF 写**：材质级 `extensions.KHR_materials_emissive_strength.emissiveStrength`；**默认 1.0 不写**；越界（规范 `minimum: 0`，含 NaN）**不写并提示一次**（不产非法文件）；进 `extensionsUsed`（字母序：灯 → 强度 → 可见性）、**不进** `extensionsRequired`。本仓**第一个材质级扩展**（此前只有根级灯 / 节点级可见性）。
- **glTF 读**：`build_material` 新增材质级扩展分支 + 扩展名入 `kSupportedExtensions`。
- **桥**：assimp `AI_MATKEY_EMISSIVE_INTENSITY`（已核实本地 assimp 头文件存在），"取到才覆盖"。

**判据**：单测（`[io][gltf]` 往返 + `[state]` 默认/克隆/compare）+ **官方 Khronos glTF-Validator**：新增 `gltf_external_validate_emissive`，`numErrors == 0`；非 GPU 门禁 **18/18**。

**边界（如实记录）**：assimp 是否真把 glTF 的 `emissiveStrength` 映射到 `$mat.emissiveIntensity` **未实测**（仓内无带该扩展的资产）⇒ 取不到时按 1.0（正确且无副作用）；待真实资产出现再补桥侧往返断言（记 `audit/state/state_todo_list.md` P2-2）。

---

## [v6 C51] V6.1 批次 1 落地：半透明 BLEND 档（混合 + 透明队列排序）

**日期**：2026-10-10 ｜ **依据**：`roadmap_v6.md` §C.1 **V6.1 半透明**；评估页 `planning/alpha_blending.md` §5/§6。

**变更**：
- **PS 输出真 alpha**：4 份内置 PS 在 `alphaMode=BLEND` 时输出 `albedo.a * base_color_factor.a`；OPAQUE/MASK 仍恒 1.0（既有场景逐位不变）。
- **PSO 透明维度**：
  - 现代端：`pso_[双面2]×[透明2]`；透明档 = `BlendDesc`（SrcAlpha/InvSrcAlpha）+ **关深度写**；用户 PSO key 加 `transparent`。
  - GL 端：`pso_[双面2]×[寻址3]×[透明2] = 12 份`；T1 缓存 key 加 `transparent`。
- **两条路径 PSO 选择**：录制期据 `uses_alpha_blend()` 取 transparent 变体（含 T1 用户 shader 缓存）。
- **顶点数据**：GL 端 `ATTRIB10` float2 → **float3**，顶点 stride 100 → **104**（+4 B/顶点）；缓存键含 blend flag；现代端 per-draw 槽 `g_alpha.z` 传 BLEND 开关。
- **透明队列排序**：在 `record_traversal.cpp` 共享编排层加 `sort_transparent_to_back()` —— 不透明项保持原相对顺序，透明项按视空间距离**远→近**排列（四端 + 单多线程提交共享同一份结果）。
- **判据 / 门禁**：
  - 单测：`tests/state/material_test.cpp` 修复一处 `Object::cast` 裸指针误用（时红时绿）。
  - GPU：`scene_diff` 新增 `alphablend` / `alphablend1` / `alphablendbase` 三联场景（三片半透明立方体沿视线前后错开、屏幕重叠）；注册 `gpu_alpha_blend`（四端一致） / `gpu_alpha_blend_identity`（alpha=1 BLEND 与不透明基线**逐位相同**） / `gpu_alpha_blend_diff`（alpha=0.5 与基线**不同**）。

**关键取舍 / 边界**：
- 透明档**关深度写**（否则排序再对也会因先画的片写深度而挡掉后面更远的透明片）；这是 BLEND 的常规做法。
- 双面 + 关深度写 ⇒ 凸几何自重叠会出脏像素；判据场景用**单面立方体**（正面朝外，任意方位仍可见）规避。
- 排序的"正确性"靠场景的重叠区肉眼可验；四端一致只能判"四端用同一顺序"（顺序错则四端同错）。机器判顺序需 CPU 参考色，记 backlog。

**验收**：非 GPU 门禁 **17/17**、GPU 门禁 **37/37**（全量）。
**真实资产复核（用户 2026-10-10）**：`model_viewer -m vk AlphaBlendModeTest.gltf`（glTF **官方样例**，
DG Samples 自带）半透效果肉眼正确 —— 比自造对拍场景更硬的一条证据（自造场景只能证明"四端同款"，
官方资产证明"语义对"）。✅ V6.1 批次 1 **MASK + BLEND 全部完成**。

---

## [v6 C50] V6.1 批次 1 落地：半透明 MASK 档（alphaMode / alphaCutoff）

**日期**：2026-10-09 ｜ **依据**：`roadmap_v6.md` §C.1 **V6.1 半透明**；评估页 `planning/alpha_blending.md`。

**变更**：
- **材质数据面**：`Material` 新增 `alpha_mode`（OPAQUE/MASK/BLEND）+ `alpha_cutoff`；clone / `compare` / read / write 全部同步（`material.h:86-93`、`material.cpp:88-133`）。
- **桥读 assimp**：`asg_data_bridge` 读 `AI_MATKEY_GLTF_ALPHAMODE` / `AI_MATKEY_GLTF_ALPHACUTOFF`（`assimp_reader_writer.cpp:254-281`）。
- **glTF 读写**：写默认值 `OPAQUE` / `0.5` 不写；MASK/BLEND 如实落盘；读回灌（`gltf.cpp:747-764`、`gltf_read.cpp:663-689`）；未知 mode 按 OPAQUE 处理并告警。
- **两条渲染路径统一**：
  - 现代端：`DrawItemData` 扩 `alpha_cutoff` + `base_alpha`（224B payload / 256B 槽）；`pack_draw_item` 写 `g_alpha`（`draw_item.h:52-73`、`modern_pipeline.cpp:164-170`）。
  - GL 端：顶点布局扩 `ATTRIB10`（`vertex_layout.h:42-49`）+ `geometry_cache` 折入 cutoff/base_alpha（`geometry_cache.cpp:186-189`）；per-vertex 成本 = **+4 B**（余量 6）。
- **PS 裁剪**：4 份像素着色器加 `clip(albedo.a * base_alpha - cutoff)`；GL 端用 `discard` 替代（GLSL 无 `clip`，报 `C7506`，修 4 处：`asg_ps_gl.hlsl`、`asg_ps_gl_cull.hlsl`、`record_ps_gl.hlsl`、`record_ps_gl_cull.hlsl`）。
- **判据 / 门禁**：
  - 单测：`tests/state/material_test.cpp`（3 用例，13 断言）+ `tests/io/gltf_test.cpp` 新增 2 例（默认值不写 / MASK 往返 / BLEND 保真 / 未知串按 OPAQUE）。
  - GPU：`asg_verification/scene_diff` 新增 `alphamask` / `alphamask0` / `alphaopaque` 三联对照场景（同一张 alpha 棋盘：左 OPAQUE、中 MASK/0.5、右 MASK/0.0）；注册 `gpu_alpha_mask` / `gpu_alpha_mask_identity`（cutoff=0 ↔ OPAQUE 基线逐位相同） / `gpu_alpha_mask_cut`（裁剪必须改变画面）。

**边界**：`BLEND` 档（混合 + 透明队列排序）**本期不做**，留在 `planning/alpha_blending.md` §5/§6。`alphaCutoff` 对 BLEND 只作数据承载。

**验收**：非 GPU 门禁 **17/17**、GPU 门禁 **34/34**。✅ `v6 批次 1 MASK` 完成；`BLEND` 为待做。

---

## [里程碑 A] 最小可用 Viewer + 多后端渲染 / Minimal Viewer with Multi-Backend Rendering

**日期**：2026-08-30 ｜ **影响**：打通「开窗 → 场景图 → Camera/MVP → DG 渲染」端到端链路，四后端可切换。

**变更**
- `core`（`Object`/`ref_ptr`/`Visitor`/`Allocator`/`Mask`…）、`maths`（header-only 向量/矩阵/四元数/包围体）、`nodes`（`Node`/`Group`/`Geometry`）、`app`（`Camera`/`View`/`WindowTraits`/`Window`/`Viewer` 三段式帧循环）、`backend`（`RenderEngine` PIMPL，公共接口不泄漏 DG 头）。
- 四后端 D3D11 / D3D12 / OpenGL / Vulkan 运行期切换（含 NDC Y 方向翻转适配）。
- 构建：单库 `pls` + 功能域划分；`PLS_API` 导出宏；GLFW 上移到库（PRIVATE）；DiligentCore 迁出独立构建（`DILIGENT_INSTALL_DIR` 引 install 产物）；vcpkg manifest（`catch2` / `glfw3`）。
- 示例：`examples/viewer`（出窗渲染两三角形）、`examples/multi_backend`（四后端 2×2 并排）。

**验收**：四后端开窗渲染同一场景正确；窗口关闭 / Esc 正常销毁退出 ✅（路线图 M0~M5 全部完成）

**边界**：❌ 多线程提交、视锥剔除、深度排序、LOD、`StateGroup`、`CommandGraph`、纹理/材质、动画、`DatabasePager`

**详见**：`docs/planning/archive/roadmap.md`；踩坑（GLFW 关闭需主动释放 `ref_ptr<Window>`；`glfwSetWindowPos` 坐标是客户区左上角）见 `docs/reference/vsg_migration/06_app_mapping.md`

---

## [里程碑 B] 相机交互 / Camera Interaction（Trackball）

**日期**：2026-09-01 ｜ **影响**：`Trackball` 接管相机，鼠标 + 键盘漫游场景。

**变更**
- `ui`：13 个事件类（对齐 `vsg/ui`）；`Window` 加 GLFW 回调构造事件 → `Viewer` 分发；`CloseHandler`（Esc）。
- `app`：`ViewMatrix`/`LookAt`（构造时正交化 up）；`Trackball`（左键旋转 / 中键平移 / 滚轮缩放；WASD+QE、JKILUO、空格回视点、数字键预设视点）；`Camera` 改持 `ref_ptr<ViewMatrix>`，与 Trackball 共享同一 `LookAt`。

**验收**：旋转/平移/缩放无漂移；键盘漫游与回视点正常；`LookAt::transform()` 动态更新渲染正确 ✅

**技术债**：惯性 throw、视点动画、GLFW auto-repeat、`cast<LookAt>()` 不缓存、多窗口、渲染区域判定、`handled` 未置位 → `docs/planning/archive/roadmap_v2.md` §4.4

**边界**：❌ 触摸；多窗口各自独立 Trackball

**详见**：三条已修根因（旋转漂移未重正交化 / "转久了乱"是坐标系错配非万向节锁 / `cross` 参数序反）→ `docs/decisions/backlog.md`「鼠标手感」条内附

---

## [里程碑 C] 纹理系统 / Texture System（贴图盒子）

**日期**：2026-09-01 ｜ **影响**：`Geometry` 重构为 VSG 式分离数组；新增 `state` 域纹理纯数据；渲染贴图盒子。

**变更**
- C1 `Geometry`：删交错 `Vertex` 结构体，改四个 `ref_ptr<Data>`（`vertex_array`/`tex_coord_array`/`color_array`/`indices`）。
- C2 `state`（新域）：`Image`（`ref_ptr<Data>` + `uint32_t format`）、`Sampler`（`Filter`/`AddressMode` + `max_anisotropy`，枚举对齐 Vk 数值）。
- C3 `create_box`：24 顶点 + 36 索引 + 每面独立 UV 的分离数组（对齐 VSG `utils/Builder.h`）。
- C4 backend：`RecordTraversal` 从 `RenderEngine` 拆出；三 slot 布局（position/color/uv）；`Image`/`Sampler` → DG 纹理；无纹理走 1×1 白纹理兜底（单 PSO 覆盖两路径）；有索引走 `DrawIndexed`。
- C5 `core/array2d.h`：`Array2D<T>`（行主序）+ `UBVec4Array2D` 别名。
- 示例：`examples/checker_texture`（程序化 256×256 棋盘格，四后端实机验证）。

**验收**：贴图盒子纹理方向正确、随相机旋转正常；彩色三角形经重构不回归 ✅

**详见**：两条踩坑（纹理上传 `Stride` 是 row pitch 而非元素 stride；`pls::Filter` 与 DG 枚举数值不同禁止强转）→ `docs/troubleshooting/gl_backend.md` §8.11 第 9/10 条

---

## [里程碑 D] 模型加载 + 日志 / Model Loading + Logger

**日期**：2026-09-02 ｜ **影响**：补齐 `Logger`；`pls_data_bridge` 工程落地；obj 模型正确加载渲染。

**变更**
- D1 `io/Logger`：自实现零依赖（`Logger` 抽象 + `StdLogger`；`std::format` 编译期校验；`fatal` 只输出不抛异常）。
- D2 `pls_data_bridge`（新工程，对齐 `vsgXchange`）：静态库 + 独立命名空间；`AssimpReaderWriter` 继承 `pls::ReaderWriter`（PIMPL 隐藏 assimp）。
- D3 obj 解析：`aiScene → pls::Node`（分离数组 position/uv/indices + `aiNode` 树递归 `Group`）；`FlipUVs`；材质贴图经 `stb_image` → `pls::Image`。
- D4 索引类型按 `indices->value_size()` 动态选 `VT_UINT16`/`VT_UINT32`。

**验收**：obj 位置/UV/面正确渲染；加载失败经 `Logger` 输出，不静默失败 ✅

**遗留（已归档）**：OpenGL MVP uniform 全零 → `docs/troubleshooting/gl_backend.md`

**详见**：四条踩坑（索引类型写死 / UV V 方向 / 定额兜底缓冲 assert / `MUTABLE` 不可重复绑）→ `gl_backend.md` §8.11 第 7/11/12/14 条

---

## [里程碑 E] 统一纹理路线 + deferred 并行录制 / Unified Texture Array + Deferred Parallel Recording

**日期**：2026-09-08 ｜ **影响**：绕开 DG GL 的 per-draw 换纹理缺陷；打通 deferred context 并行录制（`--threads N`）。

**变更**
- **纹理统一**：全场景贴图（无 mip、RGBA8_sRGB）打包单 `TEX_2D_ARRAY` + 单 SRB，末层全白兜底；`slice` 走顶点属性；顶点/索引/材质收敛为**单一 HLSL 源** + interleaved 单顶点缓冲（绕开多 BufferSlot attribute 错位）。
- **deferred 并行录制**：引擎创建预建 worker deferred contexts（GL 忽略）；`record_parallel` 均分几何列表 → 各 worker `Begin → SetRT → SetPSO → DrawIndexed → FinishCommandList` → 主线程 `ExecuteCommandLists`。
- **`record_traversal` 拆分**：`TextureBank` / `GeometryCache` / `ScenePipeline` / `vertex_layout.h` / `scene_collect.h`，编排器只做按序串联（组件互不持有）。
- **shader 外置**：`resources/shaders/*.hlsl`（单一源、可独立编辑）+ `pls_deploy_shaders()` + 运行期经 pls io 读文本（宽字符，中文路径安全）；**不接** DG `ShaderSourceStreamFactory`。
- **DG 日志降噪**：`SetDebugMessageCallback` 接入 pls Logger（INFO→debug，`PLS_DG_INFO=1` 回看）。

**验收**：四后端渲染同一模型无条纹/偏色；VK `--threads 1/4` 并行录制正常 ✅
**性能**：小场景 0.42/0.42/1.05 ms；大场景（1500/10000 draw）加速比 ~1.7×/~1.9× → `docs/verification/perf_slot_channel.md`

**遗留**：大场景线程扩展性（`threads 8` 无进一步收益）；运行期顶点/纹理数据变动的多线程接入

**详见**：三条踩坑（worker contexts 指针悬垂 / DYNAMIC 缓冲须在录制它的 context 上 Map / 窗口白闪）→ `gl_backend.md` §8.11 第 1/2/3 条

---

### E3 材质系统追加（2026-09-09，roadmap_v3 E.3 起步）

- **E3-s-a**：`ScenePipeline` 持「1 + worker 数」多 SRB，`draw_geometry(ctx, srb, geom)` 的 SRB 由录制路径给定（纯重构，零画面变化）。
- **E3-s-b**：**per-draw uniform 在 DG GL 后端系统性不可行**（`SetBufferOffset` / 每 draw `SetBufferRange` / inline constants 三种官方机制在 GL 全部按 draw 不生效）→ 改动**整体回退**，材质参数改走**顶点属性**路线（归档 `gl_backend.md` §8.5）。
- **E3-b**：bridge 产 `pls::Material`（DIFFUSE 贴图 + Kd/opacity + twosided，per-mesh 挂 `geometry.material`）；`base_color_factor` 折入顶点色；interleaved 缓存键扩为 pos/uv/color/material/image 五元组。
- **E3-v**：`examples/material_diff`（4 组 `base_color_factor`）四后端完全一致；`mt_stress` 复测加速比 ~1.73×。

**详见**：`docs/troubleshooting/gl_backend.md` §8.5；性能 → `docs/verification/perf_slot_channel.md`

---

### E.4 前向光照（2026-09-09，roadmap_v3 E.4 完成）

- **法线回补**（D5）：`Geometry.normal_array`；bridge 导 `mNormals`，缺则 `aiProcess_GenSmoothNormals`；interleaved 格式扩为 pos+uv+color+normal+slice（**stride 48**，AUTO offset 0/12/20/32/44），无法线兜底 `(0,1,0)`。
- **光照数据**：`state/light.h`（`Light`/`AmbientLight`/`DirectionalLight` 纯数据）由 `View` 持有。
- **光照 uniform**：DYNAMIC `LightParams` cbuffer，**帧粒度**（随 MVP 同机制每帧每录制 ctx Map）→ GL 安全。
- **shader**：Blinn-Phong（环境 + 平行光 diffuse/spec）；示例挂灯（`material_diff` 改径向外法线；`model_viewer` ambient 0.1 / dir 1.3）。

**验收**：女模与立方体明暗连续、四后端一致 ✅

---

### ST Scene Transform（2026-09-09，独立小里程碑，backlog 归档）

- `MatrixTransform : Inherit<Group, …>`（持列主序 `mat4`，**继承 Group** → 现有收集器零 Visitor 改动）。
- `scene_collect`：`DrawGeometry{geometry, world}` + `collect_draw_items()`（沿 MT 子树累乘世界矩阵，列向量左乘）。
- `geometry_cache`：世界矩阵**烘焙进顶点**（延续 attribute 路线），缓存键含矩阵值。
- 示例：`material_diff` 四盒改用 `MatrixTransform(translate)` 摆位。

**验收**：`material_diff` / `model_viewer` 四后端视觉与改造前一致 ✅

**已知边界**：非均匀缩放应逆转置（见下条）；运行期改 MT 矩阵不失效缓存（与静态顶点同语义）

**详见**：`docs/decisions/backlog.md` 2026-09-09 条

---

### ST-b 数据桥 aiNode 层级变换（2026-09-09）

- `aiNode` 每个节点包一层 `pls::MatrixTransform`（row-major `aiMatrix4x4` → 本项目列主序 `mat4`，即转置），mesh 转 `Geometry`、子节点递归 → glTF/FBX 层级导入正确性前提具备。
- 验证：obj（多为单位变换）四端一致；**非单位层级变换待真实资产实测**（后由 ToyCar 闭环）。

---

### ST 收尾：法线逆转置 + 相机世界空间适配（2026-09-09）

- **法线逆转置**（commit `8306139`）：非均匀缩放下法线改乘世界矩阵 3×3 的**逆转置**；A/B 对照验证（直接线性法线明暗错位、逆转置正确），四端回归一致。
- **`model_viewer` 相机适配**（commit `dd3a336`）：AABB 收集沿 `MatrixTransform` 累乘**世界空间**变换（修掉 `scale=1e-4` 模型按错误包围球摆相机导致**空屏**）；`z_near` 改为 `max((dist - radius) * 5%, radius * 0.1%)`（留放大余量 + 极小兜底）。
- **ToyCar.gltf**（自带非单位节点变换 + emissive 贴图）四后端一致 → ST-b 遗留闭环。

**验收**：ctest 全绿；`model_viewer -q ToyCar` 四端一致 ✅

**详见**：`docs/decisions/backlog.md` 2026-09-12 条（含 `z_near` 公式与 AABB 细节）

---

## [v4 F.1] 自动对拍基建：四端离屏渲染 + 像素对拍 / Offscreen Cross-Backend Diff Harness

**日期**：2026-09-11 ｜ **影响**：建立"跨后端画面一致性"的自动验证地基，并落定 F.0 验收口径（GL 一等复刻，不做 dev 入口）。

**变更**
- backend：`RenderTargetDesc` / `RenderTarget` 把渲染目标与交换链解耦；`initialize_offscreen` / `render_to_image` / `is_offscreen`；读回四端统一（`CopyTexture → staging → Map`，VK/D3D12 补 fence 同步）。
- `pls_data_bridge`：新增 `write_png`（stb_image_write，与读侧对称）。
- `scene_diff`（新工具）：四端离屏渲染 → 落盘 PNG → **两阶段互比**（① 现代三端同源档 ② GL↔VK 跨实现档）；三场景（ToyCar / 材质球矩阵 / 动态变换压力）；GL 离屏借隐藏 GLFW 窗口取 context；退出码可接 CI。

**验收**：三场景 × 四端 PASS（数据 → `docs/verification/backends_diff.md`）；ctest 3/3

**边界**：❌ 跨端 golden 图入库（只做同一次运行内互比）；❌ `RenderPath` 抽象（留到 F.2）；❌ DG `GraphicsTools`

**详见**：踩坑（GL 离屏读回**上下颠倒**——行序按后端翻转，症状是"均值相同但 18% 像素超限"；只能映射 `USAGE_STAGING`；staging Map 的 fence 同步；`NOMINMAX`）→ `docs/troubleshooting/gl_backend.md` §8.6 与 §8.11 第 20 条

---

## [v4 F.2a] 后端分叉：现代端 per-draw uniform 槽 / Backend Split: Modern Per-Draw Slot Path

**日期**：2026-09-11 ｜ **影响**：把「每 draw 可变状态如何送达 shader」按后端切开，现代端不再被 GL 限制反向塑造。

**变更**
- **共享层（双轨唯一实现）**：`draw_item.h`（`DrawItemData` + `fill_draw_item` + 槽常量）、`light_params.h`、`material_util`（emissive 解析）、`Material.emissive_image`/`emissive_factor`（含 data_bridge 读 glTF）。
- **分叉骨架**：`RenderPath` 接口 + `create_render_path` —— **全工程唯一的分叉判定点**（`DgContext::legacy_gl` → `GlCompatPath`，其余 → `ModernPath`）；`record_traversal` 瘦身为纯编排器（零 `if (backend == GL)`）。
- `GlCompatPath`：现有 attribute 折入实现**整体搬运**，行为零变化（对拍逐位一致）。
- **现代端**：顶点只含 pos/uv/color/normal（**stride 44**）→ 顶点缓存键去掉矩阵值、**同一几何多实例共享缓冲**；per-draw 数据走 `cbuffer DrawItem`（每路径 64KB = 256 槽 × 256B，两阶段：先写满本路径 → 再逐 draw `SetBufferOffset` + Draw）；法线 `inverse_3x3` 逆转置。
- shader **一变体一文件**（`record_vs/ps.hlsl` 现代读槽、`*_gl.hlsl` 读属性），不用条件编译。

**验收**：三场景 × 四端（t=0/4）PASS（数据 → `docs/verification/backends_diff.md`）；ctest 3/3

**边界**：❌ 独立 mip 纹理 / per-material SRB（F.2b）；❌ emissive 参与输出；❌ 槽容量扩展（F.3）

**详见**：5 条踩坑（D3D11 槽缓冲须 `USAGE_DYNAMIC`+`Map`、deferred 只接受 `MAP_FLAG_DISCARD`、写槽须早于任何 Commit、`SetBufferOffset` 必配 `SetBufferRange`、HLSL 不能 `#ifdef` 做双变体）→ `gl_backend.md` §8.7

---

## [v4 F.2b] 现代端独立纹理 + per-material SRB + emissive 落地 / Independent Mip Textures, Per-Material SRB & Emissive

**日期**：2026-09-11 ｜ **影响**：现代端纹理组织与绑定按现代化形态落地，并以真实 glTF 需求（emissive）打通两端。

**变更**
- **现代端**：`texture_cache`（per-image 独立 `RGBA8_UNORM_SRGB` + **CPU box-filter mip 链**，四端算法一致、不用 DG `GenerateMips`；无贴图用共享 1×1 白纹理）；`sampler_util`（`pls::Sampler` → DG `SamplerDesc`）；`modern_pipeline` 改「独立纹理 + 独立采样器」（`UseCombinedTextureSamplers=False`）+ per-material SRB 缓存（key = SRV + sampler，每录制路径一份）；`modern_path` 贴图**由 TextureCache 直接按材质绑定（不再走 array + slice）**，并**主线程预热**全部材质资源（worker 只查缓存）。
- **GL 兼容路径**：`TextureBank` 扩为 base / emissive **两个** `Texture2DArray`（各有白层兜底）；顶点 stride **48 → 64**（新增 `emissive_slice` ATTRIB5 + `emissive` 系数 ATTRIB6）；InputLayout 扩到 7 元素；PS 加 `+ emissive`。

**验收**：三场景四端（t=0/4）PASS；**跨实现档按占比校准为 ≤2%**（差异集中在几何边缘像素）；emissive 链路经 ToyCar 车灯验证 → 数据与校准依据见 `docs/verification/backends_diff.md`

**边界**：❌ bindless / descriptor indexing（MD2 后置）；❌ GL 端 mip；❌ 槽容量扩展（F.3）

**详见**：踩坑（GL 布局扩展必须同步改 InputLayout——错位时 toycar 99.5% 像素不同；缓存并发写→改主线程预热；`FILTER_TYPE_NEAREST` 不存在应为 `FILTER_TYPE_POINT`）→ `gl_backend.md` §8.8 与 §8.11 第 4/8/13 条

---

## [v4 F.4a] Shader 契约基础设施 + 走甲落地 / Shader Contract Infrastructure & PSInput Contract

**日期**：2026-09-11 ｜ **影响**：把「PLS 约定名」从文档变成**可执行契约**（单一真源 + 加载期校验），PS 不再声明 `DrawItem`。

**变更**
- `backend/shader_contract.h`：硬约束名单**单一真源**（7 资源名 / `ATTRIB` 前缀 / 布局上限 16 / `PlsPSInput` 名与 include 名），C++ 绑定与校验器共用。
- `shader_loader`：`load_shader(file, platform, stage)` —— **PLS 自行递归展开 `#include`**（含环检测，不依赖 DG stream factory，四端输入逐字一致）+ 契约校验（按平台/阶段检查必含/禁含资源名，**校验前剥离注释**）。
- **走甲**：`DrawItem` 资源变量由 `VERTEX|PIXEL` 收窄为仅 `VERTEX`；`pls_psinput.hlsli`（现代）/`pls_psinput_gl.hlsli`（GL，**成员名相同**、语义索引保持 GL 既有分配）→ **GL 端 shader 零改动**；`emissive` 用 `nointerpolation`（DG 转换器 → GLSL `flat`）。

**验收**：三场景四端（t=0/4）PASS；**GL 端与 F.2b 归档产物逐位相同**（三场景 PNG MD5 一致）；ctest 3/3 → 数据见 `docs/verification/backends_diff.md`

**观察项**：现代三端输出与 F.2b 归档 PNG 哈希 DIFF（现代三端之间仍 max=0），记为观察项 → 残余候选见 `docs/verification/backends_diff.md`

**边界**：❌ T1 契约 shader；❌ T2a/T2b；❌ P1 单文件拆分；❌ 契约扩展

---

## [v4 F.4b-1] 单文件双入口（P1）/ Single-File Dual-Entry Shaders

**日期**：2026-09-11 ｜ **影响**：一份 shader 写 VS+PS，由 PLS 按 pragma 切分下发。

**变更**
- `load_shader_program(file, platform)`：展开 include 后按 `#pragma vertex` / `#pragma fragment` 切为**公共区 + 各自段**，丢掉 pragma 行，两侧分别过契约校验；`#pragma vertex` 必须在前，缺一即报错。
- `resources/shaders/record.hlsl`（新）：现代端单文件双入口 —— **该文件即外部 shader 的书写样板**。
- 删除旧 `record_vs.hlsl` / `record_ps.hlsl`；同步更新注释指向。

**意义**：VS 编译单元不含 PS 的资源声明（反之亦然），避免后端对"另一 stage 资源"的容忍度差异 —— 这也是 §8.5「DG 转换器不支持条件编译」的**最终解法**（切分责任移到 PLS 侧）。

**验收**：三场景四端 PASS，且 **12/12 端 PNG 与改造前逐位相同** → 切开**逐位无损**；ctest 3/3

**边界**：❌ T2a/T2b 外源接入；❌ 用户文件校验提示优化

---

## [v4 F.4b-2] 外源 shader 接入开放（T2a）/ External Shader Intake (T2a)

**日期**：2026-09-11 ｜ **影响**：材质级自定义 PS（VS 由 PLS 固定提供）在现代三端渲染；**GL 端显式拒绝**并回退内置。

**四个拍板点**：① 挂载粒度 = **材质级**；② 引用形式 = **文件名（相对 `shaders/`）**；③ 首期上限 = 契约现有「2 纹理 + 5 个 per-draw 值」；④ GL 首期不支持（走 T1 契约轨）。

**变更**
- `Material::shader`（文件名，空 = 内置；同步拷贝构造与 `compare`，首期**不参与** `read/write` 序列化）；`material_util::shader_name()`。
- `shader_loader`：`#include` **优先相对 includer 目录**（失败回退 `shaders/` 搜索路径）→ 支持用户 shader 放子目录 include 同级文件。
- `modern_pipeline`：抽出 `create_pso()`（内置/用户同构）+ `pso_for(file, create_if_missing)`（用户 PS 经 `load_shader` + 校验，**VS 复用内置**）；**SRB 缓存键含 PSO**。
- `modern_path`：预热每个 (path, item) 的 PSO + SRB；`draw_item` 按材质解析 PSO，**仅在变化时** `SetPipelineState`（`current_pso` 每录制路径各自维护）。
- `gl_compat_path::reject_custom_shaders()`：带 `Material::shader` 的几何按 shader 名**各告警一次**并回退内置（**显式拒绝**，非"碰巧没实现"）。
- 样例 `user/example_ps.hlsl` + `user/common.hlsli`；`scene_diff --scene custom`。

**用户 shader 契约（T2a）**：只写 PS；入口固定 `main`；必须声明 `LightParams` + 四个纹理/采样器（**未使用也要声明**）；**不得**声明 `DrawItem`；SM ≤ 5.1；**仅现代三端** → 详见 `docs/verification/backends_diff.md`

**验收**：`custom` 现代三端 max=0；四端**预期 FAIL**（GL↔VK 7.4567%，两种不同着色）；ctest 3/3

**边界**：❌ T1；❌ T2b；❌ 契约扩展；❌ shader 热重载；❌ `Material::shader` 场景序列化

**详见**：两条踩坑（空子区间 worker 不设 PSO → 空 command list 提交崩溃；「声明未使用」资源被剔除 → SRB 失败 → 整批静默跳过造成**假 PASS**）→ `gl_backend.md` §8.11 第 5/6 条

---

## [v4 F.3] 槽位通道（多块）+ per-draw 参数带宽 / Slot Channel & Per-Draw Bandwidth

**日期**：2026-09-11 ｜ **影响**：解除单块 256 draw 上限（D3D11 CB 64KB 硬顶），per-draw 容量升级为按需增长。

**变更**
- `draw_item.h`：`k_draw_item_slots_per_block (256)` × `k_draw_item_max_blocks (64)` = **16384 draw/路径**；帧内第 i 个 draw 落 块 `i/256`、槽 `i%256`。
- `modern_pipeline`：`ensure_slot_blocks()`（**主线程**按帧 draw 数补齐，块 0 由 `create()` 建）；`write_slot_block()` 按块一次 `Map(DISCARD)`；`set_draw_item_offset()` 跨块重绑、块内只改偏移；`begin_frame_slot_binding()` + **每路径**绑定备忘。
- `modern_path`：单线程与并行**逐块**「先写块 → 再录该块的 draw」；容量超限**截断并报错一次**；并行路径末尾对**每个 deferred context** 各调 `FinishFrame`。
- `render_engine`：离屏路径补 `FinishFrame()`；Vulkan `DynamicHeapSize` 按最坏用量显式设定（D3D12 无该成员）。
- `scene_diff`：`--scene grid --grid N`（默认 40×40 = 1600 draw）、`--repeat N`、`--min-content PCT`（空画面门禁）。

**验收**：回归与 `grid 17/40/129`（跨块 / 超限截断）全 PASS → 数据见 `docs/verification/backends_diff.md`
**吞吐**：单线程 ≈10.8 µs/draw（D3D12）/13.7 µs（VK）；4 worker ≈4.0/4.6 µs（2.7~3.0×）→ `docs/verification/perf_slot_channel.md`

**边界**：❌ 无界容量（仍 16384 硬顶）；❌ GL 端槽位通道（GL 仍走顶点折入）；❌ 按 PSO/材质重排 draw

**详见**：三条踩坑（工具"空画面假 PASS"→ 加内容占比门禁；**逐 draw 重绑代价 17.3→33.2ms 翻倍**；离屏不 Present 则动态堆不回收 + 每 deferred context 各自 `FinishFrame`）→ `gl_backend.md` §8.9

---

## [v4 F.4b-3] 外源 shader 接入：T2b（完整 VS + PS）/ External Shader Track T2b

**日期**：2026-09-11 ｜ **影响**：外部 shader 可写完整 VS+PS，且**不新增 API 字段**。

**接入设计（关键）**：T2a / T2b 共用**同一个** `Material::shader`，由**文件自身形态**自动分轨 —— 有 `#pragma vertex`+`#pragma fragment` = T2b（用户 VS + 用户 PS，两侧各自校验）；仅 `#pragma fragment` 或无 pragma = T2a（内置 VS）；只写 `#pragma vertex` = 错误（材质必须有像素阶段）。分轨表见 `docs/verification/backends_diff.md`。

**变更**
- `shader_loader`：`load_shader_program` 由"必须双 pragma"放宽为**三形态**，新增 `has_vertex`/`has_fragment`。
- `modern_pipeline`：`create_pso(vs, ps, name)` 参数化 VS；`pso_for` 按 `has_vertex` 选用户或内置 VS；**新增轨道日志**。
- `resources/shaders/user/example_vsps.hlsl`（T2b 权威样例：确定性正弦形变 + 半兰伯特 + 自发光偏置）；`scene_diff --scene customvs`。
- GL 端拒收提示措辞同步为 "T2 a/b"（行为不变）。

**验收**：`customvs` × 现代三端（t=0/4）PASS（max=0，内容占比 8.71%）；**A/B 证明用户 VS 生效**（形变幅度 0.22→0.00 → MD5 改变、content 8.71%→8.66%，复原后逐位回到基线）；回归四场景 × t=0/4 与 F.3 逐项一致；ctest 3/3 → 明细见 `docs/verification/backends_diff.md`

**边界**：❌ T1 契约轨；❌ 契约扩展；❌ T2 在 GL 端生效；❌ 热重载；❌ 场景序列化

**详见**：两条踩坑（改 shader 不重建 → A/B **假阴性**；"渲染成功/PASS" **不能**证明轨道生效——拒绝后是回退内置）→ `gl_backend.md` §8.11 第 18/19 条

---

## [v4 F.4b-4] T1 契约轨（`pls_*()` ABI）：一份 HLSL 四端通用 / Contract-Track T1 (Four-Backend Single Source)

**日期**：2026-09-11 ｜ **影响**：**一份用户 HLSL 在 VK / D3D11 / D3D12 / GL 四端跑出同一效果**（T1 是唯一能让 GL 吃到同一份用户源的方式）。

**接入形态（不新增 API）**：与 T2 共用 `Material::shader`，**轨道由文件自身判定**（用户源 include 了 `pls_abi.hlsli` → T1）：

```hlsl
#include "pls_abi.hlsli"                       // 用户唯一 include（GL 平台重定向到 GL 实现）
float4 pls_material(PlsFragmentIn f) { ... }   // 用户唯一要写的东西（不写 main、不声明资源）
```

**变更**
- 契约真源加 T1 常量（ABI include + GL 重定向 / 两端包装源名 / `k_material_entry` / 禁用成员名 / 可调用函数白名单）。
- 加载器 T1 形态：**轨道判据取用户源原文（include 展开前）**；`forbidden` 与函数白名单查**用户源原文**，`required` 查**用户源 + ABI 头 + 包装源**拼装结果。
- 4 个新文件：`pls_abi.hlsli` / `pls_abi_gl.hlsli` / `pls_ps_modern.hlsl` / `pls_ps_gl.hlsl`。
- 现代端 `pso_for` 零改动支持；GL 端 `ScenePipeline` 存内置 VS + **PSO 模板**（数组改 `static`）+ `t1_pso_for()` **只替换 PS**；`GlCompatPath` 换 `resolve_material_psos` 并**按材质切 PSO**（T2 在 GL 仍拒绝）。
- 样例 `user/t1_replica.hlsl`（逐式复刻内置）；`scene_diff --scene t1`（**含阶段③同一次运行内双材质对照**）/ `--scene t1base` / `--shader <file>`。

**验收**：现代三端 max=0；**T1 复刻 vs 内置逐位一致（`[replica] builtin vs t1: max=0` × 4 端）**；GL(T1) vs VK(T1) **max=1 / 0.0000%**；两条负例精确拦截；回归与 F.3 逐项一致；ctest 3/3 → 明细见 `docs/verification/backends_diff.md`

**边界**：❌ T1-P3（用户自定义 `pls_vertex()`——两端顶点输入语义基数不同）；❌ T1-P4 契约扩展；❌ 热重载；❌ GL 端 T2

**详见**：三条踩坑（GL 的 PSO 模板要求契约常量数组 `static`；`UseCombinedTextureSamplers` 两端相反；**轨道判据必须在 include 展开前**否则误判合法输入）→ `gl_backend.md` §8.11 第 15/16/17 条、`docs/planning/t1_contract_abi.md`

---

## [工程结构] 验证工具独立为 `tools/` / Verification Tools Split Out of `examples/`

**日期**：2026-09-11 ｜ **影响**：质量保障资产（对拍回归 / 基准 / 排障）与面向使用方的演示分家。

**变更**
- 新建 `tools/`（与 `examples/` / `tests/` / `pls_data_bridge/` 平级）：迁入 `scene_diff` / `material_diff` / `mt_stress` / `gl_minimal`；`examples/` 只留 4 个演示（`viewer` / `checker_texture` / `data_bridge_demo` / `model_viewer`）。
- `pls_deploy_shaders()` 由 `examples/CMakeLists.txt` **上提到顶层**（两目录共用），shader 源目录收敛为可覆盖的 `PLS_SHADER_SOURCE_DIR`；新增 **`PLS_BUILD_TOOLS`**（默认 ON）。
- **抽取预留**：`tools/CMakeLists.txt` 不引用 `${CMAKE_SOURCE_DIR}`（一律 `CMAKE_CURRENT_SOURCE_DIR` / `PLS_SHADER_SOURCE_DIR`），链接一律 `pls::pls`。

**理由**：`examples/` 将来独立成工程（对齐 `vsgExamples`），而门禁工具必须随库留仓（依赖 `pls_data_bridge` 与 shader 契约资产）。

**验收**：9 个 exe + `plsd.dll` 全产出；资产部署正常；`--scene t1` 四端对拍与搬迁前逐项一致；ctest 3/3 ✅

**边界**：❌ CTest 用例注册与负例 fixture（下一步）；❌ `examples/` 真正迁出

**决策**：`docs/decisions/decisions.md` D79；工具形态 `roadmap_v4.md` §3 MD4

---

## [v4 基建] pls 包导出：`find_package(pls)` / Library Package Export

**日期**：2026-09-11 ｜ **影响**：`pls` 具备库的发布能力（外部工程以 install 产物为唯一依赖消费）。

**变更**
- `src/CMakeLists.txt`：`install(TARGETS pls EXPORT plsTargets)` + `install(EXPORT ... NAMESPACE pls::)` + `configure_package_config_file` / `write_basic_package_version_file`；新增模板 `cmake/pls-config.cmake.in`。
- 修正两处 `${CMAKE_SOURCE_DIR}`（`target_include_directories` 与 `install(DIRECTORY)`——该写法假定 pls 是顶层工程）→ `$<BUILD_INTERFACE:>` / `$<INSTALL_INTERFACE:>`。
- shader 契约资产随库安装到 `share/pls/shaders`，配置包暴露 **`pls_SHADER_DIR`**。
- `pls.dll` 运行期依赖自包含（vcpkg `glfw3` 是 **DLL**，缺则**加载期** `0xC0000135`，**无可读报错**）。

**验收**：试抽探针（install 产物唯一依赖、**不接 vcpkg**）编译/链接/运行三关全通（`pls_DIR`/`pls_VERSION=0.1.0`/`pls_SHADER_DIR` 解析、13 个 shader 文件就位）✅

**详见**：两条坑（消费方必带 `/utf-8`——UTF-8 CJK 字节可能被解出末尾 `\` 造成**行连接**吞代码；`$<TARGET_RUNTIME_DLLS:>` **不递归**，只给直接链接的 DLL）→ `docs/decisions/backlog.md` 2026-09-11 条

---

## [v4 基建] pls_data_bridge 包导出 / data_bridge Package Export

**日期**：2026-09-11 ｜ **影响**：`examples/` 依赖图完整（3 个 target 直接链接它，故它也必须可 `find_package`）。

**变更**
- `install(TARGETS ... EXPORT ... NAMESPACE pls_data_bridge::)` + 头文件安装 + `configure_package_config_file` / `write_basic_package_version_file`；模板 `cmake/pls_data_bridge-config.cmake.in`；公开头目录改 `$<BUILD_INTERFACE>` / `$<INSTALL_INTERFACE>`。
- 配置包内 `find_dependency(pls CONFIG)` + `find_dependency(assimp CONFIG)` —— **必须**（静态库把 PRIVATE 依赖以 `$<LINK_ONLY:...>` 写进导出接口）；stb 无需处理。

**验收**：试抽探针 2（install 产物唯一依赖 + 走 vcpkg manifest）全部解析、编译链接、`write_png` 落盘、`EXIT=0` ✅

**详见**：第 9 条坑（多配置生成器下"未安装配置"→ 生成期 `IMPORTED_IMPLIB not set` 直接失败；修法 = 给导入目标挂 `MAP_IMPORTED_CONFIG_<配置>` **目标属性**，变量方式**实测无效**）→ `docs/decisions/backlog.md` 2026-09-11 条

---

## [v4 F.4 收尾] 用户 shader 落地判据 + scene_diff 接入 CTest / Shader Landing Criterion & GPU Test Group

**日期**：2026-09-11 ｜ **影响**：堵住 F.4b 交付留下的**假绿通道**（用户 shader 被拒后渲染**静默回退内置**：画面照旧"正常"、退出码也成功，机器分辨不了）。

**变更**
- **后端暴露用户 shader 三态**：`pls::UserShaderState`（`NotRequested` / `Active` / `Rejected`）+ `RenderEngine::user_shader_state(name)`；链路 `RenderEngine → RecordTraversal → RenderPath`（新增纯虚）→ `ModernPipeline` / `ScenePipeline`；判据复用**已有**的 `user_psos_` / `t1_psos_` / `rejected_shaders_`，未新造簿记。
- **修一处分类遗漏**：GL 对 T2 的显式拒绝原先直接返回 nullptr、**未记入** `rejected_shaders_` → 三态里只能报"从未请求"；已补记入 refused。
- `scene_diff`：新增 `--expect active|rejected`（默认 active），对**每个参与后端**断言；`SceneSetup.user_shader` 由**场景构建方如实填写**（不在工具里另抄一份映射，避免漂移）。

**验收**：T1 四端 4× `state=active -> OK`；T2a/T2b 现代三端 3× active；两条负例 `rejected -> OK`；**反证：去掉 `--expect rejected` 即 exit 1**（修复前 exit 0）；标准回归 8/8；ctest 18/18 ✅

**续：`scene_diff` 接入 CTest（`gpu` 组）**：注册在 `tools/CMakeLists.txt`（跑的是集成门禁，与 `tests/` 单测是两类东西）；`enable_testing()` 上提到源码根；**15 条用例**（T1/t1_mt、T2a/T2b、2 条负例、GL 拒 T2 用 `WILL_FAIL`、4 场景 × t0/4）+ fixture 入库 `tools/scene_diff/fixtures/`（**刻意不放进** `resources/shaders/`——那是随库安装的契约资产）。跑法：`ctest -L gpu` / `-LE gpu`。

**详见**：`docs/decisions/decisions.md` D81、`docs/verification/README.md`

---

## [v4 F.4 收尾] 自定义 uniform 验证实例（R4 实测）/ Custom Uniform Verification Instance

**日期**：2026-09-11 ｜ **性质**：**验证实例，非需求驱动**（把 `t1_contract_abi.md` §8 R4 的风险从"试算估计"变成实测数字）。**D82 结论不变**（ABI core 冻结、扩展走 T2 自声明）——本实例是**一次**为取得成本数据而做的扩展。

**结论（成本高度不对称）**：一个 per-draw 标量的成本 ≈ **19 个文件 + GL 端 +25% 顶点带宽**（现代端近零）。

**验收（A/B 双向）**：A 非恒等参数四端均改变画面；**B 默认恒等逐位精确**（**证据强度锚点**——排除"参数未送达/被读成常量"）；**"默认恒等不扰动"证明整条新管道零扰动**（既有 15 条 GPU 用例一条未改即全绿，17/17）。

**判据边界（诚实标注）**：A 单独**不能**区分「送达」与「读成 0」，B 才是锚点；数值量级篡改不在覆盖内（路径**无算术**，且已逐处核对三处布局与 GL AUTO offset）。对抗审查 HIGH=0，10 条 MEDIUM/LOW 的处置亦记于此。

**全部数字、链路、判据边界与审查处置表 → `docs/verification/uniform_cost.md`**

---

## [调研] DG 资源数组 / descriptor indexing 支持度实测（关闭「bindless 后置」未决项）

**日期**：2026-09-11 ｜ **影响**：关闭 `roadmap_v4.md` §3 **MD2**「bindless 后置（DG 支持度再评估）」，`D82` 无需修改。

**做法**：新增独立探针 `tools/dg_array_probe/`（不经 pls 封装、直链 DG 四后端）；5 个量级（L0 单纹理**对照** / L1 定长数组 + 均匀索引 / L2 逐像素索引 / L2n + `NonUniformResourceIndex` / L3 运行时尺寸无界数组），判据是"**采到了正确元素**"而非"没崩"。

**结论**：**bindless / 资源数组路线四端均不成立** —— L3「运行时尺寸数组」四端全灭（D3D11/GL 无能力；D3D12/VK 有能力但 SRB 建不出来）；**D3D12 是唯一支持 `NonUniformResourceIndex` 的后端**；**Vulkan 默认关闭**该能力（DG 只在 `EngineVkCreateInfo::Features` 里看到才启用 `VK_EXT_descriptor_indexing`——读源码极易看漏）；**GL 仅支持静态定长数组 + 均匀索引**。→ viable 方向是 **`Texture2DArray` + slice**（即 GL 端既有做法）或多 SRB。

**证据与失败原文 → `docs/verification/dg_resource_arrays.md`**；另把实测表固化为 **5 条能力断言**（`ctest -R dgarrays`，全量 **25/25**）——将来 DG 升级或后端行为变化会**主动报警**。

**遗留**：D3D12/VK 的 L3 卡在 `CreateShaderResourceBinding`，未查明是 DG 用法还是限制（**不影响结论**：D3D11/GL 已出局）；未覆盖 `Texture2DArray` + 动态 slice 替代路线。

---

## [里程碑 F 收官] 后端策略分叉全部完成

**日期**：2026-09-11 ｜ **影响**：v4 主目标达成——取消 DG OpenGL 后端对全后端架构的"否决权"。

**完成清单**：F.0 验收口径 / F.1 对拍基建 / F.2 后端分叉（F.2a + F.2b）/ F.3 槽位通道 / F.4a 契约基础设施 / F.4b-1 单文件双入口 / F.4b-2 T2a / F.4b-3 T2b / **F.4b-4 T1 契约轨（四端通用）** / F.4 收尾项。

**F.4 收尾三项处置**
- ✅ ① `scene_diff` 单次运行双材质对照 —— 作为 T1-P1 前置落地（`--scene t1` 阶段③，`--expect-replica` 复用）；
- ⛔ ② T1-P4 契约扩展 —— 收敛关闭（**D82**）：额外纹理不做 / ABI core 冻结 / 扩展走 T2 自声明轨（其中"bindless 后置"的唯一悬空线由上方调研实测关闭）；
- ⛔ ③ shader 热重载 —— **正式关闭**（**D83**）：评估判定**当前无用**（改 shader 重跑一条 `scene_diff` 只需数秒，而热重载要付"监听文件 + 重走 `load_shader` + 重建 PSO/SRB + 四端 PSO 缓存失效"的代价），保留触发条件。

**下一里程碑 = 四库拆分**（**D80**）：`pls`（总集）以 FetchContent 链接 `pls_scenegraph` + `pls_examples` + `pls_data_bridge`，四库在 GitHub 建库开源 —— **本期不做实现**。

**状态**：全量 `ctest` **25/25** ✓；无新增 lint。详见 `docs/planning/roadmap_v4.md` §2.2 / §4。

---

## [v4 收官补齐] `Material::double_sided` 落地（剔除模式成为 PSO 状态）

**日期**：2026-09-12 ｜ **影响**：补齐 v4 §1 承接清单里**唯一未兑现**的一项（v3 E.3 写着"随 F.2 落地"，实际只落了 emissive 与 `Material.sampler`）。

**变更**
- `backend/material_util.h`：新增 `double_sided(geometry)` —— 有 material 取字段；**无 material 返回 `true`（双面）**作为**安全默认**（保持既有行为，避免无材质几何突然消失）。
- 两条路径各**两份内置 PSO**（0 = 单面/背面剔除、1 = 双面/不剔除）；用户 shader 的 PSO 缓存键加"是否双面"维度 → `(shader, double_sided)`。**SRB 键已含 PSO 指针 → 无需额外改**。
- **`FrontCounterClockwise` 首次显式设定为 `True`**（依据 glTF 2.0「正面三角形绕序为逆时针」）：D3D 默认 `False`、GL 默认逆时针 → 不显式设置则**两端"正面"定义相反**（此前该字段**全仓 0 命中**）。
- GL 端 `t1_psos_`（per-geometry 缓存）失效判定扩为"shader 名 **或剔除模式**变化"。

**验收（判据不止一条——"画面没变"同时是"剔除没生效"的表现，故必须反证）**
- `ctest` 全量 **25/25**；`--scene t1` 与基线**逐位相同**（四端一致；`[replica] builtin vs t1: max=0` ×4）→ 零扰动；
- **反证 A**（无条件下剔除正面）：画面**改变**（vk 89.83 vs 基线 90.69）→ **剔除确实到达 GPU**（判据非空转，**现代端**）；
- **反证 B**（反转三元 `false→NONE`）：画面**不变** → 盒体确实取 `false` 分支（`double_sided()` 解析正确）；
- **分支覆盖**：程序化盒体 = 单面剔除 / ToyCar（glTF `doubleSided:true`）= 双面不剔除 → 两条分支均被现有场景覆盖。

> ⚠️ **GL 端补充实测（同日）**：同一反证在 **GL** 上**不改变画面**（与基线逐位相同）→ **DG 的 GL 后端
> 不应用 PSO 的 `CullMode`** ⇒ GL 端 `double_sided` 的变体**被创建但无视觉效果**（GL 行为等价于始终
> 双面 = **零回归**，也拿不到剔除收益）。**不是"OpenGL 不支持剔除"——是 DG 的 GL 后端没把它映射下去。**
> 详见 `docs/troubleshooting/gl_backend.md` **§8.10**。

**结论**：闭合实体被剔除的背面本就不可见 → **"零扰动"是剔除正确的表现**，而非没生效。至此 **v4 全部条件闭合**（§1 承接清单最后一项已补齐）。

**详见**：`docs/planning/roadmap_v4.md` §4 第 6/7 条、`docs/reference/shader_contract.md` §2.6、`docs/decisions/backlog.md` 2026-09-12 条（逐 draw 管线状态四端能力边界）

---

## [v5 立项] 五大目标总纲 + 能力计划（A） / v5 Five Goals & Capability Plan

**日期**：2026-09-14 ｜ **影响**：v5 由"四库拆分"单目标重定位为**五大目标**；建立"计划（A）"与"现状（B）"的分工。

**变更**
- `docs/planning/roadmap_v5.md`：升级为**两层**——`A`~`C` 节 = **五目标总纲**（`G1` 能力清单 → `G2` glTF+PBR+域真迁移 → `G3` View/ImGui/Qt5 → `G4` 远期拆解 → `G5` 建仓拆仓**最后**）+ 前置探针 `P-a`/`P-b`/`P-c`；`§0`~`§8` = **G5 详案**（原"四库拆分"全文，编号内容保留）。新增口径 **MD7~MD10**。
- `docs/planning/capability_plan.md`（新）：**A · 计划清单**——能力项（可观测行为命名）× **1/2/3 期** + **边界 14 条**（不做·待触发）+ 候选 6 条。**不承载现状**，现状权威源 = `audit/<域>/` + `gl_backend.md` + `verification/`。
- **不另建** `docs/reference/capabilities.md`：其功能已由 `audit/core/`（图例 `✅🟡➖❌` + `P0/P1/P2`）等承担，另建即双维护。
- 决策：**MD7** 域真迁移 = 按 VSG 形态搬 + 逐族判定必搬/可缓；**MD8** `nodes` 不由 GIS 反推；**MD9** GLFW 仅 `viewer.exe`，库内抽平台窗口后端；**MD10** AI 接入 = LLM Agent 经库 API 操控（仅规划）。

**验收**：文档落盘；本步**不含任何代码与目录改动**。

**边界**：❌ 目录搬迁与 `subtree split`（属 `G5`）；❌ 能力项实施。

---

## [v5 V5.0] 消费方模板 + LICENSE(MIT) + 四仓 README 骨架 / Consumer Template, LICENSE & Repo READMEs

**日期**：2026-09-14 ｜ **影响**：把 v5「对外形态」的硬前置先立起来（**零搬迁**，不碰任何目录）。

**变更**
- `LICENSE`（**MIT**，D85）落地仓根；**第三方依赖许可证逐项核对上游原文**（DG Apache-2.0 / glfw3 zlib / assimp BSD-3 / stb MIT|PD / Catch2 BSL-1.0 / VSG MIT）。
- `cmake/consumer_template/`（新）：消费方最小工程模板，一次固化**三条实测坑**——① 必带 `/utf-8`；② DLL **整目录拷** `pls_RUNTIME_DIR`（`$<TARGET_RUNTIME_DLLS:>` 不递归）；③ `MAP_IMPORTED_CONFIG` 回退（**消费方勿覆盖**）。含 `main.cpp`（验证头文件/链接/运行三关）。
- `docs/planning/repo_readmes.md`（新）：四仓（`pls` / `pls_scenegraph` / `pls_data_bridge` / `pls_examples`）README **骨架**，拆仓时各取一节；含 MD4 版本策略。
- 根 `README.md`：v5 五目标进度、目录结构补全（`cmake/` / `tools/` / `pls_data_bridge/` / `LICENSE`）、新增「作为库被消费」与「许可证」两节。

**验收（2026-09-14 实测）**：模板**三关全通**（不接 vcpkg、仅用 install 产物）——configure ✅ / build ✅ / run ✅（`linked OK` + `root children = 1`），运行目录含 `plsd.dll` + `glfw3.dll` + `shaders/`（13 文件）。**反证**：删 `plsd.dll` → **静默无输出**、退出码 **`0xC0000135`**（无可读报错）→ 证明「整目录拷贝」块非装饰。证据登记 → `docs/verification/README.md`。

**边界**：❌ 目录搬迁与 `subtree split`（V5.1~V5.5）；❌ 渲染行为改动。

---

## [v5 G2] glTF PBR 材质四端落地（含 MR 贴图）/ glTF PBR Materials on Four Backends

**日期**：2026-09-14 ｜ **影响**：`Material` 具备 glTF `pbrMetallicRoughness` 全量语义；四端内置 PS 改 Cook-Torrance GGX 直接光。

**变更**
- `state/material.h`：`metallic_factor`（默认 **0.0**，有意偏离 glTF 的 1.0——无 IBL 时全金属只剩环境项会偏暗）、`roughness_factor`（1.0）、`metallic_roughness_image`；数据桥读 `AI_MATKEY_METALLIC/ROUGHNESS_FACTOR` 与 MR 贴图。
- **MR 贴图**（G = roughness / B = metallic）四端接入（**D86**）：现代端 = 独立纹理（**UNORM 线性**，非 sRGB）+ per-material SRB；GL 端 = 第三个 array（UNORM）+ 顶点属性 `ATTRIB9`（stride 88 → **92**，+4B/顶点）。
- T1 ABI：新增 `pls_sample_mr`（`pls_abi.hlsli` / `pls_abi_gl.hlsli`，**只新增不改既有签名**）；`user/t1_replica.hlsl` 同步 → 「T1 复刻内置」判据保持。
- 无材质几何的 metallic 回退统一为 **0.0**（此前 `material_util.h` / `draw_item.h` 写 `1.0f`，与自身注释及策略相矛盾）。

**验收（2026-09-14）**：全量 **27/27**（gpu 23 + doc 1 + unit 3）；`--scene t1` 四端 `[replica] builtin vs t1: max=0`（白层兜底路径）；**新增 `--scene t1mr`**（ToyCar 真 MR 贴图 × T1 材质）四端 `[replica] max=0`（现代三端）/ `max=1 · 0.0000%`（GL，`exact` 档）→ **`pls_sample_mr` 的真贴图路径纳入门禁**。`vk vs gl` 跨实现档 PASS。**MR 生效证据**：ToyCar mean rgb `(84.78,101.36,138.62)` → **`(84.86,101.38,138.64)`**（roughness 贴图开始起作用）。**零扰动证据**：无 MR 贴图的场景 mean rgb 逐位不变（无贴图时采白层 → factor × 1.0f 浮点精确）。

**顺带修掉一个工具缺陷（由新用例当场暴露）**：`scene_diff` 的 T1 基线视图原先**只渲 1 帧**，而 GL 的 `TextureBank` 是**单视图**缓存 → 基线视图带贴图时第 1 帧贴图不在 bank 内、退化为白层（第 2 帧才重建）。现基线固定**≥2 帧**。此前 `--scene t1` 因"白层就是正确结果"一直掩盖了这一点。

**边界**：❌ IBL / 环境反射（环境项仍是 `g_ambient × albedo` 近似）；❌ 多光源与点/聚光（→ 见下一节 v5 G2 多光源，**D87** 已落地）。

**详见**：`decisions.md` **D86**；名字真源 `src/backend/shader_contract.h`；契约文档 `reference/shader_contract.md` §2.1 / §13。

---

## [v5 G2] 多光源 + 点光/聚光落地 / Multi-Light, Point & Spot Lights

**日期**：2026-09-14 ｜ **影响**：光照从"一环境 + 一平行（同类多盏静默丢弃）"变为**逐盏累加的有限多光源**，四端一致。

**变更**
- `state/light.h`：新增 **`PointLight`**（`position` / `radius`）与 **`SpotLight`**（`position` / `direction` / `inner_angle` / `outer_angle` / `radius`），字段按 `vsg/lighting/*.h` 摘；`DirectionalLight` 补 `angle_subtended`。**不引入 `range`/衰减字段**（VSG 也没有）：衰减是 shader 约定（`1/max(d², radius²)`），要照得更远就提 `intensity`。
- `backend/light_array.h`（新）：**`LightArray` cbuffer**（dir 4 / point 8 / spot 4；**每灯恰为整数个 `float4`**）。**另开 cbuffer** 而非扩 `LightParams` —— 后者是 ABI 冻结面（`pls_light()` 按名读前 20 floats；D82/D86）。超上限**告警一次**（不再静默丢弃）。
- shader：多灯循环写在 **`pls_pbr` 内部**（ABI 两端实现）+ 内置 PS（`record.hlsl` / `record_ps_gl.hlsl`）逐式一致 → **T1 用户源一行不改**，逐位锚点保持。
- 现代端 / GL 端各加一个帧粒度 DYNAMIC 缓冲 + 契约变量（每录制路径 Map，同 `LightParams` 机制）。

**验收（2026-09-14）**：`--scene t1 / t1mr` 四端 `[replica] max=0`（**单灯画面逐位不变** = 多灯重构未扰动既有渲染）；新增 **`--scene lights`**（同 `materials` 几何 + 2 平行/3 点/2 聚光）→ 四端 mean rgb **同值** `(95.31,109.32,144.98)`、现代三端 `max=0`、`vk vs gl max=1 · 0.0000%`。**A/B**：同几何无额外灯 `(90.48,106.32,142.00)` → 有灯 `(95.31,109.32,144.98)` = 多灯确实进画面。

**踩坑（登记）**：GL 端 HLSL 转换器拒绝 **`(int)x` C 风格转换**（`C7503`）⇒ 必须写 **`int(x)`**；循环边界须编译期常量 + 运行时 `break`。

**边界**：❌ 阴影 / `Light::shadowSettings`；❌ IBL；❌ 灯**不随场景变换**（世界空间值；`Light:Node` 形态未做）；❌ 无 cluster/forward+（前向逐片元全灯，上限 4/8/4）。

**详见**：`decisions.md` **D87**；布局与衰减约定真源 `src/backend/light_array.h`。

---

## [修复] glTF 内嵌贴图 + `scene_diff --model` / Embedded glTF Textures & Custom Model

**日期**：2026-09-14 ｜ **影响**：修掉"某些 glTF 加载后**整片全白**"；并让任意模型都能做四端离屏对拍。

**变更**
- `pls_data_bridge`：`load_texture` 补**内嵌贴图**分支 —— assimp 对内嵌贴图（glTF `bufferView` / data URI、GLB）用 **`*N`** 标记（N = `aiScene::mTextures` 下标），此前被当成字面量文件名去 `fopen` → 解码全失败 → 贴图缺失；而主色系数为白的资产（如 Khronos **DamagedHelmet**）**细节全在贴图里** → **整片全白**。现：`*N` → `mTextures[N]` → `stbi_load_from_memory`（`mHeight == 0` = 压缩文件字节，长度 = `mWidth`）。主色 / 自发光 / **MR** 三条路径共用。
- `tools/scene_diff`：新增 **`--model <path>`**（`--scene toycar` / `t1mr` 用它；默认仍是内置 ToyCar），支持 assimp 可读格式（obj/gltf/glb/fbx/dae/3ds/ply/stl/x）。
- 边界：**未压缩内嵌贴图**（`mHeight > 0`，assimp 已废弃该形态）仍不支持，命中即告警跳过。

**验收（2026-09-14）**：DamagedHelmet 离屏四端 —— **无解码失败**，mean rgb 现代三端 `(86.28,104.20,141.04)` / GL `(83.30,100.62,137.11)`（不再全白），content 9.96%；全量 **28/28**。

**同一资产暴露的既有边界**：`vk vs gl` 差异 **9.2003% > 2% 档** —— 根因 = **GL 端贴图无 mip**（`texture_array.cpp` 固定 `MipLevels = 1`）+ 该资产 2048² 高细节贴图且屏幕占比小 ⇒ 缩小采样差异被放大（ToyCar 贴图小，同判据仅 `0.2941%`）。**非本次引入**，且**不只是对拍问题**（GL 画面本身有噪点/闪烁）→ 用户判定「**先记下来，后面再改**」，详见 `decisions/backlog.md` 2026-09-14 条。

**详见**：`decisions/backlog.md`「GL 端贴图无 mip 链」；`troubleshooting/gl_backend.md` §8 能力边界。

---

## [v5 G2] 灯改为场景图节点（可放置 / 随变换）/ Lights as Scene-Graph Nodes

**日期**：2026-09-14 ｜ **影响**：灯**可挂在场景任意节点下**并随 `MatrixTransform` 变换（此前灯的位置/方向只能是世界空间常量）。

**变更**
- `state/light.h`：`Light : Inherit<Node, Light>`（对齐 `vsg::Light`）—— 灯成为**叶子节点**，可挂 `Group` / `MatrixTransform` 下。
- `app/view.h`：删 `lights()` / `set_lights()` / `lights_` 成员；`add_light()` 保留为**便捷别名**（= `add_child`，单位变换）⇒ 示例 / 工具**零改动**。
- `backend/scene_collect.h`：新增 `LightInstance{light, world}` + `collect_lights`（矩阵栈语义与几何收集一致）；`light_params.h` / `light_array.h` 改为消费**收集结果**并在打包时施加世界变换。
- 变换语义：`position` 是**局部坐标**（世界 = `world × (position,1)`）；`direction` 的世界方向 = `normalize(mat3(world) × direction)`。

**验收（2026-09-14）**：全量 **29/29**（gpu 25 + doc 1 + unit 3）。
① **既有画面逐位不变**：`--scene t1 / t1mr` 四端 `[replica] max=0`（所有既有灯都挂 View → 单位变换）。
② **新能力有断言**：新增 **`gpu_lights_ab`**（`--scene lights --expect-replica differ`）= 灯挂 `MatrixTransform` vs 灯挂 View **必须不同**；若收集期丢掉世界矩阵，两版退化成逐位相同 → 判失败（这种回归**只会让四端一致性测试照过**）。
③ 量化：`--scene lights` mean rgb 由 `(95.31,109.32,144.98)`（单位变换）→ **`(94.47,109.13,145.17)`**（灯架 `translate(0.6,0.4,0) × rotate(0.6rad, Y)`）。

**边界**：❌ 阴影 / `Light::shadowSettings`；❌ IBL；❌ 灯**不参与剔除**（无 light culling，全部进 cbuffer）。

**详见**：`decisions.md` **D88**；变换语义真源 `include/pls/state/light.h` + `src/backend/scene_collect.h`。

---

## [v5 G2] 接入 DiligentFX + IBL 前置实测 / DiligentFX Integration & IBL Probe

**日期**：2026-09-14 ｜ **影响**：**修订 D5**（原「只集成 DiligentCore，暂不引 Tools/FX」）→ 正式接入 **DiligentFX**（**D89**）；IBL 从"纸面可行"变为"**四端实测可跑**"。

**变更**
- 新增探针 `tools/ibl_probe`（直链 DG 四后端 + `DiligentFX.lib`，不经 pls 封装）：6 级、**每级像素级数值断言**（不是"没崩就算过"）。
- **已核前置**（硬事实）：`lib/DiligentFX/{Debug,Release}/DiligentFX.lib` 存在；`PBR_Renderer.hpp` **只依赖 Core**（含 GraphicsTools）⇒ 无需 `DiligentTools`；FX 的 shader **编进 lib**（`shaders_inc/*.fhx.h`，构造函数不收 shader 工厂）⇒ **无需部署 shader 资产**。
- 4 条用例注册进 `label=gpu`（各带 `--expect` → DG/FX/驱动漂移时**主动报警**）。

**验收（2026-09-14）**：`gpu_ibl_d3d11 / d3d12 / gl / vk` **4/4 Passed**；探针每端 **6/6**：
① `P2` cube RT 四端**均可创建**；② `P3` FX 预计算四端**均可实跑（含 GL）**；③ BRDF LUT `center=(0.8330,0.0217)` / `quarter=(0.7432,0.2042)`、白环境辐照度/预过滤 `min=max=mean=1.0000 (spread=0)` —— **四端逐位一致** ⇒ 接入 FX 不制造新的跨端差异源。④ `IRenderStateCache*` 传 `nullptr` 即可。

**意义**：D89 当时只有静态源码判定（无 compute / 无 GS / 逐面渲染）；本步把两条"未核"（cube RT 支持度、GL 能否跑 FX 预计算）钉成测定事实——**GL 6/6 全绿**是其中最关键的结论。

**边界**：本步只验**能力**（能跑且数值对），**尚未接入渲染主线**（`pls_pbr` 的 IBL 分支 / 环境贴图字段都待下一步）。⚠️ 当时写的"`metallic_factor` 回归 glTF 默认 1.0"是**错误意图**，已作废 —— 见下方 v5 G3 节的「已修正的错误」。

**详见**：`decisions.md` **D89**；数据表 `docs/verification/diligentfx_ibl.md`；探针 `tools/ibl_probe/main.cpp`。

---

## [v5 G3] IBL 接入（环境光照）/ Image-Based Lighting

**日期**：2026-09-14 ｜ **影响**：**环境项语义变更**（`pls_pbr` 的 `g_ambient × albedo` → split-sum IBL）；新增**天空盒背景**（v5 G3 续，见下）；契约面新增资源名（**只由 PLS 声明**，用户源不改）。

> ⚠️ **已修正的错误（2026-09-15）**：本步一度把 `Material::metallic_factor` 默认值改为 **1.0**，
> 理由写作"回归 glTF 规范默认"。**那是错的**：该默认值服务的是「资产**完全没有 PBR 信息**」
>（OBJ/PLY/早期 FBX：只有 Kd/Ks/Ns）⇒ 只能取 0.0（电介质）；1.0 会让整模型变金属
>（**用户实测：OBJ 人物模型皮肤像抛光金属**，已回退为 0.0）。
> 「glTF 文件内缺 `metallicFactor` → 取 1.0」由**数据桥**保证（assimp 对 glTF 会提供该键，
> 桥"取到才覆盖"），**不靠类的构造默认值**。判据：改成 1.0 时 **ToyCar（glTF）画面逐字节不变**
>（说明 glTF 不吃默认值），而 **OBJ 模型画面变化**（说明它吃默认值）——两个证据同时成立即定位。

**变更**
- 新增 `src/backend/ibl_cache.{h,cpp}`（后端私有）：用 DiligentFX 的 `PBR_Renderer` **只做烘焙**（`InitSignature=false` → 不建材质签名、不碰我们的 SRB 布局），产出 irradiance cube / prefiltered cube / BRDF LUT；环境图**程序生成**（等距柱状渐变天空，零 HDR 资产依赖）。烘焙**首帧一次**，失败降级为 1×1 黑（环境项归零、只剩直接光，**可见地**降级而非静默崩）。
- 新增 `resources/shaders/pls_ibl.hlsli`：IBL 的**单点实现**（资源声明 + split-sum 公式），由内置现代/GL PS 与两端 T1 ABI **共用** ⇒ 公式漂移在结构上被排除（此前多灯循环是复制三份）。
- `pls_pbr` 环境项换成 `pls_ibl_ambient`：`diffuse_color × irradiance(N) + prefiltered(R, roughness) × (f0·brdf.x + brdf.y)`。
- 绑定：现代端进 per-material SRB（**全局资源、不进缓存键**）；GL 端进**帧级 SRB**（`ScenePipeline::bind_texture`）——三张图**不折顶点**（全局唯一、整帧不变），因此**不进 GL 的顶点 stride**，也绕开「DG GL 不按 draw 重放」。
- 契约：`shader_contract.h` 新增 6 名；校验器**只加在 T1 自检分支**（同 `g_mr_tex` 口径，**不要求 T2 用户源声明**）；`scene_pipeline.cpp` 的 immutable sampler 计数由硬编码 3 改为 `sizeof` 推导。

**验收（2026-09-14）**
- **33/33 全量门禁通过**（含四端 `t1/t1mr` 复刻 `max=0` —— 单点实现让内置与 T1 四端逐位一致）。
- 四端烘焙成功：VK `436ms` / D3D12 `185ms` / D3D11 `191ms` / **GL `234ms`**（首帧一次性）。
- **A/B 证明 IBL 真的进画面**：同场景改前 vs 改后 PNG 对拍 `max=115 / mean=3.65`（非静默 no-op）。
- **顺带证明**：GL 端 `TextureCube` + **mip 链** + `SampleLevel` 可用（prefiltered 9 级 mip 在 GL 上正确烘焙与采样）→ 为 `backlog.md`「GL 端贴图无 mip 链」那条**提供了可行性证据**（但材质 array 的 mip 仍待单独实施）。

**边界**：环境图目前是程序生成的固定天空（无 `.hdr` 加载、无用户可配环境）；未做 IBL 的开关；`g_ambient` 字段仍在（ABI 冻结面，`pls_light` 旧语义仍读它），但 `pls_pbr` 不再消费。

### v5 G3 续（2026-09-15）：天空盒 + HDR 环境图加载 + 一个只有 GL 犯的错

**日期**：2026-09-15 ｜ **影响**：新增天空盒背景与 HDR 环境图（`--env` / `--env-intensity` 进 `scene_diff` 与 `model_viewer`）；修掉一个**只在 GL 出现**的 IBL 反射过亮缺陷。

**变更**
- **HDR 加载**：数据桥新增 `read_image.{h,cpp}`（`stbi_loadf` → `Array2D<vec4>` **float**，**不 clamp**）。放桥而非库：`STB_IMAGE_IMPLEMENTATION` 只能实例化一次，pls 也链 stb 会重复符号。
- **强度/色调旋钮 = `AmbientLight::color × intensity`**（即冻结面里的 `g_ambient`，**零新增契约面**）：HDR 绝对亮度差几个数量级，换图就可能过曝/全黑 ⇒ shader 侧乘 `env_scale`。
- **天空盒背景**：`sky_vs/ps.hlsl`（**一阶段一文件**）+ 两端 `draw_sky`（全屏三角形、**关深度测试**、清屏后物体前）；新 cbuffer `SkyParams`（`inverse(view_proj)`，**另开不扩既有面**）+ 契约三名 + 校验器 `Stage::sky_*` 档位。等距柱状 UV **逐字对齐 FX 的 `TransformDirectionToSphereMapUV`** ⇒ "背景方位"与"物体反射方位"按构造一致（这是它作为**验证手段**的价值）。参考实现的两个坑（`v` 方向与 FX **相反**、多余的 `pow(c,1/2.2)`）写在 `sky_ps.hlsl` 头注释。
- 🐛 **只在 GL 犯的错**：`pls_ibl.hlsli` 原用 `GetDimensions` 取 prefiltered cube 的 mip 级数 ⇒ **DG 的 GL 后端对该调用支持不可靠** → 退化成 1 → `max_mip=0` → **永远采 mip 0**（最清晰最亮的原始环境）⇒ GL 反射又亮又锐（用户实测：**人物皮肤像湿塑料**）。改**编译期常量** `PLS_IBL_PREFILTERED_MIP_LEVELS` + 烘焙后断言两边相等。机理与判据 → `troubleshooting/gl_backend.md`。
- **天空盒接缝**：等距柱状图在 u 接缝处 `ddx(u)` 爆炸 ⇒ 按导数选 mip 会选到**最粗级**（整图平均色）⇒ 一条竖线。改 `SampleLevel(..., 0)`（天空是 1:1 全屏背景，本就不需要 mip）。

**验收（2026-09-15）**
- **33/33 全量门禁通过**；四端 `--env tokyo.hdr` 对拍：`vk↔gl over` **4.21% FAIL → 0.25% PASS**，四端 mean **连最后一位都相同**（`101.00, 91.69, 98.40`）。
- **确证"只有 GL 错"**：现代三端在该修复前后 **mean 一个数字都没变**。
- ⚠️ **方法论教训**：该 GL 缺陷**被程序生成的平滑天空掩盖**（四端对拍只有 0.2%），换真实高频 HDR 才暴露（4.21%）。**程序生成的测试输入会掩盖真实资产缺陷** ⇒ 签收级验收至少跑一个真实实拍环境图。

**详见**：`troubleshooting/gl_backend.md`（`GetDimensions` 陷阱）；`verification/diligentfx_ibl.md`；`decisions.md` **D89**；契约 `reference/shader_contract.md` §2.1/§6.2。

**详见**：`decisions.md` **D86**；名字真源 `src/backend/shader_contract.h`；契约文档 `reference/shader_contract.md` §2.1 / §13。

### v5 G3 续（2026-09-15）：对拍门禁加「视角」这一维（`--views`）

**日期**：2026-09-15 ｜ **影响**：仅验证设施（`tools/scene_diff`），**不改渲染**。四端对拍的判据从"单张正面"扩成"绕焦点 N 个方位"。

**动机（实测代价，不是假想需求）**：单张正面视图会让**只在特定角度看得到**的缺陷**假绿**。本轮实证 —— GL 不剔除背面（`troubleshooting/gl_backend.md` §8.10 的既有能力边界），薄壳几何（**人物头发**）被多画出的背面法线朝外 ⇒ **发黑**；**正脸看不到、侧面一眼可见**，而当时门禁全绿。

**变更**
- `--views N`（**默认 6**）：绕焦点水平环绕 N 个方位，每个方位各跑一轮"四端渲染 + 全部对拍"；任一视角失败即整例失败。**视角 0 == 历史单视角**（eye 方向逐位不变）⇒ 旧落盘证据仍可与 `_v0` 图比对。仅对环绕相机场景生效；固定相机场景自动退化为单视角。
- 循环嵌套 = **后端在外、视角在内**，引擎逐个建/用/销毁。**两条实测硬约束夹出的唯一解**（详见 §8.14）：① 同进程内反复创建 **Vulkan device 会失败** ⇒ 引擎只能建一次；② **4 引擎同时常驻会出问题**（D3D12 在 v4/v5 吐崩坏帧，**只启 2 后端时完全正常**）⇒ 同时只能活一个。

**验收（2026-09-15）**
- `--scene toycar --views 6` 四端 **PASSED**（`vk↔gl over(8)`：0.2609 / 0.2245 / 0.2501 / 0.2139 / 0.2088 / 0.2509%，均 < 2%）。
- **全量门禁 32/33**：唯一红是 `gpu_t1mr`（GL 侧 T1 多轮偏移 —— 本步新增维度**暴露**的既有隐患，已定位收窄 → §8.15 + `backlog.md`）。
- ✅ **判据有效性的自证**：本步改结构时漏了"基线视图相机同步摆位"，门禁**当场**把 `gpu_t1` / `gpu_t1_mt` / `gpu_t1mr` 三例判红（`exact` 档拿了两个机位互比）⇒ 这一维确实在起作用，不是装样子。

**边界**：只扫**水平环**（俯仰固定），**不含顶/底视角**（记 `backlog.md`）。

**详见**：`troubleshooting/gl_backend.md` **§8.14**（引擎生命周期唯一解 + 基线相机同步坑）/ **§8.15**（`t1mr` 收窄）；`backlog.md` 2026-09-15 段。

---

## [v5 G3 修复] 门禁红 `gpu_t1mr` 收口：GL 单贴图集缓存 + 主视图单帧 / Gate Red Fix

**日期**：2026-09-15 ｜ **影响**：修掉本轮新增的多视角维度**暴露**的既有隐患（唯一红），门禁 **32/33 → 33/33**。

**根因（与事故报告里列的"两处读点"都无关）**：GL 的 `TextureBank` 是**单贴图集**缓存 —— 切到另一贴图集时
**第 1 帧采白层**、第 2 帧才重建（既定行为，用"宁可白一帧也不闪错贴图"换正确性）；而 replica 模式
（`t1` / `t1mr`）下**同一个引擎要渲染两个贴图集不同的视图**（主视图 T1 材质 / 基线视图内置材质，两套贴图
各自独立加载）。主视图此前只渲 **1 帧**（`--repeat` 默认 1；基线早已固定 `max(2, repeat)`）⇒ 视角 0 靠
"引擎首帧恰好重建了主视图的贴图集"而正确，**视角 1 起**引擎上一次渲染的是基线视图 ⇒ 主视图那唯一 1 帧
就是**白层帧**。**为什么只有 `t1mr`**：需同时满足「真贴图」＋「replica 双视图」＋「同一引擎内交替」。

**变更**：`tools/scene_diff/main.cpp` —— replica 模式下主视图帧数取 `max(2, opts.repeat)`（与基线同机制、
同理由）。非 replica 场景只有**一个**视图、首帧即正确 ⇒ **帧数不变（零扰动）**。

**验收（A/B 双向）**
- **修前**：GL 主视图 mean rgb `(178.92,193.82,215.82)`（明显偏白）／`replica` 与 `vk vs gl` 同为 `8.1165%`、max=255。
- **修后**：mean rgb `(172.71,186.70,208.52)`（与视角 0 的 `(172.59,186.53,208.39)` 只差机位）；六视角
  `replica max=0` ×6、`vk vs gl` `0.2609/0.2245/0.2501/0.2139/0.2088/0.2509%`（限 2%）。
- **零扰动反证**：**视角 0 的 PNG 哈希与修前逐位相同**（`6A63E2C6…`）⇒ "视角 0 == 历史单视角"这条硬约束未被破坏；全量门禁 **33/33**。

**能力边界（登记，供消费方参考）**：**GL 端一次贴图集切换需 ≥2 帧才稳定**（第 1 帧为白层）。

**详见**：`docs/troubleshooting/gl_backend.md` **§8.15**（含 4 条已排除路线 + 两处原"读点"的核验结果）；
`docs/decisions/backlog.md` 2026-09-15 段 B。

---

## [v5 G3] 对拍判据补「成片度」维度 / Blob-ness Criterion

**日期**：2026-09-15 ｜ **影响**：补上"局部剧烈缺陷被面积稀释 → 假绿"这条通道（`backlog.md` 段 C）。

**动机（实测）**：跨实现档只按「超限像素**占比**」（2%）判定 ⇒ GL 不剔除背面导致的人物头发发黑
只占 **0.19~0.50%**（**判 PASS**），肉眼却一眼可见。

**⚠️ 原提议的判据被实测证伪**：「幅度分层」（单像素差 > 64 的占比 ≈ 0）——头发案例 `max` 只有
**44~67**（`big(>64)` 恒为 0），而**干净**用例 t1mr 的 `max` 反而高达 **167~194** ⇒ 幅度维度上
"缺陷"与"正常"**完全重叠**，该判据会**既放过缺陷、又错杀干净用例**。

**变更**：`tools/scene_diff/main.cpp` —— 每条对拍在「占比」之外**再加一条成片度**：
超限像素的**最大连通块**占全图比例 ≤ `--max-blob`（默认 **0.10%**）；FAIL 时**打印是哪条判据不达标**。
`big(>64)` 保留为**记录**（写进日志供复核，不参与判定）。

**校准（1280×720，同一次运行内互比）**：干净用例 t1mr **365~613 px（0.040~0.067%）**、bit-exact 用例
**0 px**、现代三端档 ≤ **45 px**（散斑）；头发案例 **1417~4341 px（0.154~0.471%）**。门限取两档之间
（各留 ~1.5× 余量）。

**验收（A/B 双向，同一二进制）**：female02 + tokyo.hdr 六视角 —— 加判据前 `vk vs gl` **六视角全 PASS**；
加判据后**六视角全 FAIL** 且逐条报 `FAIL 判据 = 成片度超限（局部剧烈差异，肉眼可见）`。
**旁证**：t1mr 那 365~613 px 的成片差异正是**已知的「GL 端贴图无 mip」**边界 ⇒ 修掉 mip 后余量会拉大。

**边界**：判据只能说"有一块肉眼可见的差异"，**不能定位成因**（仍需看落盘的 `_vN` 图）；门限在
1280×720 上校准（判据用**占比**而非绝对像素数，故同一内容缺陷在其它分辨率下同档）。

**详见**：`docs/verification/backends_diff.md`「多视角扫描与成片度判据」节（含完整校准表 +
多视角回归数据）；`docs/decisions/backlog.md` 2026-09-15 段 C。

---

## [v5 G3] 对拍加「视角三档」（简单 / 严格 / 定向）/ View-Mode Tiers

**日期**：2026-09-15 ｜ **影响**：仅验证设施（`tools/scene_diff`），**不改渲染**。日常迭代要快、排障要能定向。

**动机**：多视角扫描把每次运行从 1 个方位变成 6 个（全量门禁 ~3.7 min），而排查主要靠**人眼**——
"全开"对日常迭代是浪费，"只正面"对门禁又不足（正是当初漏掉头发缺陷的原因）。

**变更**（保留 `--views N`，新增 `--view-list i,j`）：
- **简单（新默认）**：`--views 1` —— 只比「正面」（= 场景自带机位 = 历史单视角）。
- **严格（门禁）**：`--views 6` —— 整圈 6 个方位，每方位各跑一轮完整四端对拍。
- **定向复查**：`--views 6 --view-list 3` —— 只比指定方位；日志打印「方位编号(偏航角)」，落盘图名
  `_vN` 用**真实方位编号**（不随本次筛了几个方位而漂移）⇒ 与人眼观察的角度一一对应。
- `tools/CMakeLists.txt`：`gpu_case` 宏**内部写死 `--views 6`** ⇒ **门禁强度不随默认值变化而降低**。

**验收**：全量 **33/33**（门禁仍为严格模式）；`--views 1`（默认）与 `--views 6 --view-list 3` 各跑一例
均 PASS 且只渲 1 个方位；模式日志正确（`单视角（简单模式：只比正面）` /
`多视角扫描（严格）：环 6 个方位，本次对拍 1 个 = [3(180°)]`）。

**边界**：只能筛**环内方位**（不含任意角度 / 俯仰）；`--views 1` 与 `--views 6 --view-list 0` 的机位
**逐位相同** ⇒ 历史单视角图仍可直接比对。

**详见**：`docs/verification/backends_diff.md`「多视角扫描」节；`tools/scene_diff/main.cpp` 文件头。

---

## [v5 G3] GL 端面剔除补齐（着色器层）/ GL Face Culling via Shader Variant

**日期**：2026-09-15 ｜ **影响**：补上 §8.10 记录的能力缺口（DG 的 GL 后端**不应用** PSO 的 `CullMode`）。
**并同时实测推翻了 `backlog.md` 段 A 的症状归因**（见下）。

**变更**：新增 GL **单面变体 PS** —— `record_ps_gl_cull.hlsl` + T1 包装 `pls_ps_gl_cull.hlsl`：入口多收
`in bool is_front_face : SV_IsFrontFace`、首行 `if (!is_front_face) { discard; }`。变体选择**复用已有的**
`double_sided` PSO 维度（`pso_[0]` 单面 / `pso_[1]` 双面；T1 侧由加载器新增的 `cull_backface` 参数选
包装源）⇒ **零新增数据通道/缓存键**，T1 用户源**逐字不变**（"同一份用户源四端通用"不降级）。

**可行性（此前未验的关键点）**：`SV_IsFrontFace` 在 DG GL 路径上**可用** —— 静态（转换器把
`sv_isfrontface` 映射到 `gl_FrontFacing`）+ **实测正对照**（把变体改成"丢**正面**"⇒ 画面剧烈改变，
`over=4.9145% / maxblob=45292`）。

**⚠️ 反证推翻了段 A 的归因**：正确逻辑（丢背面）下 **female02 画面与改动前逐位相同**
（`over=0.1940%` / `maxblob=1417` 一字未变）⇒ 它多画出的背面**本来就全被正面遮挡**（封闭体），
**没有可见的背面问题**；"GL 头发发黑"应改挂到**「GL 端贴图无 mip」**（2026-09-14 条）下继续查。
**教训**：封闭体上"画面没变"**不能**用来验收剔除类改动（既可能对也可能错）——需开放面片做正对照。

**验收（零扰动）**：全量 **33/33**；`gpu_t1mr` 六视角 `maxblob` 与改动前**逐位相同**
（`613/433/365/428/390/602`）；现有场景全是封闭体 ⇒ 剔除前后画面一致（**预期**，非"没生效"）。

**边界**：GL 仍**无法**用管线状态剔除（后端限制不变），本变体是**着色器层**替代；未加开放面片用例
（⇒ 该能力在现有场景上**无法被机器证明**，记 `backlog.md` 2026-09-15 段 A 的"遗留"）。

**详见**：`docs/troubleshooting/gl_backend.md` **§8.10 补充**；`docs/decisions/backlog.md` 2026-09-15 段 A。

---

## [v5 G3] 窗口显示判据 + 离屏读回判据（白闪收口）/ Window-Show & Readback Criteria

**日期**：2026-09-15 ｜ **影响**：修掉"白屏一闪"的**代码级成因**；并对 `model_viewer --quad` 的
"GL 启动慢"做了**量化否证**。

**量化（逐端墙钟，同场景同资产，单引擎离屏）**：

| 资产 | vk | d3d12 | d3d11 | gl |
|---|---|---|---|---|
| ToyCar（小贴图） | 2013 ms | 1308 ms | 1086 ms | **1121 ms** |
| female02 + tokyo.hdr（大贴图 + IBL） | 2361 ms | 1835 ms | 1483 ms | **1603 ms** |

⇒ **GL 两次都第二快**（VK 最慢）。"GL 启动慢"实为 **quad 的顺序效应**：4 引擎顺序建、各自首帧含一次
IBL 烘焙，窗口按 D3D11→D3D12→**OpenGL**→Vulkan 逐个显示，GL 排第 3。

**变更**
- `Window` 的显示判据由「**调用过一次 `render_frame`**」改为「**这一帧真的画了内容**」：新增返回值
  `RecordTraversal::record` / `RenderEngine::render_frame` → `bool`（空 view / 拿不到渲染目标 /
  未初始化 ⇒ false）。此前无条件显示 ⇒ 若那一帧**提前退出**，显示出来就是一块**没画过内容的窗口**。
  ⚠️ **`Present` 仍照常、不跳过**（跳过会动交换链状态机；2026-09 的 GL 修复正是删掉了那条路）。
- `render_to_image` 原先忽略同一返回值 ⇒ 未画内容的帧会**读回未初始化的离屏纹理**并当结果交给对拍
  （**假 PASS / 假 FAIL** 的静默错误）；现改为打错 + 返回空图。

**验收**：全量 **33/33**；构建**零警告**（`[[nodiscard]]` 不再被忽略）。

**边界（未定）**：只覆盖"显示空白窗口"这一类成因。若实际是"**已显示的窗口**在别的引擎预热期发白/卡白"
（单线程阻塞 + 重绘），属另一类、修法不同 → `backlog.md` 2026-09-15 段 E（含待确认问题 + 两条遗留项）。

**详见**：`docs/decisions/backlog.md` 2026-09-15 段 E。

---

## [v5 G3] GL 端 texture array 补 mip 链 / Mip Chains for GL Texture Arrays

**日期**：2026-09-15 ｜ **影响**：修掉 `backlog.md` 2026-09-14「GL 端贴图无 mip 链」—— 那是 **GL 画面本身**
的噪点/闪烁（不只是对拍判据问题）。

**变更**：`TextureBank::rebuild_bank` 为每个 slice 生成**完整 mip 链**（`MipLevels` = 全级数、逐级上传）。
过滤算法抽成 **`src/backend/mipmap_util.h`**（box filter + 链构建），**与现代化端共用同一份** —— 否则只是把
"无 mip 的差异"换成"两套 mip 算法不一致"的新差异（同 `pls_ibl.hlsli` 的先例）。上传顺序遵 DG 约定
（**slice 主序、mip 次序**，子资源下标 = `slice * MipLevels + mip`）。另加一条**运行确认日志**（重建罕见
⇒ 非每帧），打印 **array 尺寸 / 层数 / mip 数 / 各源图尺寸** —— 把"源图 vs array 尺寸"这类**静默**偏差变成可核。

**验收（实测，1280×720）**

| 用例 | 补 mip 前 | 补 mip 后 |
|---|---|---|
| `t1mr`（ToyCar 贴图；array 1024²×3 层 ×11 mips） | `over=0.2609%`、`maxblob=613`、`max=180` | **`over=0.0000%`、`maxblob=0`、`max=8`** |
| `materials` / `grid`（无贴图） | 0.0000% | 0.0000%（**零扰动**） |

全量门禁 **33/33**。⚠️ 原定验收资产 DamagedHelmet **未入库**（当时用外部路径跑的）⇒ 改用入库资产验证。

**⚠️ 同时否证了一个隐含假设**：**female02 的成片差异不是 mip 造成的** —— 补 mip 后 `mean` 减半、
`over` 降 10~15%，但 **`maxblob` 几乎不变**（1302→1226、3071→3868 …）。真候选是 **array 的"尺寸统一"**
（15 张源图 **7×256² + 8×512²** 统一到 512² ⇒ 7 张被**放大**；差异集中在**脸部**）。修法选项（边界登记 /
多 array 路线，后者属**架构红线级**、须授权）→ `backlog.md` 2026-09-14 条。

**详见**：`docs/decisions/backlog.md` 2026-09-14 条；数据表 `docs/verification/backends_diff.md`。

---

## [v5 G3] GL 材质阵列采样器丢失「寻址模式」/ Material Sampler Address Mode on GL

**日期**：2026-09-15 ｜ **影响**：修掉 **GL 端 Repeat 材质被 CLAMP 采样**的静默错渲 —— 它是 `backlog.md`
段 A「人物头发大片发黑」的**真根因**；门禁补一条**平铺 UV** 用例，堵住让该缺陷长期隐身的结构性盲区。

**根因**：数据桥**只要材质有 base color 贴图就挂默认 `pls::Sampler`**（`assimp_reader_writer.cpp`），
而 `pls::Sampler` 默认寻址 = **Repeat**（`state/sampler.h`）。现代端按 draw 绑材质采样器，**GL 的 combined
模式只能把采样器烤进 PSO** ⇒ 早先写死 **CLAMP**。UV 超出 [0,1] 的材质（female02 头发 **UV 达 110**，
平铺贴图）在 GL 端被采成"边沿那一个纹素"⇒ **整片头发平色发黑**，现代三端正常。

**为什么门禁一直全绿（结构性盲区）**：门禁用例（ToyCar/materials/T1）的 UV 全在 [0,1] 内 ——
**那里 CLAMP ≡ REPEAT 恒等**，该不一致在门禁里**不可见**。

**变更**：GL 的 PSO 变体维度由「剔除」扩为 **「剔除 × 阵列寻址」**（2×3 = 6 份内置 PSO；采样器表按模式各
一套，**IBL 三张恒 clamp**）；T1 PSO 缓存键同步加该维度；材质属性取值集中到
`material_util.h::address_mode()`（与现代端同源）；**SRB 必须逐变体建** —— immutable sampler 描述属于 DG
**资源签名**，跨变体复用会触发 `DvpVerifySRBCompatibility` 断言（实测）。

**验收（实测，1280×720）**：female02 `vk vs gl` 六视角 **`over(8)` 全 0.0000%**、`maxblob` 1222~3884 → **0**
（`max` 4/3/218/2/1/2）；`gpu_rg_*`（8 条跨端比对）+ `gpu_dgarrays_gl` + `gpu_ibl_gl` + `gpu_t1_params_*`
**12/12 Passed**（UV ∈ [0,1] 的用例零扰动 ⇒ 没误伤）；新增 `gpu_uv_tiled`。

**同轮否证的三条假设**：① mip 链（`maxblob` 几乎不动）；② array 尺寸统一（上限压到 256² 后 `max`
**逐位相同**）；③ 顶点缓存键 / 剔除（键不含 slice 但重建即全清，链路完好）。

**详见**：`docs/troubleshooting/gl_backend.md` **§8.16**；`docs/decisions/backlog.md` 2026-09-15 段 A。

---

## [v5 G3] 成片度判据补**已知答案正例** / Known-Answer Positive for the Blob Criterion

**日期**：2026-09-15 ｜ **影响**：仅验证设施（`tools/scene_diff` + 门禁），**不改渲染**。

**动机（修完 bug 之后才暴露的问题）**：成片度判据（`maxblob ≤ 0.10%`）的**唯一正例**是 female02 那块头发
blob（`maxblob` 1417~4341）—— 而它同日被证明是**上一节那个采样器真 bug 的产物**。修掉之后，判据**只剩
回归保护、没有正例**：若它哪天退化成恒真（或门限被误放大），**门禁不会有任何反应**。

**变更**：`scene_diff` 新增 `--inject-blob BACKEND:WxH` —— 在 **PNG 落盘之后、对拍之前**，把指定后端读回图
**中央**一块 WxH 的 RGB 各 **+128（模 256）**：每通道恰差 128（>`k_big_amplitude`）且**与画面内容无关**
⇒ 任何场景下都必然进超限集。注入排在落盘之后 ⇒ `_vN.png` 仍是后端真实渲染，注入只进判据。

**门禁用例**：`gpu_blob_criterion`（`--scene toycar --inject-blob gl:48x48`）**必须失败**，用
**`WILL_FAIL TRUE`** 把"失败"变成断言（同 `gpu_t1_params_identity` 的元断言思路）。

**为什么是 48×48（本用例的判别力所在）**：`2304 px = 0.2500%` 全图 ⇒ `over(8) = 0.2500% ≪ 2%`
（**占比判据通过**）、`maxblob = 0.2500% > 0.1%`（**成片度判据不过**）⇒ 失败**只可能**由成片度判据触发。
尺寸若取大到 `over` 也超限，用例就退化成"哪条判据报警都算过"，**证明不了该判据本身还活着**。

**A/B 反向对照（同一次运行）**：`vk vs d3d12` / `vk vs d3d11` 仍 **PASS** ⇒ 失败确实由注入引起；
无注入的同场景（`gpu_rg_toycar_t0/t4`）**全绿** ⇒ 特异性依赖成立（那两条若红须先修）。

**验收**：`gpu_blob_criterion` + `gpu_rg_toycar_t0/t4` + `gpu_uv_tiled` **4/4 Passed**；工具日志逐条打印
`FAIL 判据 = 成片度超限（局部剧烈差异，肉眼可见）`。

**详见**：`docs/verification/backends_diff.md`「多视角扫描与成片度判据」**§3**（新增节）。

---

## [v5 G2] `ComputeBounds` 落地（glTF 2.1 `boundingVolume` 的标准落点）

**日期**：2026-09-16 ｜ **影响**：LOD / 延迟加载 / 可见性剔除三者的**公共前置**（2.1 把它标准化为节点级 `boundingVolume`），也是 glTF 写出器的必需件。

**变更**
- 新增 `include/pls/nodes/compute_bounds.h` + `src/nodes/compute_bounds.cpp`：`ComputeBounds : ConstVisitor`，遍历场景图算出**世界空间**包围盒（`dbox bounds`）。落 **nodes 域** —— VSG 在 `utils` 域，而 PLS 无 utils 域（既定口径），同 `create_box` 的先例。
- **与渲染路径逐位同源**（包围盒可用的前提）：`world = parent_world * mt.matrix`、`p_world = world * p` —— 与 `backend/scene_collect.h` 的 `collect_draw_children`、`backend/geometry_cache.cpp` 的顶点烘焙**同一算法**；顶点按 `value_size()` 步长取 12 字节，与打包顶点**同一写法**。
- **有 `indices` 时只计被索引到的顶点**（= `DrawIndexed` 画出的集合，孤立顶点不得撑大盒）；索引宽度按 16/32 位判定，越界索引跳过（守 UB）。
- **坐标系语义（消费方必读）**：`visit<ComputeBounds>(N)` 已含 N 自身矩阵 ⇒ 结果是 **N 的子树在 N 的父系**；故"父包住后代"的精确形式是 `M_N * visit(C).bounds ⊆ visit(N).bounds`（经子矩阵抬升后成立）。
- 裁剪（等消费者出现再补）：`useNodeBounds` / `add(const dbox&)` / `add(const dsphere&)` / 实例化路径 / `Transform` / `Text` —— PLS 尚无 LOD / CullGroup / PagedLOD 等节点。

**验收**：`tests/nodes/compute_bounds_test.cpp`（6 用例 / **36 断言**）全绿；CTest 新增 **`pls_nodes`** 组；非 GPU 全量 **5/5**（含 `doc_changelog_length`）。

**详见**：`docs/audit/nodes/nodes_mapping.md`（PLS 扩展表）；`docs/planning/target_format_mapping.md` §11.6 / §15（落地顺序第 3 项）/ §16.7 **TF14**。

---

## [v5 G2 前置] 删除休眠件 `MipmapLayout` / Remove Dormant MipmapLayout

**日期**：2026-09-18 ｜ **影响**：清掉"**能力在、用户零**"的半搬件 —— 它是 `decisions.md` **D92**（元数据值域收窄为只 `Value`）的**第一步**，与 `Auxiliary` 拆分（`planning/auxiliary_split.md`）正交。

**变更**
- **删除全链路**：`core/mipmap_layout.h` / `.cpp`（类型 + 序列化）、`ObjectFactory` 的 `add<MipmapLayout>()`、`tests/core/mipmap_layout_test.cpp` + `rtti_test.cpp` 的相关断言；`Data` 的 `set_mipmap_layout` / `get_mipmap_layout` 以及 `compute_value_count_including_mipmaps` / `pixel_extents` 里的 layout 分支；`Array` / `Array2D` / `Array3D` 的构造函数与 `assign` 的 `MipmapLayout*` 尾参（**皆为默认参数 ⇒ 调用方零影响**）。
- **删除依据 = 零消费者**（**不是**"能力不需要"）：`MipmapLayout::create` 全仓**仅出现在 `tests/`**（生产代码无人能造出 layout）⇒ `data.cpp` 两个 `if (get_mipmap_layout())` 分支**永不执行**；且 `Object::read/write` 为空 ⇒ 即便挂了也不落盘（**潜在缺陷**，随删除一并消失）。
- **登记为"与 VSG 的有意偏离"**：VSG 有该类且真在用（`TransferTask` 读它算各级 mip / 压缩块偏移）⇒ 已记入 `audit/core/core_different.md` §3.2 末条与 `reference/vsg_migration/01_core_mapping.md`；**重引入触发条件** = 采用"预生成 mip 的压缩纹理资产"（KTX2 / DDS）时按届时需求重建。

**验收**：`ctest -LE gpu` **5/5 全绿**（`doc_changelog_length` + `pls_all` / `pls_core` / `pls_io` / `pls_nodes`）；构建零错误（`mipmap_layout.cpp` 已不在编译列表）。

**详见**：`decisions.md` **D92**；`planning/auxiliary_split.md` §4.2（"零作用"三条证据）/ §4.3（定档与触发条件）。

---

## [v5 G2 前置] `Auxiliary` 拆分 M1：新增 `Metadata` 容器类型 / Add Metadata Container

**日期**：2026-09-18 ｜ **影响**：`decisions.md` **D92** 的第 2 步。M1 = **只加不改** —— 新类型与成员就位，`Object` 的旧转发（`set_object` 等）**仍走 `Auxiliary`** ⇒ **零行为变化**。

**变更**
- 新增 `include/pls/core/metadata.h` + `src/core/metadata.cpp`：`Metadata : Inherit<Object, Metadata>` —— 元数据容器（`map<string, ref_ptr<Object>>` + **自带锁**）。头注释写死两条硬约束：① **持有方式**（宿主独占 ⇒ 裸指针 + **复用 `Object` 自带计数**）；与 `Auxiliary` 的**手写计数相反**，因为后者必须**活得比宿主久**；② **锁的语义边界**（只保证"已持强引用"下容器完整，**不是生命周期锁**）。
- `Object` 新增 `Metadata* metadata_{nullptr}`（**+8B/对象**）、`get_or_create_metadata()`（**惰性**：不写元数据不分配）、`metadata()` 及其 const 版；`~Object()` 释放宿主那份引用。
- **API 重命名（同日，纯重命名、零行为变化，9 处调用点）**：`Object::or_create_auxiliary()` → **`get_or_create_auxiliary()`**、`or_create_metadata()` → **`get_or_create_metadata()`**。**依据**：原"去 `get_` 前缀"整改对 `getOrCreate` 类**不适用**（去掉 `get` 后动词也没了、只剩连词 ⇒ `or_create_auxiliary` 读作句子碎片；而 `getAuxiliary`→`auxiliary` 去掉后还剩名词 ⇒ 成立）⇒ 与 VSG 原版 `getOrCreateAuxiliary` 同名。`reference/vsg_migration/01_core_mapping.md` 命名整改条已**追加更正**（原文留痕）。
- `Metadata` 是**新增可遍历类型** ⇒ 按 `visitor.h:65-67` 的明文约定同步注册 `apply(Metadata&)` / `apply(const Metadata&)`（`visitor.h` / `const_visitor.h` / `visitor.cpp` 降级转调）—— 否则该类型无法被派发。
- ⚠️ `Metadata::compare` **不调用** `Object::compare`：M2 起后者会回调 `metadata_->compare`，互相调用将**无限递归** ⇒ 改为自行做类型定序，该约束已写进注释。

**验收**：`ctest -LE gpu` **5/5**；新增 `tests/core/metadata_test.cpp`（5 用例：惰性分配 / **"旧转发仍走 Auxiliary"**（M1 零变化的关键断言）/ 容器行为 / 三态比较 / accept 精确派发），`[metadata]` 过滤 **45 断言 / 6 用例**全绿。

**顺带发现（未修，已入待办）**：`Object::object<T>(key)` / `ref_object<T>(key)` 的**模板形式在 MSVC 下不可用**（重载集里 `<` 被当比较运算符 ⇒ C3867 / C2275）；全仓**零调用点**故从未暴露 ⇒ 记入 `audit/core/core_todo_list.md` 第 10 项（附等价写法 `object(key)->cast<T>()`）。

**详见**：`planning/auxiliary_split.md`（A1/A2 已定 + M1~M5 计划）。

---

## [v5 G2 前置] `Auxiliary` 拆分 M2：元数据转发切换到 `Metadata` / Switch Metadata Forwarding

**日期**：2026-09-18 ｜ **影响**：`decisions.md` **D92** 的第 3 步。**真行为变更**：`Object` 的元数据不再挂在 `Auxiliary` 上 —— 两职责正式解耦。

**变更**
- **转发切换**（`src/core/object.cpp`）：`set_object` / `object` / `ref_object` / `remove_object` / `compare` / 拷贝构造 / 拷贝赋值 全部改走 `metadata_`；`compare` 改比 `Metadata`（`Auxiliary::compare` 随之失去唯一调用方，M3 一并删）。
- **整表接口**：新增 `Metadata::snapshot()`（**持锁**取全表副本）与 `assign()`（**持锁**整表替换）⇒ 取代拆分前"直接读 `auxiliary_->user_objects_`（**绕过锁**）"的做法。同时**删掉"宿主独有"守卫** —— 那是为 `Auxiliary` 的 `connected_object` 断链态准备的，`Metadata` 恒为宿主独占、无该状态。
- **连带改动（不做就是 bug）**：`Data::_clear()` 由 `auxiliary()->clear()` 改为 `metadata()->clear()` —— 元数据端点已迁走，不跟着迁会导致"数据清空后元数据**残留**"。
- **`Options` 解耦**（`src/io/options.cpp`）：构造由 `get_or_create_auxiliary()` 改为 `get_or_create_metadata()` ⇒ 现在 `metadata() != nullptr` 且 `auxiliary() == nullptr`（库内**唯一**预建容器的类型，其余保持惰性）。
- **旧限制消除**：`Options` / `Data` 注释里"PLS 的 Auxiliary 无整表拷贝接口 ⇒ 不复制元数据"**不再成立** ⇒ `Options` 拷贝构造现在**整表复制**元数据（经基类 `Object(rhs, copyop)`）；`Data::_copy` 仍不复制，但改为**语义选择**而非接口限制。

**验收**：`ctest -LE gpu` **5/5**（含 `value_test` / `copy_op_test` / `data_test` / `objects_*` / `observer_ptr_test` —— "旧行为保持"的证据）；`[metadata]` **77 断言 / 10 用例**（M1 时 45 / 6）。新增 `tests/io/options_test.cpp`（io 域第 2 个测试文件），并在 `metadata_test.cpp` 补 3 个用例：**转发已切换**（`metadata() != nullptr && auxiliary() == nullptr`，即 M1 那条断言的**翻转**）、**整表接口**（snapshot 是副本 / assign 是替换）、**宿主克隆**（元数据整表复制且**容器不共享**）。

**本步修掉一个覆盖盲区**：`copy_op_test` 里的克隆对象**全无元数据** ⇒ 拆分前那条拷贝路径**从未被测过**；M2 新增的克隆用例是它第一次被执行。

**详见**：`planning/auxiliary_split.md` §6（M3 = `Auxiliary` 瘦身：元数据方法转死代码待删）。

---

## [v5 G2 前置] `Auxiliary` 拆分 M3：瘦身为 `ObserverHook` / Rename to ObserverHook

**日期**：2026-09-18 ｜ **影响**：`decisions.md` **D92** 的第 4 步 —— 拆分**收口**：两个类型各自只干一件事，名字也分开。

**变更**
- **删元数据职责**：`Auxiliary` 移除 `user_objects_` 与 `set_object` / `object` / `ref_object` / `remove_object` / `clear` / `compare`（M2 后它们已是**死代码**；`Auxiliary::compare` 的唯一调用方 M2 已改用 `Metadata::compare`）。
- **改名 `Auxiliary` → `ObserverHook`**（D92 / 设计稿 §2 明文）：文件 `core/auxiliary.h`/`.cpp` → `core/observer_hook.h`/`.cpp`（**旧文件删除**）；符号 `Object::auxiliary()` → `observer_hook()`、`get_or_create_auxiliary()` → `get_or_create_observer_hook()`、`set_auxiliary()` → `set_observer_hook()`、成员 `auxiliary_` → `observer_hook_`；`observer_ptr` 内部成员同步。
- **⚠️ 与 VSG 的同构关系到此终结**：VSG 的 `vsg::Auxiliary` 是**一个**类型兼任两职（`userObjects` 容器 + 断链钩子，且被 `Object::read/write` 序列化）；PLS 侧是 **`Metadata`（容器）+ `ObserverHook`（钩子）两个**类型。已登记 `core_different.md` 族 2 与 `01_core_mapping.md`。
- **逐行未动**：`_attempt_delete` ↔ `signal_connected_object_to_be_deleted` 的**竞态协商逻辑**（设计稿 §6 明令 M1~M5 全程不得触碰）。

**验收**：`ctest -LE gpu` **5/5**；`[observer_ptr],[metadata]` **98 断言 / 12 用例**；`observer_ptr_test`（断链语义）全绿。

**⚠️ 顺带更正一处失实的验收措辞**：设计稿 §6 把 M3 验收写作"`observer_ptr_test` 绿（**含竞态用例**）"—— **该竞态用例并不存在**：全仓测试 `thread|竞态|race|atomic` **零命中**，`observer_ptr_test` 只有 2 个**顺序**用例，`core_test.md` 亦自记"锁并发竞态 ⬜ 待多线程环境"。**连带影响**：`decisions.md` **D91** 的论据 ③ 引用"`observer_ptr_test` 的（竞态）用例"作对照 —— 该**引用不成立**（删除协商**能力**确实存在且是真障碍，但**没有测试**在守它）。两处均已追加更正、**原文不动**。

**详见**：`planning/auxiliary_split.md` §6（M4 = 值域收窄 + `kind` 标签 + `External` 正式字段；M5 = 公开面收口 + 文档回写）。

---

## [v5 G2 前置] `Auxiliary` 拆分 M3.5：`Metadata` 锁纪律修复 / Lock-Discipline Fixes

**日期**：2026-09-18 ｜ **性质**：**纯内部实现修复**（无 API 变化、单线程逐位等价）。**起因**：M3 后复核"`user_objects_` 全程锁"这条优化（`core_different.md` 族 2）—— 查出**锁装对了、边界没盖住**的两处漏洞。

**H1 · `ref_object` 的 `+1` 在锁外（真 UAF 窗口）**
- 旧写法 `return ref_ptr<Object>{object(key)};`：`object()` 在**锁内**取裸指针 → **出锁** → 构造 `ref_ptr` 时才 `ref()`。该窗口内另一线程 `remove_object` / 覆写 ⇒ 在**已释放对象**上自增引用计数。
- **修**：查找与 `+1` 放进**同一临界区**（`ref_ptr{itr->second}` 在锁内构造），两版（含 const）同修。
- **来源**：从 `Auxiliary::ref_object` **原样继承**（一字不差）—— 但 M2 把它搬进了"自称线程安全"的类型 ⇒ 性质变了。

**H2 · 四条"删值"路径在锁内析构值对象**
- `set_object`（覆写）/ `remove_object` / `clear` / `assign` 都在**持锁期间**析构旧 `ref_ptr` ⇒ 可能归零删除 ⇒ **持锁跑任意析构函数**（可能回调本容器 ⇒ 自死锁；也可能去拿别的锁 ⇒ 锁顺序不可枚举）。
- **修**：四条路径统一为「**锁内摘出旧值 → 出锁后再析构**」。
- **⚠️ 反证（实测，非推理）**：把 `remove_object` 改回旧的"锁内 `objects_.erase(key)`"后，本文件的删值回调用例让进程**异常终止**（只输出 Catch2 头、无结果无摘要）—— 值的析构发生在 `erase` **进行中**，而析构回调 `set_object` **改写同一张 map** ⇒ 结构破坏（UB），**比"自死锁"更糟**（自死锁至少不破坏内存）。该结论已写进 `metadata.cpp` 注释留痕。

**新增测试**（`tests/core/metadata_test.cpp`，+2 用例 / +14 断言）
1. **删值路径不在持锁期间跑析构**：探针值（`Value<int>` 派生）**析构时回调本容器** ⇒ 旧实现下**跑不完**，新实现下四条路径全过（**确定性，不需要多线程**）。
2. **并发**：写者反复覆写/删除 + 读者只经 `ref_object` 取强引用（2000 轮）⇒ 旧实现下 UAF 可崩，新实现下终态自洽。⚠️ 属**概率性**用例：价值是"**有真 bug 时可能失败**"，而非"能稳定复现"。

**验收**：`ctest -LE gpu` **5/5**；`[metadata]` **91 断言 / 12 用例**（M3 时 77/10），**连跑 5 次稳定**。

**顺带更正两处结论**：① `planning/auxiliary_split.md` §3.1 原写"拆分后**不存在'同时持两把锁'的路径**"—— M2 的 `Metadata::compare` 正是（用 `std::scoped_lock` 防死锁算法 ⇒ **安全**，但结论句已不准确）；② `core_test.md` 的"族 2 锁并发竞态 ⬜ 待多线程环境"改为**已部分覆盖**（容器锁这一面已补；**断链协商的竞态分支仍无测试**，两者是两件事）。

---

## [v5 G2 前置] `Auxiliary` 拆分 M4：值域收窄 + `kind` 标签 + extras round-trip / Value-Domain Narrowing

**日期**：2026-09-18 ｜ **影响**：`decisions.md` **D92** 的第 5 步（**A2 落地点**）。**目标**：元数据**可无损 JSON 化** = glTF `extras` 的前置。

**变更**
- **值域收窄（A2）**：`Metadata` 只接受 **`Value<T>` 家族** —— 判据 = 「`Data` 派生」**且**「`Data::value_kind() != nullptr`」同时成立（后者排除 `Array*`，前者排除任意 `Object`）。域外一律**拒绝**（`set_object` 返 false / `assign` 剔除 / `read` 丢弃），且**被拒时不创建容器**（不破"惰性分配"）。存储类型收窄为 `ref_ptr<Data>`。
- **`kind` 标签（A5 / 提案 1 约束①③）**：`Data::value_kind()` 默认 `nullptr`；`Value<T>` 覆写为 **EXT_structural_metadata 风格**的 `type/componentType`（`SCALAR/INT32`、`VEC3/FLOAT32`、`STRING`…），由 `ValueKindTraits<T>` 提供 ⇒ **显式、稳定、不依赖 C++ 类型名**（跨语言/跨版本可映射）。**扩展槽**：自定义 `T` 特化 `ValueKindTraits` 返回 `"JSON"` 即入域（已有实测用例）。
- **内容比较（修 TF8 / A6）**：`Metadata::compare` 由「指针值比较」升级为「**kind 序 + 内容比较**」（`Data::compare_value`；`std::string` 走字典序，`memcmp` 对它是错的）⇒ round-trip 可直接断言 `compare() == 0`。
- **落盘（extras 通道）**：`Metadata::read/write` = `entry_count` + 逐条 `{key, kind, value}`；**`kind` 显式写入**且读回做**一致性校验**（不符则丢弃该条 + `warn`）。`ObjectFactory` 默认注册 `Metadata` + **值域全集 19 个**。
- ⚠️ **域外处理用 `warn()` 而非 `assert`**：域外输入是**契约内**的（返回值 / 剔除 / 丢弃），Debug 下 abort 会与"返回 false"自相矛盾，也让"故意的负例测试"无法存在；仓库既有先例 = `ObjectFactory::create` 对未知类型也是 `warn`。

**验收**：`ctest -LE gpu` **5/5**；`[metadata]` **153 断言 / 17 用例**（M3.5 时 91 / 12）。新增/改写 5 个用例：**值域收窄**（三处边界 + `assign` 剔除）、**`kind` 表**（9 标签 + 扩展槽）、**内容比较（TF8）**、**extras round-trip**（ascii 往返 + kind 校验 + 类型化读回 + 整表 `compare()==0`）、**已知陷阱钉桩**。

**⚠️ 实测踩到一个隐藏陷阱（已登记 M5 / A8）**：`Metadata` **自己也是 `Object`** ⇒ 它用容器 API **遮蔽**了基类同名成员，而 `Object::get_value<T>` 内部走的是**基类** `Object::object()`（**宿主语义**：查"该 Metadata 作为宿主"的容器）⇒ **对 `Metadata` 调用 `get_value` 会静默返回 false**。正确用法：读表用 `object()` / `kind()` / `cast<Value<T>>()`。已写进 `metadata.h` 头注释 + 专门用例钉住（改语义时会立刻显形），去留归 **M5**。

**⏸ 未做（已拍板推迟）**：**A4「`External` 正式字段」**。现值域收窄**确实断了它的挂载路**（VSG 用法 = `scene->set_object("external", external)`，就挂在元数据上），但 ① PLS 侧**零消费者**（"零消费者不补" —— D92 删 `MipmapLayout` 用的正是这条）；② 它是 **glTF 2.1 External Assets / 顶层 `files` 数组**的对应物，而 PLS 现形态（主文件写**区间** + 外文件写本体）与 2.1 形态**未必一致** ⇒ 很可能**重写**。详见 `core_different.md` 族 7 新增两条。

**详见**：`planning/auxiliary_split.md` §5 / §6（M5 = 公开面收口 A8 + 文档回写）。

---

## [v5 G2 前置] `Auxiliary` 拆分 M5（部分）：删除不可用的类型化取回模板 / Remove Unusable `object<T>` Templates

**日期**：2026-09-18 ｜ **影响**：`decisions.md` **D92** 第 6 步（**A8 公开面收口**）的**第一件**；A8 的实质决定见下「⏸ 待拍板」。

**变更**
- **删除** `Object::object<T>(key)` / `ref_object<T>(key)`（含 const 版，`object.h`）。两条理由：
  ① **入口实际不可用** —— 它们与同名**非模板**重载构成重载集 ⇒ MSVC 把 `obj->object<T>(key)` 解析成 `(obj->object) < T > (key)`（**C3867 / C2275**）；
  ② **全仓零调用点**（自 2026-09「完整 core」落地起从未被使用）⇒ **无迁移成本**。
- **等价替代**：类型化读回走 **`get_value<T>(key, value)`**（值域 M4 已收窄为只 `Value` 家族 ⇒ 该入口足以覆盖）；确需任意向下转型时用 `obj->object(key)->cast<T>()`。**删除处保留理由注释**（不静默丢接口），`01_core_mapping.md` 已追加更正（VSG 的 `getObject<T>` / `getRefObject<T>` 在 PLS 侧**无对应入口**）。

**验收**：`ctest -LE gpu` **5/5**（零调用点 ⇒ 预期零行为变化，实测一致）。

**⏸ 同属 M5、待拍板（A8 的实质决定）**：`Metadata` **自己也是 `Object`** ⇒ 它用容器 API 遮蔽了基类同名成员，而 `Object::get_value<T>` 内部走**基类** `Object::object()`（宿主语义）⇒ **`md->get_value<T>(k, v)` 静默返回 false**（M4 实测踩到；已登记 `metadata.h` 头注释 + 用例钉桩 + `core_todo_list` 第 11 项）。两条路：

| | 做法 | 结果 | 代价 |
|---|---|---|---|
| **(a) 容器语义** | `Object::object/set_object/...` 改 **`virtual`**，`Metadata` 覆写 | `md->get_value` **读表**（直觉友好） | 引入若干虚函数；`remove_object` 的 **const 签名要抹平**（基类 const / 派生非 const） |
| **(b) 宿主语义** | `Metadata` 的逐条访问器**收为 private + `friend class Object`** | 外部**一律宿主语义**（无例外、无歧义）；逐条读表改用公开的 `snapshot()` / `kind()` | 不能再从 `Metadata*` 直接取单条（须 `snapshot()`/宿主转发） |

**倾向 (b)**：不引入虚函数、无 const 签名冲突、**歧义从根上消失**（(a) 仍留"Metadata 作为宿主时它自己的元数据去向"的边角语义）。但这是**公开面语义**决定 ⇒ 拍板后落定并回写全部文档。

> ⚠️ **上述 (a)/(b)/(c) 三选项已作废**（同日）：用户提出「**对 metadata 的操作必须显式**（`node->metadata()->xxx`）」⇒ 从根上消解了"宿主 API 与容器 API 同名遮蔽"这一前提。**现行口径见下条 M5（D93）**。

---

## [v5 G2 前置] M5：元数据挂载点下移 + `Asset` 层 + 显式容器 API / Metadata as a Plain Part

**日期**：2026-09-18 ｜ **影响**：`decisions.md` **D93**（**推翻 D92 的 A3**）。**M1~M5 至此收官。**

**起因（用户两问推翻了我两轮论证）**：「**元数据自己也要背一份元数据, 这没必要吧?**」＋「**只有真正需要输出的类才要加 metadata 吧? 肯定不是 Object 加**」⇒ 我此前的"挂 `Object`（覆盖面对）"论证作废。

**① `Metadata` 去 `Object` 化**：不再是 `Object` ⇒ 无"自己的元数据"成员、无**恒为 1 的空转计数**、不进工厂、不被遍历（`apply(Metadata&)` 双向注册删除）；宿主 `Asset` 用 `std::unique_ptr<Metadata>` **独占**（**独占性由类型系统保证** ⇒ 旧注释那条「拷贝构造不得复制容器指针，否则双 unref ⇒ 双释放」**消失**）；落盘改**非虚普通方法** `write/read`（值对象仍是 `Object`，逐条走 io）。
**② 新增 `Asset` 基类**（`core/asset.h`）：判据 =「**会不会作为 glTF 实体被写出**」⇒ `Node`（含 **`Light` 及 4 派生**）+ `Material`/`Image`/`Sampler` 派生；`Value<T>`/`Array*`/`Data`/`Objects`/`Options`/`Window`/`Viewer` **不派生**。**覆盖率钉进类型系统**：`footprint_test.cpp` 用 `static_assert(is_base_of_v<Asset, T>)` 治"新增可导出类型忘加成员"。
**③ 挂载点下移**：`Object` 只留 **1 个虚只读** `metadata()`（**不增加 sizeof** —— vptr 已在）；`Asset` 持容器 + **非虚** `get_or_create_metadata()` ⇒ 经 `Object*` 只能**读**，**写必须知道具体类型**。
**④ 公开面显式化**：`Object` 上 `set_object`/`object`/`ref_object`/`remove_object`/`set_value`/`get_value` **全部撤出**；容器 API 按用户清单落地 —— `keys()`（字典序）/ `has_key()` / `size()` / `empty()` / `entry()` / `ref_entry()`（**锁内强引用**，承 M3.5 纪律①）/ `kind()` / `get_entry<T>()` / **`add_entry()`（仅新增）** / **`set_entry()`（upsert）** / `remove(key)` / `remove(keys)`（返回删除数）/ `clear()` / `snapshot()` / `assign()`。
- 裸值便利重载必须 `requires(!is_ref_ptr_v<T>)` —— **不加会无限实例化**（实测 `C1202`：模板以 `T = ref_ptr<...>` 精确匹配盖过 `ref_ptr<Data>` 重载 ⇒ 模板体内又构造 `ref_ptr<Value<ref_ptr<...>>>` 调回自己）。`is_ref_ptr_v` 因此落在 `ref_ptr.h`。

**验收**：`ctest -LE gpu` **5/5**；`[metadata]` **180 断言 / 12 用例** + `[footprint]` 2 断言（含台账）。

**⑥ 体积账实测（x64 Debug）**：`Object=24B` → **`Asset=32B`（+8B = 一个指针）** · `Node=32B` · `Group=64B` · `Material=168B` · **`Value<int>=56B`（不变）** · `Vec3Array=72B` · **`Metadata=104B`（map 24B + `std::mutex` **80B**）** ⇒ **"内嵌容器"的真实代价 = +104B × 每个对象**（`Value<int>` 会 56→160B，+186%），比设计稿早先估算（+24B）**高 4 倍** ⇒ 下移决定由实测强力支持（差 13 倍）。

**连带简化（都是 ① 的利息）**：`Data::_clear()` 退化为空操作；`Options` 撤出预建容器（不进 glTF ⇒ 不在清单内）；`Metadata::compare` 变普通成员（不再需 typeid 自判防递归）。

**两处编译期教训（已写进注释留痕）**：`unique_ptr<Incomplete>` **与** `map<..., ref_ptr<Incomplete>>` 都要求**构造/析构 out-of-line**（否则每个包含该头的 TU 都实例化成员清理路径 ⇒ `C2338`/`C2027`）；便利模板与 `ref_ptr` 重载并存时**必须约束**（见上 `C1202`）。

---

## [v5 G2 前置] glTF 元数据落盘一步：`extras` 发射器（写侧）+ 引入 RapidJSON / Extras Emitter (Write Side) + RapidJSON

**日期**：2026-09-22 ｜ **影响**：`decisions.md` **D94**（**推翻** `target_format_mapping.md` **TF1** 的"库内 + 自研零依赖"）。首期交付 = 元数据 → glTF `extras` 的 **JSON 桥（写侧）**。

**依赖**
- `vcpkg.json` 显式声明 **`rapidjson`**（此前只是 assimp 的传递依赖；`backlog.md` 早有"采用时须显式声明"的笔记）。端口 `"license": "MIT"`、**无 `jsonchecker` 特性** ⇒ 上游 copyright 点名的 `bin/jsonchecker/`（**JSON License，非自由**）**未入仓**（已核安装树零命中），许可证核对记入 `planning/repo_readmes.md`。
- `src/CMakeLists.txt` 里 RapidJSON 为 **PUBLIC**（`pls/io/extras.h` 暴露 `rapidjson::Value`）⇒ **core / maths / nodes / state / ui 仍零三方依赖**；README 的"io 域零外部依赖"表述已同步更正。⚠️ 目标名以 vcpkg usage 为准（`rapidjson`，**无** `::` 形式）。

**新增**（`include/pls/io/extras.h` + `src/io/extras.cpp`）
- `write_extras(md, out, allocator)` / `extras_to_string(md)`：把元数据**侧表**（D93）发射成 `extras` JSON 对象。
- **`kind` 驱动、不做形状推断**（提案 1 约束①）：19 类值域表驱动；整型走**整型节点**（`uint64` 上界逐位保真，不掉 double 的 53 位）、`VEC/QUAT/MAT4` → number 数组（**`mat4` 列主序**，与 glTF 一致）、`BLOB/64|128` → **base64**。
- **确定性**：键序 = `snapshot()` 字典序；数值走 rapidjson 的最短往返 dtoa ⇒ 输出可直接进对拍/字节级断言。
- 表外 kind（扩展槽 `"JSON"`）**跳过 + warn**（fail-closed：宁可少一个键，不产出读不回的东西）。

**验收**：`ctest -LE gpu` **5/5**；新增 `tests/io/extras_test.cpp`（4 用例 / **71 断言**，含 base64 与键序的逐字节断言）。

**读侧（同日补，用户拍板"**(a) 写 + (b) 作回退**"）**
- 写侧在 extras 内**追加保留键 `_pls_kinds`**（`<元数据键 → kind>` 表；**不是**元数据条目，同名用户键写侧跳过 + warn）⇒ 读侧**类型完全保真**：19 类值域**逐位往返**、`compare() == 0` 可断言（`float32` 不会退化成 `int32`）。
- 读侧**无**保留键时**回退形状推断**（canonical：number→INT32/UINT32/INT64/UINT64/FLOAT64、string→STRING、array 2/3/4/16→VEC2/3/4/MAT4；其余形状跳过 + warn）⇒ 能读**外部** extras，但明确**不保真**。`read_extras` 为**整表替换**；`Metadata` 侧零改动。
- **并发核查（用户提问，非凭印象）**：rapidjson **无进程级可变状态** —— 38 个包头里唯一的非 const 静态量是 `document.h` 的 `thread_local`／`__declspec(thread)` 解析缓冲（源码注释原文 "Use thread-local storage to prevent races between threads"）；风险只在"共享同一个 `Document`（含其 allocator）"。本桥每次调用只建**局部** Document/Writer，元数据走 `snapshot()` **持锁快照** ⇒ 零共享，已加**并发用例**（发射 vs 并发写入 2000 轮）。

**验收（读侧补后）**：`ctest -LE gpu` **5/5**；`[extras]` **139 断言 / 8 用例**。

---

## [v5 G2 前置] glTF 写出器首期：`{Compat, External}`（`.gltf` + `.bin`）/ First glTF Writer Slice

**日期**：2026-09-22 ｜ **依据**：`decisions.md` **D90**（双档）+ **D94**（JSON 层 = rapidjson）+ **D95**（模式 = 两轴自由组合）+ `planning/gltf_export_modes.md`。

**新增**（`include/pls/io/gltf.h` + `src/io/gltf.cpp`）
- API：`GltfProfile{Compat,Native}` × `GltfContainer{External,Embedded,Binary,Packaged}` + `GltfWriteOptions` + `write_gltf(root, filename, options)`；**首期只实现 `{Compat, External}`**，其余组合**显式 warn + `false`**（不产半成品）。
- 覆盖：`asset`（`version="2.0"`）/ `scene`+`scenes` / `nodes`（`MatrixTransform` 的**列主序 16 数** `matrix`；单位矩阵省略）/ `meshes`（POSITION/NORMAL/TEXCOORD_0/COLOR_0 + `indices`，POSITION 带 **`min`/`max`**）/ `materials`（`pbrMetallicRoughness` 因子 + `emissiveFactor` + `doubleSided`）/ **`extras`**（复用 D94 通道 ⇒ 元数据往返保真，含保留键 `_pls_kinds`）。
- **跳过项全部 warn（不静默）**：纹理（`*_image` 需 PNG/JPEG 编码）· `Light`/`Camera`/自研节点（整棵子树）· 自定义 shader · 空数组键（规范 `minItems:1`）· 不受支持的元素宽（索引非 2/4 字节、顶点属性非 float vec2/vec3）。
- **去重与对齐**：同源数组复用同一 `mesh`/accessor；`bufferView` 起始 **4 字节对齐**；`.bin` 末尾补齐到 4（GLB 的 BIN chunk 同要求，一份载荷两处通用）。
- **确定性**：同场景两次导出**逐字节一致**（键序 = 遍历序、dtoa 最短往返、无指针序容器参与输出）；⚠️ **不自动生成任何身份信息**（否则破坏逐字节对拍）。

**验收**：`ctest -LE gpu` **5/5**；新增 `tests/io/gltf_test.cpp`：`[gltf]` **60 断言 / 2 用例**（结构 / `min`-`max` / `extras`+`_pls_kinds` / `bufferView` 对齐 / `.bin` 大小 == `byteLength` / **确定性** / `pretty_json` / 未实现组合与非节点根返回 `false`）。

**下一步**：①「**可被第三方读**」的外部验证（§8 的真判据：需最小场景样本 + 外部加载器）；② `{Compat, Binary}`（`.glb`，容器布局已从 three.js 双侧核实）；③ `{Native, *}`（UUIDv7 in `Asset` + 2.1 语义）。

---

## [v5 G2 前置] glTF 外部校验门禁：官方 Khronos 校验器进 CTest / External glTF Validation Gate

**日期**：2026-09-22 ｜ **兑现上一步的「下一步 ①」**（`planning/gltf_export_modes.md` §8 验收项 2「**可被第三方读**」）。

**新增**
- CTest 用例 **`gltf_external_validate`**（label `external`）：清工作目录 → 跑 `[io][gltf]` 产样本（新增 `PLS_TEST_OUTPUT_DIR` 令测试**保留**产物）→ **解析报告断言 `numErrors == 0`**（不只信退出码）。实现 = `cmake/validate_gltf.cmake`（fail-closed：产物缺失 / 报告解析不出 ⇒ 红）。
- **元用例 `gltf_external_validate_negative`**：把产物 `POSITION` 索引改越界 ⇒ **必须报错**，反证"判据非空转"（对齐 `gpu_t1_params_identity` 思路）。
- CMake 开关（顶层 `CMakeLists.txt`）：`PLS_GLTF_VALIDATOR`（路径；空 = 自动搜 `PATH` / `.tools/gltf_validator/` / `.ai_scratch/gltfval/`）+ `PLS_REQUIRE_GLTF_VALIDATOR`（CI：找不到即 configure 失败）。**未找到 ⇒ 不注册该用例**（本地无此工具也能全绿）。

**工具**：官方 **Khronos glTF-Validator `2.0.0-dev.3.10`**（Windows 官方预编译 `win64.zip`，解压即 `gltf_validator.exe`；Dart AOT ⇒ **零运行时依赖**；**Apache-2.0**）。⚠️ 它**只校 glTF 2.0 + GLBv2** ⇒ 2.1 档不适用，届时另设判据。

**验收**：`gltf_external_validate` + 元用例均 **Passed**；`ctest -LE gpu` **5/5 → 6/6**；判据留档 `numErrors=0 / numWarnings=0 / numInfos=1`（`UNUSED_OBJECT` @ `/meshes/0/primitives/0/attributes/TEXCOORD_0`）。

**边界**：① 只覆盖 `{Compat, External}`（`.glb` 待 `{Compat,Binary}` 落地并入 —— **当日已补，见下节**）；② 样本场景暂无灯；③ `numInfos` 不作门禁（当前 1 条属设计选择：无贴图仍导 UV）。

---

## [v5 G2 前置] `{Compat, Binary}`：GLB v2 落盘 + 并入外部校验门禁 / GLB v2 Container

**日期**：2026-09-22 ｜ **依据**：`decisions.md` D95 + `planning/gltf_export_modes.md` §3/§8（首期 = `{Compat, External}` + `{Compat, Binary}`）。

**新增**（`src/io/gltf.cpp` / `include/pls/io/gltf.h`）
- `GltfContainer::Binary` ⇒ `.glb`：12 B 头（magic `glTF` / **容器**版本 2 / 总长）+ JSON chunk（**空格**补齐）+ BIN chunk（**0** 补齐）；`buffers[0]` **不写 `uri`**（规范：无 `uri` ⇒ GLB MUST 含 BIN chunk）。**单文件**，不再产旁路 `.bin`。
- `generator` 带模式后缀（`(Compat/External)` / `(Compat/Binary)`）⇒ 外部校验报告里可确认产物来源。
- `GlbVersion::V3` 在 `Compat` 档**显式拒绝**（+warn）：v3 = 64 位容器属 2.1 形态，不产"容器版本与 JSON 版本自相矛盾"的文件；`Auto` → V2。

**验收**：`[gltf]` **95 断言 / 3 用例**（新增 GLB 用例：头 12 B / chunk 类型与 4 字节对齐 / `buffers[0]` 无 `uri` / 空格补齐无 NUL / **BIN 载荷与 `External` 侧 `.bin` 逐字节一致** / 确定性 / V3 拒绝）；`ctest -L external` **3/3** —— **两档产物均 `numErrors=0 / numWarnings=0 / numInfos=1`** ✅（`.gltf` + `.glb`），元用例报 `numErrors=1`（判据非空转）。

**口径（用户拍板，同日）**：glTF **2.1（`Native` 档）不引入任何第三方校验** ——「2.1 别人也读不了」⇒ 自研轻量校验即可、**甚至可以不校验**。⇒ 原"2.1 校验选型核实"（`sourcemeta/jsonschema` / `microsoft/glTF-SDK` / `cgltf_validate`）**全部作废**；2.1 侧判据改为自身 round-trip（+ 需要时自研）。

**边界**：① `{Compat, Embedded}`（Data URI）与 `{Native, *}` 仍未实现（显式 `false` + warn）；② 仍未出纹理 / 灯 / 相机（warn）。

---

## [v5 G2 前置] `{Native, External}` 写侧首步：稳定身份（uuid v7）+ `asset.version="2.1"`

**日期**：2026-09-23 ｜ **依据**：`decisions.md` D90（2.1 优先双档）+ D95（§7.1 UUID 口径 / §3 `{Native,*}`）。

**新增**
- `Asset` 加**稳定身份**（16 B `block128`，D95 §7.1 口径落地）：`has_uuid()` / `uuid()` / `set_uuid()` / `clear_uuid()` / `generate_uuid()`（**v7**：48 位毫秒 + 版本/变体 + 随机；生成器 `thread_local`）/ `uuid_text()`（base64url **无补齐 = 22 字符**；全 0 = 未设置哨兵）。**绝不自动生成**（自动生成 ⇒ 每次产物不同 ⇒ 破坏逐字节对拍）；**拷贝保留**（⇒ 导出据此去重）。
- 写出器 `Native` 档（首步）：`asset.version = "2.1"`；身份落 **`extras._pls_uuid`**（保留键；2.1 draft **无 `uid` 字段** ⇒ 只能走 extras）；**`Compat` 档不写**（D95 §7.1）；未设 uuid 的实体不写。`{Native, Binary}`（需 GLB v3）/ `{Native, Packaged}`（需 `files` / External Assets）**显式拒绝 + warn**。

**体积账**：`Asset` **32 B → 48 B**（+16 B = 身份；`Object` 24 + 元数据指针 8 + `block128` 16）。D93 记的 32 B 是当时数字，本条为其增量；**数据载体（`Value` / `Array` / `Data`）仍零成本**。`footprint_test.cpp` 硬断言已同步。

**验收（实测，2026-09-23）**：`ctest -LE gpu` **8/8**；全量 `pls_tests` **962 断言 / 75 用例**、`[gltf]` **114 断言 / 4 用例**；体积台账实测 **`Asset=48B` / `Node=48B` / `Group=80B` / `Material=184B`**（各 +16 B；`Object=24B` 不变）。新增 `tests/core/asset_test.cpp`（哨兵 / base64url 往返 / v7 位域 / **克隆保留**）+ `[gltf]` 第 4 个用例（版本 / 身份只挂设了的实体 / 2.0 不写 / 两个 Native 容器拒绝 / 确定性）。
⚠️ **实现过程中被抓到的两处（记一笔）**：① `Asset::~Asset` 是 **protected** ⇒ 测试不能栈上实例化，改用**具象派生类 + `clone()`**（仓内惯用法）；② 首版**漏了拷贝构造/赋值复制 uuid**（D95 §7.1 要求"拷贝保留"）⇒ 已修。两处 `read_lints` 都报**零诊断** ⇒ **它不能替代编译**（教训）。

**边界**：**`boundingVolume` 未做** —— 2.1 draft 的 JSON 形态**仓库内无记载** ⇒ 不臆造字段，下一步先核 `draft-2.1` 规范原文再落；Packaging / 读侧 round-trip 未做。**（→ 当日已补，见下节）**

---

## [v5 G2 前置] `shapes[]` + 几何叶子 `boundingVolume` / Shapes & Node Bounding Volumes

**日期**：2026-09-23 ｜ **依据**：`decisions.md` D90 + **2.1 draft 原文实核**（`draft-2.1` 分支的 `specification/2.1/schema/`：`node` / `boundingVolume` / `shape` / `shape.box`）。

**⚠️ 实核推翻了一条仓库既记判断**：`boundingVolume` **不是**内联 box/min-max，而是
`{shape:<索引>, rotation?, scale?, translation?}`（TRS **相对节点本地坐标系**，均默认恒等，**仅 `shape` 必填**）；几何外置到**顶层 `shapes[]`**（`{type:"box", box:{size:[3]}}`：轴对齐、**居中原点**、各轴尺寸 `> 0`）⇒ **`boundingVolume` 与 `Shapes` 耦合**（`target_format_mapping.md` §11.6 / §2.7 已按原文回写更正）。⚠️ 另更正路径：2.1 的 schema 在 **`specification/2.1/`**（`2.0/` 目录在该分支仍是 2.0 内容）。

**新增（`Native` 档；`src/io/gltf.cpp`）**
- 顶层 **`shapes[]`**：`type:"box"` + `box.size`（按尺寸三元组去重，与 mesh/accessor 同口径）。
- **几何叶子的 `node.boundingVolume`**：`shape` 索引 + `translation` = 盒心（盒心为 0 时省略）。
  顶点数据本就在**节点本地空间** ⇒ 直接取局部 AABB，**无需逆变换**、也**不需要 `ComputeBounds`**；
  `min`/`max` 与包围体**共用同一份计算**（`local_bounds`）⇒ 两处不会打架。
- **fail-closed**：某轴尺寸为 0 的平面几何 ⇒ box 形状非法（`exclusiveMinimum: 0`）⇒ **跳过 + warn**。
- `Compat`（2.0）档**一个都不出**（`shapes` / `boundingVolume` 皆 2.1 新增）。

**验收**：`[io][gltf]` **114 → 128 断言 / 4 用例**（新增：`shapes[0].type == "box"`、`box.size == [1,1,1]`、`nodes[2].boundingVolume.shape == 0`、恒等 TRS 省略、组节点**不出**、2.0 档两者皆无）；全量 `pls_tests` 全绿。

**边界**：**组节点（子树盒）的 `boundingVolume` 未做**（需"子树盒抬升到父系"语义 = `ComputeBounds` 口径）；`sphere`/`capsule`/`cylinder`/`plane` 四种形状未做（box 已够表达 AABB）；Packaging / 读侧 round-trip 未做。**（→ 组节点盒当日已补，见下节）**

---

## [v5 G2 前置] 组节点 boundingVolume（子树盒 = 子盒并集）/ Subtree Bounding Volumes

**日期**：2026-09-23 ｜ **依据**：`decisions.md` D90 + `nodes/compute_bounds.h` 的坐标系语义段。

**新增**（`Native` 档；`src/io/gltf.cpp`）
- **每个节点**都出 `boundingVolume`（原先只出几何叶子）：盒 = 节点**局部空间**的 AABB —— 几何叶子取顶点 AABB；组节点取**各子节点子树盒的并集**（`child->accept(ComputeBounds)` 给出的正是"子树在**本节点本地空间**"的盒）⇒ **不需要逆变换**，也不需要手工推导"盒抬升"。
- **"父包住后代"由构造保证**：父盒 = 子盒并集 ⊇ 每一项 `M_C * V_C`，更深层逐级成立（正是 `compute_bounds.h` 记录的 `M_N * visit<C>.bounds ⊆ visit<N>.bounds`）。
- 盒以 `dbox`（double）累加（与 visitor 同口径）；尺寸转回 `float` 后按三元组去重 ⇒ 同尺寸节点**共享同一个 shape**。
- 子树内无几何（空组 / 纯变换）⇒ **静默省略**（`boundingVolume` 本就是可选项）。

**验收**：`[io][gltf]` **128 → 145 断言 / 4 → 5 用例**。关键断言：组节点**有** `boundingVolume`；根 `MatrixTransform`（含 4.0 平移）的**盒心仍为原点**（= "盒在节点本地空间"的判据：平移体现在**父**盒）；三节点同尺寸 ⇒ **共享同一 shape**。新增嵌套用例（组 → 变换 → 几何）：组的盒心 = **(4,0,0)** ⇒ 出 `translation`，而**变换节点与几何节点的盒心仍为原点** ⇒ 局部空间口径自洽。

**边界**：shape 只做 `box`（`sphere` / `capsule` / `cylinder` / `plane` 未做 —— box 已够表达 AABB）；Packaging / 读侧 round-trip 未做。**（→ 读侧当日已补，见下节）**

---

## [v5 G2 前置] glTF 读入 `read_gltf`：**自身往返判据兑现** / glTF Reader & Round-Trip

**日期**：2026-09-23 ｜ **依据**：`decisions.md` D90 + `planning/gltf_export_modes.md` §8（**2.1 判据 = 自身往返**；用户拍板"2.1 不引入任何第三方校验"）。

**新增**（`include/pls/io/gltf.h` + `src/io/gltf_read.cpp`）
- `read_gltf(filename)`：把产物重建为场景图。容器 **`.gltf`**（外部 `.bin`，按 `buffers[0].uri` 相对**产物目录**解析）与 **`.glb`**（**GLB v2** 的 BIN chunk）；覆盖 `scenes` / `nodes`（`matrix` / `children` / `mesh`）· `meshes`（首 primitive）· `accessors` + `bufferViews`（FLOAT vec2/vec3、USHORT/UINT 索引）· `materials` · `extras`（D94 通道）· **稳定身份**（`extras._pls_uuid`）。
- 新增保留键常量 **`kExtrasUuidKey`**（写侧改用；读侧取出身份后**必须从 extras 移除** ⇒ 否则它会变成一条元数据、破坏往返）。
- `Asset::set_uuid_text()`：base64url → uuid（**fail-closed**：字符表 / 长度 / 非零填充位 ⇒ false 且不改动）。
- **不猜**：`sparse` / `byteStride` / 非 0 号 buffer / 多 primitive / 文件不存在 / `asset.version ∉ {2.0,2.1}` ⇒ **warn + nullptr**。
- ⚠️ 派生字段（`shapes` / `boundingVolume`）**不读回** —— 它们由场景图**算出**、不是输入（往返判据里由**重算**覆盖）。

**验收**：`[io][gltf]` **145 → 199 断言 / 5 → 7 用例**；`[core][asset]` 34 → **40 断言**。判据取**最强形式**：写出 → 读回 → 结构 / `extras` 元数据 /（Native 档）身份一致 → **同路径重写逐字节一致**（`.gltf`+`.bin` 与 `.glb` 各一条）；几何用 `Geometry::compare`（递归比较四个数组内容）。
🧭 **过程中一处自纠**：该用例最初用默认 **Compat** 档却断言"身份被保留" ✗ —— 按 D95 §7.1 **2.0 不写身份**，读回没有身份才是**正确行为** ⇒ 断言改为"Compat 无身份 / Native 有身份"两条 ✓。

**边界**：纹理 / 灯 / 相机 / 动画 / 蒙皮 / 扩展未读（写出器当前也不出）；`{Native, Binary}`（GLB v3）/ Packaging 未做。

---

## [v5 G2 前置] glTF 灯：`KHR_lights_punctual`（写 + 读 + 门禁）/ Punctual Lights

**日期**：2026-09-23 ｜ **依据**：`decisions.md` D90 + `planning/target_format_mapping.md` §3.8/3.9（灯的标准落点 = `KHR_lights_punctual`，"结构同构：灯挂 node 上"）。

**新增**（写侧 `src/io/gltf.cpp` + 读侧 `src/io/gltf_read.cpp`）
- **写**：`DirectionalLight` / `PointLight` / `SpotLight` ⇒ 根级 **`extensions.KHR_lights_punctual.lights[]`**（`type` / `color` / `intensity` / spot 的 `spot.{inner,outer}ConeAngle`）＋ 节点级 `light` 索引；**位置/朝向属节点**（规范：灯方向 = 节点本地 −Z）⇒ `position` 落 `translation`、`direction` 落 `rotation` = `quat(−Z, 方向)`（复用 `pls::quat` 的方向对构造，自带平行 / 反平行退化处理）；同参数的灯**共享**一条资源。
- **读**：根级资源 → **模板**（每个引用节点 `clone` 一份 —— 本引擎 `Light` 是场景图节点、单父，无法一处挂两处）；`translation` → `position`、`rotation` → `direction`（按范数归一）。
- **`extensionsUsed` 声明**该扩展、**不**写 `extensionsRequired`（灯是**可忽略扩展**：写进 required 会让不支持它的 viewer **必须拒绝整个文件** ⇒ 反而更不可读）。读侧：`extensionsRequired` 含不支持扩展 ⇒ **拒绝读取**；只在 `extensionsUsed` 里 ⇒ warn（几何照读）。
- **取值域守卫**（域值**实测**）：`color` 各分量 ∈[0,1] / `intensity` ≥ 0 / 0 ≤ 内锥 < 外锥 ≤ π/2 —— 越界 ⇒ 跳过 + warn，**不**产非法产物；零向量方向等退化输入同样 fail-closed。⚠️ 环境光（`AmbientLight` / 环境图）在该扩展**无落点** ⇒ 跳过 + warn；`range` **不写**（本引擎的灯无该字段，衰减是 shader 约定）。

**判据（外部证据）**：新增门禁用例 `gltf_external_validate_lights`（灯样本进**官方 Khronos 校验器**）= **`numErrors=0 / numWarnings=0 / numInfos=1`**，报告 `info.extensionsUsed: ["KHR_lights_punctual"]` ⇒ **扩展被校验器识别并判过**。
**形态与约束的实测**（`2.0.0-dev.3.10`，先证后用）：合法灯 ⇒ 0 error；`color=[2,0,0]` / `intensity=-1` / 内锥 > 外锥 各 ⇒ 1 error；缺 `extensionsUsed` ⇒ **2 error**。

**验收**：`[io][gltf]` **199 → 269 断言 / 7 → 8 用例**；外部校验组 **3 → 4 条**、全量非 GPU **8 → 9 条**（100% passed）。
🧭 **过程中两处自纠**：① 断言用 `0.9`（double 字面量）比 float 落盘值 ⇒ 假红（正确基准是 `0.9f`）；② 用例的嵌套变换取**单位矩阵** ⇒ 写出器按既有约定不写 `matrix` ⇒ 读回退化成 `Group`、`cast<MatrixTransform>` 为 null ⇒ 改用非单位变换。

**边界**：环境图（IBL）不落盘（待纹理那一步的 `images` / `files` 落点）；`range` / 阴影 / 动画仍无；`Camera` 与其它 `KHR_*` 扩展未做。

---

## [v5 G2 前置] glTF `{Compat, Embedded}`：Data URI 自足单文件 / Embedded Container

**日期**：2026-09-23 ｜ **依据**：`decisions.md` D90 + `io/gltf.h` 的模式表（`GltfContainer::Embedded` = `.gltf` 自包含）。

**新增**
- **写**（`src/io/gltf.cpp`）：`{Compat, Embedded}` ⇒ `buffers[0].uri` = **Data URI**（`data:application/octet-stream;base64,<载荷>`）、**不产旁路 `.bin`**（单文件自足）。Data URI 在 `build()` 末尾生成 —— 需要**完整载荷**，且与 `byteLength` **同源**（实测：`byteLength` 必须等于**解码**字节数，不符即 1 error）。`{Native, Embedded}` 同样可用（档 × 容器正交）。
- **读**（`src/io/gltf_read.cpp`）：`buffers[0].uri` 以 `data:` 开头 ⇒ 就地 base64 解码；只接受 `;base64,` 形态，缺标记 / 载荷非法 ⇒ **warn + 拒绝**（fail-closed：百分号编码那种合法但我们不产的形态不猜）。
- **抽出共享 base64**：新增内部头 `src/io/base64.h`（`pls::detail`，`inline`）—— 原为 `extras.cpp` 匿名命名空间的实现，现与 **Data URI** **共用同一份**（避免"两套编码悄悄不一致"）。⚠️ 与 `core/asset.cpp` 的 **base64url**（uuid）**不可互换**（字母表 / 补齐不同）。
- `Packaged` 两档仍 **warn + false**；容器拒绝文案更新为 External / Embedded / Binary。

**判据（外部证据）**：新增门禁用例 `gltf_external_validate_embedded` ⇒ **`numErrors=0 / numWarnings=0 / numInfos=1`**，报告 `resources[0].storage = "data-uri"`、`byteLength = 552` ⇒ 官方校验器**解码了我们的 Data URI 并校了资源**。
**形态与约束的实测**（先证后用）：`application/octet-stream` 与 `application/gltf-buffer` **都判 0 error**（取前者）；`byteLength` 与解码长度不符 ⇒ 1 error；非法 base64 ⇒ 1 error。

**验收**：`[io][gltf]` **269 → 297 断言 / 8 → 9 用例**；外部校验组 **4 → 5 条**、全量非 GPU **9 → 10 条**（100% passed）。
🧭 **过程中一处自纠**：既有用例断言"`{Compat, Embedded}` 未实现 ⇒ false" —— 功能落地后该断言必须迁走（改为只钉仍未实现的 `Packaged` 与 `{Native, Binary}`），否则会重演"功能有了、旧断言还留着"。

**边界**：`Packaged`（2.1 `files` + External Assets，TF13 未决）与 `{Native, Binary}`（GLB v3）未做；纹理 / 环境图仍不落盘（Data URI 通道已就位 ⇒ 将来纹理内联的路径已通）。

---

## [v5 G2 前置] glTF 相机：核心 `cameras[]`（投影反解 + 节点位姿）/ Cameras

**日期**：2026-09-23 ｜ **依据**：`decisions.md` D90 + `target_format_mapping.md` §5.6（glTF **核心** `cameras[]`，多相机可；无需扩展）。

**新增**
- **写**（`src/io/gltf.cpp`）：顶层 `cameras[]` 只放**投影参数**（`type: "perspective"` + `yfov`/`aspectRatio`/`znear`/`zfar`，按参数去重）；位姿属**节点**：`node.camera` 索引 + 节点 `matrix` = **相机→世界** = `inverse(视图矩阵)`，并**除去祖先变换**（引擎的视图矩阵是**世界空间**的 ⇒ 不除会让祖先被施加两次 = 静默错位，比拒绝更糟）。
- **反解**：`maths::perspective()` 是**反深度**列主序 ⇒ 由固定元素位置反解（`yfov = 2·atan(1/p[5])`、`aspect = p[5]/p[0]`、`zfar = p[14]/p[10]`、`znear = p[10]·zfar/(1+p[10])`）；这六个位置之外必须全 0、`p[11]` 必须恰为 −1。
- **读**（`src/io/gltf_read.cpp`）：`cameras[]` ⇒ `set_perspective(...)` 重建（`aspectRatio` / `zfar` 规范里可选，但本引擎的投影构造需要**确定值** ⇒ 缺则跳过，不猜"默认宽高比 / 无限远平面"）；节点 `matrix` **乘回祖先变换**后由 eye/center/up 表达成 `LookAt` ⇒ 引擎侧视图矩阵仍是**世界空间**（与写出器对称）。
- **fail-closed**：正交 / 偏心（`perspective(l,r,b,t,…)`）/ 抖动过 / 未设投影 / 视图矩阵为空 ⇒ **warn + 跳过**（不产"看着对"的错相机）。

**判据（外部证据）**：新增门禁用例 `gltf_external_validate_camera` ⇒ **`numErrors=0 / numWarnings=0 / numInfos=1`**（glTF **核心**字段 ⇒ 校验器原生覆盖，无需扩展声明）。
**探针实测**（先证后用）：合法透视 ⇒ 0 error；`znear = −0.1` / `yfov = 0` ⇒ 各 1 error；**正交相机是合法 glTF（0 error）** ⇒ 读侧跳过它属**覆盖缺口**而非合法性问题（已在 `gltf.h` 边界写明）。

**验收**：`[io][gltf]` **297 → 412 断言 / 9 → 10 用例**；外部校验组 **5 → 6 条**、全量非 GPU **10 → 11 条**（100% passed）。
🧭 **过程中两处自纠**：① `Camera::clone` **没有**默认参数（与 `Light` 不同）⇒ 读侧必须显式传 `CopyOp`；② "读回再写出逐字节一致"对相机**不成立**（投影参数是 `tan/atan` + 矩阵求逆**反解**来的，末位漂移是 float 的本性）⇒ 判据改为"同一场景重写逐字节一致 + 往返闭环数值等价（1e-5）"，并在测试注释里写明理由。

**边界**：正交相机 / 偏心投影不表达（跳过 + warn）；缺 `aspectRatio` / `zfar` 的 glTF 相机不读；Packaged（TF13）/ GLB v3 / 纹理仍未做。

---

## [v5 C3] 库仓独立可构建 / Repository-Standalone Build of `asg_scene_graph`

**日期**：2026-09-24 ｜ **依据**：`docs/planning/roadmap_v5.md` V5.1.4 / V5.1.5（消 §4.2 的 ① ② 两个断裂点）。

**变更**：库仓自带顶层 CMakeLists（`project(asg_scene_graph VERSION 0.1.0)` + `DILIGENT_INSTALL_DIR` **显式必填** + validator 发现 + shader 安装 + tests 自注册 ⇒ 独立与"被伞仓纳入"共用一份定义，库内路径一律锚 `PROJECT_SOURCE_DIR`）；`cmake/{asg-config.cmake.in,validate_gltf.cmake}` 移入 `asg_scene_graph/cmake/`、`asg_data_bridge-config.cmake.in` 移入 `asg_data_bridge/cmake/`；新增 `asg_scene_graph/vcpkg.json`；伞仓顶层瘦身为工程级；`pls_deploy_shaders` → `asg_deploy_shaders`。

**判据**
- **库仓独立**：`cmake -S asg_scene_graph`（自带 manifest）→ `--target INSTALL` 成功 ⇒ `include/asg/**` + `lib/cmake/asg/{asg-config,asgTargets,asg-config-version}.cmake` + `share/asg/shaders`（18 文件）。
- **干净消费方探针**（`find_package(asg)` 三关）：编译 / 链接 / 运行全过，输出 `asg probe: asg::MatrixTransform / asg::DirectionalLight / children=1`，**`EXIT=0`**。
- **伞仓无回归**：`ctest -LE gpu` **11/11** ✓。

🧭 **探针抓到两个真缺陷（已修 —— 这正是探针存在的意义）**：① **C++20 未随 target 导出**：目录级 `CMAKE_CXX_STANDARD` 不外传 ⇒ 消费方按默认标准编公开头当场炸（`ref_ptr.h` 报 `C7525`）⇒ 改 `target_compile_features(asg PUBLIC cxx_std_20)`；② **PUBLIC 依赖缺 `find_dependency`**：导出接口里是裸名 `RapidJSON` ⇒ 消费方 `LNK1104: 无法打开文件"RapidJSON.lib"`（纯头文件本无 .lib）⇒ 包配置补 `find_dependency(RapidJSON CONFIG)`。

**边界**：`Packaged`（2.1 `files` / TF13）仍未做；V5.1.3（`subtree split` 演练）与 V5.1.6（独立仓跑测试）**未验**（本次独立构建用 `-DASG_BUILD_TESTS=OFF`）；库仓尚无自带 `AGENTS.md` / `LICENSE`。

---

## [v5 C3b] 库仓闭环：独立跑测试 + 拆仓演练 / Standalone Test Run & Subtree-Split Dry-Run

**日期**：2026-09-24 ｜ **依据**：`roadmap_v5.md` V5.1.3 / V5.1.6（承接 C3 的库仓独立构建）。

**变更**：库仓顶层补 `set(CMAKE_RUNTIME_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}/bin/$<CONFIG>")` —— 运行期产物（`asg.dll` 与加载它的 exe）必须同目录；该行原写在伞仓仓根，拆分后须由库仓自己保证（两种用法下 `${CMAKE_BINARY_DIR}` 都是**构建根** ⇒ 取值一致、伞仓行为不变）。

**判据**
- **独立跑门禁**：`cmake -S asg_scene_graph -DASG_BUILD_TESTS=ON` → `ctest -C Debug -LE gpu` ⇒ **100% passed, 0 failed out of 10**（6 条官校 external + 4 组单测；无 `doc` 用例属正确 —— CHANGELOG 篇幅断言归伞仓）。
- **拆仓演练**：`git subtree split --prefix=asg_scene_graph` ⇒ 分支 `c3bb17c`，树内顶层恰为 `CMakeLists.txt / cmake / include / resources / src / tests / vcpkg.json`（= V5.1.2 清单，无夹带）；导出到**另一路径**后 configure / build 成功 ⇒ 无跨目录绝对路径假设。
- **伞仓无回归**：`ctest --preset default -LE gpu` ⇒ **11/11** ✓。

🧭 **V5.1.6 又抓到一个只有独立构建才暴露的缺陷**：独立树里 exe 落在 `tests/Debug/`、`asg.dll` 却在 `src/Debug/` ⇒ 测试**一跑就挂**，退出码 `0xC0000135 (STATUS_DLL_NOT_FOUND)` 且**没有任何可读报错**（10/10 全失败）—— 与 `cmake/consumer_template/` 记录的第 ② 条坑同源。修复即上面那一行。

**边界**：`subtree split` 仅**演练**（临时分支 `tmp_v513` 保留未推送）；正式拆仓、以及 `-L gpu` 的独立跑（需 GPU）仍待定。

---

## [v5 C4] 库仓自带 presets + V5.1.1 跨仓耦合审计 / Library Presets & Cross-Repo Coupling Audit

**日期**：2026-09-24 ｜ **依据**：`roadmap_v5.md` V5.1.1（+ V5.1.2 的清单补入 `CMakePresets.json`）。

**变更**
- **库仓自带 `asg_scene_graph/CMakePresets.json`**：`cmake --preset default` 即可独立配置；机器相关的两项走**环境变量**、不入库（`DILIGENT_INSTALL_DIR` / `VCPKG_ROOT`）⇒ 保持"显式必填"口径的同时免于手敲长命令。
- **审计用例 `repo_coupling_audit`**（`cmake/check_coupling.cmake`，label `audit`）：只扫三个待拆仓的 CMake（**跳过注释行**），拒绝两类耦合 —— R1 越权用 `${CMAKE_SOURCE_DIR}`、R2 向上跳出自身仓的相对路径；已归因的历史耦合进**棘轮式允许清单**（新增即失败；清单项消失只提示）。
- **修掉两处真实越权**：① `asg_scene_graph/src/CMakeLists.txt` 的 Diligent **相对默认值**（`${CMAKE_SOURCE_DIR}/../.github_codes/...`）删除 —— 由库仓顶层 FATAL 兜底、伞仓以 CACHE 变量传入；② C3 里自用 `${CMAKE_SOURCE_DIR}` 去够**伞仓**的校验器工具位 ⇒ 改为只看本仓，伞仓侧先找一次再以 `ASG_GLTF_VALIDATOR` 传入。

**判据**：审计用例 **Passed**（`扫描 6 个 CMake 文件，命中 1 处（全部在允许清单内）` —— 该 1 处 = `asg_examples` 取桥仓 female02，待 V5.2.4 资产归属定案收口）；库仓 `cmake --preset default` ⇒ Configuring / Generating done ✓；伞仓 `ctest -LE gpu` ⇒ **12/12**（原 11 + 新审计）且校验器仍被自动发现 ✓。

🧭 **过程中一个真坑（值得单记）**：`file(STRINGS)` 在本仓**含中文注释的 UTF-8 文件**上会**按非行边界切分** —— 333 行的文件读成 **758 个元素**（一条注释被拆成 4 段）⇒ 行号/内容全错，审计凭空报 3 处命中、看着像真耦合 ✗。改为 `file(READ)` + 自己按 `\n` 切（`;` 先换占位符）⇒ 行号与真实文件一一对应。（`check_changelog.cmake` 用的正是 `file(READ)`，故未受此影响 ✓。）

**边界**：审计暂未覆盖 `cmake/*.cmake.in` 模板（glob 未含 `.in`，可随时加）；`tools/` 与 `cmake/` 属伞仓、不在扫描范围；V5.2.4 资产归属未定 ⇒ 允许清单保留 1 条。

---

## [v5 C5] 四仓 README 落地 + 根 README 对齐现状 / Per-Repo READMEs & Root README Refresh

**日期**：2026-09-24 ｜ **依据**：`roadmap_v5` V5.0.4 + `docs/planning/repo_readmes.md` §6（各节 → 该仓 README）。

**落地**：三仓 `README.md` —— `asg_scene_graph/` 给出**实测过**的最短路径（环境变量 + `cmake --preset default` + `ctest -C Debug -LE gpu` ⇒ 10/10）与"**三条只有独立构建/消费方才暴露的坑**"；`asg_data_bridge/` 与 `asg_examples/` **如实标注"尚未独立可构建"**（V5.2 / V5.3）并点名已登记在允许清单里的跨仓耦合。根 README 对齐现状：**四仓关系图 + 状态表**、目录树改 `asg_*` 形态、进展段与门禁 **12/12**、库消费段（`find_package(asg)` + `asg::scenegraph` + 两个变量）、Diligent 集成段（**库仓顶层 + 显式必填 + 含 DiligentFX**），并补"**目录名待改**（`pls_project` → `asg_engine`）"的操作提示。暂存位文件按 §6 登记进度（§1~§4 已落）。

**判据**：`ctest --preset default -LE gpu` ⇒ **12/12** ✓（纯文档改动，无构建影响）；根 README 的旧字形残留只剩 3 处**有意保留**（历史说明 1 处 + "目录名待改" 2 处）。

**边界**：`asg_scene_graph/AGENTS.md`（V5.1.2 最后一格）与 §5 版本策略未落；桥/示例两仓独立化仍是 V5.2 / V5.3；各仓 `LICENSE` 待拆仓时复制（V5.0.1）。

---

## [v5 C6] 四仓 LICENSE（MIT）+ 依赖"链接方式"表（V5.0.1）/ Per-Repo LICENSE & Dependency Terms

**日期**：2026-09-24 ｜ **依据**：`roadmap_v5` V5.0.1（四仓统一 **MIT**，`decisions.md` D85）+ `docs/planning/repo_readmes.md` 的**许可证核对表**（逐项核对上游原文，带来源）。

**落地**：根 `LICENSE`（MIT，`Copyright (c) 2026 HASH-WEN`）复制到三个子仓目录（`asg_scene_graph/` / `asg_data_bridge/` / `asg_examples/`）⇒ 拆仓时各仓即刻是"自带许可证的独立仓"；根 `README.md` 依赖表补 **"链接方式"** 列（Diligent 静态 + PRIVATE；glfw3 动态 `glfw3.dll` 走 `asg_RUNTIME_DIR`；assimp 随桥库进导出接口；stb / RapidJSON header-only；Catch2 仅测试期；VSG 仅架构参照）+ 指向核对来源。

**判据（上游复核，不凭印象）**：`INSTALL/Licenses/DiligentEngine-License.txt`（+ `ThirdParty/`）存在 ✓；vcpkg `share/{assimp,stb,catch2,rapidjson}/copyright` 抽查命中（stb 明示 "ALTERNATIVE A - MIT License" ✓；rapidjson 版权行 = "THL A29 / Milo Yip" ✓）。

**边界**：四仓 LICENSE **版权行相同**（同作者 + 同 MIT ⇒ 四仓统一 ✓，拆仓后无需再改）；若真迁移 VSG 代码须另附其版权声明（已在表中注明 ✓）。

---

## [v5 C7] 桥仓独立化（V5.2.1 ~ V5.2.3 发布态）/ Data-Bridge Standalone Build

**日期**：2026-09-25 ｜ **依据**：`roadmap_v5` V5.2.x（V5.2.1 包配置随仓已在 C3 完成）。

**变更**：`asg_data_bridge/CMakeLists.txt` 补**顶层身份**（`cmake_minimum_required` + `project(asg_data_bridge VERSION 0.1.0)` + C++20 + `/utf-8` + 运行期产物目录），库依赖改**双形态** —— `if(NOT TARGET asg::scenegraph) find_package(asg CONFIG REQUIRED) endif()`：总集内复用库仓已定义的 target（**不做** find_package），独立构建从**安装产物**取（V5.2.3 的"发布态"）；新增**自带** `vcpkg.json`（assimp + stb，去掉 catch2 / glfw3 = V5.2.2）与 `CMakePresets.json`（库前缀走环境变量 `ASG_PREFIX_PATH` ⇒ 机器相关项不入库）。

**判据**：独立 `cmake -S asg_data_bridge` ⇒ `vcpkg install - done` + `Configuring done` / `Generating done` ✓；`--target asg_data_bridge` ⇒ 产出 `asg_data_bridge.lib` ✓（其间经 `find_package(asg)` = V5.2.3 发布态路径 ✓）；伞仓 `ctest -LE gpu` ⇒ **12/12** ✓ 无回归。

**边界**：V5.2.3 的**开发态**（`FETCHCONTENT_SOURCE_DIR_*`，MD2）未做；V5.2.4 资产归属仍待定（允许清单里那条跨仓耦合照旧）；桥的**消费方探针**（V5.2.5）与 `write_png` 落盘判据未做。

---

## [v5 C8] glTF 纹理：`images`/`samplers`/`textures`（写 + 读 + 三容器往返）/ glTF Textures (Write, Read & Round-Trip)

**日期**：2026-09-25 ｜ **依据**：`roadmap_v5` G2（glTF 文件级）+ C1 遗留边界"纹理需 PNG/JPEG 编码"。

**变更**
- **库内 codec**（新 `src/io/image_codec.{h,cpp}`，**内部头**不进公共 API ✓）：stb 实现 + `Image`(RGBA8) ⇄ PNG 字节 ✓（库仓 manifest 加 `stb` ✓；桥仓**未动** ✓ —— 两侧各一份 stb 分处 `asg.dll` 与静态库，**不同模块 ⇒ 无重复符号** ✓）。
- **写侧**（`io/gltf.cpp`）：`Material.{base_color,emissive,metallic_roughness}_image` + `sampler` ⇒ `images`/`samplers`/`textures` ✓（按源对象 / `{source,sampler}` **去重** ✓）；承载随容器 —— **External** 落旁路 `<name>_tex<n>.png` ✓ / **Embedded** 图片自己的 `data:image/png;base64` ✓ / **Binary(GL)** `bufferView`+`mimeType`（**不写 `target`** ✓）；`samplers` 枚举**显式映射**（引擎 0/1/2 → glTF 9728/9729、10497/33648/33071 ✓）；`wrapR` 与各向异性**不可表达** ⇒ warn 一次 ✓；编码失败 ⇒ 跳过 + warn（绝不写半截 ✓）。
- **读侧**（`io/gltf_read.cpp`）：三形态 → `Image` ✓（`bufferView` 形态**强制 `mimeType`** ✓）；`sampler_at` 枚举**白名单** ✓（mipmap 变体 9984~9987 ⇒ warn 后退化 ✓）；三条"**校验器不把关**"的自查（`textures` 缺 `source` / 非法枚举 / 缺 `mimeType` ✓）。

**判据**：`[io][gltf]` **412 → 515 断言 / 10 → 11 用例** ✓；三容器**往返各一遍**（贴图 2×2 / `format=37` / 逐像素 / sampler 四项枚举 ✓）⇒ 三条 `image_at` 分支全被走到 ✓；外部校验新增 **`gltf_external_validate_textures`** ⇒ 官方校验器 `numErrors=0 / numWarnings=0 / numInfos=0` ✓ 且**独立解码**出 `/images/0` = `2×2 rgba 8bit` ✓（⇒ "我们写的 PNG 是合法图片"有了第三方证据 ✓）；全量非 GPU **13/13** ✓（external 组 7 ✓）。

**探针实测（先证后用）**：`images[].uri` **允许** `data:image/png;base64,…` ✓（与 buffer 的 data URI 规则**不同** ✗✓）；`bufferView` 形态缺 `mimeType` ⇒ **2 error** ✓；非法图片字节 ⇒ 1 error（**校验器真解码** ✓）⇒ 故编码失败必须跳过 ✓；**`textures` 缺 `source` 与 `magFilter:7` 均 0 error** ✗✗ ⇒ 读侧必须自己把关 ✓。

🧭 **过程中一个真坑（UB，值得单记）**：新加的两个读侧缓存 `images_`/`samplers_` **未按文件大小预分配** ✗ ⇒ `samplers_[index] = ...` 写空 vector ⇒ **越界 UB、进程直接中止**（Catch2 一行不输出 ✗）。修法 = 与 `materials_`/`lights_`/`cameras_` 一样的 `resize(Size, nullptr)` ✓。**定位手法**：库内插 `warn` 标记做**打印式二分** ✓（Catch2 的 stdout 被缓冲吞掉 ✗，`warn` 走 stderr 可见 ✓）⇒ 两行标记直接锁定 ✓。

**边界**：`KHR_texture_transform` / `userData` / JPEG **输出**（解码支持 ✓）不做；`texCoord` 只按默认 `TEXCOORD_0` ✓；mip 策略仍归引擎侧 ✓；`samplers` 单采样器（引擎材质只有一个 ✓，多处不同 ⇒ warn 并保留先取者 ✓）。

---

## [v5 C9] 口径清扫：散文层 `PLS`/`pls` → `asg`（145 文件）/ Prose-Wide Naming Cleanup

**日期**：2026-09-25 ｜ **依据**：C2 改名（`446a329`）的收尾 + C2.5（shader 改名）的前置。

**规则**（只动**正文**层；一次性脚本，幂等）：`\bPLS\b` → `asg`、`\bpls\b` → `asg`、`pls_d.dll` → `asgd.dll`。**按词边界** ⇒ `_` 是词字符 ⇒ `pls_abi` / `PLS_IBL_*` / `pls_tests` / `pls_scenegraph` 等**标识符与 shader ABI 天然免疫** ✓；**排除** `CHANGELOG.md`（改它等于改写历史 ✗）与 `docs/planning/archive/`（历史归档 ✗）。

**判据**
- 145 文件 / **+781 −781**（逐行等量替换 ✓ 无整块重写 ✓）；残留 `PLS = 0`、`pls = 0` ✓；B 桶（shader ABI 文件）**31 → 31**（未触碰 ✓）。
- 门禁 `ctest --preset default -LE gpu` ⇒ **13/13** ✓（纯注释/文档改动，无构建语义影响）；脚本再跑一次 ⇒ `changed = 0`（幂等 ✓）。

🧭 **两个过程中的真坑（都值得单记）**
1. **"假残留"：二进制被当正文** —— 检查原用 `git grep -l` ⇒ 把 `asg_data_bridge/resource/model/gltf/ToyCar/.../ToyCar_occlusion_roughness_metallic.png`（**PNG 二进制**，压缩字节里恰好含 ASCII `pls`）算作正文命中 ⇒ 残留**永远显示 `pls = 1`** ✗；若无人追问，很可能有人去"修"这个资产 ✗。修法：`git grep -I`（跳过二进制 ✓）。启示：**断言口径必须区分"正文"与"资产"** ✓。
2. **27 个头文件首轮写不进去**（`failed = 27`，退出码 `ERROR_SHARING_VIOLATION(32)`）—— 属性非只读 ✓、`F:` 为本地盘 ✓，且**读得到、写不了** ⇒ 判定为**活进程持独占写句柄** ✓（现场进程画像：`clion64` + `clangd` + JCEF 均在运行 ✓）。关掉 IDE 后重跑 ⇒ `changed = 27 / failed = 0` ✓。启示：**批量改写前先确认没有索引器/IDE 持有句柄**，报告要区分"未改"与"改了但没生效" ✓。

**边界**：只扫**词边界**形态 ⇒ 带 `pls_` 前缀的旧标识 / 仓名 / 产物名（`pls_tests`、`pls_scenegraph`、`pls_SHADER_DIR`、`pls_RUNTIME_DIR`…）**未动** ✓ —— 与 **C2.5（8 个 `pls_*` shader 文件 + ABI 符号）**一并收口；shader ABI（`pls_abi` / `pls_slices` / `PLS_IBL_*`）属 **D82 冻结契约** ⇒ 改名验收必须含 **GPU 四端对拍** ✓。清扫脚本是**一次性工具**（`.ai_scratch/`，未入库 ✓）。

---

## [v5 C10] shader ABI 改名：`pls_*` → `asg_*`（8 文件 + 全部 ABI 符号）/ Shader ABI Rename

**日期**：2026-09-25 ｜ **依据**：C2 改名（`446a329`）的收尾 + `decisions.md` D80/D82 —— D82 冻结的是**符号签名与语义**，不是名字本身，故本次是**纯改名**。

**变更**（零语义改动；40 文件）
- **文件**（`resources/shaders/`，`git mv`）：`pls_abi.hlsli` → `asg_abi.hlsli`、`pls_abi_gl.hlsli` → `asg_abi_gl.hlsli`、`pls_ibl.hlsli` → `asg_ibl.hlsli`、`pls_psinput.hlsli` → `asg_psinput.hlsli`、`pls_psinput_gl.hlsli` → `asg_psinput_gl.hlsli`、`pls_ps_modern.hlsl` → `asg_ps_modern.hlsl`、`pls_ps_gl.hlsl` → `asg_ps_gl.hlsl`、`pls_ps_gl_cull.hlsl` → `asg_ps_gl_cull.hlsl`。
- **符号**：`PlsPSInput` → `AsgPSInput`、`PlsFragmentIn` → `AsgFragmentIn`、`pls_material` → `asg_material`、`pls_sample_*` → `asg_sample_*`、`pls_pbr` → `asg_pbr`、`pls_light` → `asg_light`、`pls_ibl_ambient` → `asg_ibl_ambient`、`pls_slices` → `asg_slices`、`PLS_IBL_PREFILTERED_MIP_LEVELS` → `ASG_IBL_PREFILTERED_MIP_LEVELS`。
- **契约真源同步**：`backend/shader_contract.h` 的 include 名（`k_psinput_include` / `k_abi_include` / `k_abi_gl_include`）、结构体名（`k_psinput_struct`）、包装源名（`k_abi_wrapper_*`）、白名单 `k_t1_symbols[]`、禁用项 `k_abi_internal_slices` ⇒ 加载器按新名校验 ✓；`shader_contract.md` 新增 **§14 迁移表** ✓。

**判据（已过）**
- ABI 残留自检 **12 类全 0** ✓（`PlsPSInput` / `PlsFragmentIn` / `pls_material` / `pls_sample_` / `pls_pbr` / `pls_light` / `pls_slices` / `pls_abi` / `pls_ibl` / `pls_psinput` / `pls_ps_` / `PLS_IBL`）；改动 **40 文件 / failed = 0** ✓。
- **越界族完好**（刻意的）✓：`pls_tests`(7) / `pls_gltf_*`(2) / `pls_uuid`(7) / `pls_kinds`(9) / `PLS_SHADER_PATH`(5) / `pls_toon_ramp`(2) 一一未触碰 ✓。
- 非 GPU 门禁：`ctest --preset default -LE gpu` ⇒ **13/13** ✓（纯改名，构建语义无变化）。
- **历史面零改写** ✓：`CHANGELOG.md` / `docs/verification/` / `docs/decisions/` / `docs/audit/` 保留旧名 ⇒ 它们记录的是"当时的名字" ✓。

**GPU 判据（已过，2026-09-25）**：`ctest --preset default -L gpu` ⇒ **100% passed, 0 failed out of 31**（215 s ✓；含 `gpu_t1` / `gpu_t1_mt` / `gpu_t1mr` / `gpu_t2a` / `gpu_t2b` / `gpu_neg_typo` / `gpu_neg_forbidden` / `gpu_gl_rejects_t2` / `gpu_ibl_*` …）。T1 逐位判据（`--backends vk,d3d12,d3d11,gl --expect-replica match`）：`--scene t1` ⇒ **四端 `[replica] builtin vs t1: max=0`** + `PASSED` ✓；`--scene t1mr`（真 MR 贴图路径）⇒ 同样 **四端 max=0** ✓；跨实现 `vk vs gl` PASS ✓。

🧭 **首跑踩到的操作陷阱（值得记）**：GPU 组 31 例**全部依赖** `scene_diff` / `dg_array_probe` / `ibl_probe`，而本构建树此前只编过 `pls_tests` ⇒ 直接 `ctest -L gpu` 得 **31/31 `Not Run`** ✗ —— **看着像 31 个失败，其实一个都没跑** ✓（ctest 只报"找不到可执行文件"）。必须先 `cmake --build --preset default`（全量 ✓）。另：exe 若"无需重链接"，`POST_BUILD` 不会重跑 ⇒ 部署目录 `bin/Debug/shaders/` 可能仍是旧名 ✗ ⇒ 本次手动同步一次（等价 `copy_directory` ✓）后再跑 ✓。

🧭 **两个过程记录**
1. **清理过滤器开太宽（操作失误，已恢复）**：清"部署目录旧名残留"时用了 `.build` **全树** glob `pls_*` ✗ ⇒ 连带删掉 `pls_tests.exe`、其 MSBuild 元数据与测试生成的 gltf 夹具（**全在构建目录内，源码无恙** ✓；重新 `configure` + 重建即恢复 ✓，恢复后 13/13 ✓）。教训：**清理必须先限定到具体目录**，不可全树 glob ✓。
2. **两个"看着像但刻意不动"**：`pls_toon_ramp`（用户侧样例 shader 名）与 `pls_uuid` / `pls_kinds`（**glTF extras 数据键**）不属 ABI 面 ⇒ 改名会破坏用户资产 / 既有 `.gltf` ✗。

**边界（四族单列，各需单独拍板）**：② **测试/产物名** `pls_tests` / `pls_all` / `pls_core` / `pls_io` / `pls_nodes` / `pls_gltf_*`；③ **仓名/目录名** `pls_scenegraph` / `pls_data_bridge` / `pls_examples`（⚠️ roadmap 仓名段仍写 **D80「不改名」** ✗，与现状矛盾 ⇒ 需口径校正）；④ **环境变量/CMake 开关** `PLS_SHADER_PATH` / `PLS_BENCH` / `PLS_DG_INFO` / `PLS_API` / `PLS_USE_DLL` / `PLS_BUILD_DLL`（对外配置面，破坏性）；⑤ **数据键** `pls_uuid` / `pls_kinds`。本项**无对应 roadmap 行**（属 D80/D82 命名口径的收尾）。

---

## [v5 C11] 配置面改名：`PLS_*` → `ASG_*`（**不兼容旧名**）/ Config-Surface Rename

**日期**：2026-09-25 ｜ **依据**：C10 后遗留的族④；用户拍板「**不兼容旧名**」。

**关键事实（先实测再动手）**：**代码侧早在 C2 就已是 `ASG_*`** ✓ —— `include/asg/export.h` 用 `ASG_BUILD_DLL`/`ASG_USE_DLL` 判定导出宏 `ASG_API` ✓；`shader_loader.cpp` 读 `ASG_SHADER_PATH` ✓；`modern_path.cpp`/`gl_compat_path.cpp` 读 `ASG_BENCH` ✓；`render_engine.cpp` 读 `ASG_DG_INFO` ✓；`cmake/validate_gltf.cmake` 设 `ASG_TEST_OUTPUT_DIR` ✓。**残留全部在文档/README** ✗ ⇒ 本次是**文档对齐**，**零运行时改动** ✓（故无需 GPU 组 ✓）。

**变更（17 文件）**：`AGENTS.md`（导出宏 / 构建宏 / `pls_SHADER_DIR`·`pls_RUNTIME_DIR` 实为包变量 `asg_*` ✓）、`cmake/consumer_template/README.md`、`asg_scene_graph/tests/README.md`、`docs/reference/{env_variables,shader_contract}.md` + `vsg_migration/*`(6)、`docs/planning/{roadmap_v5,capability_plan,gltf_export_modes,repo_readmes,auxiliary_split}.md`、`docs/troubleshooting/gl_backend.md`。映射：`PLS_API`→`ASG_API`、`PLS_BENCH`→`ASG_BENCH`、`PLS_DG_INFO`→`ASG_DG_INFO`、`PLS_SHADER_PATH`→`ASG_SHADER_PATH`、`PLS_TEST_OUTPUT_DIR`→`ASG_TEST_OUTPUT_DIR`、`PLS_GLTF_VALIDATOR`/`PLS_REQUIRE_GLTF_VALIDATOR`→`ASG_*`、`PLS_SHADER_SOURCE_DIR`→`ASG_SHADER_SOURCE_DIR`、`PLS_BUILD_DLL`/`PLS_USE_DLL`→`ASG_*`、`pls_deploy_shaders`→`asg_deploy_shaders`、`pls_SHADER_DIR`/`pls_RUNTIME_DIR`/`pls_DIR`/`pls_VERSION`→`asg_*`、`FETCHCONTENT_SOURCE_DIR_PLS_SCENEGRAPH`→`.._ASG_SCENE_GRAPH`。

**判据**：族④ 残留**逐 token 全 0** ✓（13 类；**文档面仅"迁移表"**按设计保留旧名 ✓）；`ctest -LE gpu` ⇒ **13/13** ✓；`-L doc` ⇒ **1/1** ✓。**"不兼容旧名"**已写进 `env_variables.md` 新增的迁移节（旧名设了没有任何效果 ✓）。

**边界**：历史面**保留旧名** ✓（`CHANGELOG.md` / `docs/planning/archive/` / `docs/verification/` / `docs/decisions/` / `docs/audit/` —— 记的是当时的名字 ✓，如 `decisions/backlog.md` 的讨论引文 ✓）。仍单列：**族⑤** 数据键（`pls_uuid`/`pls_kinds`，改即破坏既有 `.gltf` ✗）；**族②**（`pls_tests`/`pls_gltf_*`）与 **族③**（仓名 `pls_scenegraph`/`pls_data_bridge`/`pls_examples`、目录名 `pls_project`）待各自处理 ✓。`shader_contract.md §8` 的 `#ifdef PLS_GL` 是**举例用的假想宏**（仓内无此宏 ✓）⇒ 刻意保留 ✓。

---

## [v5 C12] 测试/产物名收口：`pls_tests` / `pls_<域>` / `pls_gltf_*` → `asg_*` / Test & Fixture Naming

**日期**：2026-09-25 ｜ **依据**：C11 后遗留的**族②**（纯仓内名 ✓ 无外部所有者 ⇒ 改名零兼容风险 ✓）。

**变更（9 文件）**
- **测试目标与用例名**：`pls_tests` → **`asg_tests`**；四组用例 `pls_all`/`pls_core`/`pls_io`/`pls_nodes` → **`asg_all`/`asg_core`/`asg_io`/`asg_nodes`**。
- **glTF 夹具基名**：`pls_gltf_*` → **`asg_gltf_*`**（51 处 ✓）：写侧 `tests/io/gltf_test.cpp` 与**外部校验**侧 `tests/CMakeLists.txt` 的 `-DASSET=` **同步改** ✓（两侧不同步就是 7 条 external 直接红 ✗）。
- **样例 shader 辅助函数**：`pls_toon_ramp` → **`asg_toon_ramp`**（`user/common.hlsli` + `user/example_ps.hlsl`）—— C10 边界里"刻意不动"的这一项**至此收口** ✓。
- 落点：`tests/CMakeLists.txt`、`tests/io/gltf_test.cpp`、`tests/README.md`、`cmake/validate_gltf.cmake`、`AGENTS.md`、`docs/planning/{roadmap_v5,target_format_mapping}.md`。

**判据**
- **用例集合不变**：`ctest -N` ⇒ `Total Tests: **44 → 44**` ✓（只换名字，不换集合 ✓）。
- 非 GPU：`ctest -LE gpu` ⇒ **13/13** ✓（含 7 条**外部校验** ⇒ 夹具基名改名**端到端**已验证 ✓）。
- GPU 四端：`ctest -L gpu` ⇒ **31/31**（186 s ✓；`gpu_t2a`/`gpu_t2b` 会**实际编译**改名后的样例 shader ⇒ 覆盖 `asg_toon_ramp` ✓）。
- 族② 残留（历史面之外）**逐 token 全 0** ✓；越界族未触碰 ✓（`pls_uuid`/`pls_kinds`/`pls_scenegraph`/`pls_project`/`pls_data_bridge`/`pls_examples`）。
- 产物换名：`bin/Debug` 由 `pls_tests.exe` 换成 **`asg_tests.exe`** ✓（旧名已删 —— 清理**限定到目录** ✓，不再全树 glob ✓）。

**边界**：历史面保留旧名 ✓（`CHANGELOG.md` / `archive` / `verification` / `decisions` / `audit`）。仍单列：**族⑤** 数据键（`pls_uuid` / `pls_kinds` ⇒ 需**兼容策略**拍板）；**族③** 仓名与目录名（`pls_scenegraph` / `pls_data_bridge` / `pls_examples` / `pls_project`，含 roadmap 里 **D80「不改名」**的陈旧叙述 ✓）。

---

## [v5 C13] glTF extras 保留键改名：`_pls_uuid`/`_pls_kinds` → `_asg_uuid`/`_asg_kinds` / glTF extras Keys

**日期**：2026-09-25 ｜ **依据**：族⑤ 收口（命名线最后一族"代码内"的名字）。

**先评估、后动手 —— 结论：直接改，不需要兼容层** ✓（我原先"改即破坏既有 `.gltf`"的判断被实测推翻 ✗）：
| 核查项 | 实测 |
|---|---|
| 全仓提到旧键的文件 | **12 个，全是自家** code / tests / docs ✓ |
| 资产文件（`.gltf`/`.glb`/`.bin`/`.obj`/`.png`，`git grep -a`） | **0 命中** ✓ ⇒ ToyCar 等外部资产**不含旧键** ✓ |
| 读侧对"缺键"文件 | 这条路径**本就存在**（第三方 glTF 都缺键 ✓，`gpu_rg_toycar_*` 一直在跑 ✓）⇒ 旧 asg 导出退化为同一路径（丢 extras 侧身份/类型保真 ✓，**不报错** ✓） |
| 读写实现 | 全走常量（`kExtrasUuidKey` / `kExtrasKindsKey` ✓）⇒ 改名 = 2 个常量 + 注释/告警文案 ✓，**零逻辑改动** ✓ |

**变更（10 文件）**：`_pls_uuid` → `_asg_uuid`、`_pls_kinds` → `_asg_kinds`（`core/asset.h` · `io/extras.h`〔`kExtrasKindsKey`〕· `io/gltf.h`〔`kExtrasUuidKey`〕· `io/gltf.cpp` · `io/gltf_read.cpp` · `tests/io/{extras_test,gltf_test}.cpp` + 3 篇文档）；`shader_contract.md §14` 的"族⑤ 仍单列"更正为**已收口** ✓。

**判据**：旧键代码面 **0 残留** ✓；`ctest -LE gpu` ⇒ **13/13** ✓（`asg_all`/`asg_io` 的 extras 往返 + 7 条 external = "写新键 / 认新键"的端到端判据 ✓）。**不需 GPU** ✓（只影响读写侧；`gpu_rg_toycar_*` 读的资产不含这些键 ✓）。

🧭 **过程记录（本项代价最大的一条 —— 文件句柄）**：4 个核心文件被 **`clion64` 内 CodeBuddy 插件文件层**持 deny-write 句柄 ⇒ **改 ✗ / 删 ✗ / 换名 ✗ 全堵**；甚至 **CLion 自己的编辑器也存不进** ✗ —— 这条正是"凶手是插件而非 IDE 本身"的铁证 ✓。已排除：只读属性 ✗、`clangd` ✗（杀掉后 IDE 自启 ✓ 无效）、"写临时文件 + 删除换入" ✗（持有者连 `FILE_SHARE_DELETE` 都不给 ✓）。**三条教训**：① 批量改写前先确认编辑器与插件已退出 ✓；② 遇 `ERROR_SHARING_VIOLATION` 先用 **`resmon` →「关联的句柄」点名持有者** ✓，不要在锁上反复重试 ✗；③ 改写脚本必须**对占用失败自我保护**（本次给 `finish_family5.bat` 加了"占用即自动回退" ✓，避免留下半改红状态 ✗ —— 那一轮 9/13 红就是这么来的 ✓）。

**边界**：历史面保留旧键 ✓（`CHANGELOG.md` / `archive` / `verification` / `decisions` / `audit`）。命名线仅剩 **族③**（仓名 `pls_scenegraph` / `pls_data_bridge` / `pls_examples`、目录名 `pls_project` + roadmap 里 **D80「不改名」**的陈旧叙述 ✓）。

---

## [v5 C14] 族③ 收口：活文档仓名校正 + 推翻 D80「不改名」/ Repo Names in Live Docs

**日期**：2026-09-25 ｜ **依据**：命名线最后一族（③ 仓名 / 目录名）的**文档部分**（目录改名仍待执行 ✓）。

**变更（8 文件，纯文档）**
- 活文档里的旧仓名统一为现行名：`pls_scenegraph` → `asg_scene_graph`（16 处 ✓）、`pls_data_bridge` → `asg_data_bridge`（35 处 ✓）、`pls_examples` → `asg_examples`（14 处 ✓）。落点：`AGENTS.md`、`docs/README.md`、`docs/planning/{repo_readmes,capability_plan,roadmap_v5}.md`、`docs/reference/vsg_migration/08_io_mapping.md`、`docs/troubleshooting/gl_backend.md`。
- **两处语义纠错**（改名本身改不出来的 ✗）：① `AGENTS.md`/`repo_readmes.md` 把桥的**命名空间**写成 `pls_data_bridge::` ✗ ⇒ 真名 **`asg::db`** ✓（桥 CMake 实证：`project(asg_data_bridge)` / `NAMESPACE asg_data_bridge::` / 公共头 `namespace asg::db` ✓；CMake 目标为 `asg_data_bridge::asg_data_bridge` ✓ 保持不动 ✓）；② `roadmap_v5` 的 **D80「命名沿用…→ 不改」** 已被现实推翻 ✗ ⇒ 改成"**已被推翻（2026-09-25 口径校正）**"并指向 C2 + C10~C14 ✓，同时把"工作副本目录名 `pls_project` → `asg_engine` **待改**"单列清楚 ✓。

**判据**：活文档三仓名残留 **逐 token 全 0** ✓；`ctest -LE gpu` ⇒ **13/13** ✓（纯文档 ⇒ 无构建语义影响 ✓）；`pls_project`（4 处 ✓）与历史面**刻意保留** ✓。

**边界（命名线正式收口）**：族 ① ② ④ ⑤ 全部 ✅（C10~C13 ✓），族 ③ 的**文档部分** ✅（本项 ✓）；**目录改名**（`pls_project` → `asg_engine`）仍待用户在切换工具时执行 ✓（根 `README.md` 已写明"当前名 / 计划名" ✓，与仓库 URL 无关 ✓）。历史面保留旧名 ✓（`CHANGELOG.md` / `planning/archive/` / `planning/roadmap_v4.md` / `verification/` / `decisions/` / `audit/`）。

---

## [v5 C15] docs 链接「零悬空」断言（V5.4.2）/ Dangling-Link Gate

**日期**：2026-09-28 ｜ **依据**：`roadmap_v5` V5.4.2（"搬迁后全量查 docs 链接（可加**零悬空**断言）"）。

**变更**：新增 `cmake/check_doc_links.cmake`，并在伞仓 `CMakeLists.txt` 注册用例 **`doc_links`**（label `doc`，与 `doc_changelog_length` 并列 ✓）。扫 `README.md` / `AGENTS.md` / `docs/**/*.md` 里的**相对 markdown 链接** ⇒ 目标必须真实存在（文件或目录 ✓）。**排除历史面**：`docs/planning/archive/**`、`docs/planning/roadmap_v4.md`、`CHANGELOG.md` —— 它们记的是"当时的结构"，链接失效不是错误 ✓。

**判据**：**45 个活文档 / 21 条相对链接 / 悬空 0** ✓；`ctest -L doc` ⇒ **2/2** ✓（新增 `doc_links`）；`ctest -LE gpu` ⇒ **13 → 14** ✓（纯文本检查 ⇒ 无构建语义影响 ✓）。

**已知边界**（刻意不判，以免误报淹掉真问题 ✓）：① 只查目标**存在性**，不查 `#anchor` 是否存在；② **不查反引号里的路径**（`` `src/x.cpp` `` 在叙述里常指历史位置 ✓，判它会产生数百条误报 ✗）；③ 含空格的链接目标跳过（多为示例 / 命令片段 ✓）。

🧭 **两个真坑（都值得记）**
1. **护栏假设是错的** ✗：我最初拿"链接数应有上百，少于 50 就 FATAL"当自检 —— 但本仓文档习惯把路径写在**反引号**里 ✓，markdown 链接实测只有 ~20 条 ⇒ 自检一上来就误报 ✗。改为"下限 10 + 脚本头写明语料量级" ✓，并删掉基于错误假设的合成样例自检 ✓。
2. **`MATCHALL` + `\1` 在同一行多链接时会串位** ✗✗：它把同一行**第二个**链接的目标并进第一个 ⇒ 于是拿一个**不存在**的路径去判存在性 ⇒ **假红**（报 `README.md:39 → docs/planning/capability_plan.md  CHANGELOG.md` ✗，而两个目标其实都存在 ✓）。改为 `](` → 下一个 `)` 的**确定性手工扫描** ✓ ⇒ 链接数 **20 修正为 21**（被吞的那条回来了 ✓）、悬空 0 ✓。**教训**：断言里的"提取"要尽量确定性 ✓；失败报告必须打印**实际判过的路径**（本次正是靠 `[tried …]` 一眼看穿 ✓）。

**边界**：V5.4.1（总集 FetchContent）未做 ⇒ 本项只落"链接修订 + 断言"两个可独立完成的部分 ✓；断言**不做**锚点检查（留待有真实需求时再议 ✓）。

---

## [v5 C16] 修正 `check_changelog` 的正文行切分（`list()` 会切分 / 丢项）/ Line-Splitting Fix

**日期**：2026-09-28 ｜ **依据**：C15 提交后 `doc_changelog_length` 变红 ✗ —— 查实是**断言脚本自身的 bug** ✗（与新内容无关 ✓）。

**症状**：`行数自检不一致（切分 1530 vs 换行 1533）` ⇒ 判据**全体失效**（宁可红也不假绿 ✓，但判据失效本身要修 ✓）。

**实测根因**（同一份 CHANGELOG，四口径并测 ✓）
| 口径 | 数字 |
|---|---|
| 真实行数（PowerShell 独立核 ✓） | **1533** 行 / 1532 换行 ✓ |
| 文件里 ASCII 分号数 | **7** ✓ |
| 旧"手工切行"（不替换分号 ✗） | **1537** = 1530 + 7 ⇒ 每个 `;` 把一项**切成两半** ✗ |
| 旧"手工切行"（分号 → 占位符 ✗） | **1530** ⇒ `list()` **自己丢 3 项** ✗ |

⇒ `list()` 在这份内容上**双向都不可靠** ✗（既按 `;` 切、又丢项 ✓）—— 与 C4 记过的 `file(STRINGS)`（CJK 行切换错 ✗）同类 ✓。

**变更**：`cmake/check_changelog.cmake` **重写为单遍扫描** ✓ —— 不再建"正文行列表" ✗，只维护「当前行号 / 最后一个有效行号 / 标题队列」；判定语义（每步 ≤ 30 行、剔除尾部空行与 `---`）与提示文案**完全保留** ✓；文件头把 4 条实测教训写成"改本脚本务必保留"的约束 ✓（含"不要用 `list()` 切正文行"、"不要用 `REGEX MATCHALL "\n"` 数换行"—— 后者实测少算 4 个 ✗）。

**判据**：`check_changelog: 79 步 / 共 **1533** 行 | 最大 **29** 行 / 上限 30 行 | OK` ✓；`ctest -L doc` ⇒ **2/2** ✓；`ctest -LE gpu` ⇒ **14/14** ✓（HEAD 恢复绿 ✓）。

**边界**：只改切分方式 ✓，判定标准**未动** ✓。本项与 C15 的第 2 条属同一类教训 ✓：断言里的"**切分 / 提取**"必须用确定性手法 ✓，并让失败报告打印**实际判过的对象** ✓。

---

## [v5 C17] 仓规补两条实测教训（句柄 / 断言切分）/ Two Hard-Won Rules

**日期**：2026-09-28 ｜ **依据**：命名线收口（C9~C16）里**代价最大**的两类坑。

**变更**：`AGENTS.md` **§7 新增第 10 条**"批量改写前先确认没有进程持有句柄" ✓（先 `resmon` →「关联的句柄」**点名持有者** ✓、不要在同一把锁上重试 ✗、脚本要对占用失败**自我保护 + 自动回退** ✓、判据要区分"**占用失败**"与"**内容未变**" ✓）；**§9「工作方式收敛」新增第 4 条**"切分 / 提取必须确定性" ✓（三条禁令 + 正确样板 `check_changelog.cmake` 单遍扫描 ✓；两条硬要求：失败报告打印**实际判过的对象** ✓、断言要有**与语料无关的自检** ✓）。

**判据**：`ctest -L doc` ⇒ **2/2** ✓（`doc_links` 也扫 `AGENTS.md` —— 本次未新增悬空链接 ✓）；`ctest -LE gpu` ⇒ **14/14** ✓（纯文档 ⇒ 无构建语义影响 ✓）。

**边界**：两条都是**实测得来**的约束 ✓（C13 的句柄三轮 ✗、C15/C16 的 1530/1537/1533 ✗），不是理论顾虑 ✓；只写原则与样板 ✓，过程细节留在 C13/C15/C16 ✓。

---

## [v5 C18] 修正 shader 加载器的 ABI 符号扫描前缀（C10 漏改）/ ABI Symbol Scanner Prefix

**日期**：2026-09-28 ｜ **依据**：GPU 组复跑（C17 之后）⇒ **30/31** ✗ —— 唯一失败 `gpu_neg_typo` 是**真缺陷** ✗（不是环境噪声 ✓）。

**根因**：`shader_loader.cpp:414` 的"未知 ABI 符号"扫描前缀仍是 `pls_` ✗ —— C10 把它上下的白名单都改成了 `asg_*` ✓，唯独这个**字面量**漏了 ✗ ⇒ 扫描器永远匹配不到 ✓ ⇒ **拼错的 ABI 符号不再被加载期拦下** ✗ ⇒ 只能等 DG 编译期报错 ✗，而契约要求**加载期 rejected** ✓。实测日志：`vk 'user/_bad_typo.hlsl': state=not-requested but expect rejected -> FAIL` ✓。

**变更**：前缀 → `asg_` ✓（与 `shader_contract.h` 白名单同源 ✓，注释写明"必须同源 ✓"）；顺带清扫 **6 个文件 / 11 处**注释里的**裸前缀形态** `` `pls_*()` ABI `` ✗ → `asg_*` ✓。

**判据**：`ctest -R gpu_neg_typo` ⇒ **Passed** ✓；**全量 GPU 组 ⇒ 31/31**（179.96 s ✓）；非 GPU ⇒ **14/14** ✓；代码面 `pls_` 残留 **0** ✓。

🧭 **教训（比这个 bug 更值钱）**：C10 的残留自检列的是**具体符号名**（`PlsPSInput` / `pls_sample_` / `pls_pbr` … ✓），于是**前缀形态**（`pls_*`）与**裸字面量**（`"pls_"`）双双漏网 ✗ —— 而这两者恰恰是**功能性**的那一类 ✗（符号名写错最多是注释错 ✓；前缀写错会让**校验器整个失效** ✗）。规矩（已并入本次清扫脚本的自检 ✓）：**改名 / 清扫的残留自检必须覆盖"前缀 + 裸字面量 + 具体名"三种形态** ✓；并且**每一步都要复跑被它影响的整套门禁** ✓ —— 本次正是"复跑 GPU 组"把它逼出来的 ✓。

**边界**：只改前缀与注释 ✓，白名单 / 校验逻辑未动 ✓；"拼错符号 ⇒ 加载期 rejected"的语义**恢复到 C10 之前** ✓。

---

## [v5 C19] `{Native, Binary}` 落地：2.1 JSON 装进 GLB **v2** 容器 / Native Binary Container

**日期**：2026-09-28 ｜ **依据**：`gltf_export_modes.md` §3 矩阵里最后两格之一（`{Native, Binary}` 原标 🟡）。

**关键更正（先读规范再动手 ✓）**：原守卫的前提是"2.1 的 `.glb` = **GLB v3**（64 位容器）" ✗ —— 但设计文档文首的规范核对原文 ⭐ 写着「**GLB header 的版本号只表示容器版本，与 glTF JSON 版本无关**」✓ ⇒ **`{Native, Binary}` 根本不需要 v3** ✓，复用**已双侧交叉验证**的 v2 码路即可 ✓（v3 只在 >4 GiB 才有意义，且规范 GLB 章**至今未核** ✗ ⇒ 继续显式拒绝 ✓）。

**变更**：`write_gltf` 撤掉"Native + Binary ⇒ 拒绝" ✗；`GlbVersion::V3` 的拒绝**改为与档位无关**（原先措辞是"Compat 档拒" ✓，现在任何档都拒 ✓）；`gltf.h` 契约注释与 `gltf_export_modes.md` §3 矩阵行同步更正 ✓；新增专用用例 ✓（GLB **容器版本 = 2** ✓ + `asset.version == "2.1"` ✓ + JSON/BIN 两 chunk 布局 ✓ + 读回再写**逐字节一致** ✓ + `V3` 仍拒 ✓）。

**判据**：`ctest -R asg_io` ⇒ **Passed** ✓（新用例在其内 ✓）。本步只影响 glTF 读写 ⇒ **不需要 GPU 组** ✓（外部校验器只校 **2.0 / GLB v2** 的 Compat 两档 ✓ 不受影响 ✓）。

**边界**：v3（64 位容器）仍**未实现** ✓（等规范 GLB 章原文 ✓）；`{Native, Packaged}` 仍**阻塞** ✓（TF13：`files` + External Assets ✓）；`glb_version` 的 `Auto` 仍等价于 `V2` ✓。

---

## [v5 C20] 修复 `repo_coupling_audit` 冷配置漏注册：`add_test` 必须在 `include(CTest)` 之后 / Gate Registration Order

**日期**：2026-09-29 ｜ **依据**：本次根 README 审计中的实测发现（此前无任何文档记载）。

**现象（实测，非推理）**：干净配置（`cmake --preset default --fresh`）后 `ctest -N -LE gpu` ⇒ **13** 条，**缺** `repo_coupling_audit`；在同一构建目录**原地再配置一次** ⇒ **14** 条 ⇒ **首次配置静默少一条门禁且不报警** —— 而"首配"恰恰是托管 CI（MD3）的环境形态。

**根因**：顶层 `CMakeLists.txt` 中 V5.1.1 的审计注册块位于 `include(CTest)` **之前** ⇒ 该处 `if(BUILD_TESTING)` 在缓存尚未建立时判**假**（`BUILD_TESTING` 由 `include(CTest)` 定义），且此时 `enable_testing()`（源码根注册点）也尚未被调用。

**变更**：审计注册块移到 `include(CTest)` **之后**（与 `doc_changelog_length` / `doc_links` 同段）；并在「CTest 开关」注释里补上硬约束 —— **本行之后才允许 `add_test`**，附现象与后果。

**判据**：`cmake --preset default --fresh` + `ctest -N -LE gpu` ⇒ **14/14** ✓（修复前同条件为 **13** ⇒ 反证成立 ✓）；`ctest -R "repo_coupling_audit|doc_" -C Debug` ⇒ **3/3 Passed** ✓；审计脚本单跑 ⇒「扫描 6 个 CMake 文件，命中 1 处（全部在允许清单内）」✓（**判据非空转** ✓）。

**边界**：只改注册顺序 —— 审计脚本（`cmake/check_coupling.cmake`）与允许清单**未动** ✓；不涉渲染行为 ✓；`BUILD_TESTING=OFF` 时依旧不注册 ✓（与其余门禁一致）。

---

## [v5 C21] MD1 定论：`tools/` 升格为**第 5 仓 `asg_verification`** / Fifth Repository

**日期**：2026-09-29 ｜ **依据**：用户拍板（原话：「**MD1, 独立第 5 仓, 把这个事儿彻底定下来**」）⇒ `decisions.md` **D96**（**修订 D80 的「四库」为「五仓 + 总集」**、**取代 D79** 的"工具随库留在本仓"、**收口 P8** / `roadmap_v5` **MD1**）。

**为什么不是 `asg_probes`**：命名判据 = **名字必须与身份一致** —— 目录内 6 个目标**只有 2 个是 probe**（其余为对拍回归 / 材质区分 / 并行基准 / 后端排障）⇒ 取 **`verification`**（与仓内既有分工"**代码侧跑出数据 ↔ `docs/verification/` 登记结论**"正好对称）；而**归属未定时不该用仓名前缀**（`asg_*` 在本仓专指"可独立发布单元"）⇒ 先定归属、再定仓名。

**变更（第一段：决策 + 改名 + 仓形态入门）**：
- `tools/` → **`asg_verification/`**（`git mv` 保史）；新增 `README.md`（角色 / 跑法 / 门禁注册 / 依赖 / 与 `docs/verification/` 的分工）与 `LICENSE`（MIT，**五仓同一版权行**，D85）；
- **引用同步 ~40 处**：根 `CMakeLists.txt`（`add_subdirectory` + 注释）、`AGENTS.md`（目录树 / §4 新增本仓条目）、根 `README.md`（仓库构成改**五仓** / 目录树）、`docs/README.md`、`docs/planning/*`、`docs/reference/shader_contract.md`、`docs/troubleshooting/gl_backend.md`、`docs/verification/*` 及各仓 CMake/README 注释；
- **耦合审计自动纳入**（`check_coupling.cmake` 的 glob = `asg_*/`）⇒ 新增 2 处 R2 命中，按**棘轮**规矩登记进允许清单（含理由 + 收口步骤 **V5.6.3**）；
- 文档落档：`decisions.md` **D96** + **P8 收口**；`roadmap_v5` **MD1 由"搁置"改"已定"**、各仓边界改五仓、**新增 §4.3 V5.6（独立化 5 项）**、§4.1 总览与依赖图、§5 验收口径、§8 交接说明与决策状态清单。

**判据**：`cmake --preset default --fresh` → 构建 **EXIT=0**；`ctest -LE gpu` ⇒ **14/14 Passed**（含 `repo_coupling_audit`）✓；审计单跑 ⇒「扫描 **7** 个 CMake 文件（原 **6**），命中 3 处**全部在允许清单内**」✓ —— 原 `tools/` 不在扫描面，改名后**自动进入**。

**边界（明确未做）**：**第二段 = 独立化**（顶层 `project(asg_verification)` 双形态 + `CMakePresets.json` + `vcpkg.json` + 独立 configure/build 验收）**未做** ⇒ 排入 `roadmap_v5` **V5.6.1~V5.6.5**，依赖 **V5.0.3**（shader 部署对外形态）与 **V5.2.4**（资产归属）。⚠️ **历史面保留旧名**：`CHANGELOG.md` / `archive/` / `roadmap_v4.md` / `audit/` / `decisions` 的历史条目仍写 `tools/`（记的是当时的名字）；`.tools/gltf_validator` 是**另一个**隐藏工具位，**未动**。

---

## [v5 C22] 仓规补第 11 条：一次性脚本的编码与「报错 ≠ 失败」/ Script Encoding & Failure Judgement

**日期**：2026-09-29 ｜ **依据**：本次分步提交（C19 / C20 / C21）过程中写一次性脚本时的实测事故。

**现象**：`write_to_file` 产出的**无 BOM** UTF-8 `.ps1`（内含中文 `Write-Output`），用 `powershell -NoProfile -ExecutionPolicy Bypass -File` 执行时在**收尾格式化处**报 `Error formatting a string: Input string was not in a correct format`，错误信息里的中文显示为 `淇濈暀`（= UTF-8 字节被按 GBK 解读）；而**动作本身已完成且正确**（截断结果与备份行数 **1598 / 1632** 可核，段落标题齐全）。

**根因**：Windows PowerShell 5.1 的 `-File` 对**无 BOM** 文件按**当前 ANSI 代码页**（本机 936）解析 ⇒ 脚本内中文字面量乱码；与 CMake 的 `/utf-8`、MSVC 的 C4819 **同源**，只是另一个面。

**规矩（已写进 `AGENTS.md` §7-11）**：① AI 一次性脚本**输出一律 ASCII**，中文只放数据文件；② 必须写中文则给脚本**加 BOM** 并在头注释写明；③ **逻辑锚点只用 ASCII**（乱码也不影响动作确定性）；④ **报错 ≠ 失败** —— 必须另查实际产物（**只信产物，不信退出码与日志**），与 §7-10「占用失败 vs 内容未变」同源。

**判据**：`ctest -R doc_` ⇒ **2/2 Passed**（`doc_links` 会扫 `AGENTS.md`，本次未新增悬空链接）；纯文档改动 ⇒ 无构建语义影响。

---

## [v5 C23] `asg_verification` **独立可构建**落地（V5.6.1/2/4/5）/ Fifth Repo Standalone Build

**日期**：2026-09-29 ｜ **依据**：`roadmap_v5` §4.3 **V5.6**（MD1 定论 = 独立第 5 仓，`decisions.md` **D96**）第二段。

**变更**：`asg_verification/CMakeLists.txt` 改为**双形态**（`project(asg_verification 0.1.0)` + C++20 + `/utf-8` + 运行期产物目录 + `include(CTest)`；`asg` / `asg_data_bridge` 总集内复用、独立时 `find_package`；自带 `asg_verification_deploy_shaders()` 取代伞仓的 `asg_deploy_shaders()`；`DILIGENT_INSTALL_DIR` **显式必填** FATAL）；新增自带 `CMakePresets.json`（`VCPKG_ROOT` / `ASG_PREFIX_PATH` / `DILIGENT_INSTALL_DIR` 走环境变量）与 `vcpkg.json`（`glfw3` + `assimp` —— 后者因桥仓包配置 `find_dependency` 它）；资产改走 `ASG_VERIFICATION_ASSET_DIR` 且**缺失即跳过并打印原因**；伞仓开关 `ASG_BUILD_TOOLS` → **`ASG_BUILD_VERIFICATION`**（不兼容旧名，同 C11 口径）。

**判据（实测）**：**独立** configure **10.6s** → build **EXIT=0**（6 目标全产出）→ `ctest -N` 注册 **31** 条 `gpu` 用例；运行目录含 `shaders/`（20 = 契约 18 + fixtures 2）与 `ToyCar/`；**总集回归** configure ✓ / build **EXIT=0** / 非 GPU **14/14** / GPU 组 **31** 条不变。

**边界**：**V5.6.3 资产归属未收口**（依赖 **V5.2.4**）—— 现默认仍取桥仓源码树的 `resource/`（耦合审计允许清单已由 2 条收敛为 1 条）；`gpu` 组不进托管 CI（MD3）。

---

## [v5 C24] 资产口径定案（D97）：默认资产 = `ToyCar`；高细节走外部档；缺失即跳过 / Asset Policy

**日期**：2026-09-29 ｜ **依据**：用户拍板（原话「**那就用 ToyCar 作为默认资产**」）⇒ `decisions.md` **D97**（收口 `roadmap_v5` **V5.2.4** 的口径部分与 **V5.6.3** 的大半）。

**为什么不是 DamagedHelmet**（实测推翻两个前提）：① **它不小** —— 内嵌态 **4.8 MB** / 分离态 **3.6 MB**，与 ToyCar **5.56 MB** 同级；② **它许可更脏** —— 随附 `LICENSE.md` 把"模型文件"组列成 **CC-BY-4.0 与 CC-BY-NC-4.0 并列**（**含非商业**），而同生成器产出的 ToyCar / FlightHelmet 都是**单条 CC0**。**更关键**：本引擎**只消费 3 个贴图通道**（baseColor / MR / emissive）+ 顶点法线 ⇒ **换资产凸显不出更多 PBR**（FlightHelmet **14.58 MB** 却**缺 emissive**，且其 normal/AO 我们不消费；DamagedHelmet 的 AO 同）。

**变更**：`asg_verification/CMakeLists.txt` 新增 `ASG_VERIFICATION_HIFI_MODEL`（可选外部档，默认空）+ `_have_toycar` 判定，把**全部 5 条**依赖资产的用例改为**条件注册**（原先只 guard 了 2 处 ⇒ `gpu_t1mr` / `gpu_rg_toycar_t0,t4` / `gpu_blob_criterion` 在资产缺席时会**假红**）；`WILL_FAIL` 元断言清单随之条件化；本仓 `README.md` 补资产节；`roadmap_v5` 的 V5.2.4 / V5.6.3 状态更新。

**判据（实测三档 A/B/C）**：资产在位 ⇒ `gpu` 组 **31** 条；`-DASG_VERIFICATION_ASSET_DIR=<不存在>` ⇒ **26** 条（−5），且三条跳过原因各打印一次 ✓；再设 `-DASG_VERIFICATION_HIFI_MODEL=<DamagedHelmet.gltf>` ⇒ **27** 条（`gpu_hifi` 在列）✓。

**边界**：资产**物理位置**（现随桥仓 `resource/`）与 **female02 许可声明**（来源 three.js / MIT，仓内无声明）**仍未收口** ⇒ 归 **V5.2.4 剩余项**；DamagedHelmet 上游 `metadata.json`（用于定案 NC 语义）因**网络不可达**待核。

---

## [v5 C25] `AGENTS.md` 事实审查：9 处过期陈述校正 / AGENTS Fact Audit

**日期**：2026-10-03 ｜ **依据**：用户要求「挨个审查」（继根 `README.md` 之后的第二份）。AGENTS.md 是 AI 协作的**唯一入口**，过期陈述会持续误导后续会话。

**最重要的两处（会直接导致错误决策）**：
- **§5 依赖管理**：原写「**目前只集成 DiligentCore**，后续按需扩展 Tools/FX」—— 与 **D89** 直接矛盾：**DiligentFX 已集成**（`src/backend/ibl_cache.{h,cpp}` 调 `PBR_Renderer::PrecomputeCubemaps`；`src/CMakeLists.txt` 真链 `DiligentFX.lib`）。正确口径 = **Core + FX（仅 IBL 预计算）**；**DiligentTools 仍未集成**（D89「已核前置 ②」已核不需要）。
- **§3 目录结构**：整棵树仍是**拆仓前**形态 —— 树里 `include/` / `src/` / `examples/` / `tests/` 直挂根下，**实测这四个路径都不存在**（分别在 `asg_scene_graph/` 与 `asg_examples/`），且树里**缺 `asg_scene_graph/` 这一层**。已**重写为五仓形态**（「总集树 + 库本体内部树」两段），并补齐 `cmake/` 真实 4 个模块、`docs/planning` 的**现行 `roadmap_v5.md`** 等 8 个文件、`docs/decisions/decisions.md`（总账）。

**其余 7 处**：§2 当前阶段（「下一里程碑 = 四库拆分」→ **五仓 + v5 推进中**；`gpu` 组 15 → **31**、全量 18 → **45**）；§7-1 通读清单指向 `roadmap_v4`（→ 现行 **`roadmap_v5`**）；§8 常用命令的用例数（3+15=18 → **14+31=45**）与 `tests/` 路径（→ `asg_scene_graph/tests/`）；§8 `find_package` 目标名 `asg::asg` → **`asg::scenegraph`**（实测 `EXPORT_NAME scenegraph` + `NAMESPACE asg::`）；§1-4 功能域清单补 `state/ui/app`（现 **8 域**）；§9 总账范围 `D1~D90` → **`D1~D97`**；§9「当前规划」行改为 **五仓 + 总集（D96）**。

**判据**：`ctest -R doc_` ⇒ **2/2 Passed**（`doc_links` 扫 `AGENTS.md`，无新增悬空链接）；纯文档改动 ⇒ 无构建语义影响。

**边界**：只改**事实陈述**，规则条款（§1 开发准则 / §6 编码规范 / §7 工作约定）**一字未动**；历史面（`CHANGELOG.md` / `archive/` / `roadmap_v4.md` / `decisions` 历史条目）不回溯。

---

## [v5 C26] V5.2.4 资产归属落地：各归消费仓、桥仓回归纯代码 / Assets Per Consumer Repo

**日期**：2026-10-08 ｜ **依据**：`roadmap_v5` **V5.2.4**（`decisions.md` **D97** 的两项剩余：资产物理位置 + female02 许可声明）。

**定案（用户拍板）**：**各消费仓自带** —— `ToyCar` / `female02` 随**验证仓**；**桥仓不再持资产**（纯代码）；
**示例侧弃用 `female02`**。理由：彻底解耦、零跨仓相对路径 —— 而跨仓路径正是 `repo_coupling_audit` 豁免清单的**唯一来源**。

**实测前提（决定了 female02 不能随手删）**：`ToyCar` 的 `TEXCOORD_0` 实测 **U/V 全在 [0,1]**
（3 mesh：U 0.002~0.978 / V 0.002~0.996）⇒ **替代不了** `female02` 在 `gpu_uv_tiled` 里的作用
（该用例判据 = "资产必须带超出 [0,1] 的 UV"，守卫 `troubleshooting/gl_backend.md` §8.16 的 GL 采样器寻址模式 bug）
⇒ **female02 一并随验证仓**（0.71 MB）。

**变更**：① `git mv` 16 文件（**Git 识别为 rename ⇒ 史存**）：`asg_data_bridge/resource/model/gltf/ToyCar`
→ `asg_verification/assets/ToyCar`、`.../obj/female02` → `asg_verification/assets/female02`；桥仓 `resource/` 删除；
② 验证仓 `ASG_VERIFICATION_ASSET_DIR` 默认 = `${CMAKE_CURRENT_SOURCE_DIR}/assets`（原指桥仓源码树），
用例路径 5 处同步；③ 示例仓删跨仓 `copy_directory`，改为拷**同仓** `data_bridge_demo/box.obj` →
`model_viewer_demo/`，`model_viewer` 默认模型随之改（保 **V5.3.2**「默认参数即可运行」）；
④ **补 `female02/LICENSE.md`**（three.js / MIT 溯源与声明）；⑤ 文档/注释 12 处 + `check_coupling.cmake` **豁免清零**。

**判据**：① 耦合审计 ⇒「扫描 7 个 CMake 文件，**命中 0 处**」且**不再有"可删除"提示** ✓（改前 = 1 处豁免）；
② `cmake --preset default --fresh` ⇒ GPU 组仍 **31** 条；③ **实跑依赖资产的 5 条用例 = 5/5 Passed**
（`gpu_t1mr` / `gpu_rg_toycar_t0,t4` / `gpu_blob_criterion` / `gpu_uv_tiled`，80.7s）—— **非"缺失跳过"的假绿** ✓；
④ `model_viewer` 构建后 `bin/Debug/model_viewer_demo/box.obj` 落盘 ✓。

**边界**：资产**内容未改**（仅位置）；**D97 口径不变**（默认资产 ToyCar / 缺失即跳过 / 高细节走外部档）✓。
⚠️ **另记（与本轮无关）**：本机非 GPU 组为 **7** 而非 14 —— `glTF-Validator` 已不在本机
（`.ai_scratch/gltfval/` 被清、`.tools/` 不存在），7 条 external 用例**静默不注册**（`ASG_REQUIRE_GLTF_VALIDATOR=OFF`）
⇒ 属环境缺失，见 `docs/planning/roadmap_v5.md` 待办；库仓已提供 `-DASG_REQUIRE_GLTF_VALIDATOR=ON` 可让它报错而**不是静默跳过**。

---

## [v5 C27] glTF-Validator 放置点固定化 + 缺失风险登记 / Pin the Validator Location

**日期**：2026-10-08 ｜ **依据**：C26 边界记录的"7 条 external 用例静默不注册"。

**变更**：① **固定放置点 = `asg_scene_graph/.tools/gltf_validator/`**（库仓稳定工具位，`asg_scene_graph/CMakeLists.txt` 自动搜索 HINTS **第一项**）—— 不再用 `.ai_scratch/gltfval/`（`AGENTS.md` §7-8 的**临时区**，正是本次丢工具的成因）；② 该目录**入库一份说明 `README.md`**（下载来源 / 为何放这里 / 三步自检 / CI 显式开关），`.gitignore` 加**反忽略链**（`*.exe` 仍不入库）；③ `docs/decisions/backlog.md` 登记该风险 —— 与 **C20** 同型（门禁**静默**少一组）。

**判据**：`git check-ignore -v` ⇒ README 命中**反忽略**规则（`!.` 规则 ⇒ 可见）、`gltf_validator.exe` 命中忽略规则 ✓；`git status` 可见 `asg_scene_graph/.tools/` ✓。

**边界**：**未下载**工具本体（本机网络曾不可达）⇒ 7 条用例**仍不注册**，直到手动放置；CI 侧处置（`-DASG_GLTF_VALIDATOR=<abs>` + `-DASG_REQUIRE_GLTF_VALIDATOR=ON`）已写进该说明与 backlog。

---

## [v5 C28] glTF-Validator 就位：官校 7 条门禁恢复 / Validator Provisioned

**日期**：2026-10-08 ｜ **依据**：C27 固定的放置点 + `backlog.md` 同日条目的「① 待下载」。

**变更**：① 下载官方 `gltf_validator-2.0.0-dev.3.10-win64.zip`（**2,320,898 B** = 官方资产清单字节数）并解压，
`gltf_validator.exe`（5,520,896 B）+ 包内 `LICENSE` / `NOTICES`（Apache-2.0）落到 **`asg_scene_graph/.tools/gltf_validator/`**；
② 该目录 `README.md` 补**版本 / 大小 / SHA256 / SHA512 锚点**与**本机下载通道**实测；③ backlog ① 标 ✅。

**判据**：① `gltf_validator.exe --version` ⇒ `glTF 2.0 Validator, version 2.0.0-dev.3.10` ✓；
② 配置期 ⇒ `-- glTF-Validator: <路径> ⇒ 注册外部校验用例 gltf_external_validate` ✓
（**C27 里"未实证的发现链"至此被实证**）；③ `ctest -N -LE gpu` ⇒ **14**（C26 时 = 7）✓；
④ 7 条 `gltf_external_validate*` ⇒ **7/7 Passed**（1.69s）✓。

**⚠️ 环境教训（新，已入 `AGENTS.md` §7-12）**：本机 shell **无直连外网**（`curl` 连 `github.com:443` 超时），
但**系统代理只配在 WinINET**（`ProxyServer=127.0.0.1:7890`），而 **`curl` 默认不读 WinINET**
⇒ 用 `Invoke-WebRequest`（PS 5.1 走 WinINET）或 `curl -x`。这条曾让"直连下载"连续失败两次。

**边界**：工具**不入库**（`.tools/` 忽略 + `*.exe` 全局忽略）⇒ 换机器/CI 仍需 C27 的显式开关
（`-DASG_GLTF_VALIDATOR=` + `-DASG_REQUIRE_GLTF_VALIDATOR=ON`，见 backlog ②③，**未做**）。

---

## [v5 C29] V5.3.1~V5.3.3 `asg_examples` 独立：双形态 + presets + manifest / Examples Repo Standalone

**日期**：2026-10-08 ｜ **依据**：`roadmap_v5` **V5.3**（依赖 V5.1.5 / V5.0.2 / **V5.2.4 已收口**）。

**变更**：① `asg_examples/CMakeLists.txt` 改为 **V5.6 同款双形态**（`project()` + C++20 + `/utf-8` + 运行期产物目录 +
`if(NOT TARGET asg::scenegraph) find_package(asg)`；桥仓按"总集**裸名** / 包侧 `asg_data_bridge::`"两态取目标）；
② 自带 shader 部署（`asg_examples_deploy_shaders`，优先 `ASG_SHADER_SOURCE_DIR`、其次 `asg_SHADER_DIR` —— **V5.0.3 形态**）
与**运行期 DLL 整目录拷**（`asg_RUNTIME_DIR`，**仅独立构建**生效；总集内同目录 = no-op）；③ 新增本仓 `vcpkg.json`
（glfw3 + assimp）与 `CMakePresets.json`（`VCPKG_ROOT` / `ASG_PREFIX_PATH` 走环境变量，不猜相对布局）；
④ 伞仓那个 `asg_deploy_shaders()` **已无人使用 ⇒ 删除**（各仓自带等价物）。

**判据（两条路径都实跑）**：① **总集内**：reconfigure + build ⇒ 四 exe 产出、**EXIT=0** ✓；
② **独立仓**：`cmake --preset default`（env `VCPKG_ROOT` / `ASG_PREFIX_PATH`）⇒ Configuring done **EXIT=0**，
build ⇒ 四 exe **EXIT=0** ✓；运行目录实测含 `asgd.dll` + `glfw3.dll` + assimp 链路 DLL + `shaders/`（14）+ `box.obj` ✓；
③ **起窗冒烟**：`viewer` **四后端** d3d11/d3d12/gl/vk 全部起窗**存活** ✓；`checker_texture` / `model_viewer` ✓；
`data_bridge_demo` 为**控制台**示例（**无需 GPU**），打印场景树后正常退出 ✓。
⚠️ 画面正确性 = **人眼抽验**（V5.3.3 未完全关闭）；默认资产按 **CWD** 解析 ⇒ 须在 exe 目录下运行。

**边界**：示例**代码未改**（只动构建 + 文档）；`data_bridge_demo` 原标"需 GPU"**是错的** ⇒ README/根 README 已更正；
`vcpkg.json` 只放本仓自身依赖（asg / 桥仓仍经 `find_package` 取）。

---

## [v5 C30] 账本校准 + 验证口径公示 / Ledger Calibration & Gate-Environment Disclosure

**日期**：2026-10-08 ｜ **依据**：`roadmap_v5` 状态列与实际不符（"剩余工作量虚高"）；**V5.4.5** 要求"**不假装已覆盖**"。

**校准（⬜ → 实际，逐条复核）**：§2 前置 **4**（四仓 `vcpkg.json` 齐全）+ **5**（第 5 仓 DG 路径 / `DILIGENT_INSTALL_DIR`，V5.6 已落）+ **9**（库仓改显式必填，V5.1.4 已落）；
**V5.0.2~V5.0.5** 补 ✅（模板 / shader 形态 / README 骨架 / 版本策略 —— 原本只写在表下状态段，行内无标记）；
**V5.1.1** 补"零命中已达成"；**V5.1.2** 标 🟡（唯一缺口 = `AGENTS.md` 编码约定节未随库仓）；**V5.2.1** 标 ✅（包配置已随仓）；
§4.2 **④ / ⑥** 标 ✅（包配置随仓 / 四仓 manifest 齐备）。

**V5.4.5 口径公示**：`docs/verification/README.md` 新增 **§6**「门禁运行环境与责任人」—— 六类门禁的
"内容 / 运行环境 / 谁跑 / 一条命令"表，附**两条硬约束的实测教训**：① **`gpu` 组不上托管 CI**（MD3）⇒ **CI 绿 ≠ 渲染没坏**；
② external 组**缺校验器即静默不注册**（C26~C28）⇒ 对照基准 = **非 GPU 组 14 条**，出现 **7** 即工具丢了；
并明写**现状**（托管 CI 未落地，表中"托管 CI"为目标口径）。

**判据**：`ctest -R doc_|repo_coupling_audit` ⇒ **3/3 Passed** ✓（`doc_links` 扫全量活文档，无悬空）；纯文档改动 ⇒ 无构建语义。

**边界**：只改**状态与实际不符**处 + 新增口径节；历史面（`CHANGELOG.md` / `archive/` / `roadmap_v4.md`）不回溯；
**未动**任何门禁定义与判据（只补记门槛与对照值）。

---

## [v5 C31] V5.2.3 + V5.2.5 收口：桥仓三种连接方式 + 包导出探针 2 / Bridge Connections & Export Probe

**日期**：2026-10-08 ｜ **依据**：`roadmap_v5` **V5.2.3 / V5.2.5**（V5.2.4 同日收口）⇒ **V5.2 全部完成**。

**变更（V5.2.3）**：`asg_data_bridge/CMakeLists.txt` 的库依赖解析升级为**三种连接**：总集 `add_subdirectory`（目标已存在 ⇒ 跳过）
→ **发布态** `find_package(asg)`（安装产物）→ **开发态** `FetchContent` + `FETCHCONTENT_SOURCE_DIR_ASG`（编本地源码树，
免"改库 → 装库 → 编桥"摩擦）。三者皆不可得 ⇒ **FATAL 并给出两条路**（不猜相对布局）。
⚠️ **新发现（开发态的宿主依赖契约）**：把库仓拉进本租构建树后，**宿主 manifest 必须覆盖库仓自身的依赖**
（`glfw3` / `rapidjson` ← `src` 的 find_package；`catch2` ← `tests`，`ASG_BUILD_TESTS` 默认 ON）⇒ 新增 vcpkg **feature**
`dev-library-from-source`（发布态不受影响，仍只拉 assimp + stb）。

**变更（V5.2.5）**：照 `cmake/consumer_template/` 写**探针 2**（放 `.ai_scratch/`：临时、不入库），**只用两个 install 产物包**。

**判据（全部实跑）**：① **V5.2.3**：发布态与开发态 **configure + build 均 EXIT=0**（开发态从源码编出 `asgd.dll` 50.4 MB）✓；
② **V5.2.5 三关**：configure ✓ / build ✓ / run ⇒ **`PROBE OK`**，`write_png` **落盘 PNG（84 B）** ✓；
③ **坑③回归**：显式 `CMAKE_CONFIGURATION_TYPES=Debug;MinSizeRel;RelWithDebInfo`（**只装了 Debug**）⇒ Configuring / Generating done ✓
（包配置的**目标属性** `MAP_IMPORTED_CONFIG_*` 生效）；④ 文档门禁 `doc_*` + `repo_coupling_audit` ⇒ **3/3 Passed** ✓。

**边界**：开发态的**远端 URL 仍是占位**（五仓建库 = V5.5.2 后替换）；探针本体可丢弃（`.ai_scratch/`），
**长期证据**已登记 `docs/verification/README.md` §3；未改任何库 / 门禁判据。

---

## [v5 C32] 修 P0「窗口缩放」（不跟随 + 比例失真）/ Fix P0 Window Resize

**日期**：2026-10-08 ｜ **依据**：`docs/decisions/backlog.md` 2026-09-12 能力审计的 **P0 真 bug（用户可见）**。

**根因（两条独立缺陷）**：① **不跟随** —— `Window` **未注册任何 resize 回调**，只靠主循环每帧轮询
`glfwGetFramebufferSize` ⇒ Windows 交互式拖拽（模态 resize 循环占住消息泵）时"拖着不动、松手才跳"；
② **比例失真** —— viewport 本来就跟（取自 render target），错的是**相机投影**：aspect 是示例里的
**编译期常量**，全库没有"尺寸变了 → 重算投影"的点。

**修法**：① `src/app/window.cpp` 注册 `glfwSetFramebufferSizeCallback`，并把尺寸落地收敛为**唯一入口**
`apply_framebuffer_size()`（回调与每帧轮询共用）；回调里**立刻补一帧**（缓存 `last_view` + 重入保护）；
② `Camera` **保存** fov / aspect / near / far 并新增 **`set_aspect_ratio()`**（只换 aspect 重算投影；
`set_projection_matrix()` 传自定义矩阵后自动停用 —— 不覆盖用户矩阵）；`Window` 在尺寸落地时对
`view->camera()` 调用它。示例 / 验证里 5 处 aspect 常量**保留为初始值**并加注（不再需人工维护）。

**判据**：① `ctest -R asg_app` ⇒ **Passed**；`asg_tests.exe "[app]"` ⇒ **2 用例 / 7 断言全过** ✓
（含"投影确实变了"与"等价于以新 aspect 重算"两条正例，及"不覆盖自定义矩阵 / 忽略非法值"两条边界）；
② 非 GPU 组 **14 → 15**（新增 `asg_app` 组）并全绿 ✓；③ ① 的交互效果 = **示例出窗手工抽验**（自动化判不了）。

**边界**：**未动** `Camera::Viewport` / `set_viewport`（全库零调用的死代码，另记待决）；未改后端 viewport /
交换链逻辑（本已正确）；门禁条数引用（`AGENTS.md` §8 / 根 `README.md` / `verification/README.md` §6 /
校验器说明 / `tests/README.md`）已同步为 **15**。

---

## [v5 C33] 修导入侧缺陷：平滑法线阈值过宽（硬边模型被"球面化"）/ Fix Over-smoothed Normals

**日期**：2026-10-08 ｜ **依据**：用户实跑反馈 —— `model_viewer` 默认 `box.obj` "光影旋转很奇怪"。

**诊断（实测）**：临时探针打印 assimp → asg 的法线 —— `box.obj`（**无 `vn`**）36 顶点只出 **8 个法线**
（`±1/√6` 组合）= 跨 90° 棱边平均 ⇒ 立方体按**球面**着色。根因 = `aiProcess_GenSmoothNormals` 的
`AI_CONFIG_PP_GSN_MAX_SMOOTHING_ANGLE` **默认 175°**（≈ 全平滑）。

**修法**：`asg_data_bridge/src/assimp_reader_writer.cpp` 在 `ReadFile` **之前**设阈值 **60°**
（折角 >60° 的两面各自保留面法线；连续曲面照旧平滑），并把「为何不能用默认值」写进注释。

**判据（修前/修后，同一探针）**：① `box.obj` 法线**去重 8 → 6**、`n[0..3] = (0,0,1)`（平面法线）✓；
② `female02` 去重 **444 不变** + 前几个法线**逐位不变**（连续曲面零影响）✓；③ `ToyCar`（自带 `vn`）未受影响 ✓；
④ **全量 GPU 组 31/31 Passed**（241 s）✓；⑤ 非 GPU 组仍 **15/15** ✓。

**边界**：只改**缺法线时**的生成策略（自带 `vn` 的模型完全不受影响）；材质 / 兜底参数未动
（`box.obj` 无 `.mtl` ⇒ `metallic=0 / roughness=1` 哑光灰，属**预期**）。

---

## [v5 C34] 修 `box.obj` 绕序反了（inside-out）：正面被背面剔除吃掉 / Fix Inverted Winding

**日期**：2026-10-08 ｜ **依据**：用户续报 —— 法线修好后"看起来像**正面被剔除了**"。

**诊断（实测）**：逐面 `dot(几何法线, 面心 − 盒心)` ⇒ **12/12 面为负**（`-0.50`）⇒ 绕序**朝内**。
叠加剔除语义（`Material::double_sided` → `RasterizerDesc.CullMode`；导入侧为**无 `.mtl` 的模型**造默认材质，
`double_sided` 默认 **false**）⇒ **朝向相机的面被剔除**，看到的是盒内壁。
同一处错误还使自动生成的面法线**指向盒内**（与 C33 的"8 个角点法线"同根因）。

**修法**：反转 `box.obj` 的 12 个面 + 文件头写明「**CCW = 正面朝外**」约定与成因（1 个资产文件）。

**判据**：① 逐面判定 **朝外 12 / 朝内 0** ✓；② 探针：法线去重 **6**、首面 `n = (0,0,-1)`（朝外）✓；
③ `data_bridge_demo` 链路正常 ✓；④ 运行目录两处副本随构建更新（911 B）✓。

**边界 / 留作决定**：引擎口径是"**无 material ⇒ 双面**"，但导入侧**总会造材质**（`double_sided = false`）
⇒ 该兜底对导入模型**永不触发**。"是否把导入侧默认材质改为双面"**未动**（见 `backlog.md` 同日条）——
当前保持"资产应自证绕序"。

---

## [v5 C35] 修 `box.obj`「**从未入库**」+ 新增门禁「资产入库审计」/ Asset Tracking Audit

**日期**：2026-10-08 ｜ **依据**：修 C34 时发现 `git status` 里没有它 —— 顺手一查：**`box.obj` 从未被跟踪**。

**根因**：`.gitignore` 的 `*.obj`（为**编译产物**而设）把 `asg_examples/data_bridge_demo/box.obj` 一起吞了；
唯一豁免 `!asg_data_bridge/resource/**/*.obj` 在 **V5.2.4 资产迁走后已失效**。后果：**本机一直正常**（文件就在磁盘上），
而**干净 clone** 会在 `asg_examples` 的 POST_BUILD 拷资产时失败 ⇒ **直接威胁 V5.5.3「陌生人判据」**。
（同类审计：五个仓内"被忽略但构建要读"的文件**仅此一个**；验证仓 `assets/`、`scene_diff/fixtures/` 均已入库 ✓。）

**变更**：① `.gitignore` 豁免改按 V5.2.4 后的实际位置（`asg_verification/assets/**` + `asg_examples/**`）并注明成因；
② `box.obj`（含 C34 的绕序修正）**纳入跟踪**；③ `.gitattributes` 给资产 OBJ 加 `diff` 属性（默认 `*.obj binary`
让**资产改动在 git 里看不出 diff** —— C34 即被隐藏；存储仍按 binary ⇒ 零 churn）；④ **新增门禁 `asset_tracking_audit`**
（`cmake/check_assets_tracked.cmake`，label `audit`）：把各仓 CMake 里"锚在源码树"的引用当候选，逐个核对文件/目录内容
**都在 `git ls-files` 内**（跳仓外引用与构建树；无 `.git` 时**明确跳过**而非假绿）。

**判据**：① `asset_tracking_audit` ⇒ 核对 **126 个引用、全部在跟踪内** ✓；② **反证**：`git rm --cached box.obj`
⇒ 门禁**失败并点名该文件** ✓（非空转）—— 且这次反证**抓出了我自己断言的空转**：首版把 `${CMAKE_CURRENT_SOURCE_DIR}`
当仓根解析 ⇒ 26 个引用被"不存在"跳过、**box.obj 恰在其中**（已修，核对数 5 → 126）；③ 非 GPU 组 **15 → 16** 全绿 ✓。

**边界**：只加门禁 + 豁免 + 属性，**未改**任何渲染 / 导入行为；`.gitattributes` 的 `diff` 只影响显示，不动存储字节。

---

## [v5 C36] 单仓管理定案：G5 拆仓暂缓 + 上仓前清理 / Single-Repo Decision & Pre-Push Cleanup

**日期**：2026-10-08 ｜ **依据**：用户拍板（`decisions.md` **D98**）——「先不拆开，按一整个工程来管」「现在拆有点太早了，先不上 fetch」；远端 = **GitHub 私库 `Hash-Wen/ASG`**。

**决定**：**G5 拆仓暂缓** —— 五仓继续以**目录**形态共存于同一仓，`add_subdirectory` 组装，**不上 `FetchContent`**、不建五仓远端。依据：多仓收益（外部消费者 / 多协作者 / 独立发行）**当前一个都不存在**；多仓的核心技术好处「物理阻止越界耦合」**已由 `repo_coupling_audit`（命中 0）机械替代**；而其成本立即发生（跨仓改动摩擦 / 5 份 CI / 版本 pin / 资产归属）；拆仓**无截止日期**（`subtree split` 随时可做）⇒ 推迟**零成本**、早拆**永久**背成本。**重启条件**：第一个外部消费者 / 第二个长期协作者 / 需库仓独立发行（届时只拆相关 1~2 仓）。

**上仓前清理（本机绝对路径 8 处 ⇒ 0）**：① 顶层 `CMakePresets.json`：vcpkg toolchain 改 `$env{VCPKG_ROOT}/...`，删掉无用且含本机路径的 `Python3_EXECUTABLE`；② 顶层 `CMakeLists.txt`：`DILIGENT_INSTALL_DIR` 改**环境变量优先**（`-D/cache > $env{} > 仓根相邻默认值`，本机默认行为不变）；③ 文档 / 注释 6 处（`README.md` ×2、`AGENTS.md` ×2、`asg_examples/README.md`、`asg_scene_graph/src/CMakeLists.txt`）本机盘符改占位符或通用表述。**顺带修正**：`roadmap_v5` §6 风险表「大资产不进 `asg_verification`」（与 V5.2.4 定案矛盾）改为已收口并补「子仓独立构建会腐烂」新风险；`repo_readmes.md` 骨架 `asg::asg` → **`asg::scenegraph`**、子仓数 3 → **4**、重复的 `## 6.` 编号；`decisions.md` 头部「下一里程碑 = 四库拆分 D80」→ 现行 v5 + **D98**。

**判据**：① `git grep` 本机盘符（排除历史面）⇒ **0 命中** ✓；② `cmake --preset default --fresh`（仅设 `VCPKG_ROOT`）⇒ Configuring / Generating done，`DILIGENT_INSTALL_DIR` 走仓根默认值 ✓；③ 门禁注册 **16 / 31** 不变、非 GPU 组 **16/16 Passed** ✓。

**边界**：未改任何渲染 / 导入行为；子仓化成果（各自 CMake / presets / `vcpkg.json` / 包配置 / README / LICENSE + 独立可构建）**保留**，只把「仅拆仓才需要」的项（子仓根配置、`.gitignore` 规则按仓重写、门禁随仓、随库文档指针）**登记为重启待办**。

---

## [v5 C37] Trackball 按 VSG 原版完整重写（throw / 缓动 / 持续按键）/ Trackball Rewritten to VSG

**日期**：2026-10-08 ｜ **依据**：用户要求「**按照 VSG 的实现完全重写**」；同时归还 `roadmap_v2` §4.4 **债①②③⑤⑥**，并落地 `decisions.md` **D58**（键位严格对齐 VSG）/ **D59**（`Keyboard` + `FrameEvent` 驱动）—— 这两条 08-30 拍板的决策**此前从未实现**（B3 当年实现成 WASD+JKILUO、按键即时步进）。

**诊断（先定位"为什么难受"，五条均有代码 / 实测证据）**：① **ButtonMask 映射错位** —— GLFW 0/1/2（左/右/中）被直译为 MASK_1/2/3，而 Trackball 只认 MASK_1（旋转）/MASK_2（平移）⇒ **中键平移完全无响应、右键被当成平移**，右键缩放永不触发；② **归一化用帧缓冲尺寸**（`Window::width()`），指针事件却是窗口坐标 —— 本机实测 `AppliedDPI=120`（125% 缩放）⇒ 灵敏度随系统缩放漂移、球面分界跟着漂；③ **空格视点默认 `eye=原点`** 且示例从不注册 ⇒ 按空格相机瞬移钻进居中模型；④ **平移量 = 2·dist/高度×像素 ≈ VSG 的 4 倍**（"一拖就飞"）；⑤ 无惯性 throw、视点硬切、键盘靠 auto-repeat（起手 ~500ms）。

**变更**：① 新增 `ui/frame_event.h`（VSG `FrameEvent` 等价物）+ `ui/keyboard.h/.cpp`（VSG `Keyboard` 移植）+ `Visitor::apply(FrameEvent&)`（降级到 UIEvent）；② `Viewer::run` 与 `model_viewer --quad` 循环每帧派发 `FrameEvent`；③ **`Trackball` 全量重写**：`ndc` 含 **aspect 校正**、`tbc` 用 VSG 的 **cos 球面** + Y 翻转、`rotate` 相机空间数学、`zoom` 线性、`pan` **0.25×dist**、**三键语义**（含右键拖拽缩放）、**惯性 throw**、**`smoothstep` 视点缓动**、**`withinRenderArea`**、**`handled_` 置位**、构造时**缓存 `LookAt`** 并把**启动视角注册为空格键**、键位回归 **D58**；④ `Window`：**修按钮映射**（左/中/右 = MASK_1/2/3）+ 新增 `client_width()/client_height()`（客户区，与指针坐标同系）；⑤ 新增 `tests/app/trackball_test.cpp`（**非 GPU 组**，5 用例 **44 断言**）。

**判据**：① 非 GPU 门禁 **16/16 Passed**（新增 `asg_app` 用例：三键语义 / handled 与渲染区 / ndc-tbc 归一化 / 空格视点收敛 / Keyboard 与帧驱动）；② 全量编译（库 + 测试 + 示例 + 6 个验证工具）**零 error**；③ `asset_tracking_audit` 当场抓到新增头文件**未入库**（**门禁按设计生效**）⇒ `git add` 后 **16/16** ✓。

**边界**：**未做**触摸事件、`EllipsoidModel`（clampToGlobe）、`windowOffsets`（多窗口拼屏）、double 精度 —— 均属既定裁剪（见 `06_app_mapping.md` 性质分类）。**行为变更（用户可感知）**：键位改为 VSG 原版（ad / ws / qe 旋转、oi 与 ←→↑↓ 平移）；**键盘漫游需先在窗口内单击一次取得焦点**；滚轮仅在指针位于渲染区内时生效。

---

## [v5 C38] 配置 / Options 机制归档 v6 + 两条旧债结案 / Config Mechanism Deferred to v6

**日期**：2026-10-08 ｜ **依据**：用户拍板——「配置体系**不着急**，归档到下个里程碑（v6）去做」，并给定机制形态要求：**不设胖基类**，各功能自己声明配置块，**存在继承关系则链式继承之前的配置**。

**归档**：`decisions/backlog.md` 新增「**2026-10-08 复访：配置 / Options 机制**」条（机制草图 + 三层结构 `Configuration`（输入）/ `Options`（可派生上下文）/ 对象 + 三个待拍板点：机制名 · 键方案 · 存储），并接续 2026-09-08 B 条；`roadmap_v5` §8 登记为 **v6 候选**。**v5 不做。**

**顺带结案两条旧债（均因 C37 重写而解决，回写 `backlog.md`）**：① `Camera::Viewport` / `set_viewport` **死代码** ⇒ **已接上**（Trackball 的「渲染区」首选来源，顺带支撑多视口）；② 「**鼠标手感** 5 成因」逐条处置 —— ① ② ⑤ ✅ 已修、手感常量**已外露**；**③ 缩放无下限 ⚠️ 未修**（VSG 亦无 ⇒ 加护栏即 asg 扩展，**待拍板**）；**④ 指针捕获 ⚠️ 未做**（Windows 隐式捕获掩盖了本机现象，跨平台未验证）。

**边界**：纯文档登记与账本校准，**无代码改动**（判据：非 GPU 门禁文档三件套仍 16/16）。

---

## [v5 C39] 账本校准：v5 剩余项状态与门禁计数口径 / Ledger Calibration

**日期**：2026-10-08 ｜ **依据**：盘点「v5 还剩什么」时发现两处会误导读者的口径（计数类数字最容易腐烂）。

**变更**：① `roadmap_v5` **V5.4.3** 行**原本没有状态标记** ⇒ 补 ✅（总集侧已完成：31 条 `gpu` + 4 项审计/文档门禁 + `gl_minimal` DG 路径），并注明 ⏸「按仓门禁分配」随拆仓（D98）；② 同表 **V5.4.5** 的「非 GPU 组 = **14** 条」→ **16** 条（口径已随 C32 / C35 / C37 演进）；③ `docs/verification/README.md` **§6** 的「单元 **4** 条」→ **5** 条（补 **`asg_app`**：camera 缩放重算 + Trackball 用例）；④ V5.4.4 行补前置说明（远端仓已备；**待拍板 = Diligent 在 runner 上从哪来**）。

**纪律（本次固化）**：**门禁条数是对照基准**（§6 用它判定"glTF 校验器是否丢失"）⇒ **改门禁数必须同步 `verification/README.md` §6 与 `roadmap_v5` V5.4.5 两处**。

**判据**：`ctest -N -LE gpu` = **16**（5 单测组 + 7 官校 + 2 文档 + 2 审计）、非 GPU 组 **16/16 Passed**。**边界**：纯文档，无代码改动。

---

## [v5 C40] V5.1.2 收尾：库仓自带 `AGENTS.md`（编码约定随仓）/ Library-Repo AGENTS.md

**日期**：2026-10-08 ｜ **依据**：`roadmap_v5` **V5.1.2**（唯一剩余缺口 = `AGENTS.md` **编码约定节**）；用户选定收尾。

**变更**：① 新增 **`asg_scene_graph/AGENTS.md`**（≈90 行）—— 仓定位；**构建 / 测试 / 门禁**（`VCPKG_ROOT` /
`DILIGENT_INSTALL_DIR`、校验器开关、**非 GPU 16 条**与"出现 **9** 即校验器丢了"的对照基准、GPU 组不上托管 CI）；
**开发准则 8 条**；**编码规范 + 本仓特殊约定 7 条**（引用计数例外 / 禁用异常 / `noexcept` 分层 / 图形资源所有权 /
列主序 / 导出宏 / 枚举选择）；**提交与判据纪律**（双语提交、CHANGELOG ≤30 行、**判据必须能反证**、
`.ai_scratch/`、不可逆动作先演练）；文档指针（本仓自带 vs 总集）。② 根 `AGENTS.md` 的**库仓树**补该文件一行；
③ 库仓 `README.md`「随库文档」节互指。

**两个设计取舍**：① **真源关系写明** —— 总集内以根 `AGENTS.md` 为准、拆仓后本文件即该仓真源（消除"两份规范谁算数"的歧义）；
② **总集路径用反引号而非 markdown 链接** —— 独立成仓后 `docs/` 不存在，写成链接就是**注定悬空**（`doc_links` 只扫根
`README.md` / `AGENTS.md` / `docs/**`，不含本文件 ⇒ 此处靠纪律）。

**判据**：非 GPU 门禁 **16/16 Passed**（`doc_links` 扫到根 `AGENTS.md` 新增行无悬空；`asset_tracking_audit` 对新增文件
核对通过 = 已入库）。**V5.1 至此除"真正的 `subtree split`"（随拆仓 **D98**）外全部 ✅。**

**边界**：纯文档新增与互指，**未改**任何代码与门禁逻辑。

---

## [v5 C41] CI 暂缓（触发 = Diligent 进 vcpkg）/ CI Deferred to DG-on-vcpkg

**日期**：2026-10-08 ｜ **依据**：用户拍板「**CI 先不做，什么时候 DG 上 VCPKG 了我再考虑搞，这不是我现在该操心的事儿**」⇒ `decisions.md` **D99**。

**登记**：`decisions/backlog.md` 新增「2026-10-08 复访：**CI（V5.4.4）方案**」条 —— **成本拆解**（三件外部东西：
DG 产物 / vcpkg 自举 / glTF-Validator，**唯一贵的是 DG**）、**已备好三块砖**（顶层 4 个构建开关 / **C36 的 presets
env 化** / 远端私库 D98）、**两条路线**（档 A 零改动含 backend 覆盖 / 档 B「无 DG 档」更快且探路 Linux / 自托管）、
**两条边界**（`gpu` 组永不上托管 CI；**本仓从未在 Linux 编过** ⇒ Linux job 首轮大概率红）、**额度估算**与
**重启判据**（非 GPU 16 条）。`roadmap_v5`：**V5.4.4 → ⏸ 暂缓**（附触发条件）、**V5.4.5 → ⏸ 随其挂起**（§6 已按
"现阶段全部本机跑"写明，**当前即准确**）、§8 下一步改指质量 / 能力线。

**由此 v5 的活跃剩余 = 只剩 `V5.3.3`（画面人眼抽验，用户本人）**；其余全部 ✅ 或 ⏸（随 D98 / D99）。**CI 的暂缓
期替代品**：文档 / 审计 / 单测的 **16 条本机门禁照常**（`ctest -LE gpu`）—— CI 只是把"谁记得跑"变成"自动跑"。

**边界**：纯文档登记，无代码改动。判据：非 GPU 门禁 **16/16 Passed**。

---

## [v5 C42] 可见性剪枝落地（单点掩码门 + DAG 按路径判定）/ Visibility Pruning

**日期**：2026-10-08 ｜ **依据**：`backlog.md` P1 第 3 项（基座缺口）、`capability_plan.md` §1.2、`target_format_mapping.md` §2.3（落盘面 = `KHR_node_visibility`，**扩展本体已 Ratified**，2026-10-08 联网核实）。纯代码 + 单测，无远端动作。

**机制（对齐 VSG `vsg/app/View.h::t_accept`）**：`Node::mask`（默认 `mask_all`）+ `Visitor` / `ConstVisitor` 的 `traversal_mask` / `override_mask`；判定与收窄落在 `Inherit::accept` 的**单点掩码门**（`mask_enter`）—— 不相交 ⇒ **递归前剪枝**（整棵子树不访问，"组显隐扩散到组下"）；相交 ⇒ **先缓存进入前的掩码、再收窄**为 `& (override_mask | node.mask())`，访问完恢复 ⇒ 掩码是**遍历路径上的状态**。非节点对象经 `Object::is_scene_graph_node` 走编译期分支 ⇒ 零开销、零行为变化。

**⚠️ 实测踩坑（本步最值钱的一条）**：缓存与收窄顺序写反（先收窄后缓存）⇒ 兄弟节点看到被本节点收窄过的掩码、**路径隔离被破坏**（实测：两位都要时只走了 A 分支，得 3 而非 5）。`node_mask_test.cpp` 的 DAG 用例当场钉住；`inherit.h` 注释已写明"先缓存、后收窄"。

**DAG（用户提问）**：asg 允许同一节点被多个 `Group` 引用 ⇒ 该节点**没有**唯一的"是否可见"，只有"经某条路径是否可见"；本实现按路径独立判定、**节点上不留痕迹**（用例断言遍历后共享节点掩码与访问者掩码都不被改写）。位语义供多视图 / 多趟（主视图 / 阴影视图 / 拾取视图各一位）。

**接入点（唯二需要重复实现的地方）**：`backend/scene_collect.h` 的两条**手工递归**（`collect_draw_children` / `collect_light_children`）不经 `accept` ⇒ 自带同一掩码门；`GeometryCollector` 走 accept ⇒ 自动受门。`ComputeBounds` 构造即置 `override_mask = mask_all` ⇒ **包围盒无视可见性**（空间属性不随显隐变化）。

**判据**：`tests/nodes/node_mask_test.cpp`（7 用例：默认不变 / 组遮蔽整子树 / DAG 按路径 / 收窄语义 / `override_mask` / 包围盒无视显隐 / 非节点对象不受影响）；`tests/core/footprint_test.cpp` 台账更新（`Node` **+8 B = 一个 `Mask`**）；非 GPU 门禁 **16/16 Passed**（`[nodes]` 50 断言全过）。

**边界**：掩码**不参与** asg 原生 io 往返与 `compare`（运行时视图状态）；glTF 落盘（写出 / 读入 `visible`，`extensionsUsed` 声明、**不进 `extensionsRequired`**、默认值不写）**待做**，且 **DAG ⇒ "不相交严格树"** 的导出口径**已收口** ⇒ **C43 落地**（写出器复制，不需要新机制；见 `backlog.md` P1 第 3b 条）。

---

## [v5 C43] 可见性落盘：`KHR_node_visibility`（写出 + 读入 + 官方校验器判据）/ Node Visibility in glTF

**日期**：2026-10-09 ｜ **依据**：`target_format_mapping.md` §2.3 / §11.9（★ 优先）、`backlog.md` P1 第 3b 条 —— 接 C42 的**机制**（掩码剪枝），本步补**落盘面**。扩展本体 = **Ratified**（2026-10-08 联网核实）。

**映射（两侧语义逐字同义 —— 本步最省事的一点）**：`Node::mask` **不含 `mask_visible` 位** ⇔ `nodes[].extensions.KHR_node_visibility.visible = false`。规范原文「`false` 隐藏该节点**及其整棵子树**、子树自身的 `true` 不会把它翻回来」与 asg 的**递归前剪枝**同义 ⇒ **不需要翻译层**；`visible: true` 是规范默认值 ⇒ **不写**（确定性 + 产物简洁）。

**DAG（`backlog.md` P1 第 3b 条的收口）—— 结论：不需要新机制**：写出器 `build_node` **无节点缓存** ⇒ 同一 asg 节点在两个父下**各产一个 glTF node**（选项 `GltfSharedSubtrees` 的现行含义即 `Inline` 复制）⇒ 两条路径**各自**带"祖先是否隐藏"，与 asg 的**按路径**剪枝语义**恰好一致** ✓（原先担心的"分裂 / 取任一可见"口径问题不存在；`SplitFiles` 仍未实现）。

**实现**：写出侧 = 常量 `kNodeVisibilityExtension` + 节点级 `extensions` **合并助手** `node_extensions()`（惰性建对象；**灯扩展改走它** ⇒ 同一节点同时带灯与可见性时不会撞重复键）+ `visibility_used_` 标志（据此并入根级 `extensionsUsed`，顺序固定 = 灯 → 可见性 ⇒ 保持逐字节确定）。读入侧 = `kNodeVisibilityExtension` + **`kSupportedExtensions` 表**（`extensionsRequired` 的拒绝判定与 `extensionsUsed` 的提示**共用**它 ⇒ 将来新增支持扩展只改一处）。`mask_visible`（bit0）定义在 `core/mask.h`，兼作"资产级可见性位"。

**判据**：① `tests/io/gltf_test.cpp` 两用例 —— 声明 / 默认值不写 / 往返（含"隐藏组**之下**的几何仍全可见"）/ 同路径重写逐字节确定 + 手写外部文件只读（显式 `true` 不改掩码）；② **官方 Khronos glTF-Validator** 新门禁 `gltf_external_validate_visibility`（`numErrors=0`）—— 与灯样本同款，正是"缺 `extensionsUsed` 实测报 2 error"那条约束的常驻证据；③ 非 GPU 门禁 **17/17 Passed**；GPU 四后端全量扫一遍得 **30/31**（`gpu_t1_mt` 一条红）⇒ **单跑复核 13.23 s 通过**，按 `tests/README.md` §3.1 判为**状态争用型假红**（本例出现在**串行**全量里，已记入该节实例；与 P2 无关 —— P2 只动 io / mask，未碰渲染路径）。

**边界**：`extensionsRequired` **不写**（两个扩展都可忽略：写进去会让"不认识它的 viewer **必须拒绝整个文件**"）；位通道（多视图 / 多趟并行）在 glTF **无标准落点** ⇒ 其余 63 位不落盘；`SplitFiles` / `Packaged` 仍未实现。

---

## [v5 C44] 里程碑 v6 立项：质量 / 能力线（v5 只留收官）/ Milestone v6: Quality & Capability Line

**日期**：2026-10-09 ｜ **依据**：用户拍板（`decisions.md` **D100**）—— 原话「**新建 V6, 把这些没事闲的放到 V6 处理, 看看 V5 还剩下什么**」。**纯文档登记，无代码改动。**

**新建 `planning/roadmap_v6.md`**：把 v5 里「可做、但不阻塞任何交付」的项**集中收编**（不复制既有论证，只做收编 + 排序 + 判据）：
- **B.1 渲染基座缺口**：半透明（P1-4，**排首位** —— 文本 / UI 的前置）· 法线贴图 + 切线 + AO（**整链 4 段**；⚠️ 前置 = T1 冻结契约口径 + GL 折入成本先算后做；路线 A 显式 `TANGENT` vs B `ddx/ddy`，试金石 = `female02`）· 多线程资源上行 · MSAA · 实例化（`EXT_mesh_gpu_instancing`）· 单面剔除 + 绕序确认 + 阴影 · **可见性位通道接线**（机制 C42 + 落盘 C43 已备，尚无消费者）；
- **B.2 glTF 2.1 余量**：三件「合规必需」（`emissive_strength` / `texture_webp` / `mesh_quantization`）· `normalTexture`/`occlusionTexture`（随 B.1 法线）· External Assets / `files` / `Packaged` / GLB v3 · 读侧补强（`sparse` / `byteStride` / 多 primitive… 按需）；
- **B.3 技术债**：Trackball 微调 · `Camera::Viewport` 死代码（接上 or 删除）· 导入侧默认材质双面 · `io::Options`；
- **B.4 接管自 v5（本轮不排期）**：G3（View 挂载 / ImGui / Qt5，探针 `P-a` 未做）· G4（远期拆解）· `io`·`nodes` 真迁移 —— **2026-10-09 用户拍板由 v5 移交 v6**（性质 = 集成 / 规划 / 结构，非"质量线"）。

**v5 结转账（`roadmap_v6.md` §D）**：V5.4.1 / V5.4.3 / V5.5 **⏸ 随 D98**（拆仓）；V5.4.4 / V5.4.5 **⏸ 随 D99**（CI，触发 = Diligent 进 vcpkg）；**G3 / G4 / 真迁移 已移交 v6（未排期）** ⇒ **v5 名下无未开工项**（`V5.3.3` 随后由 **C45** 收口）。

**同步修订**：`decisions.md` **D100**（含**同日修订**：G3 / G4 / 真迁移 的归属由「仍挂 v5」改为「**移交 v6**」）+ 编号范围陈述（`D1~D100`）；`roadmap_v5.md` 顶部加 v6 指针 + 去掉易漂移的固定编号范围；`docs/README.md` 地图（结构树 + 清单表 + 编号范围）按"文档增删必须回写本表"更新；`capability_plan.md` 去掉固定编号范围。

**边界**：纯文档；未改任何代码行为。判据：非 GPU 门禁 **17/17 Passed**（含 `doc_links` **零悬空** —— 新文档的链接全部指向真实文件）。

---

## [v5 C45] V5.3.3 收口：四演示人眼抽验完成（v5 活跃剩余 = 0）/ Human Visual Check Done

**日期**：2026-10-09 ｜ **依据**：`roadmap_v5` **V5.3.3**（MD3：四后端 `-m` **手工抽验**，**不作为托管 CI 项**）。**由用户本人执行；纯文档登记，无代码改动。**

**范围与结论**（须在 exe 目录下运行 —— 示例资产按 **CWD** 解析）：

| 示例 | 覆盖 | 结论 |
|---|---|---|
| `viewer` | `-m d3d11` / `d3d12` / `gl` / `vk` | **起窗存活 + 画面正确** ✓ |
| `checker_texture` | 四后端 | ✓ |
| `model_viewer` | 含 `-q` 四端同屏联动 | ✓ |
| `data_bridge_demo` | 控制台（无需 GPU） | 场景树 + `total geometries` 正常 ✓ |

**唯一观感项（已定性为预期，非缺陷）**：`checker_texture` **贴近时偏糊** —— 根因 = **256² 贴图放大**（`make_checker_image(256, 32)`：每格 32 texel 被拉到 100+ 屏幕像素 ≈ 3~4×）＋ `Sampler` 默认 `mag_filter = Filter::Linear`（bilinear 只对 2×2 texel 加权 ⇒ 无细节可还原）。**改 `Nearest` 会变块状**（棋盘格"本该有的"锐利边界）；**缩小侧不受影响** —— 普通纹理走 `build_mip_chain_rgba8` **全 mip 链** ⇒ 远看**不闪**。⇒ "贴脸也锐"属**资产 / 采样策略**（高分辨率 + 各向异性 + mip bias；`Sampler` 现裁掉 `mipmapMode` / `mipLodBias` / `anisotropyEnable`，将来要锐即从那处回补），**不是库缺口**。

**后续处置（用户拍板 2026-10-09：选 **C**）**：在 `asg_examples/checker_texture/main.cpp` **加注释**写明"近看放大 = 预期 / 改 `Nearest` 会变块状 / 缩小侧有全 mip 链 / 要锐须回补采样器裁剪项"，**不改渲染行为**；**A**（示例改 `Nearest`）与 **B**（提高贴图分辨率）**保留为将来可选**（不排期）。

**结果**：✅ **v5 活跃剩余 = 0** —— 其余为 ⏸ **触发式挂起**（`D98` 拆仓 / 发布 · `D99` CI）＋ **G3 / G4 / `io`·`nodes` 真迁移 已移交 v6**（`D100`）；**质量 / 能力线在 v6**（`planning/roadmap_v6.md`）。判据：非 GPU 门禁 **17/17 Passed**。

---

## [v5 C46] v5 **条件收官**（活跃剩余 0）+ 期×里程碑对齐 + v6 执行梳理 / v5 Conditional Closure

**日期**：2026-10-09 ｜ **依据**：用户拍板（收官方式选 **A 条件收官**）。**纯文档，无代码改动；未 push。**

**v5 = ✅ 已收官（条件收官）**：`roadmap_v5.md` 头部加固化横幅（**活跃剩余 = 0**）；**文件留在 `planning/`、不进 `archive/`** —— `§0`~`§8` 的 **G5 详案**是 `D98` 拆仓重启时的**执行原案**（`D98` 明文"按原案执行"）。立项期那段 2026-09-16 快照**保留不删**并标注"现行状态以横幅为准"；`docs/README.md` 清单表与结构树同步标"已收官（挂起项随 `D98` / `D99`）"。

**v5 收官时的剩余账（快照）**：✅ 活跃工作 **0**（`V5.3.3` 于 C45 收口）；⏸ 触发式挂起 —— V5.4.1 / V5.4.3 / V5.5（随 **D98**）· V5.4.4 / V5.4.5（随 **D99**，触发 = Diligent 进 vcpkg）；✅ G3 / G4 / `io`·`nodes` 真迁移已移交 v6（C44 / `D100`）。

**小账清理（期 × 里程碑对齐）**：`capability_plan.md` §0.3 增 **§0.3.1 里程碑映射** —— 明确该文件的"期"**不是里程碑编号**：**一期**剩余能力项 = `roadmap_v6.md` §B.1~B.3（＋ §B.4 的真迁移）· **二期**（G3）→ v6 §B.4（未排期）· **三期**（G4 → v6 §B.4；**G5 → 仍挂 v5 且 ⏸ `D98`**）。⇒ "一期做完了吗"应改问"**一期尚未实现的项做到哪了**"。

**v6 执行梳理（push 前置）**：`roadmap_v6.md` §C 扩为三节 —— **C.1 批次表**（**批次 1 = `V6.1` 半透明**｜批次 2 = 三件"合规必需"｜批次 3 = V6.2 法线·AO（先评估）→ V6.9｜批次 4 = 质量 / 资源通道｜批次 5 = 按需 / 随手）· **C.2 交叉索引**（每条 → `backlog` P1/P2 · `audit/state` G-x · `target_format_mapping` §）· **C.3 完成定义**（改动 + **机器判据** + 回写三件；碰 T1 契约 / 实测成本 / PSO 维度的先出评估）；顶部标"当前执行批次 = 批次 1"。

**边界**：纯文档；未改任何代码行为；**未 push**（远端滞后，待用户发话）。判据：非 GPU 门禁 **17/17 Passed**（含 `doc_links` 零悬空）。

---

## [v5 C47] v5→v6 承接清单补全：配置 / Options 机制 + 两处过期条修正 / v5→v6 Handover Completed

**日期**：2026-10-09 ｜ **依据**：用户提问「**V5 推迟到 V6 的内容呢？**」—— 审 v6 清单时发现的**漏账**。**纯文档；未改代码；未 push。**

**漏账补登（v5 期间就已明确"归档 v6"的项）**：`roadmap_v6.md` §B.3 新增 **`V6.16` 配置 / Options 机制** —— 依据 = `CHANGELOG` **C38**（2026-10-08；用户拍板「配置体系**不着急**，**归档到下个里程碑（v6）**去做」）+ `backlog.md`「2026-10-08 复访」条 + `roadmap_v5.md` §8 的"**v6 候选**"行（该行已回填"✅ 已登记 v6 ⇒ `V6.16`"）。**形态要求已定**：各功能自带配置块（**不设胖基类**）+ **有继承则链式继承/覆盖**（子层未设则上溯父层）+ 统一入口（`apply_options` / `capture_options`）；三层 `Configuration`(输入) / `Options`(可派生上下文) / 对象；读取优先级 = **本地配置文件 > 环境变量 > 默认值**；抽象 `asg::Application` 收口来源/合成/注入；`rapidjson` 需在 `vcpkg.json` **显式声明**。⚠️ **三个待拍板点**：**机制名**（`asg::Options` 已被 io 占用 ⇒ io 那块改名 `IoOptions`，或机制叫 `Settings`）· **键方案**（字符串 + 块自带 `k_options_name`，推荐）· **存储**（先 `std::any`，**跨 DLL 一致性待实测**）。⇒ §D 结转账 · §C.1 批次 5 · §C.2 交叉索引 同步。

**顺带修正两处过期条（审账副产品）**：① **`V6.13` 结案** —— ~~`Camera::Viewport` 死代码"接上 or 删除"~~ **C38 记明已接上**（Trackball 的「**渲染区**」首选来源 + **支撑多视口**）；② **`V6.12` 收窄到真实残留** —— C38 记明「鼠标手感 5 成因」中 ① 旋转漂移 / ② 坐标系 / ⑤ 左键反向 **✅ 已修**、手感常量**已外露**；**仅剩** ③ **缩放无下限**（VSG 亦无 ⇒ 加护栏 = asg 扩展，**待拍板**）· ④ **指针捕获**（Windows 隐式捕获掩盖本机现象 ⇒ **跨平台未验证**）。

**边界**：纯文档；未改任何代码行为、**未 push**。判据：非 GPU 门禁 **17/17 Passed**（含 `doc_links` 零悬空）。

---

## [v5 C48] 文档对账修复：57 处过时 / 矛盾陈述（状态口径 · 计数 · 旧命名）/ Docs Reconciliation

**日期**：2026-10-09 ｜ **依据**：用户要求「过一遍文档看哪些过时 / 对不上」。**做法**：子代理全仓扫描 + 主代理抽验复核 ⇒ **57 处**（S1 会误导判断 **13** · S2 计数/事实错 **21** · S3 措辞/结构过期 **23**）。

**处置原则（重要，后续沿用）**：① **活文档一律改**；② **历史条目不改写**（`CHANGELOG` 各步 · `decisions.md` 已定条目 · `backlog` 日期条 · `roadmap_v5` 立项期快照）——只**加"（当时口径）"**或就地补现状指针。

**主要修正**：① **状态口径**：根 `README.md` / `AGENTS.md` / `architecture.md` / `backlog.md` 头部把「当前里程碑 = v5」「v5 进行中」改为 **v6（`D100`）+ v5 已条件收官**；桥仓 / 示例仓 README 去掉「**剩余** V5.2.3 / V5.2.5 / V5.3.3」（均已收口）；`AGENTS.md` 的「实际搬迁 = G5」「待 V5.3 补 presets」改按 **D98 单仓管理 / V5.3.1 已落地**。② **计数统一到实测**：非 GPU **16/14 → 17** · external **6/7 → 8** · 全量 **35/45/47 → 48**（`AGENTS.md`×2、根 `README.md`、库仓 `README.md`/`AGENTS.md`、`tests/README.md`、`verification/README.md` §6）；决策编号 **D97 → D100**。③ **过期"未做"改已落地**：`capability_plan.md` 的多光源 + glTF 读写两侧、`gl_backend.md` 的「T1 契约轨未实现」、`roadmap_v5.md` 快照的「glTF 文件读写未开始」（加注 + 指向 **C43**）。④ **`gltf.h` 三处自相矛盾**（「暂不出：纹理」「首期未实现纹理」「未读：纹理 / 相机」）⇒ 改为已落地，并写明"未出"只剩 **动画 / 蒙皮 / morph** 等。⑤ **旧命名与悬空**：`verification/README.md` 的 `pls_*` / `PLS_BENCH` / `plsd.dll` / `pls_RUNTIME_DIR` → **`asg_*`**；`docs/README.md` 标注 `TEMP_target_format_mapping.md` **已不在仓内**、"根目录 `tests/README.md`" 归位到**库仓**、`roadmap_v4` 行的"下一里程碑"改指 v6；「四仓 / 四库 → **五仓**」若干处。⑥ **跨文件矛盾**：`t1_contract_abi.md` 与 `shader_contract.md` §2.4 的 GL 布局占用（7/余量 9 vs **8/余量 8**）⇒ 按**权威值**统一并注明来源。

**其余零散项**：`AGENTS.md` 目录树与流程第 1 条（"现行路线图"）、`CHANGELOG.md` 头部旧项目名 **`PLS` → `ASG`** 与其"里程碑状态"指针、`backlog.md`「CI 重启判据」条（16 → **17** / 官校 7 → **8**）、`decisions.md` **D99** 条目加"当时口径"、`docs/README.md` 的 `auxiliary_split` 验收计数（5/5 → 加"当时口径"）。
**补遗（同日）**：`decisions.md` 头部"与权威文档的关系"把 `roadmap_v5` 的**现行**标记改为 `roadmap_v6`（v5 标已收官）；`asg_data_bridge/README.md` 的"五仓建库前（V5.5.2）…URL 尚为占位"改按 **`D98` 暂缓**口径（占位**不会被替换**，开发态必须显式给 `FETCHCONTENT_SOURCE_DIR_ASG`）。

**边界**：代码侧**只改 `gltf.h` 的注释**（零行为）；**未 push**。判据：非 GPU 门禁 **17/17 Passed**（含 `doc_links` 零悬空）。

---

## [v6 C49] 批次 1 起步：半透明落地评估页（MASK / BLEND 两档）+ 3 处陈旧文档更正 / Alpha Assessment

**日期**：2026-10-09 ｜ **依据**：`roadmap_v6.md` §C.1 **批次 1**（`V6.1` 半透明）；按 v6 的 DoD「**先评估 → 拍板 → 动手**」。**本步纯文档（零代码改动）**。

**新建 `planning/alpha_blending.md`**（评估页；全部证据带 `文件:行`）：
- **现状**：材质 `base_color_factor` 的 **alpha 完整保留但无人消费**（4 份 PS 输出恒 `1.0`）；**无** `alpha_mode`/`alpha_cutoff`；**`BlendDesc` 全仓 0 命中**（走 DG 默认 = 不混合）；深度**测试与写入均开**（`Func = GREATER`）；绘制**按树序、无任何排序**；GL 折入惯例 = **每值 +4 B/顶点**；glTF 写 `baseColorFactor` **含第 4 分量**却**不写** `alphaMode`。
- **档 1 MASK**（建议先做）：材质 2 字段（4 处同步）→ 桥 → GL **折入 `ATTRIB10`**（+4 B/顶点，余量 6）+ 现代端 per-draw 槽（**零顶点成本**）→ 4 份 PS 加 `clip`。**不新增 PSO 维度**；判据 = **`cutoff=0` 逐位零扰动反证** + 裁剪生效 + 校验器 + 往返 + 默认值不写。
- **档 2 BLEND**：PS 输出真 alpha（4 份 + GL 主色折入扩 RGBA）/ **PSO `BlendDesc` 维度**（现代 2→**4**、GL 6→**12**；⚠️ **`BlendDesc` 不进 DG 资源签名 ⇒ SRB 预期不必展开，须实测** —— 已列为**步骤 2.0 前置探针**）/ **两条路径每帧透明队列 + 从远到近排序**（插入点 `record_traversal.cpp:155-157`；⚠️ **排序键现无落点，需新增消费方接口**）/ 透明档 **depth-write off** / 双面透明两次绘制（**本期不做**）。
- **待拍板 `A1`~`A6`**：分期（建议先 MASK）· **排序键口径**（建议 `FrameInput` 增 `sort_key`，默认 0 ⇒ 树序不变）· 混合公式与深度（建议固定 `SrcAlpha/InvSrcAlpha` + write off）· **T1 是否暴露 alpha**（建议本期不 ⇒ 不碰 `D82` 冻结面）· GL 折入 vs 挤进 `params`（建议折入）· 双面透明（本期不做）。含**成本对照表 / 分步实施 / 明确不做**（OIT · 折射透射 · 材质排序策略 · TAA）。

**顺带更正 3 处陈旧文档**（侦查发现，均为活文档）：① `reference/shader_contract.md` §2.4：GL attribute 占用 **8 → 实测 10**（`ATTRIB0..9`，余量 8 → **6**，证据 `scene_pipeline.cpp:215-226` + `record_vs_gl.hlsl:22-34`）；② `audit/state/state_mapping.md` 的 `pls_abi.hlsli` → **`asg_abi.hlsli`**（旧前缀 + 行号漂移）；③ 同文件带宽口径 → **每值 +4 B/顶点**（`float` = +4 B / `float4` = +16 B，`vertex_layout.h:28-38`）。

**边界**：零代码改动；**未 push**（远端两次重试均 `Connection was reset` ⇒ 网络问题，本地提交完好，待网络恢复重试）。判据：非 GPU 门禁 **17/17 Passed**（`doc_links` 零悬空）。
