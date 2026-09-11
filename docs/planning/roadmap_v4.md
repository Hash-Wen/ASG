# PLS 路线图 v4：GL 与现代化的分离（后端策略分叉）

> **状态（2026-09-10）：进行中（规划起步）。**
> 主线：**取消 DG OpenGL 后端对全后端架构的"否决权"**——共享层（场景遍历 / 材质 / 光照纯数据语义）
> 不变，**分叉层**（per-draw 可变状态如何送达 shader、纹理组织、PSO/SRB 绑定）按后端切：
> 现代端（Vulkan / D3D11 / D3D12）走标准 descriptor / per-draw uniform + 独立 mip 纹理，吃到
> 结构与性能红利；GL 保留现有 attribute 折入 + 单 `Texture2DArray` + slice 路线复刻同一视觉效果，
> **不再约束现代端架构**。
>
> 先验决策与事实引用（不再重复论证）：
> - `docs/decisions/backlog.md` 2026-09-09「后端『现代化 / GL 分道』里程碑」条目（三步路线 + 对拍容差三级
>   + 槽位通道约束 + GL dev 入口 + WebGPU 触发条件）；
> - `docs/troubleshooting/gl_backend.md` §8.3（DG GL per-draw 纹理切换缺陷）/ §8.4（texture array 绕开）/
>   §8.5（per-draw uniform 在 GL 系统性不可用，三种官方机制均失效）；
> - `docs/planning/archive/roadmap_v3.md` §3 D8（分道决议）。

---

## 0. 背景与范围

**背景**：DG OpenGL 后端为官方 legacy 模拟后端，实测同一 PSO 连续 draw 间的任何变化（换 SRB/纹理、
per-draw uniform 三种机制、inline constants）均不按 draw 重放，官方无修复预期。v3 期间为保 GL 画面
一致，PLS 被迫走「每几何常量全部折进顶点 attribute + 单 Texture2DArray + slice」的统一路线
（E3-s-b 回退），材质参数、世界矩阵、纹理 slice 全部进顶点——**架构被 legacy 后端反向塑造**。

**要解决的**：让现代端恢复标准 per-draw 数据通道与正常纹理组织（mip/SRB），同时保住 GL 可运行。

**范围边界（明确不做）**：
- 不为删而删的 GL 移除——GL 保留为 **dev-only 第二实现 / 调试窗**；
- PostProcess（Bloom/TAA/AA）、IBL 预滤波等画面质量项（随 DiligentFX 另行评估）；
- WebGPU：记远期，附**触发条件**（DG WebGPU 后端达可用稳定性 + 出现明确 Web 部署需求，两者同时
  满足再评估），不做僵尸项。

---

## 1. v3 承接清单

| 来源 | 项 | v4 处置 | 状态 |
|---|---|---|---|
| v3 E.3 | 尾部扩展：`Material.sampler` 接入 / emissive / double_sided | 随 F.2「以 emissive 切开 backend」一并落地 | ⬜ 未排期 |
| v3 §6 | 中文路径 a/b/c（argv 转宽 / assimp `aiFileIO` / stb UTF8） | 移交 `docs/decisions/backlog.md` 随手项，按需补 | ⬜ 未排期 |
| v3 D2 | CommandGraph | 已结案：**不恢复** | — |
| v3 E.1 | 大场景线程扩展性 / 运行期动态数据多线程接入 | 随 F 系列后评估 | ⬜ 待触发 |
| v2 §4.4 | Trackball 债 ① ②（未排期）、③ ⑤（待触发） | 同 v3，随触发条件 | ⬜ 待触发 |
| backlog | 动态场景分级（A/B/C）、glTF2 资产格式、配置化 JSON | 与 v4 正交，按需穿插 | ⬜ 未排期 |

---

## 2. 里程碑 F：后端策略分叉（主目标）

### 2.1 总览与依赖

```
F.0 文档口径 + GL dev-only 入口（验收口径与架构解绑）
   ↓
F.1 自动对拍基建（离屏渲染 PNG + 像素 diff，容差三级提前定死）
   ↓
F.2 以 emissive 为真实需求切开 backend（现代端 per-draw uniform + 独立 mip 纹理；GL 保留现状）
   ↓
F.3 现代端槽位通道成熟 + 材质参数带宽验证
```

### 2.2 步骤明细

