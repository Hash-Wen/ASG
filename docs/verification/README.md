# 验证证据登记 / Verification

> 本目录登记**验证证据**（性能基线、回归 / 对拍基准）的存放位置与结论；**体积较大的数据表直接存在本目录**，供长期查阅。
> 归属类别：⑥ 验证（见 `docs/README.md` 文档地图）。

---

## 1. 原则

- **需长期引用的数据写进本目录**（或路线图验收列）：`CHANGELOG.md` 只留一行结论 + 指向本目录的链接
  （2026-09-12 起按 `AGENTS.md` §9 D84「CHANGELOG 每步 ≤30 行」执行）；
- `.ai_scratch/` 是**临时产物目录**（不入库、随时可清）：**文档不得引用它作为唯一证据**；
- 数据一旦失效（如架构变更导致基线不可比），在本表标注「作废」并说明原因，不删除痕迹。

---

## 2. 数据文件（正文表格所在）

| 文件 | 内容 |
|---|---|
| `backends_diff.md` | v4 F 系列四端对拍 / 验收数据表（F.1 / F.2a / F.2b / F.3 / F.4a / F.4b-1~4），含容差档（MD6）校准依据、T2 分轨表与 T1 契约细节 |
| `perf_slot_channel.md` | 并行录制性能（里程碑 E、E3-v 复测）与槽位通道吞吐（F.3），含容量上限与"逐 draw 重绑"代价 |
| `uniform_cost.md` | 自定义 uniform 成本实测（R4 验证实例）+ A/B 判据边界 + 对抗审查处置 |
| `dg_resource_arrays.md` | DG 资源数组 / descriptor indexing 支持度实测（L0~L3 × 四端 + 5 条能力断言） |
| `diligentfx_ibl.md` | DiligentFX IBL 预计算四端**实跑**实测（BRDF LUT / 两个 cube 的像素级断言） |
| `ddx_convention.md` | `ddx / ddy` 四端**导数约定**实测：GL 的 `ddy` 整体取反（D3D/VK 为 y 向下）+ MSAA 4× 一致性 + 对步 2 TBN 的处置与复核触发条件 |
| `msaa.md` | **MSAA 语义（四端实测）**：`P1` sRGB 靶 resolve 空间（四端线性）/ `P2` 多采样深度靶 / `P3` **窗口路径**（默认 FBO）+ 两条实现硬约束 / `P4` 读回口径（非边缘逐位相同）/ **`P4-window` 窗口路径读回口径**（§4.2）+ 生产路径 §5.1 |
| `upload_probe.md` | **资源上行线程安全 / 成本（四端实测，v6 `V6.3` 的 `P0` 硬前置）**：`CreateBuffer`/`CreateTexture` **并发创建**可行性（D3D11/D3D12/VK 可行 + 真读回内容校验；**GL 结构性不可行** ⇒ 只走路线 A）+ 路线 A/B 加速比 + deferred context 搬运可行性 + 探针两个踩坑 |
| `instancing.md` | **实例化（`EXT_mesh_gpu_instancing`）四端能力面（v6 `V6.5` 的 `I0` 硬前置）**：⭐ **同 PSO 连续两次实例化 draw、各换实例缓冲在四端都按 draw 生效 —— 含 GL**（⇒ `gl_backend.md` §8.3 的"不重放"限制**不含顶点缓冲** ⇒ GL 旁路粒度不必退化为"每 draw 一 PSO"）+ 逐实例元素像素级正确（**两个**逐实例槽）+ 带逐实例元素的 PSO 可用于非实例化 draw + 逐实例元素属 **PSO 维度**（非乘性膨胀）+ 归一化整型实例属性可用 + 规范原文（合成次序 `NodeWorld × Instance`、`extensionsRequired` 的 should 条款）与三方实现对照 |

---

## 3. 已登记证据

