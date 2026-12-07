# 远期想法 / Backlog

> 这里只记录"方向性想法"（可能永远不实施），不做排期与步骤细化。
> 规划状态以 `docs/planning/roadmap_v8.md` 为准（**现行**：候选清单，已在落地 C1~C5；v7 已收官 2026-10-27）——
> `roadmap_v4.md` 已收官（2026-09-12）、`roadmap_v5.md` **已条件收官**（2026-10-09；G5 拆仓 ⏸ 暂缓 = **D98**，
> 其余未开工项已移交 v6）；本文件避免把未成熟想法写进 roadmap。

---

## 2026-12-07：**Debug 全量 gpu 组首次跑通** —— 三个 Debug-only 缺陷 + 两条失效门禁

**背景**：V9 阶段 0/1 统一 Diligent 来源（`ASG_DILIGENT_MODE=auto`）时顺手在 **Debug** 下跑全量
`-L gpu`。此前 `-C Debug` 的 gpu 组**从未跑过**（`.build/bin/Debug` 不存在；12-01 验收实际是
Release）⇒ DG **Debug 库里的断言**一次暴露了三个问题（Release 里这些断言是空操作）。

**已修**：

1. **per-draw 槽的 `VerifyDynamicBufferOffset` 断言（四端全崩）**：把 DrawItem 绑**整块** SRV
   默认视图（131072 B）后再叠 `SetBufferOffset(slot * 512)` ⇒ `offset + range > size`。
   修法 = 每块一个 **512 B「单槽窗口」视图**（`ModernPipeline::slot_window_view`，懒建缓存），
   仍保留"逐 draw 只改 offset"的低开销写法。原注释「D3D12/VK/GL 无此校验」**是在 Release
   下的观察**，已更正为"只有 Debug 断言拦得住"。
2. **IBL BRDF LUT 重建覆盖 SRB 指针**：`IblCache::bake_brdf` 未 `Release()` 就
   `CreateShaderResourceBinding(&brdf_srb)` ⇒ Debug 断言「Overwriting existing shader resource
   binding pointer」。**换环境图**（`scene_diff --env-alt`）必炸。
3. **资产文件名大小写**：`asg_verification/CMakeLists.txt` 写 `Fabric_basecolor.png`，真实文件是
   `Fabric_baseColor.png`（Windows 免疫、Linux 直接找不到）。

**已删（失效门禁，不是"为绿而删"）**：

- `gpu_unlit_{off,on,changes}` / `gpu_sheen_{off,on,changes}`：靠 `ASG_UNLIT_ALL` / `ASG_SHEEN_ALL`
  造 A/B 差异，而这两个**视觉诊断环境变量**已于 2026-11-24（`5282ffc`）按"不保留诊断开关"的决定
  移除 ⇒ `_on` 与 `_off` 渲染**逐位相同**（实测 `max=0 big=0.00%`），`_changes` 必然红。
- **覆盖缺口**：`KHR_materials_unlit` / sheen 的**着色分支**暂无独立门禁；四端一致性由
  `gpu_t1mr`（ToyCar 自带 sheen）间接覆盖。**补法建议**：给 `scene_diff` 加**命令行**开关
  （如 `--force-material-unlit` / `--force-material-sheen`），**不要**恢复环境变量。

**口径调整（有理由，非下调）**：

- `gpu_msaa_diff_toycar` 加 `--modern-tol 8`：4× MSAA 下 vk vs d3d12 有个别像素差 **6/255**
  （实测 `over(3)=0.0001%` = 1 个像素）。4× 档四端采样点布局本就不同（`verification/msaa.md` §2），
  严档 3 对 MSAA 属偶发红；1× 档的逐位一致仍由 `gpu_rg_*` 守。
- `gpu_upload_stress_release_d3d12` **注销**：撞已登记的 D3D12 GPU 可见 sampler 描述符堆缺陷
  （本文件 2026-10-14 条），与"保活"判据无关 —— 与 `budget` / `prep` 两组的处置对齐。
- `gpu_upload_stress_prep_gl` 仍是**已知抖动**（`perf` 档；本次单跑红、复跑绿）。

**结论**：Debug 下非 GPU **24/24**、gpu **141 条全绿**（perf 抖动除外）。

---

## 2026-11-05：**CMake 预设重构（开源前 P0）** —— 设计已定，待实施

**现状问题**（`CMakePresets.json` 只有 1 个 `default`）：
`binaryDir` 固定 `.build`；`testPresets.configuration` 写死 `Debug`（无法测 Release）；
`ASG_BUILD_*` 全 `true`（只想编库的人也被迫编 155 条 GPU 验证）。

**设计（2026-11-05 定，**不要**用「每 preset 独立目录」）**：

| 关键决策 | 理由 |
|---|---|
| **Debug / Release 共用一个目录** | `Visual Studio 17 2022` 是**多配置生成器**，`.build/bin/{Debug,Release}` 天然共存，`--config` 决定 |
| **`binaryDir` 不带 `${presetName}`** | `msvc` 直接落 `.build`，**不破坏现有构建产物** |
| **只 4 个 configurePreset** | 日常只需 `msvc`；其余按需创建、用完可删 |
| **`"version": 5`** | = CMake 3.24；**不能写 6**（3.24/3.28 用户会报 `Unsupported version`） |

| configurePreset | 目录 | 何时用 | 增量 |
|---|---|---|---|
| **`msvc`** | `.build` | **日常（唯一必需）** | 2.8 GB |
| `msvc-full` | `.build-full` | 跑 GPU 四端对拍（`ASG_BUILD_VERIFICATION=ON`） | +3 GB（可删） |
| `asan` | `.build-asan` | 查内存错误 | +3 GB（可删） |
| `clang-cl` | `.build-clang` | 需要 UBSAN/TSAN | +3 GB（可删） |

`buildPresets`：`debug` / `release`（都指 `msvc`）+ `full-debug`（指 `msvc-full`）。

**顺带收益**：`msvc` 不编 `asg_verification` ⇒ 编译时间与磁盘都下降。

**状态**：⬜ 设计已定，**待实施**（用户 2026-11-05「明天再改」）。

---

## 2026-11-05：**跨平台 / 非 MSVC 工具链的结论**（已拍板：开源前 MSVC-only）

**决策**：开源前**不**做 `clang-cl`，**不**做 MinGW；编译器保持 **MSVC**。

**依据（2026-11-05 评审 + 实测）**：

- **Diligent 是 MSVC 编译的静态库**：`DiligentCore.lib` **1.48 GB** + 少量 2 KB 导入库 + 后端 DLL（混装）。
  实测 `asgd.dll` = **49.7 MB** 且 `bin/` 内无 `GraphicsEngine*.dll` ⇒ **Diligent 静态链入，当前无 DLL 依赖问题**。
- **MinGW 原理上不可行**：MSVC 静态库与 Itanium ABI 在**名称修饰 / 异常模型 / STL 布局**三重不兼容
  ⇒ 必须用 MinGW 自编 Diligent，而**上游从未验证 Windows + MinGW**。成本 1~3 周且可能失败，
  长期维护 每人月 10~20%（第二套 triplet / 库名 / GPU 基线 / issue 面）。
- **clang-cl 可行且便宜**（同 ABI / 同 triplet / ≈1 个 preset + 半天），但它**不是跨平台方案**
  （仍只产出 Windows 二进制）。真实收益是 **UBSAN / TSAN**（`ASG_SANITIZE` 的 clang 分支一直缺工具链，
  见 `roadmap` V7.6 与 `open_issues` §3-4）与**诊断质量**。

**重新考虑的触发条件**：

| 工具链 | 触发 |
|---|---|
| **clang-cl** | 需要 UBSAN/TSAN，或模板报错影响效率 ⇒ **半天可加** |
| **MinGW** | 出现明确的「不装 VS」用户群诉求，或要进 MSYS2 生态 |
| **Linux** | `roadmap` §B.11（评估页尚未出） |

**状态**：✅ 决策已定（2026-11-05），无待办。

---

## 2026-11-05：**`AnimationManager` 应提升为 `Viewer` 的成员实例**（用户定方向，待 viewer 优化）

**现状：两处临时落点**

| 位置 | 形态 | 问题 |
|---|---|---|
| `viewer.cpp::run()` | **局部变量** | 只服务单视图 `asg::show`；播放状态活不过 `run()` 的作用域，外部无法 `play()/stop()` |
| `model_viewer/main.cpp` | **文件级 `g_anim_manager`** | 多窗口 / 多模型下的临时解；示例层不该承担框架职责 |

**目标形态（用户 2026-11-05 明确）**：**一个 `AnimationManager` 实例挂在 `Viewer` 上**
—— viewer 进程一份，可跨帧持有播放状态、可被外部 `play()/stop()/切 clip`、可被多个 `View` 共享。

**阻塞点**：`viewer.h` 是**公共头**，不能 include `animation_player.h`
（后者 include 了 `nodes/*.h`，会污染公共依赖）⇒ 需 **PIMPL**
（`struct AnimationState; std::unique_ptr<AnimationState> anim_;`）或前置声明 + 可选依赖。

**验收**：`Viewer::play_animation(group, clip)` / `stop_animation()` / `animation_time()` 可用；
`model_viewer` 能删掉 `g_anim_manager` 那段（现在已加注释指向这里）。

**状态**：⬜ 未实施（2026-11-05 记录，**待 viewer 优化时一起做**）。

---

## 2026-11-04：**OSGB 深化清单**（已评估，暂不实施 —— 不阻塞 V8 收尾）

**现状**：解析 / 贴图（含图集 edge-extend）/ 材质 / 两级 `PagedLOD`（像素模式）/ 线程池调度 / 视锥剔除 / 目录模式全部可用；
57 瓦片整景 9180 帧不崩，画面与 `osgviewer` 基本一致。

**每条都带「触发条件」——没触发就不动。**

### A. 整景懒加载（**唯一质变项**）

- **现状**：`osgb_probe::load_tile_directory` 一次性 `read_osgb` 所有根瓦片 ⇒ 925 瓦片（黄陵 `Data`）要等几分钟、吃几 GB；视野外的也在加载。
- **方案**：把每个根瓦片包成一个 `PagedLOD`（`filename` 指向它自己的 `.osgb`，`bound` 用瓦片包围盒），交给 `DatabasePager` 按距离加载 ⇒ 目录**秒开**、按需长出来。
- **触发条件**：下一份数据 **> 200 瓦片**。
- **改动面**：`osgb_probe/main.cpp` 的一个函数（架构复用现有 `PagedLOD` + `DatabasePager`，不需要新机制）。

### B. 兼容性（换数据才中招，每条 < 1 天）

| 项 | 现状 | 触发条件 |
|---|---|---|
| `DrawArrays` / `DrawArrayLengths` | `osgb.cpp:587` 返回 `indices = nullptr`；非索引几何能否画出**取决于后端**（需实测） | 遇到非索引导出的瓦片 |
| `IMAGE_INLINE_DATA` | **零支持**（代码里无 `imageDecision` 分支） | 贴图是原始像素而非编码文件（某些 CC 导出配置） |
| `Matrix` 轴系共轭 | 顶点做了 Z-up→Y-up，但 `MatrixTransform::matrix` 没做 `R·M·R⁻¹` | 带**非单位**矩阵的瓦片 ⇒ 整棵子树错位 |
| `Switch` / `Billboard` / `Sequence` | 兜底成空 `Group`（保住子树、不表达语义） | 瓦片里真有这些节点 |

### C. 性能（要有数据支撑再做）

| 项 | 收益 |
|---|---|
| **L2 文件缓存**（卸载后保留已解码的 subgraph） | 来回拖拽时省掉「重读 + 重解码 + 重 edge-extend」 |
| **卸载改按内存预算**（现按「30 帧宽限」） | 大场景内存可控 |

### D. 暂不做（无触发条件）

- **ECEF / 大地坐标**：当前两份数据是局部 ENU（几百米），float 够用；见本文件 2026-11-01 条目。
- **测区元数据**（`metadata.xml` / SRS）：无消费者。

**状态**：⬜ 已评估、未实施（2026-11-04）。

---

## 2026-11-04：**`osgb_probe` 是诊断工具，不是正式示例** —— 需要拆分（未开工）

**用户指出的问题**：`osgb_probe` 只是个占位测试，不能当成对外示例。

**现状**：它同时承担了两件事——
1. **诊断**（`--stats` / `--dump-cull` / `--dump-order` / `--crash-test` / `--limit` / `--no-texture` / dump 场景树）；
2. **「唯一能看 OSGB 的入口」**（拖动/缩放浏览）。

两种用途混在一个二进制里：对外示例不该有 `--crash-test`，而诊断工具不该是唯一入口。

**定位（写死）**：
- `osgb_probe` = **诊断探针**（名字里就是 probe），可以继续堆调试开关，**不对普通用户宣传**；
- 正式示例 = 新的 `osgb_viewer` / 最终并入 `asg-viewer`（`roadmap_v8` **U-3 / T-1**）。

**分步计划**：
1. **近期**：新增 `osgb_viewer` 作为正式示例——命令行只有 `<path>`（文件 / 瓦片目录 / `Data` 目录）+ 可选 `--stats`；
   交互 = 拖动 / 缩放 / Esc；**默认零诊断输出**。
2. **中期**：并入 `asg-viewer`（U-3）——统一入口，`--backend` 切四端，glTF 与 OSGB 同一套操作。

**正式示例的验收标准**（避免又变成"验收示例"）：
- 新用户三条命令内跑起来：`build` → `osgb_viewer <Data目录>` → 拖动可见；
- 默认输出**只有**必要的启动信息（边界、相机），不刷 `[cull]` / `[stats]` / `[tiles]`；
- 诊断开关全部默认关闭，且不与主流程耦合（关掉不影响渲染路径）。

**注意**：`U-3` 的动手依赖「API 对照基准」（`api_ergonomics.md` §5，用户拍板"要有对照再动"）——
所以**第 1 步（`osgb_viewer`）可以做**，**第 2 步（并入 `asg-viewer`）要等对照数据**。

**状态**：⬜ 未开工（2026-11-04 记录）。

---

## 2026-11-04：**改 `nodes/*.h` 的成员布局后必须 clean 重编** —— 已踩（已解决）

**现象**：`LOD::bound` 从 `dsphere`（32B 值）改成 `ref_ptr<Bound>`（8B 指针）后，增量构建通过、回归全绿，
但整景渲染 **14 秒必崩**（访问违例，无规律）。

**dump 证据**（`cdb -z crash_*.dmp -y <pdb目录> -c ".ecxr; kb"`）：
```
asgd!asg::Bound::valid+0xf        movsd xmm0,[rax+28h]     ← radius 在 +0x28，偏移对
asgd!asg::LOD::select_child+0xb8
asgd!asg::DatabasePager::update+0x2b2
rax = 0x4026001AB3FDC760          ← 一个 double（≈11.0）被当成 Bound* 解引用
```

**根因**：某个 TU 仍按**旧布局**编译（`dsphere` 32B），写进去的 8 字节被新代码当指针读。
典型的 ODR / 陈旧 `.obj` —— **不是逻辑 bug，所以单看代码查不出来**。

**解法**：`cmake --build .build --target osgb_probe --config Debug --clean-first`（183 秒）后，
25 秒压测不崩、无新 dump。

**纪律**：改 `include/asg/nodes/*.h` 的**成员类型或顺序**（不只是加函数 / 注释）后，
一律 clean 重编 —— 增量构建对「内联函数里被折叠的成员偏移」依赖跟踪不可靠。

**顺带落地**：`osgb_probe` 内置崩溃转储（`crash_dump.{h,cpp}`，`--dump-dir` / `--no-dump` / `--crash-test`），
抓 SEH / `std::terminate` / purecall / CRT 参数错误四类；dmp 用 cdb 一条命令就能拿到 asg 侧调用栈。

---

## 2026-11-04：**包围体统一（Bound 体系）+ CPU 视锥剔除** —— 分两段，第一段在工

**背景**：`LOD::bound` 是孤立的 `dsphere` 字段；`Shape` 与它平行、互不引用；`scene_collect` **没有 CPU 视锥剔除**（只有掩码 + GPU 实例剔除），视野外瓦片照旧提交 draw。整景模式（925 瓦片）放大这一问题。

**目标分层（用户拍板）**：
- `maths/`（`dsphere` / `dbox` / `dplane`）= **值类型计算原语，全部保留**（`SphereBound` 内部就用 `dsphere`）；
- `nodes/` 的 **`Bound`** = **对外唯一包围体表示**（节点字段 / `ComputeBounds` 返回 / 剔除依据）；
- `Shape` = **只做 glTF 2.1 往返**（局部空间、声明式），不参与运行时剔除；
- **CPU 剔除是节点级**（`LOD` / `Mesh`），三角面级交 GPU（`Geometry` 不覆写）。

**第一段（Bound 体系 + LOD 迁移）—— ✅ 已完成（2026-11-04）**
- [x] `nodes/bound.h/.cpp`：`Bound : Object`（基类带 `center`/`radius`，OSG 式）+ `SphereBound` + `BoxBound`
- [x] `LOD::bound`：`dsphere` → `ref_ptr<Bound>`（`nullptr`/`!valid()` ⇒ `select_child` 返回 -1，安全失败）
- [x] `osgb.cpp`：`setCenter`/`setRadius` **暂存**到 `lod_bound_center_/radius_`（两条命令顺序不保证），`finish()` 统一材料化 `SphereBound`
- [x] `database_pager.cpp` 的 `priority`、`osgb_probe` 的 dump、`lod_test` / `database_pager_test` 同步
- [x] **序列化不改格式**：`LOD::read/write` 仍用 `bound_center_x/y/z` + `bound_radius` 四个标量，`read` 时材料化 `SphereBound`（`radius < 0` ⇒ `nullptr`）
- [x] 验收：两份 OSGB（高李庄 `Tile_+000_+001` / 黄陵 `Tile_+005_+018`）dump 与迁移前**逐字段一致**；回归 **669/165/2284/84 全过**

**第二段（Frustum + 剔除）—— 待第一段验收后**
- [ ] `maths/frustum.h`：**从 `modern_path.cpp:1028-1045` 抽出**（Reverse-Z + NDC z∈[0,1]，`dplane[6]`），GPU `CullParams` 与 CPU 共用同一函数（**不要另写 Gribb-Hartmann**）
- [ ] `ComputeBounds`：公有成员 `dbox bounds` → `ref_ptr<Bound> bound`（内部仍用 `dbox` 累加）
- [ ] `scene_collect`：`LOD` 分支**先剔除再 `select_child`**，用 `parent_world` 变换 `Bound`（`osgb.cpp:472-474` 确实会产出 `MatrixTransform`）
- [ ] `ASG_DUMP_CULL=1`：`visited` / `culled(lod,mesh)` / `draw_items.size()`

**已知遗留（不做会忘）**
- [ ] **阴影趟冲突**：全仓库只有一次 `collect`（`record_traversal.cpp:371`），阴影趟复用 `input.draw_items`；剔除后阴影「缺投射者 + `prepare_shadow_params` 范围随视锥抖动」。开阴影（`shadow_map_size_ > 0`）前必须为阴影趟做独立 collect，且 extent 不依赖可见集
- [ ] `BoxBound` 落盘会退化成球（LOD 序列化走 4 个标量）——需要时再评估是否改格式
- [ ] `Mesh` 联合球剔除（OSGB 不产 `Mesh`，第二段暂不做）
- [ ] `dsphere{}` 默认 `radius = -1`（`valid() == false`），`SphereBound` 构造须校验有效性

**状态**：🔨 第一段实施中（2026-11-04 起）。

---

## 2026-11-01：**大坐标浮点精度（ECEF / 相机相对化）** —— 触发条件待定，稍后讨论

**位置**：OSGB 倾斜摄影显示（`asg_data_bridge` 读 `.osgb`）。

**问题**：asg 变换链路**全 float**（`MatrixTransform::matrix` / `Camera` eye·view / `scene_collect.world` 均 `mat4`）。ENU/投影坐标（测区 ≤ 几百 km）float 精度 0.06mm~6mm，够用；但 **ECEF 地心坐标**（±千万级）float 精度 ~0.6m ⇒ 顶点抖动/裂缝。

**结论（2026-11-01，用户拍板「稍后讨论」）**：**暂不动**。触发条件 = 真遇到 ECEF 大坐标数据且实测抖动。届时**优先试「场景根平移偏移」**（读入时减测区中心、把场景搬到原点附近，float 照用），其次才评估全链路 float→double（`MatrixTransform`→`dmat4`、`Camera`→`dvec3`、`scene_collect`→`dmat4`、GPU 相机相对化）。

**状态**：⬜ 未排期（稍后讨论）。

---

## 2026-11-01：**OSGB 倾斜摄影显示 —— 两个待修问题**（黄陵瓦片，2026-11-02 继续）

**位置**：`asg_data_bridge/src/osgb.cpp`（贴图映射）、`database_pager.cpp` / `scene_collect.h`（LOD 切换）。

**问题 1：贴图局部区域错乱**（黄陵瓦片，中间区域出现**黑色 + 青色三角形碎片**）。

**根因（2026-11-02 定位）**：OSG 里**多个 Geometry 常共享同一个 `osg::Material`**，而贴图挂在
**每个 Geometry 自己的 StateSet** 上。`osgb.cpp` 的 `finish()` 直接往共享 Material 写
`base_color_image`，且只在 `nullptr` 时写 ⇒ **第一个几何的图「赢」**，其余几何全部贴错图。
⇒ 修复：每个 Geometry 用**独立 Material 副本**（复制颜色/unlit/double_sided 等，贴图各自设置）。

**问题 2：LOD 切换跳变**（从「最模糊」直接跳到「最清晰」）。

**根因（2026-11-02 定位）**：`LOD::select_child` 用「相机到包围球**球心**」的距离。倾斜摄影单块
瓦片半径上百米，站在建筑旁「到球心」仍有几十米 ⇒ 永远判不到近处，只能停在粗模。
⇒ 修复：距离模式改用「到包围球**表面**」的距离（像素占比模式仍用球心距离，两者语义不同）。

**顺带确立的数据认知**（两份数据实测一致，黄陵 / 高李庄）：
- 所有层级的 `bound.center` / `bound.radius` **完全相同**（是「整块瓦片」的 bound，不是子区域）；
- `range_max = radius × 2^k`（k = 从根往下的深度）⇒ **range 编码的是层级序号，不是距离阈值**；
- `RangeMode` 恒为 0（`DISTANCE_FROM_EYE_POINT`）；
- 标准 `osgviewer` 打开这类文件**不会逐级下钻**（`CullVisitor` 只在 `child == nullptr` 时加载
  `filename`，而 OSGB 把「本地几何 + filename」塞在同一级）⇒ ContextCapture 用自己的 Viewer 驱动。

**状态**：✅ 已修（2026-11-02）。遗留：拖拽时 LOD 切换仍有轻微跳动（硬切换，无过渡动画）。

### 2026-11-04：**OSGB 的 PagedLOD 真实结构（用 `osgconv` 定死）**

**用 `osgconv` 把 `.osgb` 转成 `.osgt`，一次性看清了真实结构**（此前全是猜测）：

```
osg::PagedLOD {
  RangeMode PIXEL_SIZE_ON_SCREEN        ← 不是距离模式！
  RangeList 2 { [0, 32.171] [32.171, 1e+30] }
  RangeDataList 2 { ""  "Tile_+000_+001_L16_0.osgb" }
  Children 1 { osg::Geode { ... } }     ← 只有本地几何，占 range[0]
}
```

**这是标准的两级 `PagedLOD`**：
- `range[0] = [0, R]` → `children[0]`（本地几何），`RangeDataList[0] = ""`；
- `range[1] = [R, 1e30]` → `children[1]` 不存在，`RangeDataList[1] = "L16"` ⇒ `needToLoadChild` → 请求加载。

**由此修正了三处长期误解**：

| 之前的误解 | 真相 |
|---|---|
| 「本地几何 + filename 塞在同一级，需要拆级」 | **数据本来就是两级**，不需要拆级（已删掉 `split_external_level` 调用） |
| 「`RangeMode` 是距离模式」 | **`PIXEL_SIZE_ON_SCREEN`**。用距离解释会「越远加载越细」（实测反了） |
| 「每个 PagedLOD 只有 1 个 filename」 | **2 个**，第 0 个是空串。`setFileName` 的索引必须按 `IRArg::UINT` 读（只读 `.i` 恒 0，会把 `['', 'L16']` 读成 `['L16']`） |

**`generic-osgb` 的两个已知偏差**（以 `.osgt` 为准，代码里做了兜底）：
1. `RangeMode` 解析成 0（实际是 1）⇒ `osgb.cpp::finish()` 里**强制**设为 `PixelSizeOnScreen`；
2. `RangeDataList` 的空项语义需要按索引严格存储（已修 `setFileName` 的双判）。

**官方 `examples`（vsg / opengl / threejs）都不处理 `RangeMode`**，只处理 `setFileName` / `setRange` / `setCenter` / `setRadius` / `setDatabasePath`，且都用 `uArg(args, 0)`（`unsigned int`）按索引存进 `std::map` —— 与本次修复方向一致。

**验证方法（以后再遇到解析分歧时）**：
```powershell
osgconv.exe <file>.osgb out.osgt    # 然后搜 RangeList / RangeDataList / RangeMode
```

**状态**：✅ 已修（2026-11-04），画面与 osgviewer 基本一致。

### 2026-11-02：**帧率掉到 10 FPS —— 卸载抖动**（已修）

**现象**：拉近到最细层后稳定 10 FPS；日志 `lods` 在 `114 → 1 → 43 → 57 → 1` 之间反复。

**根因**：卸载循环的判据 `i == selected` 在 `selected < 0`（相机超出**所有** range）时**恒不成立**
⇒ 所有「带 filename 的外部级」在宽限期后全被清空 ⇒ 整棵子树消失 ⇒ 相机拉回来又全部重载
（每轮重传几十张贴图）。`selected = -1` 不是「不需要数据」，只是「暂时离开视野」。

**修复**：
1. `selected < 0` 时**完全不卸载**（卸载只发生在「切到另一级」时）；
2. 宽限期 3 帧 → 30 帧（避免来回拖拽时抖动）；
3. 同步更新 `database_pager_test.cpp` 的断言（原测试断言的正是旧行为）。

**顺带修的**：
- `scene_collect` 里临时加的 `[lod]` 诊断每帧打几千行 `printf`，**本身就把帧率打到 10 以下**（已删）；
- 按 VSG 补的 3 项：`priority` 降序提交（OSG 同款相对位置公式）、`request_status` O(1) 去重、
  失败指数退避（`8 << attempts`，上限 256 帧）。

**状态**：✅ 已修（2026-11-02），帧率回到 200。

### 2026-11-02：**OSGB 目录模式（整片测区一起加载）—— 两个待修**

**位置**：`asg_examples/osgb_probe/main.cpp`（`load_tile_directory`）。

**已实现**：传 `Data` 目录自动扫描 `Tile_*/Tile_*.osgb`，逐个 `read_osgb` 后合并成一个 `Group`；
`--limit N` 限制加载数量；路径用 `Path::wstring()` 传递（`string()` 会转 ANSI，中文路径会乱码导致读不到）。

**问题 1：整体很糊、拉近只有一部分清晰**
根因已实测定位：每个瓦片的 `PagedLOD` **确实拆级了**（`ranges=2`、`files='L16_0u.osgb' ''`），
但目录模式**跳过了 `lod_limit` clamp** ⇒ 相机初始 `dist=241`（按整景包围盒算），
远超所有瓦片的 `range max`（≤50.85）⇒ `select_child` 全部返回 -1 ⇒ 全部 fallback 到粗模。
**修复方向**：目录模式按「典型瓦片半径」算初始距离，或 clamp 到「所有瓦片中有界 range 的最大值 × 0.9」。

**问题 2：LOD 加载慢**
925 个根瓦片一次性全加载，且每张贴图都要 edge-extend（512×512 ≈ 30ms）。
**修复方向**：把每个瓦片包成一个 `PagedLOD`（filename 指向它自己的 `.osgb`），交给 `DatabasePager`
按距离懒加载；或先按「相机周围 N×N 网格」只加载邻近瓦片。

**状态**：⬜ 未修（2026-11-03 继续）。

### 第二轮对抗审查（2026-11-02，27 条：5 HIGH / 17 MEDIUM / 5 LOW）

**已修**：ADV-004 —— `create_object` 对未映射的**节点类**（`Switch` / `PositionAttitudeTransform` /
`AutoTransform` / `Billboard` / `Sequence` / `ProxyNode` …）兜底成空 `Group`（原来返回 `nullptr`，
`addChild` 会把**整棵子树**静默丢掉），并 `warn` 一次。

**HIGH 未修（当前两份数据不触发，但换资产/换布局会中招）**：

