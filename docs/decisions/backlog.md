# 远期想法 / Backlog

> 这里只记录"方向性想法"（可能永远不实施），不做排期与步骤细化。
> 规划状态以 `docs/planning/roadmap_v4.md` 为准；本文件避免把未成熟想法写进 roadmap。

---

## 2026-09-08：资产格式与工程配置化方向（备忘）

**背景**：讨论中提到环境变量（`PLS_BENCH` / `PLS_DG_INFO` / `PLS_SHADER_PATH`）散落各处，
延伸出两个远期方向。当时判断"较遥远、未到规划实施时"，故先记档。

### A. 模型资产对外格式对齐 glTF2（json + bin），不再自造 .pls 模型格式
- 资产/落盘层 = glTF2；内存仍是 pls 场景图（Node/Geometry/Image），两者解耦。
- 读侧：assimp 已支持 glTF；写侧待定（assimp `aiExportScene` 或自写 glTF writer，
  或引入 tinygltf）——建议在材质系统（E.3）稳定后评估，避免材质语义两头维护。
- 注意：pls 通用 Object 的 ASCII/Binary 序列化（io read/write，tests 在用）服务于不同
  目标（Object 持久化/测试），不与"模型格式"冲突，不因该方向而删除。

### B. 配置化：Options/设置统一 JSON 化 + pls::Application 收口
- 目标形态：
  - 所有"带 option/设置"的东西（io::Options、渲染/日志/资源运行开关、WindowTraits 字段）
    收敛为纯数据 Configuration，支持 JSON 互转；
  - 读取优先级：本地配置文件 > 环境变量 > 默认值；
  - 抽象 pls::Application，收口配置来源/合成/注入与各 example 主循环样板。
- 依赖选型：rapidjson 已在 vcpkg（assimp 传递依赖），采用时需在 `vcpkg.json` 显式声明；
- 试点：三个散 env（bench/dg info/shader path）先收敛为 Config 访问器，再支持 json 覆盖；
- 现有 ASCII/Binary 序列化保留（向后兼容，tests 依赖）。

**状态**：未规划、未排期。实施时机另行评估（可能与 roadmap_v3 E 系列正交，穿插进行）。

---

## 2026-09-09：nodes 域场景变换（Transform 族）缺口（备忘）

- VSG nodes 域有 `Transform`/`MatrixTransform`/`AbsoluteTransform`/`CoordinateFrame`；PLS
  原仅 `Node/Group/Geometry/MatrixTransform/geometry_builder`。
- 现状影响：拼场景靠直接改顶点数据（如早期 mt_stress 平移写死进顶点），模型层级带动矩阵、
  实例摆放等真实场景不便；对 E.4 光照（法线变换）与多实例化是前置。
- **状态：✅ 2026-09-09 已落地（ST 里程碑）**：`MatrixTransform : Inherit<Group,...>`
  （纯数据切片，列主序 mat4）；backend `collect_draw_items` 沿 MT 子树累乘世界矩阵，
  geometry_cache 打包时把世界矩阵烘焙进位置/法线（attribute 路线、GL 安全）；缓存键含
  矩阵值。数据桥已把每个 `aiNode` 包成 `MatrixTransform`（row-major→列主序转置），
  glTF/FBX 层级导入正确性前提具备。
- **遗留收尾：✅ 2026-09-09**：① 法线在非均匀缩放下改乘世界矩阵 3x3 的**逆转置**
  （`geometry_cache.cpp`，A/B 对照验证：非均匀拉伸下直接线性法线明暗错位、逆转置正确，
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
GL 画面一致，PLS 被逼成「一切每几何常量折进顶点 attribute + 单 Texture2DArray + slice」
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

**状态**：未排期（2026-09-09 记档 + 同日补充对拍容差/槽位通道/GL dev 入口/WebGPU 触发
条件评审建议，等待正式启动）。

---

## 2026-09-10：v3 归档移交项（来自 `docs/planning/archive/roadmap_v3.md` 收口）

- **E.3 尾部扩展**（v3 E.3 验收已达标，扩展未排）：
  - `Material.sampler` 接入渲染——当前 backend 硬编码 immutable linear sampler（`scene_pipeline.cpp`），
    字段有而未消费；
  - `emissive`（`emissiveFactor` + emissive 贴图）未实现——ToyCar 自带真实需求；
  - `double_sided` 仅留槽未消费。
  - **建议**：随 v4 主线 F.2「以 emissive 切开 backend」一并落地（现代端 per-draw uniform 承载，
    见下方 backend「现代化 / GL 分道」第 2 步）。
- **中文路径 a/b/c**（原 `roadmap_v3.md` §6，d 已随 E.2 完成）：
  - a) exe `argv` 转宽（`__wargv` / `CommandLineToArgvW`）——独立小条目，成本最低；
  - b) assimp 自定义 `aiFileIO` 走 pls 宽 fopen（数据桥）；
  - c) stb 开 `STBI_WINDOWS_UTF8` 或改 `stbi_load_from_callbacks` 走 pls io（数据桥）。
  - 均为随手项，触发场景＝真实中文路径/中文资产需求。
- **CommandGraph 结案**：v3 决策 D2 定为**不恢复**（D1 选 DG deferred context 路线，无轻量命令图
  收益），结论落档于 `roadmap_v3.md` §3 D2，不再挂"待决策"。