| 数据 | 来源 | 存放位置 | 状态 |
|---|---|---|---|
| 渲染提交基线（single-thread，四后端 ms/帧） | E.0（2026-09-07） | `docs/planning/archive/roadmap_v3.md` §2.3；`perf_slot_channel.md` | 现行（架构变更后需重测） |
| 并行录制加速比（mt_stress 1500 ≈1.7× / 10000 ≈1.9×） | E.1（2026-09-08） | `perf_slot_channel.md` | 现行 |
| 并行录制复测（1500，≈1.73×） | E3-v（2026-09-09） | `perf_slot_channel.md` | 现行 |
| 单元测试全绿（`asg_all` / `asg_core` / `asg_io` / `asg_nodes` / `asg_app`） | 持续 | `tests/README.md`；`CHANGELOG.md` 各里程碑 | 现行 |
| 四端一致性回归（`model_viewer -q`） | 各里程碑 | `CHANGELOG.md` 各里程碑验收 | 现行 |
| 自动对拍（`scene_diff` 三场景 × 四端，逐通道 max ≤1/255） | v4 F.1（2026-09-11） | `backends_diff.md` §F.1 | 现行 |
| F.2a / F.2b / F.4a 各阶段对拍数据、跨实现档（≤2%）校准依据 | v4 F.2a~F.4a | `backends_diff.md` | 现行 |
| 单文件双入口切分**逐位无损**（12/12 端 PNG 与改造前 MD5 一致） | v4 F.4b-1（2026-09-11） | `backends_diff.md` §F.4b-1 | 现行 |
| 自定义 PS 三端一致（`--scene custom` 现代三端 max=0）+ GL 显式拒绝（GL↔VK 7.4567%，属两种不同着色，预期） | v4 F.4b-2（2026-09-11） | `backends_diff.md` §F.4b-2（含 T2a 用户契约） | 现行 |
| 槽位通道容量（16384 draw/路径）与跨块正确性（`--scene grid --grid 40` = 1600 draw 跨 7 块，现代三端 max=0，t=0/4 一致） | v4 F.3（2026-09-11） | `backends_diff.md` §F.3；容量与重绑代价见 `perf_slot_channel.md`；约束 `troubleshooting/gl_backend.md` §8.9 | 现行 |
| per-draw 参数吞吐（1280×720，CPU 提交 ms/帧；256/1600 draw × t=0/4 × VK/D3D12） | v4 F.3（2026-09-11） | `perf_slot_channel.md`（`scene_diff --repeat` + `ASG_BENCH=1` 可复现） | 现行 |
| T2b 外源完整 VS+PS：现代三端一致（`--scene customvs` max=0，t=0/4）+ **A/B 证明用户 VS 生效**（仅改 VS 形变 → 图像哈希变；复原后逐位回到基线）+ 轨道日志 | v4 F.4b-3（2026-09-11） | `backends_diff.md` §F.4b-3；契约规范 `reference/shader_contract.md` §7/§11.2 | 现行 |
| GL 端对 T2（a/b）自定义 shader 显式拒绝并回退内置（GL 跑 `customvs`：GL↔VK 8.3917%，预期） | v4 F.4b-3（2026-09-11） | `backends_diff.md` §F.4b-2/§F.4b-3；契约文档 §8 | 现行 |
| **T1 契约轨四端通用**：`--scene t1` 四端 PASS（现代三端同源档 max=0；GL↔VK 跨实现档 max=1 / 0.0000%） | v4 F.4b-4（2026-09-11） | `backends_diff.md` §F.4b-4；设计/审查 `planning/t1_contract_abi.md` | 现行 |
| **T1 复刻内置 = 逐位一致**——ABI 路径零偏差的判定锚点（阶段③ `[replica] builtin vs t1: max=0` × 4 端；跨运行 MD5 亦逐位相同） | v4 F.4b-4（2026-09-11） | 同上。**复现（自证，一条命令）**：`scene_diff --scene t1`（四端）→ 看 `[replica]` 行 | 现行 |
| T1 契约校验负例：拼错 ABI 符号（`pls_sample_bass`）/ 用户源声明契约资源名（`g_base_tex`）均被加载期精确拒绝 | v4 F.4b-4（2026-09-11） | 同上；可用 `scene_diff --scene custom --shader <file>` 复现 | 现行 |
| **用户 shader 落地判据**：`UserShaderState` 三态（not-requested / active / rejected）+ `scene_diff --expect active\|rejected`——把"真生效"与"被拒回退内置"变为**机器可判定**；堵掉"`--shader` 被静默拒绝仍报 PASS（exit 0）"的假绿通道 | v4 F.4 收尾（2026-09-11） | `CHANGELOG.md` v4 F.4 收尾节。**一条命令复现**：`scene_diff --scene t1`（四端 4× `state=active -> OK`）；负例：`--scene custom --shader user/_bad_typo.hlsl --backends vk --expect rejected` → exit 0；**反证**：去掉 `--expect rejected` → exit 1 | 现行 |
| **CTest `gpu` 集成组**：T1/T2 正例 + 2 条契约负例（`--expect rejected`）+ GL 拒 T2（`WILL_FAIL`）+ 4 场景 × `--threads 0/4` 回归；fixture 入库 `asg_verification/scene_diff/fixtures/`。**条数演进**：v4 F.4 收尾时 **15 条**（全量 18/18）→ V5.6 后 **31 条**（增 `gpu_ibl_*` / `gpu_dgarrays_*` / `gpu_uv_tiled` / `gpu_lights_ab`）→ v6 批次 3 步 1 增 `gpu_ao_*` → 步 2 前置增 `gpu_ddx_*`（6 条）⇒ v6 `V6.4` MSAA 增 `gpu_msaa_*` **8 条**（4 离屏 + 4 窗口）+ `gpu_msaa_diff_*` / `gpu_msaa_resolve*` **4 条** ⇒ v6 `V6.3` P0 前置探针增 `gpu_upload_*` **5 条**（四端 + 1 条 `WILL_FAIL` 元断言，2026-10-13）⇒ v6 `V6.3` `M1` 增 `gpu_upload_stress_*` **5 条**（四端 `--stream 0` 零扰动口径 + 1 条 `WILL_FAIL` 元断言，2026-10-14）⇒ v6 `V6.3` `M2` 增 `gpu_upload_stress_release_*` **5 条**（四端 `--release` 上游释放保活判据 + 1 条 `WILL_FAIL` 元断言，2026-10-14）⇒ v6 `V6.3` `M3a` 增 `gpu_upload_stress_prep_*` **4 条**（**收益判据**：同一台机器上跑串行 / 自动并行两档，比 `upload_ms` 的 p50（现代三端）或 peak（GL，`TextureBank` 只在 dirty 时重建）+ 1 条 `WILL_FAIL` 元断言，2026-10-14；⚠️ d3d12 因 sampler 描述符堆**不注册**）⇒ v6 `V6.3` `M3b` 增 `gpu_upload_stress_budget_*` **5 条**（**跨帧摊开 / 分帧额度**：d3d11 / d3d12 / vk 三条**构造性**判据（`budget=ok` + `deferred-at-least=100`，实测**四端逐位一致** `deferred_total=2415` / `skipped_total=1610`）+ GL 一条**反向**判据（`budget=ignored` —— GL 端**显式忽略**额度）+ 1 条 `WILL_FAIL` 元断言）+ `gpu_upload_stress_budget_bench_*` **3 条**（**收益判据**：同一台机器上跑不限 / 限额两档各一次，比 `upload_ms` 的 **p50**（实测 d3d11 4.25x / vk 6.13x，阈值 2.0）；⚠️ **peak 抖动达 4 倍 ⇒ 只记录不判** + 1 条 `WILL_FAIL` 元断言；d3d12 因 sampler 描述符堆**不注册**，2026-10-14）⇒ v6 `V6.6` 增 `gpu_backface_*` **2 条**（**剔除判别**：`gpu_backface_diff` = 开放面片 A/B 四端 × 三视角差区 0.69~0.74%；`gpu_backface_identity` = **元断言**（`WILL_FAIL`）：A/B 塌缩成"两侧都双面" ⇒ 实测 `max=0` ⇒ `differ` 必判失败。⚠️ 此前**没有任何用例**能证明"剔除确实生效"：封闭体上剔除前后逐位相同、四端同时静默失效也全绿，2026-10-14）⇒ **现 86 条**（⚠️ 2026-10-12 `C64`：`gpu_uv_tiled` 已随桥摘除**注销**）；非 GPU 组 **21** 条（全量 **97**） | v4 F.4 收尾（2026-09-11），条数更新 **2026-10-14** | `CHANGELOG.md` v4 F.4 收尾节（15 条时清单）。**一条命令**：`ctest -C Debug -L gpu`（**62 条实测 276.9 s**，2026-10-13 视角环 6→3 后 + **`gpu_upload_stress_*` 5 条 ≈5.0 s**（2026-10-14）+ **`gpu_upload_stress_release_*` 5 条 ≈2 s**（2026-10-14）⇒ **72 条实测 284.7 s**，2026-10-14 本机；⚠️ 同日本机负载偏高时两次整跑 341.7 / 366.6 s，**不宜作新基准**；此前 45 条 / 6 方位 = 378 s）；**成本长尾仍是 `scene_diff` 四端 × 视角类**用例 —— 单条 **10~13 s**（6 方位时 15~19 s），其中 **固定开销 5~7 s（建引擎 / 载资产 / IBL 烘焙，与视角数无关）+ 每方位 ≈2.3 s** ⇒ 继续砍视角**边际收益已很小**；`gpu_msaa_*` 12 条合计 <15 s；用例定义见 `asg_verification/CMakeLists.txt` | 现行 |
| **T1-P4 扩展成本试算 + 收敛结论**（额外纹理**不做**／ABI core **冻结**／扩展走 T2 自声明轨；仅落地自定义 uniform 作**验证实例**） | v4 F.4 收尾（2026-09-11） | `decisions.md` **D82**；`planning/t1_contract_abi.md` §6/§8；结论摘要见 `uniform_cost.md` | 现行 |
| **自定义 uniform 验证实例（R4 实测）**：19 个文件 / GL stride 64→80（**+25% 顶点带宽**）/ 现代端槽 176→192B；**默认恒等零扰动**（`gpu` 17/17、全量 20/20）；A/B 双向断言 | v4 F.4 收尾（2026-09-11） | `uniform_cost.md`；用例 `gpu_t1_params_set` / `gpu_t1_params_identity`（`asg_verification/CMakeLists.txt`）；契约 `reference/shader_contract.md` §13 | 现行 |
| **DG 资源数组支持度**（L0~L3 × 四端；bindless 路线不成立） | 2026-09-11 调研 | `dg_resource_arrays.md`；能力断言 `ctest -R dgarrays`（5 条，全量 25/25） | 现行 |
| **消费方接入三关**（模板 `cmake/consumer_template/`，**不接 vcpkg、仅 install 产物**）：configure ✅ / build ✅ / run ✅（`linked OK` + `root children = 1`），运行目录含 `asgd.dll` + `glfw3.dll` + `shaders/`（13 文件） | v5 V5.0（2026-09-14） | 本表；`CHANGELOG.md`「v5 V5.0」节。**复现**：`cmake --install .build --config Debug` → 套用模板 → `-DCMAKE_PREFIX_PATH=<prefix>` 配置并构建 | 现行 |
| **反证：缺 `asgd.dll` 的运行行为**（删掉后 → **静默无输出**，退出码 **`-1073741515` = 0xC0000135 `STATUS_DLL_NOT_FOUND`**，**无可读报错**） | v5 V5.0（2026-09-14） | 本表。**意义**：证明「DLL 整目录拷贝 `asg_RUNTIME_DIR`」不是装饰（`$<TARGET_RUNTIME_DLLS:>` 不递归故不足） | 现行 |
| **MR 贴图四端落地（D86）**：① `--scene t1` 四端 `[replica] builtin vs t1: max=0`（走白层兜底路径）；② **`--scene t1mr`**（ToyCar 真 MR 贴图 × T1 材质）四端 `[replica] max=0` / GL `max=1 · 0.0000%`（exact 档）→ **ABI 真贴图路径纳入门禁**；③ **MR 生效证据** ToyCar mean rgb `(84.78,101.36,138.62)` → **`(84.86,101.38,138.64)`**；④ **零扰动证据** 无 MR 贴图场景 mean rgb 逐位不变（factor × 1.0f 浮点精确）；⑤ 全量 **27/27** | v5 G2 收尾（2026-09-14） | 本表；`CHANGELOG.md`「v5 G2」节。**复现**：`scene_diff --scene toycar --backends vk,gl`（看 `mean rgb`）；`scene_diff --scene t1` / `--scene t1mr`（看 `[replica]` 行）；`ctest -L gpu -R t1mr` | 现行 |
| **多光源四端落地（D87）**：① **单灯画面逐位不变**（`--scene t1` / `t1mr` 四端 `[replica] max=0`）→ 多灯重构未扰动既有渲染；② **`--scene lights`**（同 `materials` 几何 + 2 平行/3 点/2 聚光）四端 mean rgb **同值** `(95.31,109.32,144.98)`、现代三端 `max=0`、`vk vs gl max=1 · 0.0000%` → **`LightArray` cbuffer 布局四端同构**；③ **A/B**：同几何无额外灯 `(90.48,106.32,142.00)` → 有灯 `(95.31,109.32,144.98)` = 多灯确实进画面 | v5 G2 收尾（2026-09-14） | 本表；`CHANGELOG.md`「v5 G2 多光源」节；布局真源 `src/backend/light_array.h`。**复现**：`scene_diff --scene lights`（四端）与 `--scene materials --backends vk`（A/B） | 现行 |
| **DiligentFX IBL 四端实跑（D89 地基）**：cube RT 创建（`P2`）+ FX 预计算实跑（`P3`）+ BRDF LUT 物理区间（`P1`）+ 白环境**各向同性**断言（`P4`/`P5`）—— **四端 6/6 全绿**，且 BRDF LUT（`0.8330/0.0217`）与两个 cube（`1.0000`）**四端数值逐位一致** ⇒ D89 那两条"未核"（cube RT 支持度 / GL 能否跑 FX 预计算）已变成测定事实 | v5 G2 收尾（2026-09-14） | **`verification/diligentfx_ibl.md`**（完整表 + 方法 + 判读）。**复现**：`ibl_probe -m vk\|d3d12\|d3d11\|gl`；`ctest -L gpu -R gpu_ibl` | 现行 |
| **IBL 环境光照落地（v5 G3）**：`pls_pbr` 的环境项由常量近似 `g_ambient × albedo` 换成 **split-sum IBL**（FX 烘焙三张图 / **自研 shader 采样**）。证据：① 四端 `t1/t1mr` 复刻 **`max=0`**（`pls_ibl.hlsli` 单点实现 ⇒ 内置与 T1 逐位一致）；② 四端烘焙成功（VK 436ms / D3D12 185ms / D3D11 191ms / **GL 234ms**，首帧一次性）；③ **A/B 对拍证明确实进画面**（改前 vs 改后同场景 PNG `max=115 / mean=3.65`，排除"静默 no-op"）；④ 顺带证明 GL 端 `TextureCube` + **mip 链** + `SampleLevel` 可用（`backlog.md`「GL 端贴图无 mip 链」的可行性不确定性消除） | v5 G3（2026-09-14） | `CHANGELOG.md` v5 G3 + `decisions.md` **D89**（含"已落地"行）+ 契约 `reference/shader_contract.md` §2.1/§6.2 | 现行 |
| **灯改场景图节点（D88）**：① **既有画面逐位不变**（`--scene t1` / `t1mr` 四端 `[replica] max=0`）；② **新增 `gpu_lights_ab`** 断言"**灯随变换生效**"（灯挂 `MatrixTransform` vs 灯挂 View 必须**不同**；相同即世界矩阵被丢）；③ 量化 `--scene lights` mean rgb `(95.31,109.32,144.98)` → `(94.47,109.13,145.17)`；④ 全量 **29/29** | v5 G2 收尾（2026-09-14） | 本表；`CHANGELOG.md`「灯改为场景图节点」节。**复现**：`scene_diff --scene lights`（四端一致）与 `scene_diff --scene lights --expect-replica differ`（A/B 断言） | 现行 |
| **GL `TextureBank` 的单视图语义**（工具侧暴露）：T1 基线视图原先只渲 1 帧 → 带贴图的基线第 1 帧退化为白层（`resolve_slice` 未命中 → 置 dirty → 第 2 帧才重建）。修法 = 基线固定 **≥2 帧**。**意义**：GL 端"两个带贴图的视图交替录制"不是免费操作——`--scene t1` 因无贴图一直掩盖此点 | v5 G2 收尾（2026-09-14） | 本表；`asg_verification/scene_diff/main.cpp`（基线渲染段）。**复现**：`scene_diff --scene t1mr --backends vk,gl`（修复前后对比 `[replica]` 的 GL 行） | 现行 |
| **metallic 无材质回退 = 0.0**：改前/改后同场景出图 `transform` / `grid` mean rgb **逐位一致** —— 因 `scene_diff` 所有程序化几何都建了 `Material`，**该回退路径未被任何场景走到**（= 门禁盲点，见 `CHANGELOG.md`「v5 G2」边界） | v5 G2 收尾（2026-09-14） | 本表。**复现**：`scene_diff --scene transform` / `--scene grid --grid 12` 看 `mean rgb` | 现行 |
| ⚠️ **桥仓三种连接方式**（**历史记录：桥已整体摘除 = `C64`，2026-10-12**）—— 总集 `add_subdirectory` / 发布态 `find_package` / **开发态 `FETCHCONTENT_SOURCE_DIR_ASG`**：两种独立模式 **configure + build 均 EXIT=0**（开发态直接从源码树编出 `asgd.dll` 50.4 MB） | v5 **V5.2.3**（2026-10-08） | 本表；`asg_data_bridge/README.md`「与库仓的连接」；CHANGELOG **C31**。**复现**：见该节两条命令（开发态另需 `-DVCPKG_MANIFEST_FEATURES=dev-library-from-source`） | 现行 |
| **`ddx / ddy` 四端导数约定（GL 取反）**：`ddx(world)` / `ddx(uv)` 四端与解析值**逐位相同**（`0.000e+00`，探针自证）；D3D11/D3D12/VK 的 `ddy` 沿屏幕 y **向下**（HLSL 语义），**GL 整体取反**（`NDC.YtoVScale` 亦为 `+0.5` vs 其余 `-0.5`）⇒ 由 `ddx/ddy` 推出的 `T` / `B` 在 GL 上**同时反向**（手性 `dot(cross(T,B),N)` 四端同为 `-1`，故手性相同 **不代表** 基向量相同）；**MSAA 4× 与 1× 逐值一致**（四端） | v6 批次 3 步 2 前置（2026-10-12） | **`verification/ddx_convention.md`**（完整表 + 方法 + 处置 + 复核触发条件）。**复现**：`ddx_probe -m d3d11\|d3d12\|gl\|vk [--msaa 4]`；`ctest -L gpu -R gpu_ddx`（6 条） | 现行 |
| ⚠️ **包导出探针 2：三关全通 + 写侧落盘**（**历史记录：桥已摘除 = `C64`；`asg::db::write_png` 现为库内 `asg::write_png`，`find_package(asg_data_bridge)` 已不存在**）—— 仅用 install 产物（`find_package(asg)` + ~~`find_package(asg_data_bridge)`~~）⇒ configure ✓ / build ✓ / **run `PROBE OK`** ✓，`asg::db::write_png` **落盘 PNG（84 B）**；**坑③回归**：显式 `CMAKE_CONFIGURATION_TYPES=Debug;MinSizeRel;RelWithDebInfo`（**只装了 Debug**）⇒ Configuring / Generating done ✓（包配置的**目标属性** `MAP_IMPORTED_CONFIG_*` 生效） | v5 **V5.2.5**（2026-10-08） | 本表；坑③说明见 `cmake/consumer_template/CMakeLists.txt`；CHANGELOG **C31** | 现行 |
| **资源上行线程安全 / 成本（四端实测，v6 `V6.3` 的 `P0` 硬前置）**：`CreateBuffer` / `CreateTexture` **并发创建在 D3D11 / D3D12 / Vulkan 可行**（两档 usage、64/64 句柄、缓冲逐字节 / 纹理逐像素读回内容正确）；⚠️ **GL 结构性不可行**（GL context 只对"使它 current 的线程"有效 ⇒ DG 断言 `Failed to initialize GL object`，只走路线 A）；**deferred context 搬运上传**三端读回正确；加速比 **路线 A 1.28~2.64x（下限 1.2）/ 路线 B 1.75~3.68x（下限 1.5，仅现代三端）**；CPU 侧准备占串行成本 **40~91%**（D3D12 最低 —— 其创建本身贵且不被路线 A 并行化） | v6 `V6.3` `P0` 前置（2026-10-13） | **`verification/upload_probe.md`**（完整表 + 方法 + 路线取舍输入 + 探针踩坑 + 复核触发条件）。**复现**：`upload_probe -m d3d11\|d3d12\|gl\|vk`；`ctest -L gpu -R gpu_upload`（5 条） | 现行 |
| **窗口路径 MSAA 的读回口径（`P4-window-*`）**：`1×` 直渲读回 vs `4×` resolve 到**交换链后备缓冲**后读回 ⇒ 四端 **`out_of_band = 0`**（非边缘逐位相同）、差异 **200/57600 = 0.35%**（GL 280/57600 = 0.49%）、最远距对角线 **0.20 px**（GL 0.29 px）⇒ 「**既有对拍基线不必重建**」这条结论**在后备缓冲这条路上同样成立**（此前只在离屏纹理上证过）。**不新增门禁用例**：复用 `P3` 的同一次开窗运行，加固既有 4 条 `gpu_msaa_*_window`（合计 **≈2.3 s**）；`P4-window-interior-identical` 同时进**自判** | v6 `V6.4` 第二步（2026-10-13） | **`verification/msaa.md` §4.2**。**复现**：`msaa_probe --window -m d3d11\|d3d12\|gl\|vk --msaa 4`（看 `[probe] P4-window` 行）；`ctest -C Debug -R _window`（4 条） | 现行 |
| **上行耗时"看得见"（`V6.3` `M1`）**：`--stream 0` 预热后**逐帧 `upload_ms` 恒 0**（四端，含 GL 的另一条缓存实现；**带真实底场景亦成立** —— `--model ToyCar.gltf` 实测 pass）+ ASCII 时间线可读；**注入资产口径可调**（`--asset-tex`：64² ⇒ `p50 0.34ms` vs 256² ⇒ `p50 1.30ms` / `p99 33.5ms`，D3D11 实测 2026-10-14） | v6 `V6.3` `M1`（2026-10-14，`C80`/`C82`） | 本表；计时口径与已知边界见 `src/backend/upload_stats.h` 头注释，方法与判据 `planning/mt_upload.md` §5 / §7 / §13。**复现**：`upload_stress -m d3d11\|d3d12\|gl\|vk --stream 0 --frames 60 --warmup 10 --expect "clean=ok,zero-perturb=ok"`（可选 `--model <gltf>` / `--asset-tex N`）；`ctest -L gpu -R gpu_upload_stress`（5 条） | 现行 |
| **生命周期契约：缓存保活（`V6.3` `M2`，§4.2）** —— 四类缓存条目改持**上游源对象强引用**（几何 `GeometryCache` / `GeometryCacheModern` 顶点条目持 `Geometry`、索引条目持 `Data`；`TextureCache` 持 `Image`（**失败条目也持**）；`TextureBank` 持像素 `Data`；`IblCache::baked_from_` 改 `ref_ptr<const Image>`），**单向禁环** + `RenderEngine::Impl` **显式析构顺序**（§10.2 `Q3` ①）+ `Pass` 两态类型化（§15 `α`）。**判据有牙齿（反证实测）**：临时停用 `GeometryCache` 保活 ⇒ `-m gl --release` 逐帧 `保活不成立 (2 -> 2)`、`keepalive_failures=20/20`、**退出码 1**；恢复后四端 `--release` 全 pass（`keepalive_probes=40 failures=0`） | v6 `V6.3` `M2`（2026-10-14，`C83`） | 本表；方法与判据 `planning/mt_upload.md` §4.2 / §15 / §7（`M2` 行），四类缓存的落点见各 `src/backend/*_cache*.h` 的 `keep_alive` / `held` / `source` 注释。**复现**：`upload_stress -m d3d11\|d3d12\|gl\|vk --stream 2 --frames 40 --warmup 5 --release --expect "clean=ok,keepalive=ok"`；`ctest -L gpu -R gpu_upload_stress_release`（5 条） | 现行 |