| id | 问题 | 为什么现在不能单点修 |
|---|---|---|
| ADV-001 | `setFileName` 的级索引是 `unsigned int`（`.u`），代码读 `.i`（恒 0） | **与 ADV-002 是同一个结构问题**：`setFileName(i)` / `setRange(i)` 用「级索引」，而 `add_child_to` 用「addChild 序号」。当前数据恰好 `i==0` 且每个 PagedLOD 只有一个 filename，所以掩盖了错位；单独修 ADV-001 会立刻让现有数据的 filename 落空（已实测验证）。 |
| ADV-002 | `setRange` 丢弃 `args[0]`（级索引），且「只有 filename、没有 child」的级不会被建出来 | 同上。需要引入「级槽位」概念：`reserve_level(i)` + `set_child(i, …)`，让 `children/ranges/filenames` 按**级索引**而非 addChild 序号对齐；同时支持「只有 filename 的空级」。 |
| ADV-003 | `DrawArrays` / `DrawArrayLengths` 完全不支持（`primFirst/primCount/primLengths` 零引用） | 需要一个 `build_indices_from_arrays()` 分支（按 `first/count` 或 `lengths` 生成索引，并对 `DrawArrayLengths` 按 run 独立展开，参考 `vsg_scene_builder.h` 的 `DrawArrays` 分支）。 |
| ADV-005 | `imageDecision` 未读 → `IMAGE_INLINE_DATA`（`pixelData` 是原始像素而非编码文件）静默无贴图 | 需要实现 `makeInlineImage`（`dataType`/`pixelFormat` → RGBA8，参考 `vsg_scene_builder.h` 的 `makeInlineImage`）。 |

**MEDIUM 里最值得先做的三条**：
- **ADV-012**：`extend_image_padding` 缺 `filled == 0` 早退 ⇒ 大 padding 图会**跑满 64 轮全图扫描**
  （每张图、每个瓦片都跑一遍；主瓦片还在主线程上）；
- **ADV-017**：`scene_collect` 的 fallback 取「**第一个非空 child**」（= 最细级），应改为取「**粗模级**」
  （否则该退回粗模时仍画细模，还让细模迟迟不卸载）；
- **ADV-027**：`Matrix` 没做 Z-up→Y-up 共轭（顶点做了 `R`，矩阵没做 `R·M·R⁻¹`）⇒ 带非单位
  `MatrixTransform` 的瓦片会整体错位。

---

## 2026-11-01：**AGENTS.md §2「当前阶段」历史快照漂移** —— 重述（桥出局→已回归、roadmap_v6→v8）

**位置**：`AGENTS.md` §2「当前阶段」（约 L40 超长段）+ §3 目录结构（L55-56 `asg_data_bridge` 占位、L65 `roadmap_v6.md（现行）`）+ 本文件 L4「roadmap_v6 现行」。

**问题**：这些位置嵌着 v4/v5/v6 里程碑历史快照，已漂移：
1. `v6 C64「桥出局」`（2026-10-12）→ 数据桥**已回归**（2026-10-20 口径，负责 `.obj` via assimp）；
2. `roadmap_v6.md（现行）` → **v7 已收官（2026-10-27）、v8 在落地**；
3. gpu CTest「93 条」等 v4/v5 逐项增量，属里程碑级历史，宜压缩或归档。

**状态**：✅ 已处理（2026-11-01 重述 §2 + 目录结构 + 本文件 L4）。

---

## 2026-10-31：**材质/贴图「值去重」** —— 工具范畴，核心库不做（`Mesh` 层设计评估产出）

**位置**：`Mesh` 层设计讨论（引入 `Mesh` 聚合多 primitive，每 primitive 独立 material）。

**问题**：用户手动 `Material::create()` 10000 次（值相同但**对象不同**）时不会自动合并——`ref_ptr` 只做"对象共享"（多个引用指向同一对象），不做"值去重"（相同值的不同对象合并）。

**判断**：这是**工具/资产管线范畴**（导入工具、优化器），不是核心库职责：
1. **语义风险**：值相同的两个 Material 可能是用户**故意分开**的（后面要单独改其中一个），自动合并破坏意图；
2. **性能成本**：值比较去重要逐字段比（PBR 参数 + 多个贴图引用），放渲染热路径/读写核心不合适。
   对比：glTF 的 `materials[]` 去重本质是"索引引用"（作者决定哪些共用一个），asg 用 `ref_ptr` 对象共享天然对齐；读侧 `build_material` 按索引缓存、写侧按对象指针去重，已自动复用。

**状态**：⬜ 未排期（记备，等"资产导入/优化工具"出现时再议）。

---

## 2026-10-22：**`MaterialKey` 不含三张 IBL SRV** —— 换环境图后 SRB 不会重绑（潜伏 bug，待修）

**位置**：`modern_pipeline.cpp` 的 `MaterialKey{pso, base, emissive, mr, occlusion, normal, sampler}`
与 `if (!srb)` 才 `Set` 的分支。

**问题**：三张 IBL（irradiance / prefiltered / BRDF LUT）是**每帧传入**的指针，但不在缓存键里，
且 `Set` 只在 SRB 新建时执行一次 ⇒ **重新烘焙（换环境图 `--env`）之后，所有已建 SRB 仍绑旧纹理**。

**影响**：换环境不生效（画面还是旧环境）；也让"替换 LUT 再对拍"这类实验**默认失真**
（本轮判断失误的直接原因之一）。

**修法**：把三张 IBL SRV 纳入 `MaterialKey`（或检测指针变化时重绑）。

**状态**：✅ **已修（2026-10-27）**。实际修法与验证过程中另发现**同源的第二个 bug**：

1. `MaterialKey` 扩到 **10 元**（加入 irradiance / prefiltered / BRDF LUT 三张 SRV）；
2. **换环境时清空 `material_srbs_`**（`ibl_key_` 记录上一组 IBL 指针）：只把 SRV 加进键还不够 ——
   新键在**录制期**才首次命中就会在录制期建 SRB，直接撞 `assert(pass == Prewarm)` / DG 的
   `VerifyResourceBinding`。清空后由本帧预热重建，顺带避免环境反复切换导致缓存无限增长；
3. **天空 SRB 也必须重建**：`g_sky_tex` 是 MUTABLE，DG 不允许给"已提交过"的变量改绑新纹理
   ⇒ 换环境后第一次 `CommitShaderResources` 就断言
   （`Non-null texture view ... already bound to mutable shader variable 'g_sky_tex'`）。
   现按 `sky_srv_key_` 变化 `Release()` 后重建。

**判据**（`gpu_env_switch` / `_changes` / `_meta_assert`）：
用 `--scene toycar`（**天空不可见**）+ `--env A --env-alt B`，同一进程内换环境各渲一张；
两张图**必须不同**（实测 max=245 / 98.35% 像素）。选 toycar 是为了**排除天空**这条干扰：
天空变了也会让两张图不同，那样判据就测不出材质 SRB 的复用。元断言 = "环境 A vs 环境 A 必须判失败"。

---

## 2026-10-22：GL 与三端在**掠射视角**的 IBL 差异（`gpu_two_textures` view1，14.5%）—— **已解决**

**状态**：⏸ 停查（用户决定：先收尾，记录结论）。

**现象**（`two_quad --views 2`）：

> ⚠️ 勘误：本文早期写"GL 老路径/现代路径结果相同" —— 实则自 `b11087b` 起 **GL 恒走现代路径**
> （`render_engine.cpp` 里 `legacy_gl = false`，`render_path.cpp` 只有 `ModernPath`），
> `--gl-modern` 已是**空操作** ⇒ 两条命令必然相同，**不构成排除依据**。

| 视角 | 结果 |
|---|---|
| view0（正面） | `max=7` → **PASS** |
| view1（绕焦点 120°，掠射） | `max=33`、**面积 14.5118%**（`blob=133741px`，**恰好等于 quad 面积**）、`mean=2.7`、`big(>64)=0` |

**已排除（全部实测，探针输出 vs VK 均为 `max=1` 级）**：
albedo / 法线 `nrm` / AO / `mr_tex` 采样 / `ps_input.mr`（per-draw 因子）/ `view_dir` /
`irradiance` cube / `prefiltered` cube（mip 0 / 6 / **6.5 小数 LOD**）/ `g_ambient` /
IBL 烘焙产物（三端均值差 **1e-9**）/ 关闭 mip（`MipLevels=1`，数值逐位不变）/
`--env-intensity 0` 时 **`max=1 PASS`**（⇒ 差异 100% 在 IBL 项内）。

**BRDF LUT 实验（重要，且**证伪**了"LUT 是 view1 根因"）**：
- FX 的 LUT 由 `PBR_Renderer::PrecomputeBRDF` **各端各算**，内容确实不同
  （整表对拍 `max=188`、`big(>64)=6.49%`）；
- 用 **CPU 生成确定性 LUT**（Karis split-sum，RGBA8 与 RGBA16F 都试过）后：
  **现代三端变为 `max=1` 逐位一致** ✅，但 **GL 仍不同**，且
  **view1 的 14.5118% / 133741px 完全没变** ❌
  ⇒ **LUT 不是 view1 的原因**。

**✅ 已解决（2026-10-22，一次改动 + 独立审查纠正了错误结论）**

**真因**：GL 的 **IBL immutable 采样器寻址用了 `WRAP`**，而三端的 IBL 采样器是
`pipeline_->sampler(nullptr)` = `default_sampler_desc()` = **`CLAMP`**
（老 GL 路径同样是 clamp）。LUT 的查表坐标是 `u = n·v`、`v = roughness`，
**掠射时 `u → 0`，正是 WRAP 与 CLAMP 唯一分歧的地方**；cubemap 面边界同理。
⇒ 完美解释"只在 IBL 参与时出现 / 只在掠射视角出现 / 面积恰等于物体面积"。

**修法**（`modern_pipeline.cpp`）：IBL 三张单独用 `ibl_immutable_desc = default_sampler_desc()`
（clamp），材质那 5 张仍用自己的 desc。

**结果**：`two_quad` view0/view1 双双 **`max=1` PASS**；全量门禁由
**97/124** 提升到 **124/124**（另两条红是"GL 二等公民"时代的过期断言，已同步更新：
`gpu_gl_rejects_t2`→`gpu_gl_accepts_t2`；`upload_stress --budget` 的 GL 判据
`budget=ignored`→`budget=ok`）。

> ⚠️ **记录一次判断失误**：本条曾被我判定为"掠射角浮点放大、不可修"，
> 依据是"换 CPU BRDF LUT 后 view1 面积不变"。该推理**错**在两点：
> ① `MaterialKey` 不含三张 IBL SRV，SRB 只在创建时绑一次 ⇒ 换 LUT 的实验可能根本没生效；
> ② 真正的原因是**采样器的寻址模式**，与 LUT 内容无关。
> 结论来自一次独立代码审查（逐行核对 immutable 表的构造），而不是继续加探针。

**遗留可选改进**（未合入）：CPU 版 BRDF LUT 能让**现代三端** LUT 同源
（`max=1`），是与"四端同源"目标一致的独立收益；因对 view1 无效且 GL 仍读不到，
暂未合入。

---

## 2026-10-22：**场景级材质合并**（`material_switches` 有数据支撑，优先级低于能力线）

**数据**（`ASG_DUMP_DRAW_ORDER=1` 的汇总行新增 `material_switches`）：

| 场景 | draw | 材质切换 |
|---|---|---|
| `toycar` | 3 | 2 |
| `materials` | 16 | 15 |
| `grid` | **1600** | **1599** |
| `transform` | 9 | 8 |

⇒ **`material_switches ≈ N-1`**：现有场景里**每个几何各自持有一个材质对象**
（glTF 读侧按 `material` 索引去重是对的 —— `gltf_read.cpp:1532` 命中 `materials_[index]` 缓存；
但测试场景用 `make_colored_box(color)` 逐个新建材质）。

**后果**：`V7.3` 批 2 的「不透明段按 `(bin, value, 材质)` 聚簇」**目前完全空转** ——
排序键正确，但数据里没有可聚簇的相同材质。VSG / DG 的批处理收益都以"材质已共享"为前提。

**做法**：给 `Material` 加**值语义去重**（同参数 ⇒ 同一实例），或提供场景级 `material_cache`，
让同参材质只保留一份；然后用 `material_switches` 量化收益（判据：明显小于 draw 数）。

**风险**：需定义"相同"的字段集（含 shader 名 / 参数 / 贴图指针），且不能破坏现有去重测试
（`tests/state/material_test.cpp` 已有"仅阈值不同的材质不得被去重"的用例）。

**为什么不做**：能力线（蒙皮）优先；此项属微优化，且必须**先有共享材质的数据**才谈收益。

---

## 2026-10-22：**色调映射（Tone Mapping）缺失** —— 应作为独立功能排期

**性质**：**管线缺失的一环**（正确性），不是"画面特效"。

**现状**：`resources/shaders/` 里没有任何 tonemap / ACES / Reinhard / exposure 实现；
光照结果（线性 HDR）**直接写进 8-bit sRGB 靶**。

**后果**（实测可见）：高光硬裁剪（无滚降）、中间调压平、暗部发闷 —— ToyCar 的
`Fabric` 资产是 `roughness=1` 的哑光红布，我们渲染出来接近**黑褐色**。

**与 DG 官方 `GLTFViewer` 的差距主要来自这里**：对方开了 tone mapping
（`Average log lum 0.300 / Middle gray 0.180 / White point 3.000`），并另配
`light intensity 3.0` / `IBL scale 1.0`。⚠️ 但**不能指望"加上 tonemap 就与示例一致"** ——
光照强度与 IBL scale 的语义也不同。

**为什么单独排期（不混进 M7）**：
1. M7 的目标是"GL 与三端一致"，与 tonemap 无关；
2. tonemap 会改变**所有像素基准**，与 M7 的验收互相干扰；
3. 它是四端共有的一步，做完反而让跨端对拍更稳（差异不被硬裁剪放大）。

**实施要点**：主 Pass 之后、写最终靶之前加一步 —— 曝光 → tonemap（ACES 近似或 DG 的
log-average 方案）→ sRGB 编码；参数（曝光 / 中间灰 / 白点）进 `RenderSettings`，
供 `model_viewer` / `scene_diff` 调节。

**判据**：无逐像素基准（观感项）⇒ 与参考实现在**同参数**下的直方图 + 肉眼对比。

**状态**：✅ **已实现（2026-10-27，`V7.10`）**。

| 层 | 内容 |
|---|---|
| 纯数学 | `include/asg/render/tonemap.h`：ACES（Narkowicz 拟合）+ Reinhard 扩展式；`None` **逐位原样返回** |
| 单测 | `tests/render/tonemap_test.cpp`（6 例）：关闭档逐位、ACES 解析锚点（x=1 ⇒ 2.54/3.16）、Reinhard 白点语义、单调性/值域、曝光在曲线之前、通道独立 |
| 管线 | `RenderSettings::{tone_map, exposure, white_point}` → `DgContext` → `ModernPath` → `ModernPipeline::update_tonemap`（16B 帧级 `AsgToneMap` cbuffer）→ PS 尾部 `asg_tonemap_apply` |
| 参数 | `scene_diff --tonemap off|aces|reinhard --exposure X --white-point Y` |
| 门禁 | `gpu_tonemap_off/aces/changes/identity/identity_check/modern/reinhard3/reinhard_changes`（8 条） |

**两条值得记住的实现细节**：

1. **恒等门比"观感对比"强得多**：`reinhard` 在 `white_point = 1` 时数学上恒等 ⇒ 其输出与**关闭档逐位相同**（实测 `max=0`）。这一条同时证明"曲线正确"与"参数通路不扰动像素"，比人为设阈值稳。
2. **白点差异无法用图像判据覆盖**：本场景 `w=3` vs `w=8` 只有 `max≈18~26`（低于比较器的 64 阈值）⇒ 白点语义改由 **CPU 单测**保证（断言 `tone_map(w) == 1` 对 `w ∈ {1,3,8}`）。
3. 顺带纠正一个概念错误：Reinhard **扩展式**在 `w=1` 时是**恒等**，不是经典 Reinhard（经典对应 `w → ∞`），最初写错过、被单测当场抓出。

**未覆盖（明确划界）**：天空（`sky_ps.hlsl`）**不做** tonemap —— 它的输出本来就在 [0,1]，且走独立 PSO/SRB；将来若天空也用 HDR 环境强度，再一并接。
**log-average 自动曝光**（DG `GLTFViewer` 那套：平均亮度 → 自适应曝光）未做，当前只有手动 `exposure`；需要时按"先降采样求 log 平均 → 单 float 回读/或 GPU 侧缓冲"另立一项。

**它不会解释"GL 独有"的任何差异**：tonemap 是四端同一段代码，只改变整体观感。
（当前 GL 独有残差 ≈ `toycar` 0.71% 面积、`max=47`，且 `--env-intensity 0` 时**归零** ⇒
只在 IBL 参与时出现，与 tonemap 无关。）

---

## 2026-10-19：**外部"基建成熟度清单"评审结论**（采纳 / 不采纳 —— 避免重复评估）

**缘起**：外部 AI 给了一份"如何把 ASG 提升为优秀 / 稳定 / 基建级项目"的通用清单（DX / CI / 功能 / 运维）。
逐条对照 ASG 实际状态后的结论 = **有选择地吸收**（口径：个人 / 私有 / 无向后兼容承诺 / `D98` 拆仓暂缓 /
`D99` CI 暂缓 ⇒ **只有少量条款真的适用**）。

### ✅ 采纳（真缺口，已登记进 `roadmap_v7.md`）

| 项 | 落点 | 理由 |
|---|---|---|
| **动画 / 蒙皮 / morph** | `V7.5` | 唯一真能力缺口；阴影 / 位通道的前置 |
| **Sanitizers（ASAN / UBSAN / TSAN）** | `V7.6` | `V6.3` 多线程 + 裸 DG 调用 |
| **glTF reader fuzzing** | `V7.7` | 解析不可信文件 |
| **静态分析 / profiler markers** | `V7.8` | 低成本 |
| README quickstart + 截图 | `V7.9` | 低成本 |

### ❌ 不采纳（现在；附理由，避免重复评估）

| 清单项 | 不采纳理由 |
|---|---|
| **托管 CI（PR / nightly / GPU runner）** | 与 `D99` 冲突（成本 90% 在三件外部依赖；私有仓无 PR / 贡献者） |
| **Golden-image 测试** | 与"跨后端对拍"哲学相反（跨 GPU 厂商脆）；现有 `scene_diff` 更强 |
| **CONTRIBUTING / COC / ISSUE·PR 模板** | 面向开源社区；私有 + 单人 |
| **ABI 检测 / semver** | 与 `AGENTS.md` §1.1"不保证向后兼容"冲突 |
| **vcpkg port / Conan** | 私有仓无外部消费者；`find_package` + 消费方模板已有 |
| **资产外置 / LFS** | 私有仓无 bloat 压力 |
| **devcontainer / "新用户 5 分钟上手"** | 无新用户；单人 Windows 下低优先 |

> ⚠️ 该清单把它**已完成**的项也当成了缺口（实例化 `C104`~`C108`、MSAA `V6.4`、多线程 `V6.3`、阴影 `D105`
> 已决策暂缓）⇒ **未读项目状态，不能直接照做**。

**关联**：`roadmap_v7.md`（V7 立项）· `decisions.md` `D98` / `D99` · `AGENTS.md` §1.1。

---

## 2026-10-20：M7 步④ 唯一已知差异 —— **GL 现代路径的天空（sky）渲染**

**状态**：⏸ **暂缓**（用户决定：先把 GL 全面切到现代路径，再回来细查）。

**现象**（`scene_diff --scene two_quad --backends vk,gl --gl-modern`）：
`max=49 / over(8)=6.11% / maxblob≈5.7%`，**全部集中在天空**：VK 的地平线是**柔和渐变**，
GL（现代路径）是**分明硬边**。**几何、材质、贴图、UV 全对**（肉眼 + 数据双重确认）。

**已排除**（都有证据）：
| 项 | 证据 |
|---|---|
| 贴图/UV/材质绑定 | `two_quad` 画面内容一致；无 `material SRB not prewarmed` |
| 色彩空间 / sRGB | 两端均值差 <1 灰阶 |
| MSAA | `--msaa 4` 仍 FAIL |
| **shader 不同** | 两条路径用的**是同一份** `sky_vs.hlsl` / `sky_ps.hlsl` |
| **纹理不同** | 两条路径都传 `ibl_cache_->environment_srv()`（同一张） |
| **采样器缺失** | 现代端用 `default_sampler_`（注释与实现均为 linear+clamp） |
| GL 老路径本身 | 老路径 vs VK = **max=1 PASS** ⇒ GL 平台没问题，是**现代路径**的问题 |

**又排除三项**（2026-10-20 当日逐字段对照 / 实测）：

| 项 | 证据 |
|---|---|
| **PSO 光栅/深度状态** | 两个 `draw_sky` 的 PSO 描述**逐字段相同**：`DepthEnable=False`、`DepthWriteEnable=False`、`CullMode=NONE`、`FrontCounterClockwise=True`、`SmplDesc.Count=dst.sample_count`、拓扑 TRIANGLE_LIST、RTV/DSV 格式同 |
| **shader 加载平台** | 让现代路径在 GL 设备上按 `Platform::gl` 加载 sky（与老路径一致）⇒ **`max=49` 一模一样** |
| 采样器 | 老路径是 PSO 内 immutable（linear+clamp）；现代是 `default_sampler_`（实现同为 linear+clamp） |

**剩余怀疑（都较隐蔽）**：
1. ~~`sky_params_buffer_` 的逆矩阵约定~~ ⇒ **已排除**：两条路径都调同一个 `pack_sky_params(view_proj, mapped)`；
2. ~~`ibl_cache_` 的 mip 链~~ ⇒ **已排除**：两条路径 `IblCache(device_, context_)` 同参构造、同调 `bake_if_changed`、传同一个 `environment_srv()`；
3. ~~DSV/RTV 绑定顺序~~ ⇒ **已排除**：两条 `render_frame` 的调用序列逐条比对一致（`SetRenderTargets` → `ClearRenderTarget` →
   `ClearDepthStencil(…, 0.0f)` → `SetViewports` → …），唯一差别是 `SetScissorRects` 的位置（改到 sky 之前实测**数值不变**）。

**再排除两项（2026-10-21）**：
| 项 | 证据 |
|---|---|
| sky 被跳过（`sky_srv` 空 / `sky_unavailable_`） | 加日志实测：`modern sky drawing` ⇒ **确实画了** |
| 采样器挂法（运行期变量 vs `ImmutableSamplerDesc`） | 把现代端改成 immutable（与 legacy 一致）⇒ **数值逐位相同** |

**关键观察（下一步的判据）**：无论改**平台加载方式**、**采样器挂法**、还是 **scissor 顺序**，
`two_quad --gl-modern` 的结果都是**逐位相同**的 `max=49 / mean=0.993 / over=6.1085% / maxblob=52153`。
⇒ 差异是**确定性**的，且**不在这些被改动的环节**。

**再排除（2026-10-21，共 14 项）**：
- sky 确实被执行（日志 `modern sky drawing`）；
- 采样器挂法（改成 `ImmutableSamplerDesc` 与 legacy 一致 ⇒ 数值逐位相同）；
- 拿到手的**天空纹理规格**：两条路径都是 `256x128 / 9 mips / 同一格式`；
- 调用序列（RTV → Clear → ClearDepthStencil(0.0) → Viewports → sky）逐条一致。

> **"抽 `SkyPass` 共享实现"这条路已被证伪**：两个 `draw_sky` 的文本差异只有
> ①`load_shader` 的平台参数 ②采样器挂法 —— 两者都单独测过且**数值逐位相同**
> ⇒ 它们在行为上等价，合并实现不会消除差异。**差异不在 `draw_sky` 内部。**

**所有改动后结果都逐位相同**：`max=49 / mean=0.993 / over=6.1085% / maxblob=52153`。
这个"怎么改都不变"的确定性特征，说明差异来自**尚未被检查的帧内状态**（不是天空绘制本身）。

**下一步唯一的候选**：把 `two_quad --gl-modern` 的 GL 帧与 GL 老路径帧**逐 draw 打点**
（draw 序号 + PSO 指针 + RTV/DSV + 视口），确认两条路径的**实际提交序列**是否真的等价 ——
这次要打的是"实际发生了什么"，而不是"代码写了什么"。

**下次怎么查**：把两段 PSO 创建代码并排放（`modern_pipeline.cpp` 的 `draw_sky` vs
`modern_pipeline.cpp` 的 `draw_sky`），逐字段列成表；或直接把老路径的 sky PSO 描述整段复制给现代版，
用 `two_quad --gl-modern` 的 `max` 是否归零作判据。

---

## 2026-10-20：`DrawItem` 容量策略（**即将填满**：256 B / 槽 256 B）

**事实**：`k_draw_item_payload_size = 256`、`k_draw_item_slot_size = 256`（权威源 `draw_item.h:98`；本条原记 240，`M6-b` 贴图 slice 后已涨满，2026-10-28 更正）。
`M6-b` 把 3 个贴图 slice 放进 `DrawItem` 后 = **252 B**，只剩 4 B。

**后续确定要放的**（合计约 +50 ~ +150 B，**必然超 256**）：蒙皮关节 SSBO 基址/数量（~8 B）·
morph 权重 ×4（16 B）· 阴影/多趟光源索引（4~8 B）· LOD bias（4 B）· 用户 shader 参数扩容（16~112 B）。

**四条对策（按时间顺序，逐条独立可做）**

| 序 | 做法 | 收益 | 触发条件 / 时机 |
|---|---|---|---|
| ① | **把 `normal_matrix` 从 cbuffer 里删掉**（shader 用伴随矩阵现算；GL 早已这么做） | **省 64 B**（240 → 176） | **`M6-b` 之后立刻做**（成本低、纯赚） |
| ② | **拆「每 draw」/「每材质」两段槽**（材质段按版本缓存写） | 每 draw 写入量减半；两段各自可扩容 | `V7.3`（分层 / 多 bin）时一起做 |
| ③ | **`DrawItem` 改 SSBO**（无 64 KB / 16 B 对齐限制，直接加字段） | 根治 | 触发：槽位**再次逼近 256 B**，或需要"动态长度的每 draw 数据" |
| ④ | 压缩字段（slice 从 float 改 uint16 打包等） | 省十几字节 | **不推荐**（省得少、可读性差、易错） |

> ③ 的前提已被 `M3` 打通：GL 的 SSBO 通路（`g_instances` / `g_visible`）已在用，四端都验过。

---

## 2026-10-19：shader 路径「太散」—— 待退回 **per-engine**（方案 C）

**问题**（用户口径：「**这一块有问题，太散**」）：`C21` 引入的 `asg::set_shader_root()` 让"shader 从哪读"
一个概念摆了 **4 个旋钮**：自由函数 · `RenderEngine::initialize*` 尾参 · 进程级可变全局 · 三步回退。

**方案 C（待做）**：把根目录退回**引擎级注入**（与 `gpu_cull` / `bench` 同一条通道）：

1. **删** `include/asg/io/shader_path.h` + `src/io/shader_path.cpp`（公共 API 撤回）；
2. `DgContext::shader_dir`（std::string）；
3. `ModernPipeline` / `ScenePipeline` 构造收 `shader_dir`；`ComputePass::create_internal(..., shader_dir)`；
4. `resolve_shader_file(file, base)` / `load_shader*` 加 `base`（**纯函数，无全局**）；
5. `RenderEngine::initialize*(..., shader_dir)` = **唯一入口**；空 = 内置顺序（行为不变）。

**已核事实**：全部 shader 加载点都在 `ModernPipeline` / `ScenePipeline` / `ComputePass` 内 ⇒ **都在引擎生命周期内**
⇒ per-engine 可行（先前"加载早于引擎"的判断是错的）。**估 ≈1.5h**，净效果 = 旋钮 4 → 1、全局状态归零。

**状态**：⬜ 待做（用户已认可问题，未排期）。

---

## 2026-10-19：**分层 / 多 bin（渲染队列）** + **场景数据库（OSGB 组织形式）** —— 目标 `V7`（后者为远期里程碑）

### A. 分层 / 多 bin（+ 透明排序合并）—— **目标 = `V7`**

**需求**（2026-10-19 用户拍板）：分层 / 多 bin 是**通用渲染能力**（背景 / 主场景 / 透明 / 覆盖层 / 调试层；
半透明队列、后处理分层都靠它）⇒ **要做**。

**asg 形态**（非 VSG `Layer` 照搬）：`draw item` 打「层 / 队列」标签 → `collect_draw_items` 阶段按标签
分桶 → 每桶独立排序策略 → 逐桶录制。**必须与透明排序（`audit/state` P1-2）合并设计**——二者是同一件事的
两侧。**为什么不在 `V6`**：V6 主体已收口；本项属"渲染能力线"，与 `V7` 的 compute / GPU 剔除同轴。

**状态**：⬜ **`V7` 候选**（未排期）。判据 = 多层 + 透明排序正确（四端对拍 / 排序稳定性）。

### B. 场景数据库（OSGB 组织形式）—— **远期里程碑（V8 候选），评估页待出**

> ⚠️ **绑定项（2026-10-19 用户拍板，`D108`）**：**`PagedLOD` 落地后，立刻补完「进程级实例」**
> （`asg::Application`：模块/格式注册、全局资源根、进程级缓存、日志与崩溃处理）。
> 理由：分页/`DatabasePager`（后台加载线程 + 驻留预算 + 跨引擎缓存）**天然是进程级**，
> 届时会强制需要那一层 —— 所以生命周期形态**不要提前拍**，等 `PagedLOD` 一起设计。

**需求**（2026-10-19 用户拍板）：类似 OSGB 的**分页 / 瓦片 / LOD / 状态继承**组织形式，是引擎的**重要组成
部分**。⚠️ **不是"不要"** —— 当前审计把 `StateGroup` / `Compilable` / `PagedLOD` / `TileDatabase` 标 C / 可缓，
含义 = "**VSG 形态照搬会撞 `RenderPath` 红线**"（D4 砍 Command 体系 + Diligent 托管），不是"能力不需要"。

**构成**（链条，每环都要在 asg 模型下重新设计）：