| # | 步骤 | 域 | 内容 | 依赖 | 验收 | 状态 |
|---|---|---|---|---|---|---|
| F.0 | 验收口径解绑 + GL dev 入口 | 文档/构建 | GL 降为 dev-only 第二实现：保留**显式 dev 入口**（如 `--backend=gl-dev`），默认构建/验收排除 GL；"四端一致"口径改为以 VK/D3D11/D3D12 为准、GL 单独 sanity | 无 | 文档口径落定；GL 仍可开窗快速验证 shader | ⬜ |
| F.1 | 自动对拍基建 | examples/tools | `model_viewer` 离屏渲染各端出 PNG + 像素 diff；**容差三级提前定死**（`exact` ≤1/255 同端回归；`perceptual` ≤3/255 跨端主档；`structural` SSIM 仅确认方向一致）；对拍场景集固定：① ToyCar（emissive 真实需求）② 材质球矩阵（参数带宽）③ 动态变换压力 | F.0 | 一键出对拍报告；容差判定稳定不抖 | ⬜ |
| F.2 | 以 emissive 切开 backend | backend | 现代端恢复 per-draw uniform + 独立 mip 纹理 + per-material SRB；emissive（factor + 贴图）作为首个分叉层真实需求；GL 保留 attribute + array 复刻 | F.1 | 现代端 emissive 正确；GL 复刻一致（perceptual 档）；ToyCar 对拍通过 | ⬜ |
| F.3 | 槽位通道 + 材质带宽 | backend | per-draw 数据走**槽位通道**（环形/持久映射 → 每 draw 写槽 → SRB 引用槽位 offset）；⚠️ **勿退回"每 draw 独立小 UBO 创建/绑定"旧路**；材质球矩阵扫描验证参数带宽 | F.2 | 动态变换/材质参数吞吐可测；结构与性能红利可见 | ⬜ |

> **共享槽位填充逻辑**：分叉只在"槽位内容如何抵达 shader"（现代端 offset 引用 vs GL 折顶点）——
> 双轨只维护一份填充代码，见 `docs/decisions/backlog.md` 后端分道条目第 2 步。

### 2.3 里程碑验收汇总

- 对拍报告：现代三端（VK/D3D11/D3D12）逐场景 `perceptual` 档通过；
- GL dev 窗视觉与改造前一致（可 sanity，**不参与架构验收**）；
- 共享层（`collect_draw_items` / 材质 / 光照）在分叉前后保持**单一实现**，无散落的
  `if (backend == GL)` 双路径；
- ctest 全绿；无新增 lint。

---

## 3. 关键技术决策（需在里程碑内逐项确认）

> 编号为**里程碑内局部编号**（`MD` = Milestone Decision），与 `docs/decisions/decisions.md`
> 的项目级决策编号（`D1~D73`）**独立**，引用时须注明来源。

| # | 决策 | 选项 | 参考/约束 |
|---|------|------|-----------|
| MD1 | 分叉层边界划定 | 共享层与分叉层各覆盖什么 | 提案：共享＝collect / 材质纯数据 / 光照语义；分叉＝「每 draw 可变状态送达方式」+ 纹理组织 + PSO/SRB 绑定 |
| MD2 | 现代端资源组织 | 独立 mip 纹理 + per-material SRB vs bindless / descriptor indexing | 首期独立纹理即可；bindless 后置（DG 支持度再评估） |
| MD3 | GL 的长期定位 | dev-only 第二实现（保留）vs 未来移除 | 提案：保留为 dev 调试窗，架构上不阻塞现代端 |
| MD4 | 对拍工具形态 | example（如 `model_diff`）vs 独立 tools | 参考 `examples/mt_stress` 既有模式 |

---

## 4. 排期建议

1. **F.0 + F.1 先行**（口径与地基，零/低代码风险；没有对拍基建后续全裸奔）；
2. **F.2 为核心**（首次真正分叉），以 emissive 驱动，勿为分叉而分叉；
3. F.3 随 F.2 稳定后推进，与 backlog「动态场景分级」的槽位设计保持一致，勿脱节；
4. 每个 F 步完成即更新本文件状态列与 `CHANGELOG.md`。

---

## 5. 决策与映射归档

- 关键差异/坑记入 `docs/reference/vsg_migration/16_backend_mapping.md` 与 `docs/decisions/architecture.md`（新增 ADR 或
  在 ADR-010 旁补渲染决策）；
- GL 后端能力边界事实统一维护在 `docs/troubleshooting/gl_backend.md`，勿在多处分散。