---

## 4. 自动对拍基建（v4 F.1，2026-09-11 建成）

- 工具：`asg_verification/scene_diff`——四端离屏渲染同一场景（固定相机/光照/分辨率）→ 落盘 PNG →
  **同一次运行内互比**（以 VK 为基准）；
- **容差分档**（取代最初"三级"提法，权威定义见 `docs/planning/roadmap_v4.md` §3 MD6）：
  - 同源档：VK / D3D11 / D3D12（共享同一提交路径）→ **逐像素严格**（超限像素占比为 0，
    实测 max=0）；单像素差阈值 `--modern-tol`（默认 3/255）只用于统计口径；
  - 跨实现档：GL ↔ VK → **超限像素占比 ≤ `--gl-over`（默认 2%）**；差异集中在几何**边缘像素**
    （两条路径浮点顺序不同 → 边缘落在不同三角形覆盖，单像素差可达 255），实测占比 0.63%~1.46%；
  - `exact` ≤1/255 只用于**同机同端**回归；
- **跨端 golden 图不入库**（受驱动/硬件影响）：跨端判定只在同一次运行内互比；
- 固定场景集：① ToyCar（真实 glTF + 贴图）② 材质球矩阵 ③ 动态变换压力；
- 产物（PNG / 报告）默认落 `.ai_scratch/scene_diff/`（临时）；长期基准图如入库放本目录。