```
格式 / 资产层（glTF 瓦片 / OSGB / 3D Tiles）
  → TileDatabase（瓦片索引 + LOD 树）
  → PagedLOD（按距离触发加载 / 卸载）
  → DatabasePager（异步线程 + 驻留预算 + 回收；依赖 V6.3 多线程 / 预算）
  → StateGroup 等价物（沿树继承材质 / 状态）
  → 分层 / 多 bin（渲染队列，见 A）
```

**为什么单独里程碑**：G4 档（`roadmap_v6.md` B.4「远期拆解，只出规划不实现」）；**格式选型 / 分页粒度 /
驻留预算 / 状态继承语义 / 与 `RenderPath` 的边界** = 5 个必须先拍的点。**不占 `V7` 档期**。

**状态**：⬜ **评估页待出**（建议 `planning/scene_database.md`）。触发 = `V7` 收口 / 出现真实瓦片资产需求。

**关联**：`audit/nodes/nodes_mapping.md`（族 5/6）· `roadmap_v6.md` B.4（G4）· `planning/instancing.md` §8 ·
`audit/state`（透明排序）· `decisions.md` D4（砍 Command 体系）/ D82。

---

## 2026-10-19：`V6.6` 阴影 + `V6.7` 位通道接线 —— **明确延后到「动画 / 蒙皮」之后**（GL 端待评估）

**决策（2026-10-19 用户拍板）**：两者**一并明确延后**到「动画 / 蒙皮」等内容之后。原因 = 二者是**同一条
"多趟遍历"**的两面：

- `V6.6` 阴影 = 给主渲染路径加**第二趟 depth-only pass**（评估页 = `planning/shadows.md`，`D105`）。
- `V6.7` 位通道接线 = 让同一棵场景树用**不同 `traversal_mask` 各跑一趟**（机制 `C42`/`C43` 已就绪，缺的
  正是"第二趟"这个消费者）⇒ **它天然挂在阴影后面**（`roadmap_v6.md` V6.7 前置 = 阴影视图或多趟需求）。

⇒ 阴影一延后，位通道接线也**随之延后**（无消费者，做它 = 空转架构，违背"无消费者不补"）。

**回来时的触发条件**（任一）：
1. **动画 / 蒙皮立项并落地**（用户口径"放在动画之后"）；或
2. 出现真实阴影需求（展示 / 截图 / 资产评审 / 下游提出）；或
3. 出现**另一条真实"多趟遍历"需求**（拾取 / 后处理等）⇒ 位通道接线可脱离阴影先行。

**⚠️ 回来后还有一件必须先做：评估 GL 端内容**（本条显式记账）：

- **阴影在 GL**：`planning/shadows.md` §5 已列风险 —— GL 阴影贴图只能**帧级绑定**（恰好吻合"全帧一张"，
  不吃 per-draw 不重放的亏）；但 comparison sampler 在 GL 是 **immutable / PSO 级固定**，不接受材质自定义。
  仍需**实测**：可采样深度靶 + depth-only PSO + `SamplerComparisonState` 四端（`S0` 探针，未做）。
- **位通道在 GL**：`traversal_mask` 是**遍历期**数据（CPU 侧 `Inherit::accept` 掩码门），与 GL 的 per-draw
  状态无关 ⇒ 预计**不吃 GL 的坑**；但要确认"两趟 draw 数对照"在 GL 端可观测（draw 计数已有）。
- ⇒ **结论**：回来时先跑 `shadows.md` §10 的 `S0` 探针，并复核 `gl_backend.md` §8.3/§8.5 是否已变
  （DG GL 若走路线 A patch，多趟在 GL 的可行性会上一个台阶）。

**关联**：`roadmap_v6.md` `V6.6` / `V6.7` 行 · `planning/shadows.md`（§5 GL 风险 / §9 触发 / §10 探针）·
`decisions.md` `D105` · 本文件「DG GL per-draw 缓存失效 bug」（路线 A 落地后，阴影/多趟在 GL 更好走）。

---

## 2026-10-17：GPU 剔除与 **compute shader 能力**（可实现项 —— 库本体 vs 消费方）

**缘起**：实例化示例（`asg_examples/instancing`）实测 10M 实例 ≈10 fps、帧率与视角无关（无剔除）。已落
**CPU 分块剔除**（示例内 tile + `Node::mask`）拿到大头。GPU 剔除（compute cull + indirect draw）评估后
判为「**库本体不做、消费方可做**」，但**compute shader 支持**是比 GPU 剔除更基础、更通用的能力缺口。

### A. 消费方 GPU 剔除 demo（DG 直链，现代三端；库本体不做）

- **形态**：仿 `instancing_probe`，不经 asg 封装、直链 DG —— compute cull pass（视锥 + 原子计数/前缀和）
  + `DrawIndexedIndirect`（`pCounterBuffer` 计数缓冲）+ VS 二次间接（`SV_InstanceID → 可见实例列表 → SSBO`）。
- **前置（DG 已核实，非阻塞）**：compute（`Dispatch`）+ indirect（`DrawIndexedIndirect` / `DrawCount` /
  `DrawArgsStride` / `pCounterBuffer`）现代三端原生；⚠️ GL 的计数缓冲变体要 **GL 4.6**
  （`DeviceContextGLImpl.cpp:1286` `#if GL_VERSION_4_6`），否则降级 ⇒ demo 只承诺现代三端。
- **为什么库本体不做**：属「策略」且绑定的 bindless 前置已判**四端不成立**（`D82`）；`roadmap_v6.md`
  明确视锥剔除 = 消费方策略。
- **状态**：⬜ 可实现项（未排期）。**触发条件** = 需要展示 GPU-driven 能力 / 做千万级性能前沿验证。

### B. 库本体 compute shader 支持（更基础、更通用，建议**优先于** GPU 剔除）

- **现状（缺）**：`backend` 域**零 compute** —— 无 compute PSO、无 `Dispatch`、无 UAV/SSBO、无 compute 契约
  （`src/backend` 全仓 0 命中 `SHADER_TYPE_COMPUTE` / `Dispatch` / `BIND_UNORDERED_ACCESS`）；唯一"compute 味道"
  的 IBL 烘焙是 **PS 逐面渲染**（`ibl_cache.cpp` 注释明言"无 compute"），不算。
- **要做（最小可用）**：compute PSO + SRB（uniform + UAV/SRV）+ `Dispatch` + UAV/SSBO 缓冲 + compute shader
  契约（仿 `shader_contract.h` 的 graphics 契约，单 `.hlsl` 入口 + 资源声明）+ 帧内插 compute pass 的遍历点。
- **为什么值得（四端统一、不依赖 bindless）**：DG compute **四端原生**（GL 4.3+ / D3D11 CS5.0 / D3D12 / VK），
  基础 compute **不需要** bindless ⇒ 是比 GPU 剔除**干净得多**的能力层，且是它的前置；同时解锁粒子 / 物理 /
  程序化生成 / 后处理等一类需求。
- **状态**：⬜ 可实现项 —— **目标 = `V7`（下一里程碑，2026-10-17 用户拍板）**；若做，建议**先做 B 再做 A**
  （B 是 A 的前置能力层）。**触发条件** = `v6` 收官进入 `V7`。

**关联**：`roadmap_v6.md` §明确不做②（视锥剔除=消费方）· `decisions.md` `D82`（bindless 四端不成立）·
`capability_plan.md`（视锥剔除不做）· `asg_examples/instancing`（CPU 分块剔除范例）。

---

## 2026-10-17 / 2026-10-19：DG GL per-draw 缓存失效 bug —— **升级为 `V7` 候选**（先探针 → 本地小补丁 → 视情况 thin fork/PR）

**事实（已定位到源码级）**：DG GL 后端「同一 PSO 连续 draw 之间任何变化都不重放」（`gl_backend.md`
§8.3 / §8.5）—— per-draw 换纹理 / `SetBufferOffset` / `SetBufferRange` / inline constants 全部失效，
VK/D3D 正常。根因倾向 = **缓存失效**：`ShaderResourceCacheGL::BindDynamicBuffers` 本有正确重绑逻辑
（`ShaderResourceCacheGL.cpp:344`），但 `DeviceContextGLImpl.cpp:740-743` 只在 `!DynamicBuffersIntact` 时才
调它 ⇒ 疑 `SetBufferOffset` 未置脏该标志（inline constants / 纹理切换同属一类失效）。官方把 GL 定位
legacy 模拟后端、无修复预期。

**影响**：asg 被迫走 **attribute 折入**（world 矩阵 + 逐几何常量折进顶点属性）⇒ 烧掉 GL 的 16 属性预算
（逐实例颜色/材质在 GL 放不下）+ GL 用户拿不到 per-draw UBO（`DrawItem` 槽）。**现代三端完全不受影响**。

**决策（2026-10-17 用户拍板）**：**暂不处理**（继续 attribute 折入）。

**⚠️ 2026-10-19 升级：列为 `V7` 候选 + 显式触发条件** —— 用户判断「**已经比较影响到 GL 端的未来实现**」
（GL 从此只能折入、16 属性预算被烧光、用户拿不到 per-draw UBO）。**不是"fork DG"，而是"先证实、后小补丁"**：

1. ~~**`S0` 探针（先做，≈0.5 天）**~~ ✅ **已完成（2026-10-19，`C22`）= `asg_verification/dg_gl_replay_probe`**。
   **结果推翻了整条前提**：四端（含 **GL**）在 **graphics 与 compute** 上都**正确重放**逐 draw /
   逐 dispatch 的资源绑定 —— P1（cbuffer offset）· P2（切 PSO）· P3（换纹理，两 SRB）·
   **P4（compute 换 UAV，两 SRB）** 全 `ok`。
   ⚠️ **重要更正**：先前 `compute_probe` P2 报"GL 换 UAV 不生效"是**探针缺 `WaitForIdle`** 的误判
   （未同步时 d3d11/gl 过、vk/d3d12 挂 —— 正好是读回时序问题的指纹）。
   ⇒ **本条（DG GL patch / `V7.4`）可以关闭**：没有需要修的"不重放" bug。
   GL 侧真正待验证的只剩 **indirect draw 是否可用**（`V7.2` 补 GL 的前置，另测）。
2. **本地小补丁**：在已有本地 DG 源码（本就独立构建 `INSTALL/`）里改，存成 `gl-fix.patch`；验证"修完是否
   真解锁 per-draw UBO"。
3. **视补丁量决定形态**：≤ 几行 ⇒ **patch 文件**（build 时 `git apply`，**不 fork**）；需跟踪上游 / 多人用 ⇒
   **thin fork / 本地分支**；想贡献回上游 ⇒ **PR**（DG 为 **Apache-2.0**，合法合理）。
4. **暂停条件**：补丁要动 DG **大结构**（非局部标志）⇒ **放弃**，继续 attribute 折入 —— **不要为一个疑似
   几行的缓存失效 fork 整个 DG**。

**DG 新 release 仍是复测触发**：届时若上游已修 ⇒ 直接升级、删掉本地补丁。

**关联**：`gl_backend.md` §8.3 / §8.5 · 本文件「GPU 剔除与 compute」（B = compute → V7；与路线 A 同属
「GL 解放 UBO / 走向 GPU-driven」的一组前置）。

---

## 2026-10-17：glTF 读侧产出 `InstancingNode`（含自定义 shader 回退策略）

**缘起**：`V6.5` 步 1（`C104`，路线 C）读侧把 `EXT_mesh_gpu_instancing` **展开**成 N 个 `MatrixTransform`
（数据无损、画面正确、能往返）；步 2/3（`C105`~`C107`，路线 A）落地了 `InstancingNode` 节点 + 收集层 +
四端 GPU 实例化渲染。但**读器没有接 `InstancingNode` 产出** —— 目前 `InstancingNode` 只能由应用代码手工
构造（如 `scene_diff::build_instanced`），真资产读进来仍走展开 ⇒ **拿不到"一次提交画 N 实例"的绘制收益**。

**为什么不是"一律产 `InstancingNode`"**：`InstancingNode` 是**专用管线**（`I3`：只喂内置 VS）——带 T1
自定义 shader 的几何若被产成它，绘制期会 **fail-closed 跳过该 draw**（`C106`/`C107` 的 fail-closed 逻辑）；
且规范限制"同批次不能给不同实例不同材质"。展开形态对任何材质 / shader 都**无条件正确**。⇒ 正确形态是
**双轨**：

- 几何无自定义 shader 且满足 `I3` 约束 ⇒ 产 `InstancingNode`（拿一次提交收益）；
- 否则 ⇒ 展开成 `MatrixTransform`（保底正确）。

**状态**：✅ **已落地（2026-10-19，`C108`）** —— 双轨读法：单 `Geometry` 且无自定义 shader ⇒ 一个
`InstancingNode`（四端一次提交）；多 primitive / 自定义 shader ⇒ 展开兜底。写出侧 `build_node` 直写
扩展、包围盒计入逐实例 `T·R·S`；`asg_tests` 153/153 + 官方校验器 + `gpu_instancing` 7/7 全绿。

**关联**：`planning/instancing.md` §10（步 1 展开 / 步 2·3 渲染）· `gltf_support.md` §2 / §3.1（读侧展开口径）·
`gltf_read.cpp::read_instance_matrices → add_mesh_or_instances`。

---

## 2026-10-16：glTF 扩展**归属判据修订** —— 默认归**库本体**（`V6.5` `I5` 收口）

**缘起**：`planning/instancing.md`（`C100`）点名一处口径冲突 —— `EXT_mesh_gpu_instancing` 的规范文档在
`extensions/2.0/**Vendor/**`，而 `D102`（2026-10-13）的字面判据是"**是否 Khronos 注册（Ratified）**"⇒ 该扩展
会被判到**桥**，但**桥已整体摘除**（`C64`，只剩占位仓）⇒ 无处落（= 待拍板项 `I5`）。用户就此重定判据。

**用户原话**：

> 「GLTF扩展归属主体在 asg 中, 因为要全面支持 GLTF；碰到实在无法用 asg 本体的 node/贴图等支持的技术,
> 才考虑用桥/assimp/三方扩展来处理」

**新判据（取代 `D102` 原判据）**：

> **本体的 `nodes` / 贴图 / 几何等数据结构与渲染机制能否承载该扩展** —— 能承载 ⇒ **库本体**（**默认值**，
> 因为目标是**全面支持 glTF**）；**实在承载不了**（需引入本体没有的领域概念 / 运行时求值·交互 / 解析
> **非 glTF** 格式）⇒ 才考虑**桥 / assimp / 三方扩展**。

「是否注册（Ratified）」与「传递依赖脏 / 失败可降级」**全部降级为优先级 / 排期依据**（不再担任归属依据）。

**三处后果**：

| 扩展 / 格式 | 旧归属（`D102`，2026-10-13） | 新归属 | 说明 |
|---|---|---|---|
| `EXT_mesh_gpu_instancing`（`Vendor/`） | 字面判据 ⇒ 桥（桥不存在 ⇒ 无处落） | **库本体** | = `V6.5` 的 `I5` **就此收口**；该条立项本来就是库本体项 |
| `EXT_texture_avif`（`libavif` + `aom`/`dav1d`/`libyuv`） | 桥 | **库本体** | **改判的是归属，不是排期** —— 仍按「无消费者不补」不做，触发条件见本文「2026-10-13：图片容器类扩展的归属」§D |
| **非 glTF** 格式（obj / fbx / dae / 3ds / ply / stl） | 桥（assimp） | **进不了库** | 本体只认 glTF（`D90`）⇒ 多格式解析**正是**"本体承载不了"的一类 ⇒ 属 assimp / 桥的地盘，桥重启条件不变 |

**与本文件「2026-10-13：图片容器类扩展的归属（库 vs 桥）」的关系**：那条的 §A 判据与 §B 表中
`EXT_texture_avif ⇒ 桥` 的结论**已作废**；但 §B 的**核实证据**（官方注册表 Ratified 名单、官方校验器探针、
依赖离线可装）与 §C 的**代价数据**、§D 的**触发条件**仍然有效，可继续引用（改的是归属，不是排期）。

**回写**：`decisions.md` `D102`（原格内标注修订）；`AGENTS.md` §4（桥的边界判据）；`planning/instancing.md`
（`I5` 收口）；`planning/texture_webp.md` / `texture_basisu.md`；`src/io/geometry_codec.h`、`src/CMakeLists.txt`
（注释口径）；`CHANGELOG` **`C101`**。

**状态**：判据已生效（2026-10-16）；**零代码改动**（本条只改口径）。

---

## 2026-10-16：`WindowTraits` 其余字段是否并入配置链（判据 + 回来条件）

**背景**：`V6.16` `X6`（`CHANGELOG` **`C94`**）把 `WindowTraits::render_settings` 从"内嵌 `RenderSettings`
副本"改为持 **`ref_ptr<Settings>` 配置链**（`RenderSettings` 成为链上的 `"render"` 段）。当时**刻意未**把
`WindowTraits` 的其余字段一并搬进链，本条目留档判据与回来条件。

**判据（两类）**：入链 = 跨运行稳定 + 可由 env / 文件 / CLI 三层供给 + **与实例无关** + **可序列化成 JSON 值**
（块内禁止容器字段 ⇒ 运行时指针天然排除）；否则留作**本次创建的实参 / 实例标识**。

- `native_window_handle` —— **不进**（运行时指针，机制上不可序列化）。
- `width` / `height` —— **不进**（本次实参：同进程可建多窗口 / 多离屏靶，`mt_stress` 即
  `traits.width/height = ...` 传参 ⇒ 进链会造出"链里一个值、调用传另一个值"的**第二处真源**）。
- `vsync`（Present 的 `SyncInterval`）—— **候选，暂不搬**（当前只有一处真源，无消费者）。
- `num_worker_threads`（`E.1b` **录制**并行度）—— **候选，暂不搬**；搬之前必须先定**键名与关系**：它与
  `RenderSettings::prep_workers`（`M3a` **准备**并行度）是**两个不同阶段**的并行度，同段并存需如
  `record_workers` 这样的键名 + 一句关系说明，否则段里两个 worker 键语义打架。
- `backend`（引擎工厂选择）—— **候选但更敏感**：现行口径是示例 / 门禁**显式 `-m d3d11`**（对拍靠显式指定）
  ⇒ 让配置文件决定后端要**单独拍板**。
- `title` —— 纯实例数据，不进。

**为何暂不搬**：这几个字段当前**只有一处真源**（`WindowTraits` 字段 → `window.cpp` 直传引擎）⇒ 没有 `X6`
要消的那种"第二处真源"，也没有 `apply_options` 双入口；而每个键一旦进链即成**对外契约**
（`decisions.md` `D106` 口径 ⑥ 的唯一不可逆项）⇒ 没有消费者就不提前承担。

**回来条件**（出现任一条即动手）：① 出现"**必须由 env / 文件供给**"的消费者（例：部署环境统一关 vsync；
CI 固定 `record_workers = 1` 做 A/B 对照）；② 需要"配置文件决定 `backend`"（按机器切换 / 打包分发）。

**搬的形状**（低成本、不堵死）：给对应块加成员 + **删掉** `WindowTraits` 那个字段 + **删掉** `initialize*`
那个形参（`AGENTS.md` §1.1「不保留向后兼容」）⇒ 纯加法 / 替换，不是重构。顺带清理：
`checker_texture/main.cpp:120` 与 `material_diff/main.cpp` 的 `vsync = true` 是**显式写默认值**（无用代码）。

**状态**：未排期（2026-10-16 拍板"后期再统一处理"）。对应 `planning/config_options.md` §5 的
「不入链的参数（`WindowTraits` 其余字段）」行。

---

## 2026-09-08：资产格式与工程配置化方向（备忘）

**背景**：讨论中提到环境变量（`PLS_BENCH` / `PLS_DG_INFO` / `PLS_SHADER_PATH`）散落各处，
延伸出两个远期方向。当时判断"较遥远、未到规划实施时"，故先记档。

### A. 模型资产对外格式对齐 glTF2（json + bin），不再自造 .asg 模型格式
- 资产/落盘层 = glTF2；内存仍是 asg 场景图（Node/Geometry/Image），两者解耦。
- 读侧：assimp 已支持 glTF；写侧待定（assimp `aiExportScene` 或自写 glTF writer，
  或引入 tinygltf）——建议在材质系统（E.3）稳定后评估，避免材质语义两头维护。
- 注意：asg 通用 Object 的 ASCII/Binary 序列化（io read/write，tests 在用）服务于不同
  目标（Object 持久化/测试），不与"模型格式"冲突，不因该方向而删除。

### B. 配置化：Options/设置统一 JSON 化 + asg::Application 收口
- 目标形态：
  - 所有"带 option/设置"的东西（io::IoOptions、渲染/日志/资源运行开关、WindowTraits 字段）
    收敛为纯数据 Configuration，支持 JSON 互转；
  - 读取优先级：本地配置文件 > 环境变量 > 默认值；
  - 抽象 asg::Application，收口配置来源/合成/注入与各 example 主循环样板。
- 依赖选型：rapidjson 已在 vcpkg（assimp 传递依赖），采用时需在 `vcpkg.json` 显式声明；
- 试点：三个散 env（bench/dg info/shader path）先收敛为 Config 访问器，再支持 json 覆盖；
- 现有 ASCII/Binary 序列化保留（向后兼容，tests 依赖）。

**状态**：未规划、未排期。实施时机另行评估（可能与 roadmap_v3 E 系列正交，穿插进行）。

---

## 2026-09-09：nodes 域场景变换（Transform 族）缺口（备忘）

- VSG nodes 域有 `Transform`/`MatrixTransform`/`AbsoluteTransform`/`CoordinateFrame`；asg
  原仅 `Node/Group/Geometry/MatrixTransform/geometry_builder`。
- 现状影响：拼场景靠直接改顶点数据（如早期 mt_stress 平移写死进顶点），模型层级带动矩阵、
  实例摆放等真实场景不便；对 E.4 光照（法线变换）与多实例化是前置。
- **状态：✅ 2026-09-09 已落地（ST 里程碑）**：`MatrixTransform : Inherit<Group,...>`
  （纯数据切片，列主序 mat4）；backend `collect_draw_items` 沿 MT 子树累乘世界矩阵，
  geometry_cache 打包时把世界矩阵烘焙进位置/法线（attribute 路线、GL 安全）；缓存键含
  矩阵值。数据桥已把每个 `aiNode` 包成 `MatrixTransform`（row-major→列主序转置），
  glTF/FBX 层级导入正确性前提具备。
- **遗留收尾：✅ 2026-09-09**：① 法线在非均匀缩放下改乘世界矩阵 3x3 的**逆转置**
  （`geometry_cache_modern.cpp`，A/B 对照验证：非均匀拉伸下直接线性法线明暗错位、逆转置正确，
  四端回归一致）；② 非单位层级变换经真实 glTF 实测（ToyCar scale=1e-4，`model_viewer`
  相机适配补世界空间 AABB 收集）。仍遗留：`AbsoluteTransform`/`CoordinateFrame` 未做。

---

## 2026-09-09：动态场景分级策略（备忘）

**背景**：讨论"后期实时变化模型如何处理"。结论是**按变化性质分级治理**，勿全塞"动态顶点"：

- **A. 变换/参数每帧变**（位移/骨骼矩阵/材质参数）：顶点静态，只更新 uniform / dynamic-buffer 槽
  —— 由 v4 现代端 per-draw uniform **槽位通道**（D8 第 2 步）覆盖。⚠️ 原引用「E3-s 槽位通道」
  已随 E3-s-b 回退作废（该通道当前不存在，勿当既有能力引用）。
- **C. 蒙皮/实例（大 mesh，主流路径）**：顶点保持 IMMUTABLE/STATIC，VS 用每帧 bone/instance
  参数槽做变换（GPU skinning / instance transform）；同是 v4 槽位通道的容量扩展。
- **B. 拓扑/顶点形状每帧变**（CPU 蒙皮、软体、编辑器改 mesh、粒子重建）：顶点缓冲切
  `USAGE_DYNAMIC` 按需 Map 上传；并须给 GeometryCache 顶点路径补 **modified 判定**（现在
  顶点打包只看 key、不看 Data 变化；索引路径已有 modified 重建）。大 mesh 全 CPU 重传是反模式。
- 纹理运行时更新：走 `images_dirty` 重建（现成），高频再评估 `UpdateData` 通道。
- 约束：CPU 打包/上传放主线程"预热/预填"段（worker 只读），与并行录制兼容。

**状态**：未规划、未排期（先记档，实施随 E3-s 槽通道成熟后评估）。

---

## 2026-09-09：后端「现代化 / GL 分道」里程碑（备忘，下次正式排期）

**背景**：DG OpenGL 后端是官方定位的 legacy 模拟后端；实测同一 PSO 连续 draw 间的任何
变化（换 SRB/纹理、per-draw uniform 三种机制、inline constants）均不按 draw 重放
（`docs/troubleshooting/gl_backend.md` §8.3/§8.5，master 分支仍复现，官方无修复预期）。为保
GL 画面一致，asg 被逼成「一切每几何常量折进顶点 attribute + 单 Texture2DArray + slice」
的统一路线（E3-s-b 回退），材质/纹理/变换的**架构自由持续被 legacy 后端否决**。

**方向决策（2026-09-09 对齐）**：目标是「一套渲染语义、两套提交策略」——

- 现代端（**Vulkan / D3D11 / D3D12** 为主，WebGPU 记远期待 DG 成熟）：标准 per-draw
  uniform / descriptor、per-material SRB、正常 mipmap，结构合理、性能可发挥；
- OpenGL 端：**保留为第二实现**（attribute 折入 + array + slice 沿用现状），复刻同一
  视觉效果但不与 VK 等共享渲染路径——**不再让 GL 的能力边界否决全后端架构**。

**划界**：共享层＝场景遍历/collect_draw_items、材质纯数据（state/material.h）、光照等
纯数据语义；分叉层＝「每 draw 可变状态如何送达 shader」（UBO/descriptor vs 折顶点）、
纹理组织（独立 mip 纹理 vs array）、PSO/SRB 绑定。

**实施路线（三步，下次排期）**：
1. **第 0 步**：roadmap_v3 声明后端策略分叉 + GL 降为 dev-only 调试窗/第二实现（今天只动
   文档，已随本条落档）。GL 保留**显式 dev 入口**（如 `--backend=gl-dev`），默认构建/验收
   排除 GL——日常开发不被 GL 拖累，需要快速验证 shader/无 validation 噪音时仍有低摩擦窗口；
2. **第 1 步**：自动对拍基建——model_viewer 离屏渲染三端各出 PNG + 像素 diff（双轨对齐的
   验证地基，否则后续全裸奔）。**容差三级提前定死**，否则对拍会变噪声源：
   - `exact`：≤1/255——GL attribute 折入的归一化/量化精度损失 vs 现代端 UBO 浮点，本就有
     细微差异，exact 只用于同端回归；
   - `perceptual`：≤3/255——视觉无差异，跨端对拍主档；
   - `structural`：SSIM 阈值——仅确认整体光照/材质方向一致（feature 级宽松档）。
   **对拍场景集固定**：① ToyCar（emissive 真实需求）；② 纯材质球矩阵（roughness/metalness
   扫描，验证材质参数带宽）；③ 动态变换压力场景（验证 per-draw uniform 槽位路径吞吐）。
3. **第 2 步**：以 emissive 贴图（ToyCar 实测资产自带 emissive texture）为真实需求，把
   backend 在分叉层切开：现代端恢复 per-draw uniform + 独立纹理 + mip；GL 保留现有路线。
   ⚠️ **陷阱：勿退回"每 draw 一个独立小 UBO 创建/更新→绑定→提交"的旧路**。现代端正确
   形态是**槽位通道**：
   ```
   槽位通道（环形/持久映射）→ 每 draw 写入槽位 → SRB 引用槽位 offset
   ```
   而非"每 draw 新建/更新独立 UBO"。前者才真正吃到现代 API descriptor 红利，且与既有
   E3-s 槽位设计对齐。**两条路径共享同一槽位填充逻辑**，分叉只在"槽位内容如何抵达
   shader"（现代端 offset 引用 vs GL 折顶点）——共享槽位逻辑 = 双轨只维护一份填充代码。

**约束/教训**：不搞"为删而删"的空转架构翻新，须以真实需求（如 emissive/法线贴图）驱动；
现代端性能收益在当前演示场景不可感知，价值在结构健康与未来能力；E3-s 槽位通道（见上
一条动态场景备忘）是 per-draw 数据自然归宿，勿与之脱节。

**WebGPU**：记远期，但给**触发条件**而非纯时间点，避免变僵尸项——"DG WebGPU 后端达到
可用稳定性（feature 覆盖/无 blocker）+ 出现明确的 Web 端部署需求"两个条件同时满足再评估，
否则不投入。

**状态**：**已启动（2026-09-11）**，落地为 `docs/planning/roadmap_v4.md` 里程碑 F。
- 现状（2026-09-11 决议）：第 0 步的「GL 降为 dev-only + `--backend=gl-dev` + 默认构建/验收
  排除 GL」**被取代**——GL 保留为一等复刻实现，四端由 `-m` 运行期自动切换、不做构建期排除；
  对拍改为双轨（现代三端同源档 + GL↔VK 跨实现档，以 VK 为基准）；离屏渲染走 backend 自建
  `RenderTarget` 抽象（不引入 DG `GraphicsTools`）。原文保留以存决策演进痕迹。

---

## 2026-09-10：v3 归档移交项（来自 `docs/planning/archive/roadmap_v3.md` 收口）

