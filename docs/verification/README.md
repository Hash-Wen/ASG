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

---

## 3. 已登记证据

| 数据 | 来源 | 存放位置 | 状态 |
|---|---|---|---|
| 渲染提交基线（single-thread，四后端 ms/帧） | E.0（2026-09-07） | `docs/planning/archive/roadmap_v3.md` §2.3；`perf_slot_channel.md` | 现行（架构变更后需重测） |
| 并行录制加速比（mt_stress 1500 ≈1.7× / 10000 ≈1.9×） | E.1（2026-09-08） | `perf_slot_channel.md` | 现行 |
| 并行录制复测（1500，≈1.73×） | E3-v（2026-09-09） | `perf_slot_channel.md` | 现行 |
| 单元测试全绿（pls_all / pls_core / pls_io） | 持续 | `tests/README.md`；`CHANGELOG.md` 各里程碑 | 现行 |
| 四端一致性回归（`model_viewer -q`） | 各里程碑 | `CHANGELOG.md` 各里程碑验收 | 现行 |
| 自动对拍（`scene_diff` 三场景 × 四端，逐通道 max ≤1/255） | v4 F.1（2026-09-11） | `backends_diff.md` §F.1 | 现行 |
| F.2a / F.2b / F.4a 各阶段对拍数据、跨实现档（≤2%）校准依据 | v4 F.2a~F.4a | `backends_diff.md` | 现行 |
| 单文件双入口切分**逐位无损**（12/12 端 PNG 与改造前 MD5 一致） | v4 F.4b-1（2026-09-11） | `backends_diff.md` §F.4b-1 | 现行 |
| 自定义 PS 三端一致（`--scene custom` 现代三端 max=0）+ GL 显式拒绝（GL↔VK 7.4567%，属两种不同着色，预期） | v4 F.4b-2（2026-09-11） | `backends_diff.md` §F.4b-2（含 T2a 用户契约） | 现行 |
| 槽位通道容量（16384 draw/路径）与跨块正确性（`--scene grid --grid 40` = 1600 draw 跨 7 块，现代三端 max=0，t=0/4 一致） | v4 F.3（2026-09-11） | `backends_diff.md` §F.3；容量与重绑代价见 `perf_slot_channel.md`；约束 `troubleshooting/gl_backend.md` §8.9 | 现行 |
| per-draw 参数吞吐（1280×720，CPU 提交 ms/帧；256/1600 draw × t=0/4 × VK/D3D12） | v4 F.3（2026-09-11） | `perf_slot_channel.md`（`scene_diff --repeat` + `PLS_BENCH=1` 可复现） | 现行 |
| T2b 外源完整 VS+PS：现代三端一致（`--scene customvs` max=0，t=0/4）+ **A/B 证明用户 VS 生效**（仅改 VS 形变 → 图像哈希变；复原后逐位回到基线）+ 轨道日志 | v4 F.4b-3（2026-09-11） | `backends_diff.md` §F.4b-3；契约规范 `reference/shader_contract.md` §7/§11.2 | 现行 |
| GL 端对 T2（a/b）自定义 shader 显式拒绝并回退内置（GL 跑 `customvs`：GL↔VK 8.3917%，预期） | v4 F.4b-3（2026-09-11） | `backends_diff.md` §F.4b-2/§F.4b-3；契约文档 §8 | 现行 |
| **T1 契约轨四端通用**：`--scene t1` 四端 PASS（现代三端同源档 max=0；GL↔VK 跨实现档 max=1 / 0.0000%） | v4 F.4b-4（2026-09-11） | `backends_diff.md` §F.4b-4；设计/审查 `planning/t1_contract_abi.md` | 现行 |
| **T1 复刻内置 = 逐位一致**——ABI 路径零偏差的判定锚点（阶段③ `[replica] builtin vs t1: max=0` × 4 端；跨运行 MD5 亦逐位相同） | v4 F.4b-4（2026-09-11） | 同上。**复现（自证，一条命令）**：`scene_diff --scene t1`（四端）→ 看 `[replica]` 行 | 现行 |
| T1 契约校验负例：拼错 ABI 符号（`pls_sample_bass`）/ 用户源声明契约资源名（`g_base_tex`）均被加载期精确拒绝 | v4 F.4b-4（2026-09-11） | 同上；可用 `scene_diff --scene custom --shader <file>` 复现 | 现行 |
| **用户 shader 落地判据**：`UserShaderState` 三态（not-requested / active / rejected）+ `scene_diff --expect active\|rejected`——把"真生效"与"被拒回退内置"变为**机器可判定**；堵掉"`--shader` 被静默拒绝仍报 PASS（exit 0）"的假绿通道 | v4 F.4 收尾（2026-09-11） | `CHANGELOG.md` v4 F.4 收尾节。**一条命令复现**：`scene_diff --scene t1`（四端 4× `state=active -> OK`）；负例：`--scene custom --shader user/_bad_typo.hlsl --backends vk --expect rejected` → exit 0；**反证**：去掉 `--expect rejected` → exit 1 | 现行 |
| **CTest `gpu` 集成组（15 条，全量 18/18）**：T1/T2 正例 + 2 条契约负例（`--expect rejected`）+ GL 拒 T2（`WILL_FAIL`）+ 4 场景 × `--threads 0/4` 回归；fixture 入库 `tools/scene_diff/fixtures/` | v4 F.4 收尾（2026-09-11） | `CHANGELOG.md` v4 F.4 收尾节（含用例清单）。**一条命令**：`ctest -C Debug -L gpu`（≈34s）；用例定义见 `tools/CMakeLists.txt` | 现行 |
| **T1-P4 扩展成本试算 + 收敛结论**（额外纹理**不做**／ABI core **冻结**／扩展走 T2 自声明轨；仅落地自定义 uniform 作**验证实例**） | v4 F.4 收尾（2026-09-11） | `decisions.md` **D82**；`planning/t1_contract_abi.md` §6/§8；结论摘要见 `uniform_cost.md` | 现行 |
| **自定义 uniform 验证实例（R4 实测）**：19 个文件 / GL stride 64→80（**+25% 顶点带宽**）/ 现代端槽 176→192B；**默认恒等零扰动**（`gpu` 17/17、全量 20/20）；A/B 双向断言 | v4 F.4 收尾（2026-09-11） | `uniform_cost.md`；用例 `gpu_t1_params_set` / `gpu_t1_params_identity`（`tools/CMakeLists.txt`）；契约 `reference/shader_contract.md` §13 | 现行 |
| **DG 资源数组支持度**（L0~L3 × 四端；bindless 路线不成立） | 2026-09-11 调研 | `dg_resource_arrays.md`；能力断言 `ctest -R dgarrays`（5 条，全量 25/25） | 现行 |

---

## 4. 自动对拍基建（v4 F.1，2026-09-11 建成）

- 工具：`tools/scene_diff`——四端离屏渲染同一场景（固定相机/光照/分辨率）→ 落盘 PNG →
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