---

## 5. CHANGELOG 精简说明（2026-09-12）

`CHANGELOG.md` 按 D84 收敛为「每步 ≤30 行」：原先只存在于其正文的**数据表与判据边界**已搬入本目录
（`backends_diff.md` / `perf_slot_channel.md` / `uniform_cost.md`），CHANGELOG 侧只留一行结论 + 指向；
**`##` 节标题全部保留**，故外部按节名的引用不断链。

---

## 6. 门禁运行环境与责任人（v5 **V5.4.5** · MD3）

**原则**：**不假装已覆盖** —— 哪类门禁在什么环境跑、由谁跑，写在此处，并与 CI 实际一致。

| 门禁组 | 内容 | 运行环境 | 谁跑 | 一条命令 |
|---|---|---|---|---|
| 单元 **6** 条（`asg_all` / `asg_core` / `asg_io` / `asg_nodes` / **`asg_app`** / **`asg_config`**） | Catch2 单测（`asg_app` = camera 缩放重算 + **Trackball 三键语义 / 视点 / Keyboard**，C32 / C37；`asg_config` = 配置链 / 派生不污染父层 + 块名编译期把关，**C91**；+ **判据固化套件**（`block_judgement_test.cpp`：判据 1/4/5 按块跑 + 判据清单与名字表锁死，**`C98`**）） | **任意机器**（无 GPU） | 托管 CI（落地后）；现阶段 = 本机 | `ctest -R asg_` |
| external **13 条**（`gltf_external_validate*`） | 官方 Khronos 校验器（对 `{Compat,*}` 档） | 任意机器 | 同上 | `ctest -R gltf_external` |
| doc 2 条（`doc_changelog_length` / `doc_links`） | 文档篇幅上限 / 链接零悬空 | 任意机器 | 托管 CI | `ctest -R doc_` |
| audit **2 条**（`repo_coupling_audit` / `asset_tracking_audit`） | 跨仓耦合（棘轮式豁免清单，**现 0 命中**）+ **资产入库**（构建要读的源码树文件必须在 git 里，现核对 126 个引用） | 任意机器（`asset_tracking_audit` 需 `.git`，否则明确跳过） | 托管 CI | `ctest -R "repo_coupling\|asset_tracking"` |
| **gpu 93 条（`-L gpu`）** | 四端对拍 / 探针 / 基准 | **仅本机 / 自托管**（**需 GPU**；托管 runner 无 GPU） | **用户本机手工** | `ctest -L gpu`（**62 条 276.9 s**（2026-10-13）+ **`gpu_upload_stress_*` 5 条 ≈5.0 s** + **`gpu_upload_stress_release_*` 5 条 ≈2 s**（2026-10-14）+ **`gpu_upload_stress_prep_*` 4 条 ≈63 s**（2026-10-14；其中 **GL 那条判 `peak` ⇒ 3 轮 × 2 档 = 六次**完整运行（`C87` 判据加固，改前 21 s），其余 3 条各**两次**）+ **`gpu_upload_stress_budget_*` 5 条 + `..._bench_*` 3 条 ≈33 s**（2026-10-14；其中 4 条各跑**两次**完整运行）⇒ **84 条实测 358.5 s**（2026-10-14，`C86` 收口整组 84/84 全绿）；`C87` 后 `upload_stress` 22 条 93.9 s（改前 ≈46 s）；`C88` 后新增 `gpu_backface_*` 2 条 ≈23 s ⇒ **86 条实测 448.9 s**（2026-10-14，整组 **86/86** 全绿）；⚠️ 同日本机负载偏高时整跑 341.7 / 366.6 / 595.9 s（后者其中 `gpu_t2b` 整组连跑偶发红、单独重跑通过） |
| 演示出窗（四例，**非门禁**） | 画面正确性 = **人眼抽验** | 本机（需 GPU） | 用户 | `asg_examples` 四 exe（V5.3.3） |