- **E.3 尾部扩展**（v3 E.3 验收已达标，扩展未排）：
  - `Material.sampler` 接入渲染——当前 backend 硬编码 immutable linear sampler（`modern_pipeline.cpp`），
    字段有而未消费；
  - `emissive`（`emissiveFactor` + emissive 贴图）未实现——ToyCar 自带真实需求；
  - `double_sided` 仅留槽未消费。
  - **建议**：随 v4 主线 F.2「以 emissive 切开 backend」一并落地（现代端 per-draw uniform 承载，
    见下方 backend「现代化 / GL 分道」第 2 步）。
- **中文路径 a/b/c**（原 `roadmap_v3.md` §6，d 已随 E.2 完成）：
  - a) exe `argv` 转宽（`__wargv` / `CommandLineToArgvW`）——独立小条目，成本最低；
  - b) assimp 自定义 `aiFileIO` 走 asg 宽 fopen（数据桥）；
  - c) stb 开 `STBI_WINDOWS_UTF8` 或改 `stbi_load_from_callbacks` 走 asg io（数据桥）。
  - 均为随手项，触发场景＝真实中文路径/中文资产需求。
- **CommandGraph 结案**：v3 决策 D2 定为**不恢复**（D1 选 DG deferred context 路线，无轻量命令图
  收益），结论落档于 `roadmap_v3.md` §3 D2，不再挂"待决策"。

---

## 2026-09-11：槽位通道容量无界化（备忘）

**背景**：v4 F.3 落地的槽位通道容量是**硬上限 16384 draw/路径**（`k_draw_item_max_blocks=64` × 每块
256 槽；超限报错并截断后面的 draw）。上限是约束链的必然结果：一个槽 256B + D3D11 constant buffer
硬顶 64KB → 每块只能装 256 个 draw；而 D3D11 deferred 的 `Map` 只接受 `DISCARD`、且不能重写已被本帧
命令引用的块（`gl_backend.md` §8.9 的约束②③）→ **帧内每块只能写一次**。

**两条无界化路线**：

- **A. 帧内分批提交（真无界、内存恒定）**：录满 N 块 → `FinishCommandList` + `ExecuteCommandLists`
  提交 → 该批块解绑 → 再用 `DISCARD` 重写继续录。代价：每帧多次提交；并行 worker 需"录制中途交出"并由
  immediate context 提交/同步；每条新 command list 要重设 RT/viewport/scissor/PSO 状态；
  **须先实测确认 D3D11 deferred「提交后 DISCARD 同一块」的行为**（本项目 D3D11 结论均来自实测，不可推理）。
- **B. 抬高块数上限（廉价版"够大"）**：只改常量 + 同步放大 VK `DynamicHeapSize`；内存按
  **每 draw 256B/路径**线性增长（512 块 = 32MB，4096 块 = 256MB）。

**暂缓理由**：① 16384 draw/路径远超项目场景规模（压力场景 1600），目前是病态场景的**安全阀**而非真实
瓶颈；② 真要冲十万级 draw，瓶颈顺序首先是**每 draw 的 CPU 提交**（实测 ≈10.8µs/draw → 10 万 draw
≈ 1 秒/帧），槽位容量排在其后；③ 路线 A 会改帧结构，值得**独立里程碑 + 独立验证**，不适合挂在 F.3 尾部。

**将来推进顺序**：先做 draw 排序/合批（降 CPU 提交）→ 再看容量 → 确需无界则走路线 A，首验
D3D11「提交后 DISCARD 同一块」。

**状态**：未规划、未排期（结论与理由已记档，勿重复讨论）。

---

## 2026-09-11：`examples/` 独立成工程（前置清单，已"试抽"探明）

**背景**：`examples/` 将来要独立成工程（对齐 VSG：库仓只含 `include`/`src`，示例与集成程序在
独立仓 `vsgExamples` 的 `examples/` + `tests/`）。第 1 步**已完成**——仓内分家：验证/基准/排障
工具迁至 `tools/`（`decisions.md` D79）。同时做了**"试抽"实测**：以 install 产物为唯一依赖建
独立探针工程（`.ai_scratch/external-probe/`，临时产物不入库），编译 / 链接 / 运行三关全通。

**已完成的前置**（`asg` / `pls_data_bridge` 的库发布能力，详见 `CHANGELOG.md` 同日三条基建记录）：

- `install(EXPORT)` + `asg-config.cmake` → `find_package(asg CONFIG REQUIRED)` 可用；
- 头文件路径改 `$<BUILD_INTERFACE>` / `$<INSTALL_INTERFACE>`（原 `${CMAKE_SOURCE_DIR}` 写法
  假定 asg 是顶层工程，外部消费即失效——**这是原清单第 2 条，已修**）；
- shader 契约资产装到 `share/asg/shaders`，经 `pls_SHADER_DIR` 暴露（**原清单第 3 条，已修**）；
- `asg.dll` 的运行期依赖随库安装，install 产物自包含（**新发现，原清单没有**）；
- **`pls_data_bridge` 包导出**（**原清单第 4 条，已修**）——STATIC + PRIVATE(asg, assimp)，导出接口
  带 `$<LINK_ONLY:asg::asg>;$<LINK_ONLY:assimp::assimp>`，故其配置文件 `find_dependency` 两者；
  stb 无需处理（header-only，实现已编译进静态库，公开头不泄漏）。

**剩余前置（真正迁出前必须补齐）**：

