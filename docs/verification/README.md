# 验证证据登记 / Verification

> 本目录登记**验证证据**（性能基线、回归 / 对拍基准）的存放位置与结论，供长期查阅。
> 归属类别：⑥ 验证（见 `docs/README.md` 文档地图）。

---

## 1. 原则

- **需长期引用的数据写进正文**（`CHANGELOG.md` 表格 / 路线图验收列），本目录负责**登记与索引**，
  并存放体积较大的基准产物（对拍基准图、报告）；
- `.ai_scratch/` 是**临时产物目录**（不入库、随时可清）：**文档不得引用它作为唯一证据**；
- 数据一旦失效（如架构变更导致基线不可比），在本表标注「作废」并说明原因，不删除痕迹。

---

## 2. 已登记证据

| 数据 | 来源 | 存放位置 | 状态 |
|---|---|---|---|
| 渲染提交基线（single-thread，四后端 ms/帧） | E.0（2026-09-07） | `CHANGELOG.md` 里程碑 E；`docs/planning/archive/roadmap_v3.md` §2.3 | 现行（架构变更后需重测） |
| 并行录制加速比（mt_stress 1500 ≈1.7× / 10000 ≈1.9×） | E.1（2026-09-08） | `CHANGELOG.md` 里程碑 E | 现行 |
| 并行录制复测（1500，≈1.73×） | E3-v（2026-09-09） | `CHANGELOG.md` E3 追加节 | 现行 |
| 单元测试全绿（pls_all / pls_core / pls_io） | 持续 | `CHANGELOG.md` 各里程碑 | 现行 |
| 四端一致性回归（`model_viewer -q`） | 各里程碑 | `CHANGELOG.md` 各里程碑验收 | 现行 |
| 自动对拍（`scene_diff` 三场景 × 四端，逐通道 max ≤1/255） | v4 F.1（2026-09-11） | `CHANGELOG.md` v4 F.1 节（含逐场景结果表） | 现行 |
| 单文件双入口切分**逐位无损**（12/12 端 PNG 与改造前 MD5 一致） | v4 F.4b-1（2026-09-11） | `CHANGELOG.md` v4 F.4b-1 节 | 现行 |
| 自定义 PS 三端一致（`--scene custom` 现代三端 max=0）+ GL 显式拒绝（GL↔VK 7.4567%，属两种不同着色，预期） | v4 F.4b-2（2026-09-11） | `CHANGELOG.md` v4 F.4b-2 节（含验收表与两条踩坑） | 现行 |
| 槽位通道容量（16384 draw/路径）与跨块正确性（`--scene grid --grid 40` = 1600 draw 跨 7 块，现代三端 max=0，t=0/4 一致） | v4 F.3（2026-09-11） | `CHANGELOG.md` v4 F.3 节（含容量边界与吞吐表）；约束见 `troubleshooting/gl_backend.md` §8.9 | 现行 |
| per-draw 参数吞吐（1280×720，CPU 提交 ms/帧；256/1600 draw × t=0/4 × VK/D3D12） | v4 F.3（2026-09-11） | `CHANGELOG.md` v4 F.3 节吞吐表（`scene_diff --repeat` + `PLS_BENCH=1` 可复现） | 现行 |
| T2b 外源完整 VS+PS：现代三端一致（`--scene customvs` max=0，t=0/4）+ **A/B 证明用户 VS 生效**（仅改 VS 形变 → 图像哈希变、content 变；复原后逐位回到基线）+ 轨道日志 | v4 F.4b-3（2026-09-11） | `CHANGELOG.md` v4 F.4b-3 节；契约规范 `reference/shader_contract.md` §7/§11.2 | 现行 |
| GL 端对 T2（a/b）自定义 shader 显式拒绝并回退内置（含 GL 跑 `customvs`：GL↔VK 8.3917%，属两种不同着色，预期） | v4 F.4b-3（2026-09-11） | `CHANGELOG.md` v4 F.4b-2 / F.4b-3 节；契约文档 §8 | 现行 |
| **T1 契约轨四端通用**：`--scene t1` 四端 PASS（现代三端同源档 max=0；GL↔VK 跨实现档 max=1 / 0.0000%） | v4 F.4b-4（2026-09-11） | `CHANGELOG.md` v4 F.4b-4 节；设计/审查 `planning/t1_contract_abi.md` | 现行 |
| **T1 复刻内置 = 逐位一致**——ABI 路径零偏差的判定锚点（同一次运行内阶段③ `[replica] builtin vs t1: max=0` × 4 端；跨运行 MD5 亦逐位相同） | v4 F.4b-4（2026-09-11） | 同上。**复现（自证，一条命令）**：`scene_diff --scene t1`（四端）→ 看 `[replica]` 行；需要手工对照时再跑 `--scene t1base` 并比对 `t1_<be>.png` / `t1base_<be>.png` 哈希 | 现行 |
| T1 契约校验负例：拼错 ABI 符号（`pls_sample_bass`）/ 用户源声明契约资源名（`g_base_tex`）均被加载期精确拒绝 | v4 F.4b-4（2026-09-11） | 同上；可用 `scene_diff --scene custom --shader <file>` 复现 | 现行 |
| **用户 shader 落地判据**：`UserShaderState` 三态（not-requested / active / rejected）+ `scene_diff --expect active\|rejected`——把"真生效"与"被拒回退内置"变为**机器可判定**；堵掉"`--shader` 被静默拒绝仍报 PASS（exit 0）"的假绿通道，负例可自动断言 | v4 F.4 收尾（2026-09-11） | `CHANGELOG.md` v4 F.4 收尾节。**一条命令复现**：`scene_diff --scene t1`（四端 4× `[shader] ... state=active -> OK`）；负例断言：`--scene custom --shader user/_bad_typo.hlsl --backends vk --expect rejected` → exit 0；**反证**：去掉 `--expect rejected` → exit 1 | 现行 |
| **CTest `gpu` 集成组（15 条，全量 18/18）**：T1/T2 正例 + 2 条契约负例（`--expect rejected`）+ GL 拒 T2（`WILL_FAIL`，把既定行为变成断言）+ 4 场景 × `--threads 0/4` 回归；fixture 入库 `tools/scene_diff/fixtures/` | v4 F.4 收尾（2026-09-11） | `CHANGELOG.md` v4 F.4 收尾节。**一条命令**：`ctest -C Debug -L gpu`（≈34s）；用例定义见 `tools/CMakeLists.txt` | 现行 |
| **T1-P4 扩展成本试算 + 收敛结论**（经对抗审查判定：额外纹理**不做**／ABI core **冻结**／扩展走 T2 自声明轨；仅落地自定义 uniform 作**验证实例**） | v4 F.4 收尾（2026-09-11） | `decisions.md` **D82**；`planning/t1_contract_abi.md` §6 T1-P4 行 + §8 R4（试算已完成）；`CHANGELOG.md`。审查痕迹 `.ai_scratch/adversarial_review/`（临时不入库，正文已吸收结论） | 现行 |
| **自定义 uniform 验证实例（R4 实测）**：19 个文件 / GL stride 64→80（**+25% 顶点带宽**）/ 现代端槽 176→192B（余 64B，打包零改动）；**默认恒等零扰动**（`gpu` 17/17、全量 20/20）；A/B 双向断言（改参数四端皆变 + 反证） | v4 F.4 收尾（2026-09-11） | `CHANGELOG.md`「自定义 uniform 验证实例」节；**一条命令**：`ctest -C Debug -L gpu`；用例 `gpu_t1_params_set` / `gpu_t1_params_identity`（`tools/CMakeLists.txt`）；契约 `reference/shader_contract.md` §13 | 现行 |

---

## 3. 自动对拍基建（v4 F.1，2026-09-11 建成）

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