**条数更新（v6 `V6.5` `I0` 前置探针，2026-10-16）**：新增 `gpu_instancing_{d3d11,d3d12,gl,vk}` **4 条**
（`instancing_probe`，四端**全绿**，实测 ≈**2.1 s**）⇒ **gpu 90 条 / 全量 112 条**。事实与判读见
`verification/instancing.md`。

**条数更新（v6 `V6.5` 步 1 = 实例化数据侧，2026-10-16，`C104`）**：新增 `external` 用例
`gltf_external_validate_instancing` **1 条**（`numErrors = 0`，实测 ≈**0.5 s**）⇒
**非 GPU 23 条 / 全量 113 条**（`gpu` **90** 不变；`C104` 整组复跑 `gpu` **90/90**（**408.3 s**）+ 非 GPU **23/23**）。
判据见 `planning/instancing.md` §7-④。

**条数更新（v6 `V6.5` 步 2 = 实例化绘制（现代三端），2026-10-16，`C106`）**：新增 **3 条** ——
`gpu_instancing_diff`（现代三端 `--expect-draws 1`，判据 §7-①②）、`gpu_instancing_diff_meta`
（`WILL_FAIL`，判据 §7-③ 元断言）、`gpu_instancing_diff_gl`（GL 展开档 vs VK 实例化档）⇒
**`gpu` 93 条 / 非 GPU 23 条 / 全量 116 条**。实测：实例化档**提交 1 次**、展开档 **8 次**；
同端 replica **`max = 0`（逐位相同）**；回归 `gpu_rg_{grid,materials}_t{0,4}` +
`gpu_upload_stress_budget_meta` + `gpu_t1_params_identity` 全绿。判据与口径见
`planning/instancing.md` §7「判据落地」+ §10.2。