1. **消费方必带 `/utf-8`**（**新发现**）——asg 头文件是 UTF-8；MSVC 默认按系统代码页解读会让
   CJK 注释的字节对解出末尾 `\` → 行连接、吞掉下一行（实测报错行号比实际少 2 行）。须写进
   独立工程的 CMake 模板与 README；
2. **`$<TARGET_RUNTIME_DLLS:>` 不递归**（**新发现**）——消费方拷 DLL 要么整目录拷
   `pls_RUNTIME_DIR`、要么自带 vcpkg 环境（`VCPKG_APPLOCAL_DEPS`），否则加载期 `0xC0000135`
   且无任何可读报错；
3. **多配置生成器下"未安装配置"致生成期失败**（**新发现**）——`$<CONFIG>` 分目录安装 →
   `install(EXPORT)` 只为已装配置写 `IMPORTED_LOCATION`；VS 默认含 MinSizeRel / RelWithDebInfo
   → 消费方报 `IMPORTED_IMPLIB not set ... "MinSizeRel"`。**触发需「find_package」×「vcpkg
   toolchain」两者同时**，故仓内与不带 vcpkg 的探针都看不到。修法：包配置给导入目标挂
   `MAP_IMPORTED_CONFIG_<配置>`——**必须用目标属性**（变量方式太晚，实测无效）；
4. **vcpkg 依赖**——独立工程需自己的 `vcpkg.json`（assimp + stb，并让 applocal deps 生效）；
5. **`gl_minimal` 的特殊性**（原清单第 6 条）——它直链 Diligent 四后端、不走 asg 封装，迁出后
   需自带 `DILIGENT_INSTALL_DIR` 一类 DG install 路径配置；
6. **`git mv` 搬迁本身**——机械操作，成本小。

**建议时机**：v4 F 系列收官后。当前契约 shader 仍在高频改动，迁出会把每次验证变成
"改库 → 装库 → 编 examples"三段摩擦，收益最小、摩擦最大。

**状态**：方向已定、第 1 步完成、库侧前置已探明并修好；**已转入 `planning/roadmap_v5.md`（2026-09-12
立项；MD1~MD6 见该文 §3）**——本条的"剩余前置 6 条"与新增决策点均由 v5 承接。
其中「`tools/` 归属」本次**搁置**（roadmap_v5 **MD1**）→ 已登记为 `decisions.md` **P8**。

---

## 2026-09-11：T1-P4 契约扩展 —— 已评估，结论「不做额外纹理」（备忘）

**背景**：T1-P4（`planning/t1_contract_abi.md` §6）原列「额外纹理 / 自定义 uniform」为**可选**扩展。
按 §8 **R4** 的要求「用 T1-P4 的扩展需求试算」，做了一轮**对抗审查**（攻击 → 辩护 → 裁决，三方独立子代理）。

**试算结论（成本高度不对称）**：

| 扩展 | 现代端 | GL 端 |
|---|---|---|
| 自定义 uniform（per-draw 标量） | 槽 payload 176B / 槽 256B，**余 80B** → 新增 1 个 `vec4` 近乎免费 | 每值 **+16B/顶点**折入带宽（stride 64→80） |
| 额外纹理 | 需把 `TextureCache` array 化（**输出契约变更**） | 需再开一条 `Texture2DArray` 通道 |

**裁决要点（4 条 HIGH）**：

1. 额外纹理若走「单 array + 槽内 slice」，与现代端 `TextureCache` 的**输出契约类型**不相容
   （`texture_cache.h:41` 的 `ensure_srv` 返回**单个** `ITextureView*`）→ **不存在"并存"形态**；
2. 整体 array 化 = **回退 F.2b**（`CHANGELOG.md`「v4 F.2b」节「贴图由 TextureCache 直接按材质绑定，不再走 array + slice」、`roadmap_v4.md` MD2）
   → **MD1 架构红线**级改动，须显式授权；
3. T1 承诺「同一份用户源四端通用」是**不可违反级**不变量 2（`t1_contract_abi.md:31`）
   → 任何仅现代端的扩展都会降级它；
4. 原草案给的「per-draw 标量舒适上限」是**无实测结论**（结论强于证据）。

**结论（`decisions.md` D82）**：**额外纹理不做**；**ABI core 冻结**，扩展能力走 **T2 自声明轨**；
仅落地「自定义 uniform」，定位**验证实例**（非需求驱动）。

**状态**：✅ 已收敛，**勿重复讨论本条目**。若将来确需额外纹理，**唯一入口**是先实测 DG 的
descriptor indexing / 资源数组支持度（见 `roadmap_v4.md` MD2「bindless 后置（DG 支持度再评估）」）。

> ✅ **该唯一入口已于 2026-09-11 走完**：实测报告 `docs/verification/dg_resource_arrays.md`
> （工具 `tools/dg_array_probe/`，四后端 × 5 量级，均做像素级正确性断言）。
> **结果：bindless / 资源数组路线四端均不成立**（运行时尺寸数组四端全灭；D3D11/GL 无动态索引；
> VK 需 opt-in 且 glslang 不支持 `NonUniformResourceIndex`；D3D12 是唯一完整支持者）。
> → **本条目彻底关闭**：既有结论（扩展 B 不做、ABI core 冻结、扩展走 T2 自声明轨）**无需修改**。

---

## 2026-09-11：Phase 2 对抗审查的两条转待办（备忘）

**来源**：Phase 2「自定义 uniform 验证实例」的对抗审查（**HIGH = 0 通过**；三份报告见
`.ai_scratch/adversarial_review/20260911_phase2_uniform_*.md`）。以下两条**非本轮引入**，故转待办：

### A. `Material::compare` 进比较、`read/write` 不序列化的不对称

- 位置：`src/state/material.cpp`（`compare` 含 `shader` / `shader_params`；`read`/`write` 二者均不序列化）
- 后果：反序列化后对象的 compare **等价类**可能与序列化前不同（材质去重键语义漂移）
- 现状：与 `shader` **同一策略**（头注释已声明"由调用方代码设置"），非本轮引入
- 处置：**待定**——要么把两者纳入序列化，要么在文档里显式写明"运行时字段不参与序列化、故不保证往返等价"

### B. 三处 per-draw 布局**无编译期校验**

- 位置：CPU 结构体 `src/backend/draw_item.h` ↔ 打包偏移 `src/backend/modern_pipeline.cpp`
  （硬编码 `payload + 44` 等）↔ cbuffer 字段顺序 `resources/shaders/record.hlsl`
- 后果：任一处改动而另两处未同步 → **静默错位**（画面错但可能四端一致，对拍抓不到）
- 现状：当前三处一致（审查已逐字段核对），但靠人工同步
- 处置：**待定**——可加 `static_assert(k_draw_item_payload_size == 192)` 之类的锚，
  或让打包改由宏/单一表驱动（须权衡 §1.2 最简实现）

**状态**：⬜ 未排期，**勿重复讨论**（需要时直接引用本条）。

---

## 2026-09-12：能力审计与优先级（F 系列收官后盘点；**全部未排期**）

**来源**：收官后由用户提问驱动的全库审计（三路只读侦察 + 补充核查）。
**分组口径**：按"**是不是基座的责任**"排，不按问题序号。

### 一、9 类问题（含 2 个真 bug）

**P0 真 bug（用户可见）**

1. **窗口缩放**（两个独立缺陷叠加）：
   - **不跟随**：**未注册任何 resize 回调**——`src/app/window.cpp:311-317` 只有 key/mouse/cursor/scroll/focus/close；靠主循环每帧轮询 `glfwGetFramebufferSize`（`window.cpp:401-410`）→ 交互式拖拽（消息泵被占）时表现为"拖着不动、松手才跳"。
   - **比例变了**：**viewport 其实是对的**（`modern_path.cpp:119-128` 取自 render target 尺寸，交换链会 resize）；**错的是相机投影**——`aspect` 是**编译期常量**（`examples/*/main.cpp` 构造期 `set_perspective(k_fov_y, 16.0f/9.0f, …)`），**全库无 resize 后重算 projection 的代码** → 画面被拉伸。
   - 附带：`Camera::Viewport` / `set_viewport`（`camera.h:30-36,60`）**全库零调用**（死代码，语义可疑）。

   > ✅ **已修（2026-10-08）**：① 注册 `glfwSetFramebufferSizeCallback`（`Window` 构造内），回调里
   > **更新尺寸 → 交换链 resize → 相机 aspect 跟随 → 立刻补一帧** ⇒ 模态拖拽期间"跟手"；
   > ② `Camera` **保存投影参数**并新增 `set_aspect_ratio()`（只换 aspect 重算投影；`set_projection_matrix()`
   > 传自定义矩阵后自动停用，不覆盖用户矩阵）⇒ 比例不再失真；每帧轮询保留为**兜底**路径。
   > **回归**：新增 **`asg_app`** CTest 组（`tests/app/camera_test.cpp`，2 用例 / 7 断言）把 ② **断言化**；
   > ① 属交互 / GPU 面 ⇒ 由示例出窗**手工抽验**（V5.3.3）。
   > **未动**：附带项（`Camera::Viewport` / `set_viewport` 死代码）—— 留待决定"接上 or 删除"。
   > ✅ **已结案（2026-10-08，C37）**：**接上了** —— Trackball 重写后把 `Camera::viewport()` 作为
   > 「渲染区」的**首选来源**（相机显式 viewport 优先 → 否则窗口客户区），用于轨迹球归一化与
   > 「指针是否落在渲染区内」判定 ⇒ 不再是死代码，且顺带支撑多视口场景（旧债⑤）。

2. **鼠标手感**（`src/app/trackball.cpp`）——5 个具体成因，非玄学：
   ① 灵敏度与 **framebuffer 像素尺寸**耦合（`:96` `x/width` 归一化；`:77` `world_per_pixel` 用 `height`）→ **DPI / 窗口尺寸改变手感**；
   ② **无平滑/阻尼/惯性**（`trackball.h:10-12` 明示不实现）；
   ③ **缩放无限位钳制**（`:83-90` `dist*exp(-δ*0.15)`）→ 可穿模；`dist→0` 时**平移突然失效**（"怪怪的"最典型来源）；
   ④ **无指针捕获** → 拖出窗口即中断；
   ⑤ 旋转靠 lookAt **重正交化**而非四元数累加 → roll/up 漂移。
   手感常量写死在 `trackball.h:111-119`（**应外露**——手感是消费者偏好）。

   > **逐条处置（2026-10-08，C37 —— Trackball 按 VSG 原版完整重写）**：
   > ① ✅ **已修**（归一化基准改为「渲染区」，渲染区取**窗口客户区**；本机 125% 缩放下实测）；
   > ② ✅ **已修**（惯性 `throw` + 视点 `smoothstep` 缓动 + 键盘按帧积分）；
   > ③ ⚠️ **未修（与 VSG 一致，需单独拍板）**：VSG 的 `zoom` 同样无下限 ⇒ 仍可缩进模型内部；
   >    且 `pan` 仍 ∝ `dist` ⇒ 极近处平移步长趋 0。**是否加「最小距离」护栏 = 待拍板**（加即 asg 扩展）；
   > ④ ⚠️ **未做**：未启用指针捕获（Windows 下按下按钮时系统会隐式捕获 ⇒ 本机不显；跨平台未验证）；
   > ⑤ ✅ **已修**（`up` 改为按**方向**变换，与 VSG `rotate()` 同构）；
   > **常量已外露** ✅（重写后是 `Trackball` 的 public 可调项）；⏳ **统一配置机制**（`Options` 链）
   >    归档到下个里程碑 —— 见本文件末「2026-10-08 复访：配置 / Options 机制」条。
   ⚠️ **里程碑 B 已修的三条根因（改这块前先读，勿重犯）**：① **旋转漂移**——`rotate_view` 旋转后未
   重新正交化 `up`，float 精度下累积误差致失正交、相机逐渐翻转 → 旋转后按
   `forward=normalize(center-eye); side=normalize(cross(forward,up)); up=normalize(cross(side,forward))`
   重建；② **"转久了就乱"**——根因是**坐标系不匹配**（非万向节锁）：`tball` 返回的旋转轴是相机
   NDC/屏幕空间轴，直接在世界空间绕该轴转 eye-center 即错配 → 改为相机局部空间旋转
   （`inverse(lookAt)` 包裹，对齐 VSG 原版 `rotate()`）；③ **左键反向**——`cross(a,b)` 参数顺序反 →
   改 `cross(b,a)`。

**P1 基座缺口（不做就不是基座）**

3. ✅ **可见性剪枝 —— 已实现**（2026-10-08，`CHANGELOG.md` **C42**）。落地形态 = 原建议 + 两处细化：
   - **数据**：`Node::mask`（默认 `mask_all`）+ `mask()` / `set_mask()`（`asg::Mask` 从"零使用"变为在用）；
   - **判定**：`Inherit::accept` 的**单点掩码门**（`mask_enter`，对齐 VSG `vsg/app/View.h::t_accept`）——
     不相交 ⇒ 递归前剪枝（整棵子树不访问）；相交 ⇒ **先缓存进入前的掩码、再收窄**为
     `& (override_mask | node.mask())`，访问完恢复。⚠️ **顺序写反即破坏路径隔离**（实测踩过，用例钉住）；
   - **消费者**：`Visitor` / `ConstVisitor` 各带 `traversal_mask` / `override_mask`（多视图各给一位）；
     两条**手工递归**（`collect_draw_children` / `collect_light_children`）不经 accept ⇒ **自带同一掩码门**
     （本项唯一需要"重复实现"的地方，已在其头注释写明）；
   - **`override_mask` 的用途**：`ComputeBounds` 构造即置 `mask_all` ⇒ **包围盒无视可见性**
     （空间属性不随显隐变化，否则相机取景 / glTF `boundingVolume` 会抖动）；
   - **判据**：`tests/nodes/node_mask_test.cpp`（7 用例）+ `tests/core/footprint_test.cpp` 台账（`Node` **+8 B**）；
   - **边界**：掩码**不参与** asg 原生 io 往返与 `compare`（运行时视图状态）；glTF 落盘见第 3b 条。
3b. ✅ **DAG ⇒ glTF 落盘（已收口，2026-10-09，`CHANGELOG.md` C43）**：结论 = **不需要新机制**。
   写出器 `build_node` **无节点缓存** ⇒ 同一 asg 节点在两个父下**各产一个 glTF node**（选项
   `GltfSharedSubtrees` 现行含义即 `Inline` 复制）⇒ 两条路径**各自**带"祖先是否隐藏"，与 asg 的
   **按路径**剪枝**恰好一致** ✓（原先担心的"分裂 vs 取任一可见"口径问题不存在）。
   可见性落盘 = `KHR_node_visibility.visible`（`mask` 不含 `mask_visible` 位 ⇔ `false`；默认值不写；
   进 `extensionsUsed`、不进 `extensionsRequired`），判据 = 官方校验器 `numErrors=0` + 往返 + 逐字节确定。
   ⚠️ 仍存的两处边界：**位通道**（多视图并行）无标准落点 ⇒ 其余 63 位不落盘；`SplitFiles` 未实现。
4. **半透明**：✅ **已实现（2026-10-10，`CHANGELOG.md` C50+C51）**。
   关键落地：MASK 档（`alphaMode=MASK`/`alphaCutoff`，PS `clip`/GL `discard`，零扰动）+ BLEND 档（PS 输出真 alpha + PSO 透明维度：开混合 + 关深度写 + GL 折入 `ATTRIB10` float3 / 现代端 `g_alpha.z` + 透明队列远→近排序 + 四端对拍，含 alpha=1 零扰动反证）。
   **仍余**：与 `CULL_MODE_NONE` 的相互影响（双面透明需两次绘制 / 单面则正面朝外）的独立对拍用例。
5. **多线程资源上行**：`src/backend/` **零 mutex** → `GeometryCache`/`TextureCache` **未同步，后台线程调用即 UB**；上传为**首帧一次性**（无暂存队列/分帧）；缓存键**存裸指针**（对象销毁→悬垂）。
   → **asg 该给机制**（线程安全上行通道 + **驻留预算/回收** + 生命周期契约）；**不该给策略**（LOD 规则 / 瓦片金字塔 / 四叉树 / 视锥剔除 = 消费方领域逻辑）。
   - ✅ **"缓存键存裸指针"已消（2026-10-14，`C83`，v6 `V6.3` `M2`）**：四类缓存条目改持上游源对象 `ref_ptr`（几何持 `Geometry` / 索引持 `Data` / 纹理持 `Image` / `TextureBank` 持像素 `Data` / IBL 持环境 `Image`），且**单向禁环**；判据 `upload_stress --release` 的 `keepalive=ok`（反证实测有牙齿）。⚠️ **仍未消**：`零 mutex`（属 `M3` 通道）与**驻留预算 / 回收**（属 `M4`，`U3` 待拍板）—— 保活只解决"悬垂"，**不解决"只增不减"**。

**P2 渲染质量（基座留口 + 默认实现）**

6. **抗锯齿**：`SampleCount`/`MSAA`/`SampleDesc` **全仓 0 命中**（全部 =1）。基座给 `RenderSettings{sample_count}`；**FXAA/TAA 属消费方**。⚠️ MSAA × sRGB × 离屏 × staging 读回需 **resolve 后再读**（对拍工具依赖读回）。
   → ✅ **2026-10-13 已落地（`V6.4`，`C72` 离屏 + `C73` 窗口读回口径 + `C75` 窗口路径与 `--msaa`）**：`RenderSettings`（落 `state` 域）+ 能力协商回落 + 离屏靶 / `resolve` 插在 `CopyTexture` 前 + PSO 采样数与靶同源 + **窗口路径**（自建多采样靶 + 帧内 resolve 回后备缓冲，含 D3D typeless 硬约束）+ `viewer` / `gl_minimal` 的 `--msaa` + 4 条新门禁（`gpu_msaa_diff_{materials,toycar}` / `gpu_msaa_resolve` / `..._floor_meta`）。⚠️ **窗口路径无读回通道 ⇒ 无逐像素判据**（由 `gpu_msaa_*_window` 4 条 + 人眼守）。口径原文 ⇒ `planning/msaa.md`（⚠️ **§6.1 判据修订必读** / **§13 窗口口径**）；实测 ⇒ `verification/msaa.md` §5.1 / §5.2。
7. **双面缺口的真正方向是反的**：`Material::double_sided` 字段**存在但未消费**（`material.h:44` 注释"本期仅留槽"）；`CullMode` **恒为 `CULL_MODE_NONE`** → 现在"双面"靠**不剔除**实现，**真缺的是单面剔除的性能选项**；且 `FrontCounterClockwise` **全仓 0 命中** → **绕序约定从未显式确认**（隐患）。
   → ✅ **2026-09-12 已补齐**（见 `CHANGELOG.md`「v4 收官补齐」节）：两份内置 PSO + `(shader, double_sided)` 变体键 + **`FrontCounterClockwise = True` 首次显式设定**（依据 glTF 规范：正面 = 逆时针）；反证证明剔除确实生效（**现代端**）；⚠️ **GL 端无实效**——DG 的 GL 后端不应用 PSO 的 `CullMode`（2026-09-12 实测，`gl_backend.md` §8.10）。**本条关闭**。
8. **实例化 / 阴影 / 天空盒**：均零实现（`NumInstances` / `shadow` / `RESOURCE_DIM_TEX_CUBE` 0 命中）。天空盒可直接用 **`Texture2DArray` + slice** 绕开 cubemap（承接 2026-09-11 实测结论）。

**P3 独立层**

9. **文本**：全仓零支持（`font|glyph|freetype|stb_truetype|Text` 0 命中；`vcpkg.json` 无字体库）；`ui/` 域**只有事件体系、无渲染**。对齐 **`vsgText`** → 放独立项目；**依赖混合（第 4 项）**，顺序上不可前置。

### 二、已确认**不必做**的（免得反复怀疑）

- **深度测试：已完成且跨端一致** —— `DepthEnable/DepthWriteEnable=True` + **`DepthFunc=GREATER`（反深度）** + `ClearDepthStencil(…, 0.0f, …)`（`src/backend/modern_pipeline.cpp-186`、`modern_path.cpp:115`）；`D32_FLOAT`；窗口/离屏一致；GL 端 `ZeroToOneNDZ=true`（`render_engine.cpp:303`）对齐 [0,1]。

### 三、由此产生的建议（未排期）

- **能力清单（拟建；建成后落 `docs/reference/capabilities.md`——该文件当前**不存在**，勿当失效链接）**：**来源 = 三源 + 一判据**——① **VSG**（形态，D3 已定）② **DG 四端实测**（可行性，如 `verification/dg_resource_arrays.md`）③ **自己的 D/MD 决策**（取舍）；判据 = **"去掉它，消费者会不会被迫 fork 库或复制库内部代码？"**（会 → 基座；不会 → 消费方/独立层）。
  **内容不需要外部来源**：它已散在 **6 处**——`reference/vsg_migration/`（冻结，只记差异）／`roadmap_v4.md` §1 承接清单／`decisions.md` D1~D84／`backlog.md`／`troubleshooting/gl_backend.md` §8.x／**CHANGELOG 各节"明确不做"**——缺的只是**聚合**。
- **清单必须区分 `无`（待办）与 `不做（有理由）`（边界）**：混在一起会退化为无限待办——**这正是"对比 UE/Unity"的病**（拿产品比库，永远缺）。
- 格式可借 Filament 一类"**库而非引擎**"项目的**按后端矩阵排版**，**内容不借**。

**状态**：⬜ 全部未排期，**勿重复审计**（需要时直接引用本条）。

**⚠️ 2026-09-11 追加：目标形态已明确为「四库 + FetchContent 总集」**（用户拍板，**取代**上文"examples
单独迁出"的早期设想）：

```
asg（总集，最外层）
 ├── FetchContent ──> pls_scenegraph（场景图 / 库本体）
 ├── FetchContent ──> pls_examples（示例）
 └── FetchContent ──> pls_data_bridge（数据桥）
```
四个库在 GitHub 上建库开源；总集通过 **FetchContent** 链接三者。实施时机 = **下一个或下两个里程碑**
（不在 v4 内）。

**对已做工作的影响（重要，勿误判）**：

- 已补的 `install(EXPORT)` / `asg-config.cmake` / `$<INSTALL_INTERFACE>` **仍然有价值**——它们让
  `pls_scenegraph` 成为**陌生人可消费的开源库**（开源分发的必要条件，且该库本就会被独立使用）；
- 但**总集走 FetchContent（≈ `add_subdirectory`），不走 `find_package`** → 上文的第 9 条坑（多配置
  下 `IMPORTED_LOCATION` 缺失）在总集路径上**不会触发**，`asg::asg` ALIAS 直接可用（即现状）。
  即：**包导出是"对外发布能力"，不是"总集内部连接方式"**；
- shader 契约资产（`resources/shaders`：ABI 头 + asg 包装源 + 用户样板）**应随 `pls_scenegraph` 走**
  ——它是库的契约产物，不是示例或总集的资产（已由 `install(DIRECTORY ... share/asg/shaders)` 支持）；
- **待拍板**：`tools/`（`scene_diff` / `mt_stress` / `material_diff` / `gl_minimal`）在新四库结构中归谁？

---

## 2026-09-12：逐 draw 管线状态（剔除类）的四端能力边界（备忘，**未排期**）

**来源**：v4 收官补齐 `double_sided` 后由用户提问驱动（"以后想逐 draw 改剔除怎么办"）。

**已核事实（DG 层面）**：`RasterizerStateDesc` **只**作为 `GraphicsPipelineDesc::RasterizerDesc`
存在（`DiligentCore/.../interface/PipelineState.h:311`），DG **没有** `IRasterizerState`、**没有**
运行期 `SetRasterizerState`（唯一的 `Set` 是构造 PSO 时的链式 setter `SetRasterizerDesc`）⇒
**在 DG 里"改管线状态"只有一条路：另建一份 PSO**，四端皆然。

**各端原生能力（若将来绕开 DG 自写后端；按官方 API 语义核对，未经本机实测）**：

| 后端 | 逐 draw 改剔除 | 机制 |
|---|---|---|
| Vulkan | ✅ 但**需 1.3 / `VK_EXT_extended_dynamic_state`** | `vkCmdSetCullMode` / `vkCmdSetFrontFace` |
| D3D11 | ✅ **天然**（最便宜） | `RSSetState`（D3D11 光栅状态本就是状态对象） |
| D3D12 | ❌ **无动态剔除** | 光栅状态烘焙在 PSO 内，与 VK 1.0 同 |
| OpenGL | ✅ **天然**（最便宜） | `glCullFace` + `glEnable(GL_CULL_FACE)` |

→ 若"逐 draw 任意状态"成为硬需求，**四端里唯一从 API 层就做不到的是 D3D12**（**不是** GL）。

**当前状态（已经够用）**：`double_sided` 走"**多份 PSO + 逐 draw 切换**"，变体数 = `2 × 用户 shader
数`（内置再 +2）——**有界** ⇒ "逐 draw 按材质改剔除"**已经可用**，无需 dynamic state。**只有状态维度
组合爆炸、无法预建 PSO 时**（如 填充模式 × 剔除 × 深度偏移 的自由组合）才需要 dynamic state，而 DG
不提供 ⇒ 届时唯一出路是**自写后端**或**降级为多 PSO**。

**GL 端现状**：DG 的 GL 后端**不应用** PSO 的 `CullMode`（`troubleshooting/gl_backend.md` §8.10 实测）
⇒ GL 端双面开关无实效；若将来 GL 画面必须反映单/双面，只能在**几何 / 着色器层**解决（两套几何 /
翻转背面法线），**不能依赖管线状态**。

**旁证（测试盲点，同源于 §8.10）**：GL 端 `--scene t1` 的 `[replica] builtin vs t1: max=0`
**无判别力**——T1 是内置效果的**逐位复刻**，若"切 PSO"在 GL 上静默失效、退回内置着色，两者画面
**也**相同。要验证 GL 端"切 PSO 确实有效"，须补一个**用户 shader 明显改变画面**的 GL 用例。

**触发条件**：出现"每帧上百种状态组合"或"状态由数据驱动、无法穷举"的真实需求。

**状态**：⬜ 未排期，**勿重复讨论**（需要时直接引用本条）。
  用户列的三个子项目里没有它。候选：① 留在总集 `asg`（总集不只做连接器，也挂验证工具）；② 归
  `pls_examples`（对齐 VSG 把集成程序放 `vsgExamples/tests/`）。**实施前须定**。

---

## 2026-09-14：光照载体与多光源（VSG `vsg/lighting/` 对照后的缺口清单）

**来源**：用户提问"这个实现跟 VSG 的 Light 对比呢?"，目标是**能正常高效地渲染 PBR 材质模型，
同时允许用户自由放置 / 设置各种类型的灯光**。

**已核事实（VSG 1.1.16 本地源码 `include/vsg/lighting/`）**：

| 项 | VSG | asg 现状 |
|---|---|---|
| 载体 | `Light : Inherit<Node, Light>`（**场景图节点**） | `Light : Inherit<Object, Light>`（**纯数据**，`View::lights()` 持有） |
| 类型 | Light / AmbientLight / DirectionalLight / **PointLight** / **SpotLight** | 同左前三个（**缺点/聚光**） |
| `Light` 字段 | `name`、`color`(vec3)、`intensity`、**`shadowSettings`** | `color`、`intensity` |
| `DirectionalLight` | `direction` = **dvec3（double）**、**`angleSubtended` = 0.0090f** | `direction` = vec3（float） |
| 送达 GPU | RecordTraversal 收集进 **`LightData` uniform**（多盏） | `LightParams` 帧粒度 cbuffer（20 floats）✓ 有 |
| 便捷构造 | `createHeadlight()` = 白环境 0.05 + 平行 0.95（**显式 API**） | 打包内**隐式**兜底（有平行无环境 → 0.15） |

**四条缺口（按对"自由布灯 + PBR"的影响排序）**：

1. ~~**灯不随变换**（影响最大）：`asg/nodes/matrix_transform.h` **已存在**，但光照收集**不遍历变换**，
   灯参一律是世界空间常量 ⇒ 无法"把灯放在某处"。原 `state/light.h` 注释称"asg 无变换节点体系"
   **已过时**（2026-09-14 修正）。~~ → ✅ **已解决（2026-09-14，`decisions.md` D88）**：`Light` 改为
   场景图节点（`Inherit<Node, Light>`），`collect_lights` 带矩阵栈收集，位置/朝向随祖先链变换；
   既有画面**逐位不变**（`t1`/`t1mr` 四端 `max=0`），并新增 `gpu_lights_ab` 断言"灯随变换生效"。
2. **多盏同类灯静默丢弃**：`pack_light_params`（`src/backend/light_params.h`）每类型只取**最后一盏**
   （`out[0..2]` / `out[4..6]` 覆盖写）⇒ 加第二盏平行光**不生效且无任何警告**。
3. **点/聚光 + 阴影输入缺失**：无 `PointLight` / `SpotLight`；无 `angleSubtended`（光源视直径）与
   `shadowSettings` ⇒ 阴影不是"少个实现"，是**少两个数据项**。
4. **环境项只是近似**：`LightParams` 的环境项 = `g_ambient × albedo`，无 IBL；且 **VSG 也无内置 IBL**
   （`lighting/` 只给数据节点，环境光在其示例 shader 里）⇒ **IBL 无可照抄项**，需先探
   「接 DiligentFX IBL」还是「自写」。

**⚠️ 更正（同日自查，原稿有误）**：初稿曾写"PBR 化后 `g_spec` 已无读取者"——**错误**。`g_spec.x`
的唯一读取者是 **ABI 白名单函数 `pls_light()`**（旧 Blinn-Phong；`resources/shaders/pls_abi.hlsli`（已删）
与 `pls_abi_gl.hlsli`（已删）），而该函数属 **ABI core 冻结**面（`shader_contract.md` §13.1 + `decisions.md` **D82**）
⇒ `g_spec` 是**冻结兼容面**，不是死字段；它只是"不再与内置 PBR 画面一致"。

**由此得一条硬约束（多灯方案必须遵守）**：`LightParams` **前 20 floats 的字段名/语义/偏移不可动**
（`pls_light()` 按名读 `g_ambient` / `g_directional` / `g_dir` / `g_view_pos` / `g_spec`，且用户 T1 源
按名声明同名 cbuffer）。⇒ 多灯数组应**另开一个 cbuffer**（如 `LightArray`）承载，**不追加、不重排**
`LightParams`。**新增 cbuffer 等于扩 ABI 契约面** ⇒ 须走一次明确拍板（D 编号），不能顺手加。

**同日记账修正**：`planning/capability_plan.md` §1.3「光照扩展」行原写"**① VSG 无对应**（属 asg 扩展）"
——**事实错误**，已改为 `vsg/lighting/PointLight` / `SpotLight`；并新增「灯光可放置」行。同时移除
`include/asg/state/light.h` 中指向**不存在**的 `docs/reference/vsg_migration/09_lighting_mapping.md`
的悬空引用（该域从未建档；`vsg_migration/` 实有 01~06 / 08 / 13 / 16）。

**状态**：⬜ 未排期（能力项已进 `capability_plan.md` §1.3，属一期 G2 范畴）。
**前置**：`roadmap_v5` G2「glTF + PBR 四端可见」跑通之后再动，避免与 PBR 通道/带宽工作打架。

---

## 2026-09-14：GL 端贴图**无 mip 链**（高细节资产跨端差异被放大；登记待办）

**来源**：用户换模型实测（Khronos `DamagedHelmet`，2048² 高细节贴图）：
`scene_diff --scene toycar --model <helmet>` → `vk vs gl: max=255 mean=3.159 over(8)=9.2003%`，
**超跨实现档（≤2%）**。用户实看窗口版后确认"GL 确实拉跨" → 明确「**先记下来，后面再改**」。

**已核事实**：

- GL 路径 `TextureBank::rebuild_bank` **固定 `MipLevels = 1`**（`src/backend/texture_array.cpp`，注释写明"无 mip 约定"）；
  现代路径 `TextureCache::create_texture` 用 **CPU box filter** 生成完整 mip 链（`texture_cache.cpp`）。
- 两者在**缩小采样**下取到的是不同频率内容 ⇒ 逐像素差异随「贴图细节 × 缩小倍率」增长：

| 资产 | 贴图 | 屏幕占比 | `vk vs gl` |
|---|---|---|---|
| ToyCar（内置） | 小（256² 级） | 8.00% | `0.2941%` PASS |
| DamagedHelmet | 2048² 高细节 | 9.96% | **`9.2003%` FAIL** |

- **后果不只是对拍**：GL 端画面本身就是"无 mip 的闪烁 / 噪点" ⇒ 这是**画质问题**，不只是判据问题。

**为什么当初没做**：DG 的 GL 后端**不提供 `GenerateMips`**（DG 的自动 mip 生成走 `GraphicsTools`，本项目不引）
⇒ 必须 **CPU 生成 mip + 逐 slice 上传**（三张 array × 每 slice 多级），且要处理"不同尺寸贴图 → array 统一尺寸"的既有重采样逻辑。

**修法（候选，动手前须评估）**：

① 在 `TextureBank::rebuild_bank` 内用与 `TextureCache` **同一套 CPU box filter** 生成 mip 链、
   `MipLevels = 完整级数`、逐级上传（`texture_cache.cpp` 的 `box_filter_rgba8` 可直接复用 →
   天然满足"四端算法一致"，不会引入新的跨端差异）；
② 代价：GL 显存 **×1.33**、上传耗时 **×1.33**（按 `perf_slot_channel.md` 的 bench 口径实测后再定）。

**验收判据（"做完"的定义）**：DamagedHelmet 的 `vk vs gl` 从 9.2% **降回 ≤2% 档**（可机器判定）；
并把它固化成一条 ctest 用例（资产入库或按需拷贝）。

**不做时的替代口径**：对高细节资产显式放宽 `--gl-over`（**不改默认值**），并在文档声明
"GL 端无 mip 是已知画质边界"。

**v5 G3 补充证据（2026-09-14，IBL 接入顺带产出）**：IBL 证明 **GL 端可以做 mip 链 + 分级采样** ——
`prefiltered env cube` 在 GL 上正确烘焙出 **9 级 mip**，并被 shader 以
`SampleLevel(prefiltered, R, roughness × (mips-1))` 采样（四端 `t1/t1mr` 复刻 `max=0`、
`vk vs gl over=0.483%` PASS）。⚠️ **但两者不是同一件事**：cube 的 mip 是**渲染进去的**
（我们控制每级内容），材质 array 的 mip 需要**生成**（`MipLevels > 1` + CPU box filter 逐 slice 上传）。
⇒ **本条结论与修法不变**；被消除的是"GL 到底能不能用 mip"这个不确定性——且原先的担心点
（"DG GL 后端不提供 `GenerateMips`"）对 CPU 生成路线**本就不适用**（IBL 已实证）。

**状态**：✅ **已修（2026-09-15）**。实现见下；修完还**否证了本条的一个隐含假设**（female02 的 blob 不是 mip 问题）。

**实现（2026-09-15）**：`TextureBank::rebuild_bank` 为每个 slice 生成**完整 mip 链**（`MipLevels` = 全级数、
逐级上传）。过滤算法抽成 **`src/backend/mipmap_util.h`**（box filter + 链构建），**与现代化端共用同一份**
—— 否则只是把"无 mip 的差异"换成"两套 mip 算法不一致"的新差异（同 `pls_ibl.hlsli` 的先例）。
上传顺序遵 DG 约定：**slice 主序、mip 次序**（子资源下标 = `slice * MipLevels + mip`；依据
GraphicsEngineOpenGL 的 `Texture2DArray_GL/TextureCubeArray_GL` 与 WebGPU 实现的取址方式）。
另加一条**运行确认日志**（重建很罕见 ⇒ 非每帧）：`[gl] array '<名>' (sRGB): N image(s) [各源图尺寸] -> WxH x L layers, M mips`
—— 它把"源图尺寸 vs array 尺寸"这类**静默**偏差变得可核。

**验收（2026-09-15 实测，1280×720）**

| 用例 | array | 补 mip **前** | 补 mip **后** |
|---|---|---|---|
| `t1mr`（ToyCar 贴图） | 2 图 [1024,512] → 1024²×3 层 | `over=0.2609%`、`maxblob=613`、`max=180` | **`over=0.0000%`、`maxblob=0`、`max=8`** ✅ |
| `materials` / `grid`（无贴图） | 1×1 | 0.0000% | 0.0000%（**零扰动**）✅ |

全量门禁 **33/33**。⚠️ 本条原定的验收资产 DamagedHelmet 未入库（当时用外部路径跑的）⇒ 改用**入库资产**
（ToyCar / female02）验证。

**⚠️ 新发现（同时否证了本条的一个隐含假设）**：**female02 的成片差异不是 mip 造成的**。补 mip 后它的
`mean` 减半（0.030→0.017）、`over` 降 10~15%，但 **`maxblob` 几乎不变**（1302→1226、3071→3868 …）。
真候选是 **array 的"尺寸统一"**：该模型 15 张源图（**7×256² + 8×512²**）被统一到 **512² × 16 层**
⇒ **7 张 256² 被"放大"**（`bilinear_resize`），而现代化端用**原生尺寸**纹理 ⇒ 放大是**低通**，mip 只帮
"缩小"，管不到它；差异也正好集中在**脸部**那一条带（`bbox y[51,161]`，脸部高频细节）。
**决定性实验（未做，成本 ~1 轮）**：临时把 array 上限强制为 256 再跑 —— 若 blob 从脸部**移走**，即证实
"尺寸统一"是成因。
**修法选项**：① 判为 GL 侧 **array 路线的固有边界**（单 array 必须同尺寸）并登记；② 走**多 array
（按尺寸分组）+ 每顶点 array 索引**路线 —— 属 T1-P4 审查点名的"**架构红线级**改动"（`backlog.md`
2026-09-11 条），**须显式授权**。

> **✅ 收口（2026-09-15 同日，两段都作废）**：
> **① 决定性实验已做，假设被否证** —— 用 `PLS_PROBE_ARRAY_CAP=256` 把 array 上限压到 256²（7 张 256²
> 回到原生尺寸、8 张 512² 改为缩小）后：`max` **逐位相同**（36/51/218/58/57/53）、`maxblob`
> 1222→1222 / 1880→1882 / 3868→3884 ⇒ **"尺寸统一"不是成因**。
> **② 真因是别的东西，且已修** —— **GL 材质阵列采样器丢失寻址模式**（Repeat 材质被 CLAMP 采成"边沿单色"），
> 见 `troubleshooting/gl_backend.md` **§8.16**；修后 female02 `over(8)` 全 **0.0000%**、`maxblob` **→ 0**。
> ⇒ 上面两条**修法选项都不该做**（都失去理由）：① **不是边界**（是真 bug，已修）；② **架构红线级的
> 多 array 路线**建立在被否证的假设上，**不要动**。
> **教训**：把"候选成因"写成待办时，**决定性实验必须一起写清**（本条的实验一行就否证了假设，却挂了
> 一天才做）——否则下游会按假设立项（本条差点换来一次架构红线级改动）。

---

## 2026-09-14：IBL 探针结论（DiligentFX 能否用 / 三条路）

**背景**：PBR 已落地（D86/D87），但环境项仍是近似 `g_ambient × albedo`；IBL 是"PBR 完整度"的下一块。
本探针回答"**怎么做**"，尚未拍板。

**已核事实（证据位置为 DG 源码树 `Source_latest`）**：

1. **预计算是纯 pixel shader，不含 compute**：`DiligentFX/Shaders/PBR/private/` 下
   `ComputeIrradianceMap.psh` / `PrefilterEnvMap.psh` / `PrecomputeBRDF.psh`（另有 `PrecomputeSheenBRDF.psh`）。
   ⇒ 不需要 compute shader（GL 端 CS 需 4.3+，这条风险**不存在**）。
2. **无几何着色器、无 `SV_RenderTargetArrayIndex`**（全仓 grep **0 命中**）⇒ cube 面是**逐面渲染**
   （6 次 draw + 每面视图矩阵）⇒ **GL 端原理上同样可行**（不触已登记的任何 GL 能力边界）。
3. **运行期采样端极小**：`SamplePrefilteredEnvironmentMap(R, roughness × lastMip)` +
   `SampleBRDFIntegrationMap(NdotV, roughness)` + `ComputeDiffuseIBL(N)` —— 参考实现见
   `DiligentSamples/Tutorials/Tutorial27_PostProcessing/assets/shaders/ComputeLighting.fx`（约十余行）。
4. **资产与头文件本机已有**：`INSTALL/include/DiligentFX/PBR/interface/PBR_Renderer.hpp`、
   `INSTALL/Shaders/PBR/public/PBR_Shading.fxh`、`PBR_Textures.fxh`；DG 的 `GLTFViewer` 演示了完整用法
   （建 irradiance cube + prefiltered env map → `PrecomputeCubemaps`）。
5. ⚠️ **但 DiligentFX 是 DiligentCore 之外的独立模块** → 与 **D5「只集成 DiligentCore，暂不引 Tools/FX」** 冲突。

**三条路**：

| 方案 | 做法 | 代价 | 四端 |
|---|---|---|---|
| **甲（推荐首期）** | **离线烘焙资产 + 我方采样**：prefiltered env cube（mip = 粗糙度层）+ BRDF LUT + 辐照度（SH9 或最粗 mip）；运行期只在 PS 加约十余行采样 | 需一次性生成资产（借用 DG `GLTFViewer` 跑一次导出，或离线脚本）；**无新依赖、无预计算代码** | ✅ 完全四端一致、可纳入对拍 |
| 乙 | 接 **DiligentFX**（`PBR_Renderer::PrecomputeCubemaps` + 其 shader 资产） | **破 D5**；引入 FX 模块与其 shader 目录；运行期预计算开销 | ⚠️ 原理可行（①②已核），但**未实测**；GL 端仍要独立验证 |
| 丙 | **自己实现预计算**（复用 DG Core：逐面渲染 + 逐 mip，照抄 3 个 `.psh` 的数学） | 中等工作量（cube RT + 逐 mip 编排 + 3 个 PS）；无新依赖 | ✅ 可行 |

**建议顺序**：**甲 →（可选）丙 → 乙（不做）**。理由：甲最快拿到"不再靠 env 近似"的观感且不引入依赖、
不碰四端一致性；丙作为"环境贴图可变"的二期；乙破 D5，且能力与丙重叠。

**未核（若选丙/乙须先验）** → ✅ **已实测解决（2026-09-14）**：新增探针 `tools/ibl_probe` 在四端实跑
FX 的 IBL 全链路（建 `PBR_Renderer` → BRDF LUT → cube RT → `PrecomputeCubemaps` → 回读数值断言），
**四端 6/6 全绿，含 GL**；BRDF LUT（`0.8330/0.0217`）与两个 cube（`1.0000`）**四端数值逐位一致**。
数据 → `verification/diligentfx_ibl.md`；用例 → `ctest -L gpu -R gpu_ibl`。

**状态**：✅ **已拍板 → 走「乙」（接入 DiligentFX）**，见 `decisions.md` **D89**（2026-09-14 用户：
「我的 FX 已经编译好了，你直接用就行，要的就是全面接入 DG 呢，反正 MIT，不用白不用」；**修订 D5**）。
下文保留探针证据（含"未核"两条），接入后**第一件事**就是补验它们。

---

## 2026-09-15：多视角门禁暴露 / 登记（备忘）

**背景**：本轮给四端对拍加了「视角」这一维（`--views`，见 `CHANGELOG.md` v5 G3 续）。它**当场**
抓出两个真问题（其中一个是引入时我自己漏的，已修）并换来下面这批待办。

### A. GL 背面剔除不生效（**✅ 能力已补齐；但"头发发黑"的归因被实测推翻**）

- **能力缺口（成立，已补）**：DG 的 GL 后端**不应用 PSO 的 `CullMode`**（§8.10 实测）⇒ 单面材质在
  GL 端**照画背面**，与另三端语义不一致。
- **已落地（2026-09-15）**：按 §8.10 指出的"只能在**着色器层**解决"——新增 GL 的**单面变体 PS**
  （多收 `SV_IsFrontFace` + 首行 `discard` 背面）：`asg_ps_gl_cull.hlsl` / `pls_ps_gl_cull.hlsl`；
  变体由**已有的** `double_sided` PSO 维度选择（**不新增数据通道/缓存键**；T1 用户源对此不可见）。
- **⚠️ 但"GL 头发发黑 = 不剔除背面"这条归因是**推断**，**实测不成立**（2026-09-15 反证）**：
  - 剔除生效后，female02（OBJ，单面）的 GL 画面与改动前**逐位相同**（`over=0.1940%`、`maxblob=1417`
    一字未变）—— 说明**它多画出的背面本来就全被正面遮挡**（封闭体），**没有可见的背面问题**；
  - **正对照**（证明机制确实生效）：把变体临时改成"丢**正面**"⇒ 同一画面**剧烈改变**
    （`over=4.9145%`、`maxblob=45292`）⇒ 变体**确实被选中**、`gl_FrontFacing` 在 DG GL 路径上**可用**。
  - ⇒ **A 的验收案例（female02）测的不是背面问题**。GL 与 VK 在那块区域的差异（frozens 竖带、
    贯穿全高、`max 44~67`）真因更可能是**已知的「GL 端贴图无 mip 链」**（见 2026-09-14 条：
    "GL 画面本身就是无 mip 的闪烁/噪点"）——它才是这条 blob 的候选成因。
- **结论**：**能力对齐已做完**（GL 现在与另三端语义一致，且对既有场景**零扰动**：全量 33/33、
  `gpu_t1mr` 六视角 `maxblob` 逐位不变）；**"头发发黑"症状应改挂到「GL 无 mip」条下继续查**，
  不要再用"背面剔除"解释它。
- **遗留（可选）** ✅ **已收口（2026-10-14，`C88`）**：`scene_diff` 新场景 `backface` = **两块水平开放面片**（正面朝上 / 背面朝上各一，只差索引顺序）+ 仰角恒正、只绕世界 Y 轴转的轨道相机 ⇒ 背面那块**每个视角都被剔除** ⇒ `gpu_backface_diff` 四端 × 三视角差区 **0.69~0.74%**；配 `gpu_backface_identity` **元断言**（A/B 塌缩成"两侧都双面" ⇒ 实测 `max=0` ⇒ `differ` 必判失败）反证其不是空转。⚠️ 它不可被四端一致性替代：四端**同时**静默失效时跨端照旧一致、一条告警都没有。原处置记录（保留原文）：想在门禁里**证明**剔除生效，需要一条**开放面片**（单面 quad）用例——封闭体上
  剔除前后画面必然相同，不具判别力（这正是本条的教训：**"画面没变"既可能对也可能错**）。
- **✅ 收口（2026-09-15 同日）**：真根因 = **GL 材质阵列采样器丢失「寻址模式」**（材质是 Repeat、GL 把
  CLAMP 烤死在 PSO 里；female02 头发 **UV 达 110** ⇒ 整片只采到贴图边沿那一个纹素）—— 详见
  `troubleshooting/gl_backend.md` **§8.16** + `CHANGELOG.md` 同节。
  ⇒ **本条列的两个候选成因都不是它**：① 剔除——实测**逐位零变化**（上文正对照已证明变体确实生效）；
  ② 无 mip——只解释 `mean` 下降，`maxblob` 几乎不动；且"上限压到 256²"后 `max` **逐位相同**
  ⇒ 与**采样内容/分辨率**无关，是**采样位置**。修后 female02 六视角 `over(8)` 全 **0.0000%**、
  `maxblob` **→ 0**；门禁补 **`gpu_uv_tiled`**（平铺 UV 用例）堵住"UV ∈ [0,1] 时 CLAMP ≡ REPEAT"
  这条结构性盲区。

### B. `gpu_t1mr` 多视角下 GL 侧画面偏白（**✅ 已修，2026-09-15**）

**根因**：GL 的 `TextureBank` 是**单贴图集**缓存 —— 切到另一贴图集时**第 1 帧采白层**、第 2 帧才重建
（既定行为）；而 replica 模式下同一引擎要渲染**两个贴图集不同的视图**，主视图当时只渲 1 帧
（基线早已是 `max(2, repeat)`）⇒ 视角 0 靠"引擎首帧"侥幸正确、**视角 1 起**那唯一 1 帧就是白层帧。
**不是**缓存键 / PSO 变体问题（两处均已核验完备）。
**修**：`scene_diff` 主视图在 replica 模式下同样取 `max(2, repeat)` 帧。
**验收**：`replica max=0` ×6；`vk vs gl` `0.2609~0.2509%`；全量 **33/33**；**视角 0 图哈希逐位不变**。
证据、4 条排除项与两处原"读点"的核验 → `troubleshooting/gl_backend.md` **§8.15**。
**遗留能力边界**：GL 端一次贴图集切换需 **≥2 帧**才稳定（消费方切换后第 1 帧取图会拿到白层帧）。

### C. 对拍判据缺「视觉显著性」这一维（**✅ 已落地，2026-09-15**）

- **问题（成立）**：跨实现档只按「超限像素**占比**」（默认 2%）判定 ⇒ **局部但剧烈的缺陷被面积稀释**。
  实测：头发发黑的像素在远景全身像里只占 0.19%~0.50%（**判 PASS**），肉眼却一眼可见。
- **⚠️ 原建议的判据（幅度分层：单像素差 > 64 的占比 ≈ 0）已被实测证伪，勿再试**：头发案例 `max` 只有
  **44~67**（`big(>64)` 恒为 0.000~0.0002%），而**干净**用例 t1mr 的 `max` 反而高达 **167~194**
  ⇒ 幅度维度上"缺陷"与"正常"**完全重叠**，该判据会**既放过缺陷、又错杀干净用例**。
  （原文"正常端的采样差异只有个位数"**与实测不符** —— 单像素**极值**可达 180+，只是占比极小。）
- **实际落地**：改判**空间成片度** —— 超限像素的**最大连通块**占全图比例 ≤ `--max-blob` **0.10%**
  （干净用例 ≤ 613 px = 0.067%；头发案例 1417~4341 px = 0.154~0.471%；门限取两档之间，各留 ~1.5× 余量）。
  **A/B**：同一二进制、同一输入，加判据前六视角**全 PASS** → 加判据后**六个全 FAIL**
  （`FAIL 判据 = 成片度超限`）。数据表与校准依据 → `verification/backends_diff.md`。
- **已知边界**：判据只能说"有一块肉眼可见的差异"，**不能定位成因**（仍需看 PNG）；门限在 1280×720 上校准。
- **旁证（已按实测更新）**：t1mr 的 365~613 px 成片差异正是「GL 端贴图无 mip」边界（2026-09-14 条）——
  同日补上 GL 的 mip 链后 **`maxblob` 613 → 0**、`over` 0.2609% → **0.0000%** ⇒ 余量如预期拉大。

---

## 2026-11-08：`DiligentFX` 暂留，**稳定后再评估移除**（⚠️ 待评估 ・ 用户拍板「先用着，后面稳定了就考虑干掉」）

**现状（实测，非估计）**：
- 全项目**只有一个翻译单元** include FX：`src/backend/ibl_cache.cpp` 的 `<PBR/interface/PBR_Renderer.hpp>`
  （头在 `ibl_cache.h` 被 `struct Impl` + 前向声明藏住，不外泄）。
- 只用 **4 个 API**：`PBR_Renderer` 构造（`InitSignature=false`，不建材质签名）、`CreateIrradianceCube`、
  `CreatePrefilteredEnvMap`、`PrecomputeCubemaps`。逐像素采样全在**自研 shader**（`asg_pbr` / `record*.hlsl`）。
- 构建代价：`DiligentFX.lib` **Debug 123.5 MB / Release 46.3 MB**；同期 DG Debug 安装库合计约 790 MB
  （`DiligentCore.lib` 495 MB + `SPIRV-Tools-opt` 160 MB + `glslang` 60 MB + …）⇒ **FX 约占 16% 的构建产物，换 3 个烘焙函数**。
- 头文件体量：33 个 / 7,859 行。`DiligentTools` **确认零使用**（不参与，勿拉）。

**三条出口（按代价从低到高）**：
- **A 只支持固定内置环境** ⇒ 三张图**全部离线烘焙成资产**（BRDF LUT 本就与环境无关；irradiance/prefiltered 只依赖那张固定 HDR）⇒ 运行时零烘焙，`ibl_cache` 的烘焙段与 FX 依赖**一起删**，无需自研。
- **B 需支持任意 HDRI** ⇒ 自研 3 个烘焙 PS（BRDF LUT ~40 行 / irradiance ~30 行 / prefiltered GGX importance sampling ~60 行）+
  约 350~450 行 C++（cubemap RT、逐面·逐 mip 视图）。自研可改用 **compute**（FX 为了四端兼容走逐面渲染）。
- **C 暂留** ⇒ 只把 FX 与 Core 一样**钉死 commit**（不追 master），不做其他动作。

**触发条件（任一满足即重新评估，不是现在做）**：
1. 采用 **FetchContent/`add_subdirectory` 嵌入**，希望把「Core + FX 两个仓」收敛成「Core 一个仓」，并省掉一次 123 MB 编译；
2. 需要 **compute 版烘焙**（更快、更好调、便于对拍）；
3. FX 在 master 上发生破坏性 API 变更（届时是自研的**充分理由**，而不是被动救火）；
4. 产品形态定为「只支持固定内置环境」⇒ 直接走 A，跳过自研。

**不可省的一步（自研的真实成本）**：FX 这一路是 **四端 6/6 已实测** 的现成资产
（`docs/verification/diligentfx_ibl.md`）。自研后必须重做对拍：BRDF LUT 的数值精度、prefiltered 的
importance-sampling 噪声容限（不能沿用像素级 `max` 判据，应看均值/能量守恒）。

**本次未做**：未改任何代码 / CMake；FX 保持现状。

---

## 2026-11-09：**DG 源码化（FetchContent）已尝试 → 回退**（保留 install 产物方案）

**目标**：用 `FetchContent(DiligentCore)` 替代"手工 build install + `DILIGENT_INSTALL_DIR`"，
以消除四条痛点：无 vcpkg 端口 / 无 release tag / 20 条手写库路径 / 人肉复制
`nvapi64`+`volk`+`xxhash`。

**改动面**（已全部回退）：根 `CMakeLists.txt` 的三级路径回退、库仓必填校验、
`src/CMakeLists.txt` 的 include + 45 行手写库路径、新增 `asg_scene_graph/cmake/diligent.cmake`。

**卡点（硬失败，generate 阶段）**：
```
CMake Error at .../vcpkg.cmake (_add_library):
  Target "absl_strings" links to itself.
  → _deps/abseil-cpp-src/CMake/AbseilHelpers.cmake (add_library)
```
> 行号随 vcpkg / abseil 版本漂移（原文带具体行号，此处省略），故记录为文件 + 函数名，
> 避免文档代码引用门禁（`check_doc_code_refs`）悬空。
根因：`DiligentCore/ThirdParty/CMakeLists.txt:160` **无条件** `add_subdirectory(abseil-cpp)`，
而 abseil 的 `absl_cc_library` 在 vcpkg 重定义的 `add_library`（`z_vcpkg_function_arguments`
重解析参数）下产生自引用。

**试过且无效的绕法**（勿重复）：
1. `-DVCPKG_APPLOCAL_DEPS=OFF` —— wrapper 仍生效；
2. 在 `FetchContent_MakeAvailable` 前把 `add_library` 覆盖成 `_add_library(${ARGV})` 直转 —— 仍报错；
3. `-DCMAKE_TOOLCHAIN_FILE=""`（preset 会覆盖该值；另开目录不带 preset 亦失败）。

**顺带确认的两条事实**（将来重开时有用）：
- DG 的 `ThirdParty/`（glslang / SPIRV-Tools / SPIRV-Cross / volk / xxHash / **dawn**）在本地
  `DiligentEngine/Source_latest/DiligentCore/ThirdParty` 是**齐全的** ⇒ 源码化本身**可零联网**
  （用 `-DFETCHCONTENT_SOURCE_DIR_DILIGENTCORE=<本地源码>`）。
- SPIRV-Tools 的 `find_host_package(Python3 REQUIRED)` 是**无条件**的 ⇒ 源码化必须提供 Python3；
  本机可用 `E:\Miniconda3\python.exe`（3.13.11），configure 时传 `-DPython3_EXECUTABLE=...`。
- `DILIGENT_NO_*` 开关应在项目侧以**不 FORCE**的方式给默认值（如
  `if(NOT DEFINED X) set(X ... CACHE BOOL "")`），保证外部 `-D` 可覆盖。

**重开条件（任一）**：DG 修掉 abseil 与 `add_library` wrapper 的冲突；或 vcpkg 修 wrapper；
或改用不引入 abseil 的 DG 版本（需核 `ThirdParty/CMakeLists.txt` 的 abseil 是否变成条件引入）。

**本次保留的成果**：IBL 烘焙已**自研**（2026-11-08），`DiligentFX` 依赖与 `DiligentFX.lib`
链接已删除 —— 与本节回退无关，仍生效。

---

## 2026-11-11：v8 收尾决策（DrawItem 扩容路线 + 材质着色线 + CI 推迟 + DG 源码化）

**用户拍板（四条）**：
1. `DrawItem` **先删 `normal_matrix`**（省 64 B），**再接着色材质线**（`clearcoat` / `ior` / `specular`）；
2. **v8 就此收尾**（不再新增能力项）；
3. **CI 推迟到 V9**（`.github/workflows/ci.yml` 已落地但**未实跑**，届时重启）；
4. **自建 DG Core fork** 走 FetchContent 嵌入（用户安装 GitHub CLI 后自行 fork）——
   用于绕开上游 abseil 与 vcpkg `add_library` 的冲突（见 2026-11-09 条）。

### DrawItem 实测数字（2026-11-11 核实，权威源 `src/backend/draw_item.h`）

- payload = **256 B / 槽 256 B**；字段实际占用 **58 floats**；
  **剩余 6 个散落 spare float**（`slices.zw` / `pbr.zw` / `alpha.w` / `surface.w`）—— **不连续**，
  塞不下一个 `float4`；
- `static_assert(k_draw_item_material_offset + 4 == k_draw_item_payload_size / sizeof(float))`
  已在源码里锁死 ⇒ **字节级零剩余**；
- draw 容量 **16384 / 路径**（256 槽 × 64 块，每块 64 KB = D3D11 cbuffer 硬顶）；
  压力场景仅 1600 draw ⇒ **容量不是瓶颈**，紧的是**每 draw 载荷**。这两件事勿再混淆。

### 为什么现在必须动

v8 主线② 的材质着色层需要：
`clearcoat_factor` + `clearcoat_roughness`（2）+ `specular_factor` + `specular_color`（4）+ `ior`（1）
= **7 floats** > **6 spare** ⇒ **必然溢出**。
删 `normal_matrix` 可腾 **+16 floats（64 B）**，够装完材质线并留余量。

### 阶梯（勿跳步）

| 阶段 | 触发 | 做法 |
|---|---|---|
| **① 删 `normal_matrix`** | **现在** | shader 用 **world 的逆转置**现算法线（⚠️ 非均匀缩放**必须**真逆转置，不能直接取 world 的 3×3）；四端对拍回归 |
| **② 拆「每 draw / 每材质」两段** | 材质字段继续涨 | 材质段按材质切换绑定一次（不再随 draw 复制） |
| **③ per-draw 改 storage buffer** | **与 WebGPU 后端一起做** | 不做中间形态（见下） |

### ③ 的关键事实（2026-11-11 核实，含一处**更正**）

- DG **有** `DrawIndexedAttribs::FirstInstanceLocation`（`DeviceContext.h:378`）⇒ 能做到
  **零 cbuffer、零重绑**：每 draw 设 `FirstInstanceLocation = slot`，shader 用 `SV_InstanceID`
  索引 `StructuredBuffer<DrawItem>`。
  ⚠️ **此前"DG 无该字段、必须用小索引 cbuffer"的判断作废**（是名字搜错：它叫
  `FirstInstanceLocation`，不是 `StartInstanceLocation`）。
- **WebGPU 默认 limits**（决定"上 WebGPU 后这套还能不能活"）：
  - `maxUniformBufferBindingSize` = **64 KB** —— 与 D3D11 cbuffer **同限** ⇒ 现有槽位通道搬上去**一样会满**；
  - `maxStorageBufferBindingSize` = **128 MB** ⇒ storage buffer 才是终局；
  - 两者的 offset 对齐都是 **256 B** ⇒ 现有 256 B/槽设计**刚好合规**（不用改）。
- WebGPU 原生有 `drawIndexed(..., firstInstance)` + `@builtin(instance_index)` ⇒
  「storage buffer + instance_index」是它的标准 per-draw 做法。
- ⇒ **③ 不为 DrawItem 单独做**，**并入"上 WebGPU"那一次改动**（那时本来就要重验五端，省一轮）。

### SSBO 的定位（防止再次混淆）

它是 `draw_item 容量策略`（2026-10-20 条）四条对策里的**第 ③ 位备选**，**不是既有路线**。
当前路线 = per-draw uniform 槽；①② 各能顶一次，③ 是终局。
另外注意：`backlog.md` 2026-09-11 的「槽位通道容量无界化」讲的是**另一个限制**
（每路径 draw 数 16384，对策 = 分批提交 / 抬块数，**与 SSBO 无关**）。

**状态**：① 待开工；②③ 未排期（③ 绑定 WebGPU 后端）。

---

## 2026-11-23：**后端组合决策 —— 砍 D3D11 / 留 GL / 上 WebGPU**（用户拍板）

### 决策

| 后端 | 处置 | 理由 |
|---|---|---|
| **D3D11** | **砍掉** | 唯一不支持 per-draw SSBO 动态 offset 的后端：DG 的 `ShaderVariableManagerD3D11.hpp:131` 对 structured buffer 直接 `UNSUPPORTED("Dynamic offset may only be set for constant buffers.")`（`SetBufferRange` 亦限 cbuffer）。它是"per-draw 数据必须挤 256 B cbuffer 槽"这条约束的根源 |
| **OpenGL** | **保留** | 国产化 / 信创 / 老旧平台的唯一现代图形 API（多数国产 GPU 只有 GL/GLES，无 Vulkan）。砍掉 GL 会直接丢失这些场景，而 WebGPU 补不上（Dawn 在 Linux 要 Vulkan） |
| **WebGPU** | **新增** | 浏览器（Emscripten）与 macOS（Dawn→Metal）的唯一出口；且其 `storage buffer` 128 MB + 原生 `firstInstance` 与 SSBO 路线天然相容 |
| D3D12 / Vulkan | 保留 | 现有主力 |

**收益**：四端（D3D12 / VK / GL / WebGPU）**全部支持** per-draw SSBO 的动态 offset ⇒
`DrawItem` 不再受 256 B / 64 KB 约束，可从 cbuffer 槽迁到 structured buffer
（详见本文件 2026-11-11 条与 2026-10-20 条的 ③）。

**代价**（已逐项评估，见对话记录）：
- 失去 Win7/8 + 老 GPU（Intel HD3000/4000、GTX 600 及更早）覆盖 —— 均 EOL，Steam 占比 < 1%
- 失去一个廉价的调试端（D3D11 启动最快、无 PSO 编译停顿）
- 无 GPU 的软渲染场景**不受影响**（Win10+ 有 D3D12 WARP）

**注意（勿混淆）**：WebGPU 在 Windows 上由 **Dawn → D3D12** 实现，因此
① 它**不增加** Windows 覆盖（D3D12 已覆盖）；② 它**不能**替代 D3D11 的老机器覆盖；
③ 它与 D3D12 的对拍独立性低（同源）。
它真正的价值是 **浏览器 / macOS 出口**，以及 Linux 上的 Dawn→Vulkan 路径。

### 执行顺序（三步，每步独立可验证）

| 步 | 内容 | 判据 |
|---|---|---|
| **A. 砍 D3D11** | 删 `Backend::D3D11` 枚举（用编译器报错当改动清单）+ `create_d3d11()` + CMake 链接 + 命令行/示例/verification 的后端列表 | 三端（D3D12/VK/GL）构建通过、单测通过、`scene_diff` 三端全绿 |
| **B. 接 WebGPU** | ① 在 `DiligentEngine/BUILD` 补 `cmake --install`（拿到 181.8 MB 真库；Dawn 的 `dawn_native.lib`/`dawn_proc.lib` 需手工拷，`DAWN_ENABLE_INSTALL=OFF`）② asg 链接 `GraphicsEngineWebGPU_64<d\|r>.lib` + Dawn 两库 ③ `render_engine.cpp` 加 `Backend::WebGPU` + `GetEngineFactoryWebGPU()` ④ 命令行加 `webgpu` | `model_viewer -m webgpu` 出画面（设备/PSO/shader 转译/IBL 烘焙全链路） |
| **C. per-draw 转 SSBO** | `DrawItem` 从 cbuffer 槽迁到 `StructuredBuffer<DrawItem>`，每 draw 用 `SetBufferOffset`（四端均支持）或 `FirstInstanceLocation` | `scene_diff` 四端全绿；`DrawItem` 加字段不再受 256 B 限制 |

---

## 2026-11-24：**中文路径加载失败（命令行 argv 编码）—— 已知未修**

**现象**：`model_viewer --env <hdr> "D:\...\08_通用数据\瞪羚谷精模\dlg.gltf"` 加载失败，
日志里的路径已损坏成 `08_通觾式驖湹蓙绻堯珓dlg.gltf`。

**根因**：`main(int argc, char** argv)` 拿到的是**系统 ANSI 编码**（中文 Windows = GBK/CP936），
而项目内部按 **UTF-8** 解释 `Path` ⇒ 路径在进入文件系统**之前**就已损坏。

⚠️ **文件 IO 本身没问题**，不要把责任归到磁盘层：
`gltf_read.cpp:198` 已用 `std::filesystem::path(path.native())`、
`file_system.cpp:271` 已用 `_wfopen_s`（宽字符）—— 只要路径字符串是对的，中文完全能读。

**验证（已实测）**：同一文件经纯 ASCII 路径（目录联结 `D:\tmp_dlg\dlg.gltf`）可正常加载
（模型 AABB、HDR 加载、IBL 烘焙全部正常）。

**修法（未实施，约 30 分钟）**：抽 `asg/config/argv_utf8.h` —— Windows 下用
`GetCommandLineW` + `CommandLineToArgvW` 取宽字符 argv 并转 UTF-8，其他平台透传；
每个 `main` 一行调用。影响面：4 个示例 + 若干 verification 程序。

**临时绕过**：把资产放到纯 ASCII 路径下（**不要**在 C 盘建目录联结/符号链接）。

---

## 2026-11-24：`dlg.gltf`（瞪羚谷精模）**贴图缺失** —— ✅ 已定位为**资产问题**（非引擎缺陷）

**结论先说**：不是"贴图错乱"，是**完全没有贴图**（灰模），根因在资产侧。

| 检查 | 实测结果 |
|---|---|
| `dlg.gltf` 的 `images` / `textures` / `baseColorTexture` | **全部为 0** |
| glTF 材质数 | **1 个**（`Material__2138412846`，`baseColorFactor = [0.5,0.5,0.5,1]` ⇒ 灰）|
| 目录里的贴图文件 | **都在**（473 `.jpg` / 15 `.png` / 25 `.tif` / 1 `.tga`）|
| 原始 `.mtl`（3ds Max OBJ 导出器） | **有 335 个 `map_Kd`**，如 `瞪羚谷工业园\ggd.jpg` |
| 该子目录 | **不存在** —— `ggd.jpg` 实际就在**根目录** |

⇒ **两处资产问题**：
1. **glTF 转换丢了材质**：335 个材质被合并成 1 个，且所有贴图引用消失（`images`/`textures` 为空）；
2. **`.mtl` 的贴图路径多了一层不存在的 `瞪羚谷工业园\` 前缀** ⇒ 即使走 OBJ 路径也读不到贴图。

**引擎侧无缺陷**：日志**没有任何贴图加载失败**；灰模正是 `baseColorFactor` 0.5 的正确渲染。
（排查方向 1~5 全部作废，不涉及 texture array / sRGB / UV / GL 绑定。）

**修法 A 已实施并验证（2026-11-24）**：

把 `.mtl` 的 335 条 `map_Kd` 从 `瞪羚谷工业园\ggd.jpg` 改成 `ggd.jpg`（去掉不存在的目录前缀），
**备份在 `瞪羚谷.mtl.bak`**（可随时回滚）。

```powershell
# 注意：行首是 **tab**，正则必须允许前导空白（首次用 `^map_` 匹配 0 条就是这个原因）
$fixed = $lines -replace '^(\s*map_\w+)\s+.*\\([^\\]+)$', '$1 $2'
```

**结果**：`model_viewer -m vk "D:\...\瞪羚谷.obj"` 正常加载且**贴图显示**（此前是灰模）。
命令示例：
```powershell
model_viewer -m vk "D:\01_GEO_DATA\08_通用数据\瞪羚谷精模\瞪羚谷.obj"
```

⚠️ **`dlg.gltf` 本身仍然没有贴图** —— 它的缺失发生在转换环节（`images`/`textures` 数组为空），
改 `.mtl` 不会影响它。要带贴图的 glTF，需按修法 B 重新导出。

---

### 原记录（已作废的猜测，留作对照）

**现象**（用户实测）：该模型看着"贴图错乱"。

**现象**（用户实测，`model_viewer`）：该模型的贴图映射错乱，画面不对。
**前置**：该模型在中文路径下，需先按上一条解决路径编码（或移到 ASCII 路径）才能稳定复现。

**未定位，以下只是排查方向（按可能性排序，均**未验证**）**：

| # | 可能成因 | 判据/手法 |
|---|---|---|
| 1 | **texture array slice 分配**：材质数 / 贴图组合超过 array 层数或 slice 复用错位 | 打印每个材质的 `g_tex_slices`（base/emissive/mr/occlusion）与实际 SRV 的对照表 |
| 2 | **glTF 材质 ↔ 贴图映射**：该模型材质数多、贴图命名复杂（可能是 obj 转换来的 glTF） | 用 `--scene` 的 `two_quad` 类比探针；或先确认 glTF 本身贴图引用是否正确（外部校验器） |
| 3 | **sRGB / 线性格式**：base color 与 metallic-roughness / normal 的格式搞反 | 单贴图可视化（输出 UV 或单通道） |
| 4 | **UV / TBN 范围**：模型尺度巨大（AABB 3146×2032），若 UV 是米级而非归一化，配 `wrap` 会出现周期重复 | 看错误是否呈"平铺重复"图案 |
| 5 | **GL 端专属**（若只在 GL 上出现）：见 `gl_backend.md §8.4` 多纹理绑定缺陷 | 四端 `-q` 对比：只有 GL 错 ⇒ 走 §8.4 |

**下一步**：先跑 `-q` 四端，判断是"全端都错"（数据通路/映射）还是"只有 GL 错"（后端缺陷）——
这一步能砍掉一半方向。然后再看错误图案是"整张贴错"还是"平铺重复"。

---

## 2026-11-24：v8 材质着色线 **②a 完成**（specular + ior）

**提交**：`3665d9d`（数据通路）+ `8874bef`（F0 着色）。

**布局变更**：`DrawItem` payload 240 → **272 B**、槽 256 → **288 B**，
新增 `g_specular`（`factor` + `color.rgb`）与 `g_ior`。
**为什么直接扩槽而不是挤 spare**：SSBO 改造（`dda5d49`）后扩容零成本；而 spare 分散在
`slices.zw` / `pbr.zw` / `alpha.w` / `surface.w`，把 `ior` 塞进 `g_surface.w` 属语义污染。

**F0 收敛为共享函数**：新增 `resources/shaders/asg_material.hlsli`
（`asg_dielectric_f0` / `asg_f0` / `asg_f0_default`），6 处硬编码（4 个内置 PS + 2 个 ABI）统一改用。
原因：`t1` / `t1mr` 要求「T1 复刻内置」**逐位一致（max = 0）**，公式分散在 6 处时
任何运算符顺序差异都会引入 1 ulp 并让门禁变红 ⇒ 把"必须逐位一致"变成**结构性保证**。

**ABI 边界（已知且有意）**：`asg_pbr` 的签名冻结在 `decisions.md` D82，不含 specular/ior
⇒ 它等价于**规范默认材质**。声明了 `KHR_materials_specular` / `KHR_materials_ior` 的资产，
内置 PS 与 T1 复刻会不同 —— 那类资产要走 T2 轨（自定义 VS/PS）。

**判据**：

| 项 | 结果 |
|---|---|
| `scene_diff --scene t1` / `t1mr` | **max=0**（三端）|
| `scene_diff --scene toycar --views 3` | PASSED（`vk↔d3d12 max=1`、`vk↔gl max=2~3`，与改动前同值）|
| 元断言 `ASG_IOR_ALL=1`（强制 ior=2.0） | `t1mr` **max=19 / over(1)=7.0% → FAIL** ⇒ 证明 F0 通路**真的生效**（非死代码）|

**遗留**：`②b clearcoat`（2 floats，`g_ior_block.yzw` 已预留）、`②c`（specular/clearcoat 贴图通道）。

---

## 2026-11-24：**②b 完成**（clearcoat 着色）+ **ABI 演进**（`asg_pbr_full`）

**提交**：`7eb50cd`（②b-1 数据通路）+ `5c1420d`（②b-2 着色 + ABI）。

### 卡点与解法（三次尝试）

| 尝试 | 结果 |
|---|---|
| ① 循环内加 `+ asg_clearcoat_spec(..., ps_input.clearcoat.x, ...)`，ABI 侧仍是常量 `0.0` | **`t1mr` max=5** —— 一边被常量折叠、一边没有 ⇒ FMA 差异 |
| ② `#ifdef ASG_CLEARCOAT_ON` 诊断开关 | 能看效果，但**不是真接入**（依赖环境变量，已随 `5282ffc` 删除）|
| ③ **让 ABI 也拿到运行时值**（`asg_pbr_full`） | ✅ **成功** |

### 关键洞察

> `t1`/`t1mr` 的「逐位一致」门禁，实际要求**内置 PS 与 ABI 的表达式结构完全相同**。
> 只要一边是编译期常量（被折叠）、另一边是运行时值（不折叠），FMA 融合就会分叉，
> 表现为阴影 PCF 的 1ulp 差 → `max=5` 的散点。

⇒ **任何新的 per-draw 着色项，ABI 必须同步拿到同一个运行时值。**

### D82 的边界（本次明确，见 `decisions.md` **D141**）

D82 冻结的是**既有函数的签名与语义**，**不禁止**「新增数据成员 + 新增函数」。
落地：`AsgFragmentIn` 加 `specular` / `ior` / `clearcoat` 三个字段、新增 `asg_pbr_full()`、
**`asg_pbr` 一个字不改**（宁可多一份 93 行实现，避免影响旧 T1 用户的对拍）。

### 判据

| 项 | 结果 |
|---|---|
| `scene_diff --scene t1mr` / `t1` | **max=0**（三端）+ `state=active`（用户 shader 真生效）|
| `scene_diff --scene toycar --views 3` | PASSED（vk↔d3d12 `max=1`、vk↔gl `max=2`）|
| `ASG_*_ALL` 环境变量 | **0**（资产驱动，无开关）|

### 遗留

- **GL 的 ABI 未同步**（`asg_abi_gl.hlsli` 无 `asg_pbr_full`）：因 GL 的 T1 包装源
  （`asg_ps_gl.hlsl`）当前**未启用**（T1 一律以 `Platform::modern` 加载）。
  文件内已注明"启用时须同步实现，否则编译 fail loud"。
- **②c 贴图通道**（specular / clearcoat 贴图）未做 —— 现代端要扩 SRB，GL 端要扩 texture array。

### ②c 的实施记录（2026-12-01）：**5/5 张完成**

**提交**：`58691dc`（强度）+ `3d5a8b8`（粗糙度 & specular 强度）+ `960abcb`（specular 颜色）。

| 贴图 | 通道 | 采样 | 用法 |
|---|---|---|---|
| `clearcoatTexture` | R | 线性 | `cc_factor = factor × .r` |
| `clearcoatRoughnessTexture` | G | 线性 | `cc_roughness = factor × .g` |
| `specularTexture` | A | 线性 | `spec_factor = factor × .a`（喂 `asg_f0`）|
| `specularColorTexture` | RGB | **sRGB** | `spec_color = factor × .rgb`（喂 `asg_f0`）|

**每张的固定模式（10 处）**：`shader_contract.h`（变量名 + 白名单）→ `asg_abi.hlsli`
（声明 + `asg_sample_*`）→ 4 个内置 PS → `t1_replica.hlsl`（**同式乘**，保「T1 复刻内置」逐位一致）→
`material_util.h`（`*_image` 辅助）→ `modern_pipeline.{h,cpp}`（`MaterialKey` 扩维 +
`material_srb` 加参数 + 资源布局 + immutable sampler + SRB 内 `Set`）→
`modern_path.cpp`（预热 / 录制两处调用）。

**三个关键点**：

1. **白纹理兜底 ⇒ 构造性零扰动**：无贴图时采样值恒为 1 ⇒ 数值等于 factor ⇒
   现有资产逐位不变。这正是每张都能安全落地、且判据（`t1mr`/`t1` max=0）始终能守卫的原因。
2. **线性 vs sRGB**：只有 `specularColorTexture` 是**颜色**数据 ⇒ `find_srv`；
   其余三张走 `find_srv_linear`（按 sRGB 采会把强度/粗糙度解码错）。
3. **`MaterialKey` 已扩到 14 维**（每张贴图 +1）。**若还要加，建议改成 struct + 自定义 hash** ——
   14 个裸 `const void*` 的元组在可读性和错位风险上都到了上限（这次的 `key` 构造已经需要跨 4 行排版）。

**⑤ `clearcoatNormalTexture`（`b77f21c`）—— 清漆层独立法线**：

与基材 `normalTexture` 语义不同：**不叠加**到基材法线，只作用于清漆层 BRDF。
实现 = 用同一套屏幕导数 TBN 采样该贴图、扰动**几何法线**得 `cc_nrm`，三个光源循环里
清漆层用它自己的 `N·L / N·H / V·H / N·V`。

- `scale` 借 **`g_surface.w`**（最后一个 spare）⇒ **槽尺寸零增长**（288 B 不变）。
- **不进 ABI**（同基材法线贴图的既定决策，`record.hlsl:319-324`）⇒ `t1mr` 判据天然安全。
- **边界**：`clearcoatNormalTexture.scale` **未读入**（`Material` 没有该字段）⇒ 用规范默认 **1.0**；
  要支持非 1 值需给 `Material` 加字段并同步 5 处（copy / serialize / deserialize / compare / `gltf_read`）。

---

## 2026-12-01：**WebGPU 的两处 per-draw 约束**（`dlg.gltf` 首次暴露）

在 `dlg`（335 材质 / 大量 draw）上跑 `-q` 四端时**只有 WebGPU 全黑**，另三端正常。
两个约束叠在一起，都表现为 `[Invalid CommandBuffer]`：

| # | 报错 | 根因 | 修法 |
|---|---|---|---|
| ① | `Dynamic Offset[3] (288) is not 256 byte aligned` | WebGPU 的 `minStorageBufferOffsetAlignment` **恒为 256**（D3D12 / VK / GL 只要 ≤ 32）| 槽 288 → **512** + `static_assert(slot % 256 == 0)` |
| ② | `Dynamic Offset[3] (512) is out of bounds ... bound range (0, 131072)` | DG 给 structured buffer 的 SRV 绑**整块** bindingSize，Dawn 硬校验 `offset + size <= bufferSize` | WebGPU 改用**每槽 512 B 子视图**（懒建 + 缓存），offset 恒 0 |

**踩坑（值得记）**：`is_webgpu` 若写成 `static const bool`，`-q` 四端**同进程多 device** 时
只初始化一次 ⇒ 会拿到第一个 device 的判定 ⇒ WebGPU 那端又走偏移路径而**再崩**。**必须用成员**。

**代价**：槽利用率 53%（272 payload / 512 槽），每块 72 → 128 KB；SSBO 无 64 KB 上限，可接受。

**验证**：`t1mr` max=0、`toycar` PASSED、`dlg` 四端错误数 **0**（用户确认画面可见）。

**备注**：`dlg.gltf` 的**灰模**是**资产问题**（`images` / `textures` 数组为空），与本次修复无关；
用 `.obj`（已修过 mtl 路径前缀）加载能看到完整贴图。

---

**（历史）当时为什么先跳过第 5 张**：
它是**清漆层自己的独立法线** —— 规范要求它**不叠加**到基材法线，而是给清漆层单独做 TBN 扰动。
因此需要新的 `scale` 通路（per-draw 槽 / `AsgPSInput` / `asg_pbr_full` 参数）+
清漆层专用的法线计算，改动量约前 4 张的 **2~3 倍**，而视觉收益只在车漆「橘皮」这类场景明显。
**建议单独排期**，不要塞进本批次。

### 已知风险

- **WebGPU 的能力缺口**（读 DG 源码 `EngineFactoryWebGPU.cpp:360-408` 确认）：
  `BindlessResources` / `ShaderResourceRuntimeArrays` / **`MultithreadedResourceCreation`** 均 **DISABLED**
  ⇒ 与 GL 同类的"资源必须主线程建"约束继续存在；`prep_pool` 的 worker 不得建资源。
- **Dawn 体积**：Release 28.5 MB / Debug 255.9 MB 静态库，链接时间与 asg.dll 体积会显著增加。
- **DG 的 WebGPU 后端为实验性**：GL 那串坑（`GetDimensions` / NDC y / float mip）可能重演，需按 `gl_backend.md` 的同类经验逐项验证。

**状态**：A **已完成**（`600fe8e`）；B **已完成**（Release 实跑通过）；C **已完成**（`dda5d49`，2026-11-24）。

### C 的实施记录（2026-11-24）：per-draw 数据迁到 `StructuredBuffer`

**做法**：新增 `resources/shaders/asg_draw_item.hlsli`（`AsgDrawItem` 256 B + `StructuredBuffer DrawItem`
+ `g_xxx` 字段宏），5 个 VS 改为 `#include`；`modern_pipeline.cpp` 的槽块改
`BIND_SHADER_RESOURCE` + `BUFFER_MODE_STRUCTURED` + `ElementByteStride = 256` +
`USAGE_DEFAULT` / `UpdateBuffer`；绑定改用 `Set(IBufferView*)`。

**三个坑（全部表现为「全黑且无错误」，是本次排查耗时最长的部分）**：

| # | 坑 | 症状 | 正确做法 |
|---|---|---|---|
| ① | `Set(IBuffer*)` 对 SRV 变量**无效** | Release 静默塞错描述符 ⇒ shader 读全 0 ⇒ 全黑（模型位置对、但颜色/法线全 0） | `block->GetDefaultView(BUFFER_VIEW_SHADER_RESOURCE)` 后 `Set(view)`；只有 Dev 构建才报错 |
| ② | 宏名与被展开的字段同名 ⇒ **递归展开** | DXC `undeclared identifier`、GL `syntax error, unexpected '('` | struct 字段用裸名（`world` 而非 `g_world`） |
| ③ | `USAGE_DYNAMIC` + `Map(DISCARD)` 与 SRV 不兼容 | Map 换新分配、SRV 仍指旧位置 ⇒ 读 0；且占满 VK dynamic heap ⇒ **MVP/光照 cbuffer 的 Map 也失败**（`[modern] MVP Map failed`） | `USAGE_DEFAULT` + `UpdateBuffer`（改后 12 MB heap 即够） |

**方法论教训**：本次几次误判都源于**只看 stderr 尾部**（shader 编译错误被上千行 heap 警告淹没）、
以及**用截图当判据**。正确手段是 `scene_diff --expect-draws N`（能区分「零 draw / 有 draw 但空」）
+ 完整日志。

**验证**：`scene_diff` toycar（3 视角）+ instanced 均 **PASSED**；`model_viewer -q` 三窗
fps 239.5 / 239.8 / 239.9 画面一致；WebGPU 正常；单测 216 用例 / 15636 断言全过。

**遗留**：`draw_item_slots.{h,cpp}` 是未被实例化的死代码（`ModernPipeline` 用自己的实现），可删。

### B 的实施记录（2026-11-24）

| 项 | 结果 |
|---|---|
| DG 的 WebGPU 库 | `Diligent-GraphicsEngineWebGPU-static.lib` **181.8 MB**（在 `BUILD/` 里编译；`INSTALL/` 里的 install 产物是 **2 KB 空壳** ⇒ 手工拷入） |
| Dawn / Tint | `dawn_native` 28.5 MB + `dawn_proc` + **66 个 `tint_*` 细粒度库**（Dawn 不把 Tint 并进 monolithic）；`DAWN_ENABLE_INSTALL=OFF` ⇒ 全部手工拷 |
| abseil | Dawn 依赖 **39 个 `absl_*.lib`** ⇒ 一并手工拷（与 2026-11-09 源码化被卡住的是同一套依赖） |
| asg 链接 | `file(GLOB)` 批量挂 **105 个库**（66 Tint + 39 absl），路径经 `DILIGENT_LIB_DIR`（含 `$<CONFIG>`）解析；MSVC linker 对静态库顺序不敏感 |
| 代码 | `Backend::WebGPU` + `create_webgpu()`（`NumDeferredContexts = 0`；`CreateSwapChainWebGPU` 无 `FullScreenModeDesc` 参数）+ `backend_from_name("webgpu")` |
| 实跑 | `model_viewer -m webgpu`：设备 ✅ / 阴影 ✅ / **IBL 烘焙 9 mips 162.6 ms** ✅ / 画面与三端一致 ✅（fps 240） |

**遗留**：
- **Debug 库待补**（当前只做了 Release 的 105 个库；Debug 构建会链接失败）—— 已在后台编译 `Diligent-GraphicsEngineWebGPU-static`（Debug）
- `asg_verification` 的 133 处 `d3d11` 引用未清（与 C 一并处理）
- `Dawn: Old OnSubmittedWorkDone APIs are deprecated` 是 Dawn 自身警告，无害
- `generic_osgb` 跟 `GIT_TAG master` ⇒ 上游 `570c1e3`（11-13）改了源码结构，Release 首次编报
  `C1083 GenericInputStream.h`；已在 `asg_data_bridge/CMakeLists.txt` 给该 target 补 `core/` include 路径
- **✅ 收口（2026-09-15 同日）**：本判据的**校准正例**（female02 那块头发 blob，`maxblob` 1417~4341）被证明是
  **真 bug 的产物**（GL 采样器丢失寻址模式 → `troubleshooting/gl_backend.md` §8.16），修后 female02
  `maxblob → 0` ⇒ 判据**失去正例**（只剩回归保护：退化成恒真也无人报警）。⇒ 补**已知答案正例**：
  `scene_diff --inject-blob BACKEND:WxH`（**PNG 落盘之后**注入一块 +128 的中央方块，与画面内容无关）
  + 门禁 `gpu_blob_criterion`（**`WILL_FAIL` 元断言**；尺寸 48×48 使 `over(8) 0.25% ≪ 2%` 而
  `maxblob 0.25% > 0.1%` ⇒ **只有成片度判据**能触发失败）。详见 `verification/backends_diff.md` §3。

### D. 现代三端在**真实 HDR 环境图**下不是逐位一致（**已查清；判定：不改**）

- **原怀疑方向（贴图采样 / JPG 解码 / MR 兜底）** —— ⚠️ **已实测推翻**（2026-09-15）：`female02`
  **不带 `--env`** 时 `vk vs d3d12: max=1 / over(3)=0.0000% → PASS` ⇒ **模型/贴图/材质本身逐位一致**。
  当初看着像"资产特异"是因为那些运行**都带了 `--env tokyo.hdr`**。
- **真因定位（三步实证）**：
  1. **与资产无关**：`toycar`（glTF）**带同一个 HDR** 同样判红（`over=0.0699%`）⇒ 不是 OBJ/JPG 的事；
  2. **与 IBL 光照无关**：`--env-intensity 0`（物体 IBL 归零）后差异图**几乎不变**（642 px vs 644 px，
     格子完全一致）⇒ 差异**不在物体着色**；
  3. ⇒ 差异在**天空盒背景那一遍**（唯一仍读 HDR 源图的 pass）。
- **性质 = "极小数值差 × 高频内容"**（幅度/数量随环境图 HF 程度单调放大，见
  `verification/backends_diff.md` 新增数据表）：程序生成天空 `0.0000%` → monoLake `0.0060%`/max 8 →
  barcelona `0.0111%`/max 10 → tokyo `0.0699%`/max 48。`d3d11` 与 `d3d12` **逐位相同**（FXC≡DXC），
  只有 VK 偏 ⇒ 指向**着色器编译路径**（HLSL→SPIR-V）在**等距柱状 UV 的超越函数**（`atan2`/`asin`）上的
  实现差异 —— 这类函数**无位精确规范**。**又一次§8.12 的教训**：程序生成的平滑天空把它掩盖了。
- **处置（2026-09-15 用户拍板）：⛔ 不改** —— 口径 = **判据只追肉眼可见的差异**，本条实测"视觉不可见"
  （`mean=0.065/255`、**无成片**、`max≈48` 只见于零星高频像素）⇒ 既不修渲染（**不做乙**、不动
  `g_sky_tex` 契约），也不为它放宽判据（**没有任何 gpu 用例带 `--env`**，现有门禁不受影响）。
  ⚠️ **触发条件**（出现任一再回来）：① 需要"带 HDR 环境的四端逐位对拍"；② 出现**肉眼可见**的天空盒
  差异（届时先用 FAIL 时自动打印的**差异分布图**确认是否同一类）。
- **判据现状**：**没有任何 gpu 用例带 `--env`** ⇒ 这条路径此前**从未进过门禁**（它不挡 #3 的 GL 剔除：
  那类用例用 `--backends vk,gl` 就绕开了 modern 档）。

### E. `model_viewer --quad`（四端同跑）启动慢 + 白屏一闪（**已量化；白闪修掉代码级成因**）

**场景定位**："四端同跑" = `model_viewer --quad`（`examples/model_viewer/main.cpp` 的 `run_quad`：
单进程开 4 窗口 / 4 引擎，共享同一 View）。

**"GL 启动慢"不成立（实测：同场景同资产，逐端墙钟，离屏单引擎）**：

| 资产 | vk | d3d12 | d3d11 | **gl** |
|---|---|---|---|---|
| ToyCar（小贴图） | 2013 ms | 1308 ms | 1086 ms | **1121 ms** |
| female02 + tokyo.hdr（大贴图 + IBL） | 2361 ms | 1835 ms | 1483 ms | **1603 ms** |

⇒ **GL 两次都是第二快**（VK 最慢）。真因是 **quad 的结构**：4 个引擎**顺序**创建、各自**首帧**含
一次 IBL 烘焙（代码注释已写"4×200~500ms 启动开销"），且窗口按槽位顺序 D3D11→D3D12→**OpenGL**→Vulkan
**逐个显示** ⇒ GL 排第 3，"等 GL 出现"自然久 —— 是**顺序效应**，不是 GL 慢。

**白闪（已修掉"显示空白窗口"这一类成因）**：本仓"隐藏创建 + 首帧 Present 后再 `glfwShowWindow`"的
补丁在位，但原判据是**无条件**的（调用过一次 `render_frame` 就显示）——若那一帧**提前退出**
（空 view / 拿不到渲染目标 / 管线未就绪），显示出来的就是一块**没画过内容的窗口**。现改为**按返回值判**：
`RecordTraversal::record` / `RenderEngine::render_frame` 返回"本帧是否真的提交了内容"，
`Window::render_frame` 仅在 `true` 时显示（`Present` 仍照常、**不跳过** —— 跳过会动交换链状态机，
2026-09 的 GL 修复正是删掉了 `set_skip_next_present` 那条路）。
**顺带**：`render_to_image` 原先忽略同一返回值 ⇒ 未画内容的帧会**读回未初始化的离屏纹理**并当作
结果交给对拍（**假 PASS / 假 FAIL** 的静默错误）；现改为打错 + 返回空图。

**⚠️ 仍未定（需用户确认"闪的是什么"）**：上面只覆盖"显示空白窗口"这一类。若实际是
"**已经显示的窗口**在别的引擎预热期间发白/卡白"，那是另一类（单线程阻塞 + 窗口重绘），修法与上不同
（例如 quad 改为"建一个窗 → 渲首帧 → 显示 → 再建下一个"，或预热期间泵消息）。

> **用户口径（2026-09-15）**：闪的是 **GL 那个窗口、在 `--quad` 里**（它是**第 3 个**出现的窗口），
> **单独跑不复现** ⇒ 属"**冷启空窗期**"这一类：四窗先全部建好（皆隐藏），再按数组顺序逐个
> "首帧（含一次 IBL 烘焙 ≈200~500 ms）→ 显示"；GL 排第 3 ⇒ 它的窗口要等前两窗烘完才开始画，
> 那段"已存在但未画过"的时间在 Windows 上就是一闪白。
> **A/B 否证（2026-09-15，用户实测）**：把 GL 调到数组第一个（= 第一个"首帧 → 显示"）后**仍然闪**
> ⇒ **顺序不是成因**；该改动已**回退**（理由不成立就不留在仓库里，也不给待提交的改动加噪声）。
> **用户决定不再追**（"不管了"）⇒ 本条**搁置**。剩下一半未验证的怀疑方向 = **显示（隐藏→可见）触发
> 重绘**，而 GL 的默认帧缓冲在 `glfwShowWindow` 那一刻是否已有内容，与 D3D/VK 交换链语义不同。
> **若将来回头（最短路径）**：别再试顺序，直接试 **GL 首帧渲染两次后再显示**（与段 B「GL 一次贴图集
> 切换需 ≥2 帧」同一类边界）。

**遗留（可选，未做）**：① 启动**分段计时**（engine init / 首帧 / IBL 烘焙）——本次用墙钟已足以定位
"不是 GL 的问题"，要继续压启动时间才需要它；② quad 的窗口显示顺序改为"就绪一个显示一个"（观感更好，
总时长不变）。

### F. 多视角只扫**水平环**（俯仰固定）

"顶 / 底视角"未覆盖。是否需要取决于将来是否出现只在俯仰方向暴露的缺陷（法线贴图 / 遮挡）。

---

## 2026-10-08：glTF-Validator 缺失 ⇒ 官校 7 条**静默不注册**（待办 · 环境侧）

**现象（实测）**：`cmake --preset default --fresh` 后 `ctest -N -LE gpu` = **7**（应 **14**）——
`gltf_external_validate*` 那 **7 条不注册**。`CMakeCache.txt` 中 `ASG_GLTF_VALIDATOR:FILEPATH=`（空）、
`ASG_REQUIRE_GLTF_VALIDATOR:BOOL=OFF`。

**根因**：工具**已不在本机** —— 原放置点 `.ai_scratch/gltfval/` **被清**（该目录按 `AGENTS.md` §7-8 属临时区）、
`.tools/` 不存在。库仓逻辑（`asg_scene_graph/CMakeLists.txt` L76-91）：找不到 ⇒ **不注册**
（"本地没这工具也能全量跑绿"是**设计**，不是 bug；但"**不报警**"是风险面）。

**与 C20 同型**：同属"门禁静默少一条 / 少一组"（C20 = `add_test` 注册顺序；本条 = 环境缺失）。

**处置**：
- ✅ **已做（2026-10-08）**：固定放置点 = **`asg_scene_graph/.tools/gltf_validator/`**（库仓稳定工具位，
  CMake HINTS 第一项），并**入库一份说明** `README.md`（`.gitignore` 已加反忽略；`*.exe` 仍不入库）；
  `.ai_scratch/` 不再承担长期存放。
- ✅ **已做（2026-10-08 同日）**：① 工具**已下载就位** —— `gltf_validator-2.0.0-dev.3.10-win64.zip`
  （**2,320,898 B**，与官方资产清单一致）解压到该目录；**版本 / 哈希 / 本机下载通道**见该目录 `README.md`。
  门禁**恢复 14/14**（7 条官校 **7/7 Passed**，1.69s）。
- ⬜ **待做**：② 关键环境改用 `-DASG_GLTF_VALIDATOR=<绝对路径>` + **`-DASG_REQUIRE_GLTF_VALIDATOR=ON`**
  —— 让"缺失"变成 configure **报错**而不是静默少 7 条；③ **MD3** 的 CI 范围（Windows + Linux 托管）
  落地时把该开关写进 workflow（GitHub runner 有外网 ⇒ 届时可评估 **vcpkg overlay port** 方案，
  让"工具就位"进 vcpkg 依赖而不是靠目录约定）。

**决定（2026-10-08）：②③ 暂不启用（"先不动"）** —— 工具已就位且落点固定，缺的只是"报警"那一环，
而报警的刚需场景（托管 CI）尚未到来。**已有三层缓冲**：① 说明文件入库（版本 / 大小 / SHA256 / SHA512 / 自检三步）；
② 配置期会打印「未找到 ⇒ 跳过外部校验用例」（**不静默**，只是不失败）；③ 期望值写死 —— `AGENTS.md` §8
与说明均记 `ctest -N -LE gpu` = **15**（同日新增 `asg_app` 组后；早些为 14），出现 **8** 即异常。
**触发条件（任一即动）**：① **MD3** 托管 CI 落地；
② 换机器 / 重装 / 新克隆（按说明重放一次，届时可顺手做 fetch 脚本）；③ **第二次**出现"静默丢失"。

---

## 2026-10-08：assimp 平滑法线阈值过宽 ⇒ 硬边模型被"球面化"（**已修**）

**现象（用户实跑报告）**：`model_viewer` 默认 `box.obj` "**光影旋转很奇怪**"。

**诊断（实测，非推理）**：临时探针（`.ai_scratch/probe_geom/`，打印 assimp → asg 后的几何事实）——
`box.obj`（8 顶点 / 12 面 / **无 `vn`**）加载成 36 顶点却只产出 **8 个法线**（`(±0.408, ±0.408, ±0.816)` = `±1/√6` 组合）
⇒ 正是**跨 90° 棱边平均**的角点法线 ⇒ 立方体按**球面**着色（面上渐变、高光随旋转"滑动"）。
根因 = `aiProcess_GenSmoothNormals` 的 `AI_CONFIG_PP_GSN_MAX_SMOOTHING_ANGLE` **默认 175°**（≈ 全平滑）。

**修法**：桥仓 `assimp_reader_writer.cpp` 在 `ReadFile` **之前**把阈值设为 **60°**（折角 >60° 各自保留面法线）。

**判据（修前/修后对照，同一探针）**：① `box.obj` 法线**去重 8 → 6**，且 `n[0..3] = (0,0,1)`（每面一个平面法线）✓；
② `female02` 去重 **444 不变**、前几个法线**逐位不变** ⇒ 连续曲面零影响 ✓；③ `ToyCar`（glTF 自带 `vn`）**未受影响** ✓；
④ **全量 GPU 组 31/31 Passed**（241 s）✓。

**遗留（预期，非缺陷）**：`box.obj` 无 `.mtl` ⇒ 兜底材质 `metallic=0 / roughness=1`（哑光灰）。若想让 demo 更像样，
另议：给它补 `.mtl`，或让示例挂一套默认材质参数。

### 续（同日）：同一资产的**第二个**缺陷 —— 绕序反了（inside-out）

**现象（用户续报）**：法线修好后，"**看起来像正面被剔除掉了**"。

**诊断（实测）**：逐面算 `dot(几何法线, 面心 − 盒心)` ⇒ **12/12 面全部为负**（`dot = -0.50`）⇒ 绕序**朝内**。
叠加两处既有语义（`state/material.h:69`、`backend/material_util.h:81`）：剔除由 `Material::double_sided` 决定
（→ `RasterizerDesc.CullMode`），而导入侧会为**无 `.mtl` 的模型**造默认材质（`double_sided` 取默认 **false**）
⇒ 走**背面剔除** ⇒ **朝向相机的面被剔掉**，看到的是盒内壁。**同一处错误还使自动生成的面法线指向盒内**
⇒ 光照反向（与上一条"8 个角点法线"是**同一根因的两个面**）。

**修法**：反转 `box.obj` 的 12 个面（`f 1 2 3` → `f 1 3 2` …），并在文件头写明「**CCW = 正面朝外**」约定。

**判据**：① 逐面判定 **朝外 12 / 朝内 0** ✓；② 探针：法线去重 **6**、首面 `n = (0,0,-1)`（朝外，与 `z=-0.5` 面吻合）✓；
③ `data_bridge_demo` 转换链路仍正常 ✓；④ 运行目录两处副本随构建更新（911 B）✓。

**顺带发现（未改，留作决定）**：引擎口径是"**无 material 的几何按 `double_sided = true`**（双面，保持既有行为）"，
但**导入侧总会造一个材质**（`double_sided = false`）⇒ 该兜底对**导入的模型永不触发**。若希望"绕序不规范的第三方
资产不要整面消失"，可把导入侧的**默认材质**设为 `double_sided = true`；代价是这类资产不再剔背面（无 `.mtl` 的资产
渲染会变，须重跑 GPU 组）。**当前保持现状**（资产应自证绕序）。

### 再续（同日）：第 3 个"本机看不出"的缺陷 —— `box.obj` **从未入库**（**已修 + 已断言化**）

**经过**：修绕序时 `git status` 里它**不出现** ⇒ 一查：`.gitignore` 的 `*.obj`（为编译产物设的）把它吞了，
唯一豁免 `!asg_data_bridge/resource/**/*.obj` 在 **V5.2.4 资产迁走后已失效**。

**后果**（为什么危险）：**本机一直正常**（文件在磁盘上）⇒ 只有**干净 clone** 才会在 `asg_examples` 的 POST_BUILD
拷资产时炸 ⇒ **直接威胁 V5.5.3「陌生人判据」**。**同类审计**：五个仓内"被忽略但构建要读"的文件**仅此一个** ✓。

**处置**：① `.gitignore` 豁免改到实际位置；② 文件入库（含绕序修正）；③ `.gitattributes` 给资产 OBJ 加 `diff`
（默认 `*.obj binary` 让资产改动**看不出 diff**，C34 即被隐藏；存储不变、零 churn）；④ **门禁化**：
**`asset_tracking_audit`**（`cmake/check_assets_tracked.cmake`）—— 核对"各仓 CMake 锚在源码树的引用，其文件/目录内容
都在 `git ls-files` 内"（现 **126** 个引用；跳仓外与构建树；无 `.git` 明确跳过）。

**判据**：正例通过 ✓；**反证** `git rm --cached box.obj` ⇒ 门禁失败并**点名该文件** ✓。
⚠️ **本轮还暴露了断言自身的空转**：首版把 `${CMAKE_CURRENT_SOURCE_DIR}` 按仓根解析 ⇒ 26 个引用被"不存在"跳过、
box.obj 恰在其中（核对数仅 5）⇒ 已修（核对数 5 → **126**）。**教训与 C15/C20 同一族：判据必须能反证，否则可能恒真。**

---

## 2026-10-08：`gpu_rg_grid_t0` 偶发失败（待观察 · 非确定性）

**现象**：全量 GPU 组（31 条）连跑时 `gpu_rg_grid_t0` **偶发 Failed**；**单跑 Passed（13.6s）**，
随后全量复跑 **31/31 Passed**。本轮（**C37** Trackball 重写）只改 app / ui 层（事件、键盘状态机、
相机控制），**不触碰 backend / 渲染路径** ⇒ 与改动**因果不成立**，判断为**非确定性**（资源 / 时序）。

**为何登记**：这类"偶发红"最容易被误判成回归，浪费一轮排查；也说明 GPU 组除了"判据对不对"，
还缺一条**"重复跑稳定性"**维度（与 C20 的注册顺序、C26 的静默跳过同属"**门禁自身可信度**"）。

**处置建议（未做）**：① 再遇到时先**单跑该用例**（区分偶发 / 稳定）；② 若复现 ≥2 次，抓
`scene_diff` 的差异报告（容差分档见 `docs/verification/backends_diff.md`）判断是"真差异"还是
"采集时序"；③ 长期可给 `gpu` 组的关键用例加"重复跑 3 次"的准入门槛。

---

## 2026-10-08 复访：配置 / Options 机制（**归档到下个里程碑 v6**）

**来源**：用户提问「Trackball 参数能不能动态改？我没有 config 体系吗？」，并**明确否掉"胖基类"形态**：

> 「我想要的是一套 **Options 机制**：各功能需要配置的，就**声明自己的配置**；如果存在**继承关系**，
> 就**继续继承之前的配置**。」

**现状（2026-10-08 实测）**：无应用级配置体系，现有三套都不是它 —— `io::IoOptions`（**IO 上下文**，
且当时有 **4 个**字段空转（2026-10-15 `C90` 核查修正）：`file_cache` / `map_rgb_to_rgba_hint` / 两个坐标系字段 —— ✅ **该 4 个已于 `C97` 全删**，`io::IoOptions` 现无空转字段）、环境变量（功能性开关 `ASG_BENCH` / `ASG_DG_INFO`
+ 测试期若干）、示例各自手写 CLI（`-m` / `--quad` / `--threads` / `--env`）。

**已确认的机制形态（草稿，待 v6 拍板）**：

- **`Options` = 机制本身（零业务字段）**：`set<T>(block)` 只写本层；`find<T>()` 查本层 → 父层 → …（**这就是"继承"**）；
  `derive()` 派生一层（`parent = this`，**覆盖而不污染父层**）。各功能自带配置块（`TrackballOptions` /
  `IoOptions` / `WindowOptions`…），块自带**稳定名**（同时是 JSON 段名）。
- **优先级链 = 链的深度**：`默认 → env → 文件 → CLI` 各挂一层，`find()` 由近及远 ⇒ 2026-09-08 B 条定的
  「配置文件 > 环境变量 > 默认值」**无需任何判定代码**。
- **对象侧统一入口**：`apply_options(*options)`（拉取）/ `update_options(block)`（单块）/ `capture_options(*options)`
  （回读生效值 → 落盘/打印 ＝ 配置体系的**输出端**）。
- **顺带收益**：`prepend_path_to_options_if_required`（现**零调用**）的语义即 `derive_with(...)` ⇒ 正好承载
  glTF 多文件 / 嵌套引用 / `Packaged` 的 `files` 虚拟文件系统的**路径派生**（与 OSG/VSG 同源机制）。

**三个待拍板点（v6 开工时定）** —— ⚠️ **已于 2026-10-15 全部拍定（= `decisions.md` `D106`）**：① **机制名** —— io 那块（原 `asg::Options`）已被占用（`C99` 已改名 `IoOptions` ✅，
或机制改叫 `Settings`）；② **键方案** —— **字符串 + 块自带 `k_options_name`**（推荐：跨 DLL 稳定、
与 `ObjectFactory` 的 `type_name` 同款；`std::type_index` 项目已明确规避跨 DSO 使用）；③ **存储** ——
先用 `std::any` 并把「跨 DLL 一致性」列为**待实测**，如有问题换自研槽（`void*` + 拷贝/析构函数指针）。

**纪律（v6 开工前提）**：**字段 = 有消费者才进**；预留字段必须**显式标注**。理由即 `io::IoOptions` 的教训 ——
照 VSG 抄了字段清单，机制只做了 1/3，留下 **4 个**无人消费的字段（2026-10-15 `C90` 核查修正，见上）＝ **假承诺**（比没有更糟）。

> **2026-10-13 增补**：`V6.4`（MSAA）落地时新增的 `RenderSettings` 正是本机制的第一个真实配置块
> ⇒ 其**命名 / 域归属 / 是否继承 `io::IoOptions`** 已单列一条（见文末「2026-10-13：`RenderSettings`
> 的命名与归属」），并给 ①「机制名」补了一个实测输入。

---

## 2026-10-08 复访：CI（`roadmap_v5` V5.4.4 / MD3）方案 —— **暂缓**（触发 = Diligent 进 vcpkg）

**决定（用户拍板 → `decisions.md` D99）**：「**CI 先不做，什么时候 DG 上 VCPKG 了我再考虑搞，这不是我现在该操心的事儿。**」

**成本拆解（已核实）**：CI 的难点**不在 YAML，而在三件外部东西从哪来** ——

1. **Diligent install 产物**：库仓 `DILIGENT_INSTALL_DIR` **必填**（未设直接 FATAL），托管 runner 上**没有**
   ⇒ **这是唯一贵的一项**（要么 CI 里构建 DG + Actions cache 并守 MSVC 版本漂移；要么多养一个"无 DG 构建档"）；
2. **vcpkg**：需自举（clone + bootstrap），配 binary cache 后基本免费；
3. **glTF-Validator**：**最好办** —— runner 有外网，官方 win64 zip 是 Dart AOT、**零运行时依赖**；库仓早备
   `-DASG_REQUIRE_GLTF_VALIDATOR=ON`（注释原文即「**CI 用**」）⇒ 缺失会 configure **报错**而非静默少 7 条。

**已备好的三块砖（重启时不必重做）**：① 顶层 **3** 个构建开关（`ASG_BUILD_EXAMPLES` / `ASG_BUILD_VERIFICATION` /
`ASG_BUILD_TESTS`；原第 4 个 `ASG_BUILD_DATA_BRIDGE` 已随桥摘除 —— `C64`，2026-10-12）⇒ CI 可只编「库 + 测试」；② **C36 已把 presets 改为走
`$env{VCPKG_ROOT}` / `$env{DILIGENT_INSTALL_DIR}`** ⇒ 路径可直接以 env 注入；③ 远端私库已建（**D98**）。

**两条路线（重启时直接选）**：

- **档 A（零代码改动，更真实）**：CI 真装 Diligent（pin **`bf9b8ae`**，**只编 Core + FX**，不做 Samples/Tools）
  + Actions cache（key = DG commit + runner 镜像）⇒ 首跑 40~60 min、常态 10~15 min；**含 backend 编译**。
- **档 B（库加"无 DG"构建档，更快 + 探路 Linux）**：`option(ASG_BUILD_BACKEND ON)` + backend 源清单条件化 +
  DG 校验改条件 + **`window.cpp` 的 `RenderEngine` 调用加 guard**（≈10-20 行；⚠️ 副作用：无 DG 档下 `Viewer`
  不可用 —— `Window` 依赖 `RenderEngine`）⇒ CI **3~5 min**。
- **自托管 runner**：零构建成本，且是 **`gpu` 组（31 条）**长期自动化的**唯一现实路径**。

**两条不可忘的边界**：① `gpu` 组**永不上托管 CI**（无 GPU）⇒ **CI 绿 ≠ 渲染没坏**；
② **本仓从未在 Linux 编过**（V5.5.1 的「Win + Linux」至今是承诺）⇒ Linux job 首轮**大概率红**，
建议先 `continue-on-error: true` **观察一轮**再转必过。

**额度**：私有仓 Free = 2000 min/月，**Windows ×2 计费** ⇒ 档 A 首月一次性 ≈60~120 计费分钟、之后 ≈20~30/次；
档 B ≈10/次。（~~**可选优化**：把 `assimp` 移为非默认 feature + CI 用 `-DVCPKG_MANIFEST_NO_DEFAULT_FEATURES=ON`
跳过 ⇒ 首次省 10~20 min~~ ⇒ **已自然消解（`C64`，2026-10-12）**：桥摘除后**总集 manifest 也已无 assimp** ✓。）

**重启时的判据（拟）**：CI 只跑**非 GPU 17 条**（文档 2 + 审计 2 + 单测 5 组 + 官校 **8**）；`push(main)` + `pr` +
`workflow_dispatch`；绿 = 16/16。

---

## 2026-10-12：数据桥**已摘除**（`C64`）⇒ 少掉的能力与恢复条件

**背景**：C63 给了"整体摘掉"的开关后，用户拍板**现在就摘**（不再长期挂开关）。`asg_data_bridge/` 只剩
占位（`README.md` + 一个不产出 target 的 `CMakeLists.txt`），顶层 `ASG_BUILD_DATA_BRIDGE` 开关已删除。
本条目登记**摘掉之后少掉的东西**与**各自的恢复前置**，免得将来重新推演一遍。

### A. 非 glTF 模型导入（obj / fbx / dae / 3ds / ply / stl）
- 现状：库内只有原生 `GltfReaderWriter`（`.gltf` / `.glb`）⇒ 上述格式**无入口**。
- 恢复前置：① 拍板是否仍用 assimp（**重**依赖：动态库 + 5 个传递 DLL）；② 若用，做成 manifest
  **feature** 或独立可选仓，别让默认构建重新背上它；③ 产品口径：多格式由使用方自己转 glTF，还是引擎直接吃。
- ⚠️ **随源码删除、未保住**：`AssimpReaderWriter` 的贴图解码（内嵌 `bufferView` / data URI / 外部文件
  三路）与材质映射（`base_color_factor` / MR / emissive / alphaMode）—— 重启需重写（glTF 侧有对应实现可参照）。

### B. `gpu_uv_tiled`（平铺 UV / GL 材质阵列采样器写死 CLAMP）
- 现状：**已注销**。判据与实测代价（`maxblob` 1222~3884、GL 端头发整片发黑）**完整保留**在
  `asg_verification/CMakeLists.txt` 的用例区注释里（含"恢复时资产必须带超出 [0,1] 的 UV"这条纪律）。
- 恢复条件：搞到一个**带超出 [0,1] UV 的 glTF 资产**（原 `female02` 是 `.obj`）。自制路径同
  `model_viewer` 的默认资产（`.ai_scratch/gen_box_gltf.ps1` 那套手法：程序化 UV > 1 + 内嵌贴图）。

### C. `female02` 资产（兼切线路线的"试金石"）
- 现状：**已移出**验证仓（唯一消费者 = B 的用例；原按 `V5.2.4` / `D97` 随验证仓入库）。
- 上游出处：three.js r185 `examples/models/obj/female02`（MIT；本机 `.github_codes/` 下可再取）。
- 影响：`planning/normal_ao.md` 拿它当**法线 / 切线**路线的试金石（头发 UV 达 110 的硬边场景）
  ⇒ 将来做步 3「切线」时需另备资产（优先 glTF，同 B 的恢复条件）。

---

## 2026-10-13：图片容器类扩展的归属（库 vs 桥）—— **AVIF 家族归桥**（⚠️ 判据与 AVIF 结论已于 2026-10-16 修订）

> ⚠️ **2026-10-16 修订**：本条 §A 的判据（「是否 Khronos 注册（Ratified）」）**已作废**；现行判据见
> `decisions.md` **`D102`** 与本文顶部「**2026-10-16：glTF 扩展归属判据修订**」条 —— 现行 = 「**本体能否承载**」，
> 且 `EXT_texture_avif` 已由**桥**改判为**库本体**。下表（§B）的归属列按此口径读；§B 的**核实证据**（注册表
> 名单 / 校验器探针 / 依赖离线性）、§C 的**代价数据**、§D 的**触发条件**仍然有效（本次改的是**归属**，
> 不是**排期**）。

**缘起**：素材库兼容性审计定下"**几何压缩**扩展（`KHR_draco_mesh_compression` / `EXT_meshopt_compression`）
进库本体"后，用户追问「**图片容器**类扩展（webp / avif / basisu）该归库还是归桥」。当时源码头注释把它们
**一律划出库外**，但给的理由（传递依赖脏 / 失败可降级）是**成本**论据，撑不起**归属**结论 ⇒ 需要一条判据。

### A. 判据（本次定）

> **是不是 Khronos glTF 注册表里的扩展**（已 **Ratified**）—— 是 ⇒ 属"**glTF 规范覆盖**"，**库本体**的职责；
> 否（未注册 / 厂商私有）⇒ **桥**。

理由：库本体的边界就是"glTF 规范覆盖度"（**D90** = glTF 2.1 优先）。几何压缩扩展进库走的正是这条，
图片容器扩展**同构**，不该两套口径。"传递依赖脏 / 失败可降级"降级为**成本与排期**依据（仍可用）。

### B. 归属结论（官方注册表**逐条核实** 2026-10-13）

| 候选 | 对应 glTF 扩展 | 注册状态 | 归属 |
|---|---|---|---|
| `libwebp` | `EXT_texture_webp` | ✅ **Ratified** | **库本体** |
| `ktx` | `KHR_texture_basisu` | ✅ **Ratified** | **库本体** |
| `libavif` | `EXT_texture_avif` | ❌ **未注册** | **桥** |
| `aom` / `dav1d` / `libyuv` | —（**根本不是扩展**） | — | 随 `libavif` |

**证据链**：
- **官方注册表**：`KhronosGroup/glTF` → `extensions/README.md`（`main`）的 **Ratified 节含
  `EXT_texture_webp` / `KHR_texture_basisu`**；**五类清单（Ratified / In-progress / Multi-Vendor /
  Vendor / Archived）全查，`EXT_texture_avif` 零命中**。`draft-2.1` 分支同一份表里**同样只有前两个**
  ⇒ "2.1 会不会收编它"这条路也堵着。
- **生态侧唯一痕迹** = `glTF-Transform` 有 `EXTTextureAVIF` 类 ⇒ 有权具用这个名字，但**无注册 = 无互操作性**
  （文件里只能靠 `image.mimeType: image/avif`，而核心 glTF 只允许 jpeg / png）。
- **`aom` / `dav1d` / `libyuv` 并非扩展**：AV1 编解码器 + 色彩空间转换库，是 `libavif` 的**传递依赖**
  ⇒ 归属随 `libavif` 走，无独立决策空间。
- **官方校验器探针**（`2.0.0-dev.3.10`，`.tools/gltf_validator/`）：`EXT_texture_webp` **零消息**（完整支持）；
  `KHR_texture_basisu` / `EXT_texture_avif` 各报 **1 条 Info**（"not supported by the validator"），
  **Errors 保持 0** ⇒ 前者可进 `external` 门禁，后两者只能靠**自断言**。

### C. 代价参照（决定"要不要做、什么时候做"）

- `libwebp`：读侧 ≈ 半天（`planning/texture_webp.md` §5），源码包**已在本地缓存**。
- `KHR_texture_basisu`：**不需要 `basisu` 端口** —— 实测 `ktx.lib` 已含 UASTC / Basis 转码符号
  ⇒ 只加 **`ktx` 一个依赖**。
- **依赖账更正**：`io` 域现有外部依赖 **4 个**（`stb` / `rapidjson` / `draco` / `meshoptimizer`）
  ⇒ `libwebp` / `ktx` 将是**第 5 / 第 6 个**。⚠️ `planning/texture_webp.md` 里"第二次破例"的说法
  **写于 rapidjson 之前、已过期**，引用时按本条口径。
- AVIF 家族：`dav1d` 端口要 **meson + 整套 msys2 工具链**、`aom` 是大块头 —— 正是"传递依赖脏"的实证
  ⇒ 更坐实放桥。

### D. AVIF 侧的恢复条件（**未做，登记触发点**）

- **触发**：① 桥**重启**（见上一条「2026-10-12：数据桥已摘除」的前置）+ ② 出现**真实 AVIF 资产需求**。
  二者缺一不做（`AGENTS.md` §1.6「无消费者不补」）。
- **前置已清**：`libavif` / `aom` / `dav1d` / `libyuv` **四个源码包已落 `.vcpkg/downloads`**
  ⇒ 届时**离线可装**（2026-10-13 实测：无代理重跑 **5/5 `Using cached`**）。
- **纪律**：即使做也**不进** `external` 门禁（未注册扩展没有可校验的规范形态），只留自断言读入用例。

**⚠️ 2026-10-16 复核（联网重新核实，订正两处）**：

- **注册状态 = 比原记更弱**：`extensions/README.md` 五节**仍零命中**（原记确认）；此外
  `extensions/2.0/Vendor/`（GitHub Contents API，33 项逐个核）里**也没有** `EXT_texture_avif` ⇒ 它在
  Khronos 仓**连 Vendor 草案目录都不存在**。three.js 源码注释指向的
  `extensions/2.0/Vendor/EXT_texture_avif` 现已 **404**。
- **生态采用 = 比原记更广**（原记"生态侧唯一痕迹 = `glTF-Transform`"作废）：除 `glTF-Transform`
  （`EXTTextureAVIF`）外，**three.js r185**（`examples/jsm/loaders/GLTFLoader.js` 的
  `GLTFTextureAVIFExtension`，r185 约 `:1549`）与 **Babylon.js**（glTF loader 的 `EXT_texture_avif`
  开关）**都已实现** ⇒ 它是**事实通用名**（生态自发约定），但**无规范文本 = 无互操作性保证**
  （文件只能靠 `image.mimeType: image/avif` 承载，而核心 glTF 只允许 jpeg / png）。
- **结论不变**：归属 = **库本体**（2026-10-16 判据修订，见本文顶部条）；**排期不变**（无消费者不做）。

---

## 2026-10-13：`RenderSettings` 的命名与归属 —— **暂不改名、不继承 `io::IoOptions`**（待配置机制）

**缘起**：`V6.4`（MSAA）落地新增 `RenderSettings{sample_count}` 值类型（落 `state` 域；载体
`WindowTraits::render_settings`；真源 `RenderEngine::Impl::sample_count_`）。用户提出方向：

> 「`RenderSettings` 理论上来讲应该叫 `RenderOption`，应该从 `Options` 里面继承，放在 `WindowTraits` 或者
> 其他地方，最上层可接收传入，并可以在统一 `ApplicationOption` 这种全局的地方往外读；但现在还没有一个
> 整体的 OPT 规划，所以可以在 `WindowTraits` 里面放一个 struct 先顶着，完成后后期从用户操作和其他实现上
> 入手再规划。」

**结论**：**顶着 ✅ / 改名与继承点 ⏸**（理由见 B —— 代价不对称：现在定父类要立刻付 Object 体系的成本，
而改名/换父类在无外部用户时是一次性 ~10 行的机械改动，`AGENTS.md` §1.1）。

### A. 现在的形状 = 最终三层骨架（将来不必返工）

| 层 | 现在落点 | 将来对应 |
|---|---|---|
| 顶层可传入 | `Viewer` 持 `WindowTraits traits_` ⇒ `window_traits().render_settings.sample_count = 4` | `Application` 提供的默认块 + 每窗口覆盖 |
| 每引擎覆盖 | `initialize*` 形参（`const RenderSettings& = {}`） | `apply_options(*options)`（拉取） |
| **实际生效（单一真源）** | `RenderEngine::Impl::sample_count_` | 同上 |
| 回读生效值 | `RenderEngine::sample_count()` | `capture_options(*options)`（**输出端**） |

### B. 本次为什么不改名、不继承

1. **`io::IoOptions` 语义不同，且已有既成口径**：它是 io 域的 `Inherit<Object, IoOptions>`，成员全是
   `read/write` 分派相关（`paths` / `reader_writers` / `extension_hint` / 坐标系约定），且 **`D93`** 已钉死
   "`IoOptions` 是**运行时 IO 配置**、不进 glTF"。渲染设置继承它 ⇒ "IO 插件列表"与"渲染靶属性"共用基类。
2. **一继承就进 Object/ref_ptr 体系，而当前载体是值类型**：`IoOptions` 有 `clone/compare/read/write` 四个虚函数
   要实现，而 `WindowTraits` 是**按值拷贝的纯 struct**（`Viewer` 内嵌 `traits_`）⇒ 立刻要改成
   `ref_ptr<RenderOption>` 或借用指针 = **现在付成本、将来才受益**。
3. **VSG 原版就是两条线**：`vsg::WindowTraits : public Inherit<Object, WindowTraits>` 直接带
   `VkSampleCountFlags samples`（`include/vsg/app/WindowTraits.h:96`），与 `vsg::Options`（io）**无继承关系**
   ⇒ 我们的落点（采样数放 `WindowTraits`）与 VSG 一致，差的只是"值类型 vs Object"。
4. **`RenderOption` 这个名很可能不是最终名**：本文件「2026-10-08 复访：配置 / Options 机制」的草稿里，
   配置块命名是 **`TrackballOptions` / `IoOptions` / `WindowOptions`**（**复数**）⇒ 按那套口径本块应叫
   **`RenderOptions`**。现在改成 `RenderOption`（单数）很可能**再改一次**。

### C. 接到「2026-10-08 复访」时要一并定的点

- **机制名（那条 ①）直接决定本块名**：机制保留 `Options` ⇒ 本块 = `RenderOptions`；机制改叫 `Settings`
  ⇒ 本块天然是 **`RenderSettings`（= 现状名）**。⇒ **名字等 ① 拍板**，这正是"先不改名"的实质理由。
- **本块届时需补**：稳定名（`k_options_name`，同时是 JSON 段名）+ 接入 `set/find/derive` 三件套。
- **⚠️ 本条的显式决策点 —— `WindowTraits` 内嵌 vs 引用**：若机制的对象侧入口是 `apply_options(*options)`，
  则 `WindowTraits::render_settings` 应改为**持有优先级链上那一层的引用/`ref_ptr`**，而不是内嵌副本。
  现在的内嵌值只是"单块 + 单层"的最简形态（不堵死）。
- **纪律沿用**：字段 = 有消费者才进（`sample_count` 的消费者 = `RenderEngine` ✓），不留假承诺字段。

### D. 落地这一版时的口径（已于 `C72` 按此回写）

- 域归属 = **`state`（零依赖纯数据）而非 `app`**：该类型要出现在 `backend` 的公共签名
  （`RenderEngine::initialize*` 形参）里，而 app 域**依赖** backend（`window_traits.h` include
  `render_engine.h`）⇒ 落 `app` 会方向倒置。`planning/msaa.md` §5 `1` 原写"值类型落 `app` 域"
  （`decisions.md` **`D103` ③ 未涉域**，无需改）⇒ 已就地标注 + 记入 `planning/msaa.md` **§12**。
- **PSO 变体键不加 `sample_count` 维度**（`msaa.md` §5.3 曾预计"变体数 ×2"）：`ScenePipeline` /
  `ModernPipeline` 是**每引擎一个实例**（`create_render_path` ← `RecordTraversal` ← `RenderEngine`），一个
  引擎的采样数是常量 ⇒ 缓存键无需该维度。代价只是"开了 MSAA 时那套 PSO 按 4× 建"，**不是**键维度翻倍。

**状态**：⬜ 未排期，随「2026-10-08 复访：配置 / Options 机制」一起进 v6。
**触发条件** = 该机制开工（或用户明确要"改名/换继承点"）；在那之前：**不改名、不换继承点**。

## 2026-10-13：环境贴图**资产 / 容器**（KTX1 cube · 等距柱状 HDR）—— 登记待办（**未排期**）

**缘起**：用户在看 DiligentSamples 的 `GLTFViewer.exe`
（`F:\...\DiligentEngine\INSTALL\bin\DiligentSamples\Samples\GLTFViewer\Release\`）时问：它自带的天空盒是哪个、
ASG 现在能不能也加上看。用户当日裁定 =「**标记一下，后续支持**」⇒ 本条只登记，不做。

**事实（已核，非记忆）**：

- 那个天空盒 = `Release/textures/papermill.ktx`（加载点 `GLTFViewer.cpp:728`
  `LoadEnvironmentMap("textures/papermill.ktx")`；默认背景模式 `BackgroundMode::PrefilteredEnvMap`，
  `GLTFViewer.hpp:93`，UI 可切 `None / Environment Map / Irradiance / PrefilteredEnvMap`）。
  ⚠️ 另有一个**不是天空盒**的"白天空"：选中 `White Furnace Test` 时切到程序生成的纯白 cube
  （`CreateWhiteFurnaceEnvMap`，`GLTFViewer.cpp:357/730`）并关掉默认光强 —— 那是环境测试用。
- 文件头实测（读 KTX 头，非推测）：**KTX1 / little-endian / `glType 0x140B`(HALF_FLOAT) /
  `glFormat` RGBA / `glInternalFormat 0x881A`(RGBA16F) / 512×512 / `numFaces = 6` = 立方体图 /
  10 级 mip / 无 key-value**，16 777 304 B。

**ASG 侧现状 —— 缺口在四处，不是一处**：

1. **输入形态**：`backend/ibl_cache` 只吃**等距柱状 2:1 的 float HDR**（`create_environment_from_image`），
   且 `sky_ps.hlsl` 的 UV 公式**必须与 DiligentFX 烘焙方逐字一致** ⇒ **cube 输入不能直接喂**，须先重投影到 equirect。
2. **读侧容器**：io 域只有 `asg::read_hdr`（Radiance `.hdr`）；KTX 支持仅限 glTF **内嵌 KTX v2 2D**
   （`src/io/image_codec.h`）；**无 KTX1 / DDS / cubemap 文件读取**；DG 的 `CreateTextureFromFile`
   在本库**从未被使用**（全库 0 命中）。
3. **写侧**：只有 `write_png`（RGBA8）—— **没有 HDR 写侧** ⇒ 即便读进来也落不了盘（环境资产链目前是**单向**的）。
4. **资产**：全仓**没有任何 `.hdr` / `.ktx` / `.dds`**；示例默认靠 `IblCache::Sky` 的**程序生成渐变天空**兜底
   （`ibl_cache.h:71-78`，天顶蓝 / 地平线白 / 地面暗）。

**三条路（按代价升序）**：

- **A（零成本，非 ASG）**：直接跑 `GLTFViewer.exe`（须在该 Release 目录下跑，`models/` `textures/` 是相对路径）
  —— 今天就能看到 papermill 本体。
- **B（零代码改动，推荐先做）**：**离线**把 `papermill.ktx` 转成等距柱状 `.hdr`（读 KTX1 六面取 mip 0 → 重投影 → 写 `.hdr`，
  几十行脚本），再 `model_viewer --env <xx.hdr>` —— ASG 立刻有天空盒 + IBL，且顺带补上"全仓无 HDR 资产"这个缺口。
- **C（库内原生支持 KTX1 cube 环境图）**：io 解析六面 + **cube→equirect 重投影**（FX 只收 equirect，重投影躲不掉）
  + 大概率要补 **HDR 写侧**（否则能力仍是单向的）。

**状态**：⬜ **未排期**（2026-10-13 用户裁定「标记一下，后续支持」）。
**触发条件**：① 需要把**真实拍摄 / 第三方 cubemap 环境图**（`papermill.ktx` 这类）当一等资产；或
② 要给 ASG 补 HDR 环境资产（此时 **B 先做一次**即可，C 仍可延后）。
**落点**：桥已整体出局（`C64`）⇒ 只有**库本体**一个落点（与 `libwebp` / `libktx` 同侧；`D102` 的桥判据不适用 —— 它管的是 glTF 扩展）。
**做 C 时的硬前置**：⚠️ cube→equirect 的重投影约定**必须与 `sky_ps.hlsl`（= FX 的
`TransformDirectionToSphereMapUV`）对齐** —— `+Y → v = 0`、`SphereMapRow0IsNegativeY = false`；
不一致 ⇒ 天空盒与物体反射**系统性错位**（且**看不出是谁错**）。

## 2026-10-14：外部尽调文档（workbuddy）评估 —— **暂记**，触发 = **v6 整体收官后**再议

**缘起**：用户提供 2026-10-13 与另一 AI（workbuddy）的「尽调评估 + 宣传 / 开源 / 工程优化」对话整理。用户裁定
「**不着急，可以暂记一下，等 V6 整体完成后再说**」⇒ 本条只登记；**本次未改任何仓库文件、未出对外材料**。
原件已存 `.ai_scratch/workbuddy_due_diligence_2026-10-13.md`（`gitignore` 内，防会话临时目录被清）。

**A. 已逐条核实、可信可引用**

- 改名 **2026-09-24**（C2 commit `446a329`；09-25 = C2.5 `pls_*` → `asg_*` 收尾）—— ✅ 文档正确。
- 提交 **165** / 首提交 **2026-08-30** / 近 30 天 **87**；**无 tag**（`project(... VERSION 0.1.0)` 写死）；
  项目内**无** `.clang-tidy` / `.clangd` / `.github` / `.codebuddy`；`docs/**/*.md` = **58**；
  项目代码 **TODO / FIXME / HACK = 0**（全扫命中 239 处**全在第三方** catch2 / stb / assimp / rapidjson）；
  决策账最新 = **`D103`**；文档引用的 `D21`/`D22`/`D33`/`D52`/`D68`/`D78`/`D82`/`D84`/`D88`/`D90`/`D98`/`D99` **含义逐条对得上**。

**B. 数字对不上 —— 勿对外引用**

口径 = `asg_scene_graph/{include,src}/**` 的 `.h/.cpp` **物理行**（含空行注释），排除 `vcpkg_installed` / `build`。

| 文档 | 实测 | 备注 |
|---|---|---|
| 门禁 非 GPU 20 + GPU 46 = **66** | **非 GPU 21 + `gpu` 67 = 88** | 权威源 `docs/verification/README.md:53` / `:108`（2026-10-14 复测：`V6.3` `M1` 增 `gpu_upload_stress_*` 5 条后）；❌ 两个数都错，且已进其「防弹衣」叙事 |
| 库本体 36,369 行 / 68 文件 | **28,336 行 / 186 文件** | ❌ 内部自相矛盾：`68` 恰 = `src` 下 `.cpp` 数；36k ≈ 含 `tests` + `shaders` + CMake 的全仓量 |
| 单测 6,958 行 / 36 文件 | 36 文件 ✅ / **5,690 行** | ❌ 行数 |
| 验证仓 19,295 行 | **9,670 行 / 32 文件** | ❌ 恰 ≈2 倍 ⇒ 疑似重复计数 |
| 模块分布 backend 6,201 / io 7,665 / core 2,672 / app 1,356 / state 1,000 / nodes 576 / maths 425 | `src`：backend 7,678 / io 6,484 / core 2,096 / app 1,094 / state 890 / nodes 468 / maths 334（缺 `ui` 94）；`src`+`include`：backend 7,812 / io 8,552 / core 5,436 / app 1,504 / state 1,274 / nodes 697 / maths 2,431 | ❌ 对不上**任一**单一口径 |
| `gltf_read.cpp` 2,684 行 | **2,356 行** | ❌ |

**C. 与既定决策 / 路线图冲突（三处 —— 待议的实质）**

1. **§十二 P0「CI 最小版」推翻 `D99`**（CI 暂缓，触发 = Diligent 进 vcpkg），且**技术上不成立**：非 GPU 组也要**编译库本体**，
   而库本体链接 DG（`DILIGENT_INSTALL_DIR` 必填）⇒ 上 Actions 仍要解决 DG install 产物 —— 正是 `D99` 说的"90% 成本在这里"。
2. **§十 把「动画族」当 10 月主线** —— 但 `roadmap_v6.md` **搜不到任何** 动画 / 蒙皮 / morph；`capability_plan.md` 把它列在
   **「外部建议 / 待触发」**（`:196`「动画 / 蒙皮 / 动画混合 | 外部建议 | 是否有真实需求」、`:179`「动态场景分级（…蒙皮实例…）| 待触发」）。
   ⇒ 接受该排期 = **把动画族插进 v6 且优先级高于已排项**，属**改方向**，不是"纠正排期"。
3. **§三「待拍板 `U1`~`U5`」已部分拍板**（2026-10-13：`U1`/`U2`/`U4`/`U5` 定向、`U3` 未定 ⇒ `planning/mt_upload.md` §6 / §9~§13）；
   另 §三「WebP / KTX2 … **读**」实为 **读 + 写**（`C66`/`C67`），只有 draco / meshopt 是只读。

**D. 一处论证依据被仓库证据推翻**

「MSAA 实际走了 **5 天** + ~10 个 C 条目」：条目数基本对（`C68`~`C78` = **11** 条），但**"5 天"不成立** ——
这 11 条的 CHANGELOG 日期**全部是 2026-10-13**，对应 5 个 commit（`00e1b3d` → `12ae91d`）也全在 10-13；
v6 批次 2/3（`C54`~`C67`）落在 10-12~10-13。⇒「动画 ≈ 2~3 个 MSAA」的换算**不能再用**；
支撑"动画族大"应改用**结构性依据**（7 模块接触面 / GL 把世界矩阵烘焙进顶点与蒙皮冲突 / T1 冻结面 / 四端对拍口径）—— 该文档 §五 / §十 已写对。

**E. 若将来要采纳（均未排期，本次不拍板）**

- §十一 改进点（外部反馈环 / 商业侧探针 / 文档对外皮 / 英语输入面）—— 性质 = **运营与个人节奏**，与库能力正交。
- §十三 CLion + CodeBuddy 优化（`.clang-tidy` 对齐 `D21~D33` / `AGENTS.md` 拆「常驻核心 + 按需指针」/ 门禁进 AI 闭环）——
  属**工程基建**，可独立于 v6 排期。
- 若采纳「动画族」⇒ 按纪律**先出评估页**（接触面 / GL 烘焙冲突 / 是否按 `D78` 先行拒绝 GL / 与 `V6.5` 实例化的顺序），拍板后再改 `roadmap_v6.md`。

**状态**：⬜ **暂记**（2026-10-14 用户裁定「等 V6 整体完成后再说」）。
**触发条件** = **v6 里程碑整体收官**（届时连同「对外材料数字口径」一并复核；建议先落一份可复现的度量脚本 + 口径说明）。
**本次未做**：未改仓库代码 / 文档以外的任何东西、未出对外材料、未写 `CHANGELOG`（属登记而非里程碑步骤）。

---

## 2026-10-14：`V6.3` `M1` 收口后的两处"已知口径差 / 待拍板"（备忘）

**背景**：`C82` 收口 `M1` —— 删掉 `B` 载体（`model_viewer --stream`）、"具体场景"改由 `A` 的 `--model` 承担、`model_viewer` 近远平面改为按缩放范围预留。收口时留下两个**明确不解决**的点，记在这里免得将来重新发现。

### A. `A` 的注入几何规模不可调 ⇒ 与 `upload_probe` 的上行探针口径仍不对齐（⬜ 未排期）
- 现状：`upload_stress` 的注入资产 = **24 顶点正方体** + 可调边长贴图（`--asset-tex N`，默认 64，对齐探针用 256）；而 `upload_probe` 的上行探针用的是 **128KB 顶点缓冲 + 256² RGBA8 全 mip 链**（`docs/verification/upload_probe.md`）。
- 影响：`--asset-tex 256` 只把**纹理侧**对齐了，**几何侧**仍差一个量级 ⇒ 两边数字**不可逐项对照**（探针那句"CPU 准备占 40~91%"不能直接搬到 `A` 的时间线上）；`A` 的价值在于**自身前后对比**（`M3` 落地前 vs 后）。
- 若将来要逐项对齐：给 `A` 加 `--asset-verts N` 或"注入 N×N 网格"（几何构造放在验证工具内，**不动库**）。
- **状态**：⬜ 未排期。**触发** = 需要把 `A` 的实测数字与探针的 40~91% 并列引用时。

### B. `Trackball` 缩放下限仍待拍板（= `roadmap_v6.md` §B.3 `V6.12` ③）
- `C82` 只修了**示例侧**（`model_viewer` 的 near/far 按缩放范围预留，实测拉远阈值 ~5 格 → ~65 格）；**库侧 `Trackball::zoom` 依旧无下限**（`eye` 可越过 `center` ⇒ 视线反转、看着"翻过来"；`dist→0` 时平移突然失效）。
- 无下限是 **VSG 同款行为**（`vsg/app/Trackball.h` 完全不碰 near/far，`zoom` 亦无钳制）⇒ 加护栏 = **asg 扩展、偏离字面一致性**，故必须由用户拍板。
- 候选：`dist = max(dist, radius*0.05f)` 一行即可；代价 = 与 VSG 不再逐字一致。
- **状态**：⬜ **待拍板**（`V6.12` ③，2026-09 起挂账）。**触发** = `V6.12` 动手时一并拍。

---

## 2026-10-14：D3D12 GPU 可见 sampler 描述符堆会被"新材质组合"吃光（登记待办 · 属 `U3`）

**现象**：`upload_stress -m d3d12 --stream N`（每帧注入 N 个**全新**材质/贴图组合）在 **N ≥ 4** 时必崩：
`ERROR: [dg] Debug assertion failed in Diligent::ShaderResourceCacheD3D12::Initialize(), ... Failed to allocate 8 GPU-visible Sampler descriptor(s). Consider increasing GPUDescriptorHeapSize[1] in EngineD3D12CreateInfo.`

**定性（已做对照）**：与贴图尺寸 / mip 链 / `M3a` 改动**无关** —— `--asset-tex 8` 同样复现、`--prep-workers 1`（串行档）同样复现、SRB/sampler 创建路径本页未改。根因 = **per-material SRB 只增不减**（`material_srb` 的缓存键随材质组合增长）把有限的 GPU 可见 sampler 堆耗尽。现有门禁只覆盖到 `--stream 2`（`gpu_upload_stress_release_*`）⇒ 未暴露。

**为什么归 `U3`（预算 / 回收，仍未拍板）**：这是"缓存只增不减"在 d3d12 上的**硬失败**形态，不只是内存数字 ⇒ 抬 `GPUDescriptorHeapSize[1]` 只抬高上限、**不解决根因**；真解法是 `U3` 的帧末淘汰队列。

**影响**：`V6.3` `M3a` 的收益判据在 d3d12 上**无法注册**（能触发并行的批量正好撞堆）；反过来，`M4`（预算 / 回收）在 d3d12 上拿到了**可复现的验收靶**。

**同日另记（环境性偶发）**：整组连跑偶发单条红 —— `gpu_upload_d3d12`（75/76）；`gpu_rg_grid_t0` 见本页 2026-10-08 既有条目。**单独重跑均通过** ⇒ 与单条判据无关，是"整组连续占用 GPU"下的偶发，建议观察是否与机器负载相关。