**两条硬约束**（均为实测教训）：

1. **`gpu` 组不上托管 CI**（MD3）⇒ **CI 绿 ≠ 渲染没坏**；渲染回归**只能**由本机跑（四端对拍、探针、基准都在此）。
2. **external 组需要 `gltf_validator.exe`**，且**缺失时不注册、不报警**（`CHANGELOG.md` **C26/C27/C28**）⇒
   关键环境用 `-DASG_GLTF_VALIDATOR=<绝对路径>` + `-DASG_REQUIRE_GLTF_VALIDATOR=ON`；
   **对照基准：非 GPU 组 = 23 条**，出现 **10** 即"工具丢了"（= 23 − 13 条 `external` 官校用例**全不注册**）。

**当前状态（2026-10-09）**：**托管 CI ⏸ 暂缓**（`decisions.md` **D99**，触发 = **Diligent 进入 vcpkg**）⇒
表中"托管 CI"是**目标口径**，现阶段**全部在本机跑**。远端仓**已建**（**GitHub 私库 `Hash-Wen/ASG`**，`main` 已推；
**单仓管理** —— `D98` 拆仓暂缓 ⇒ V5.5.2 的"五仓建库"已按单仓形态兑现）。届时 `gpu` 组**按 MD3 明确排除**在托管 CI
之外（无 GPU），external 组是否纳入取决于"校验器怎么上 runner"（见 `docs/decisions/backlog.md` 2026-10-08 条 ②③）。
