# 远期想法 / Backlog

> 这里只记录"方向性想法"（可能永远不实施），不做排期与步骤细化。
> 规划状态以 `docs/roadmap_v3.md` 为准；本文件避免把未成熟想法写进 roadmap。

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
  glTF/FBX 层级导入正确性前提具备。遗留：非均匀缩放的法线应逆转置；
  `AbsoluteTransform`/`CoordinateFrame` 未做；**非单位层级变换待 glTF/FBX 真实资产实测**。

---

## 2026-09-09：动态场景分级策略（备忘）

**背景**：讨论"后期实时变化模型如何处理"。结论是**按变化性质分级治理**，勿全塞"动态顶点"：

- **A. 变换/参数每帧变**（位移/骨骼矩阵/材质参数）：顶点静态，只更新 uniform / dynamic-buffer 槽
  —— E3-s 的"大槽位 + 每 draw offset"通道天然覆盖。
- **C. 蒙皮/实例（大 mesh，主流路径）**：顶点保持 IMMUTABLE/STATIC，VS 用每帧 bone/instance
  参数槽做变换（GPU skinning / instance transform）；同是 E3-s 槽通道的容量扩展。
- **B. 拓扑/顶点形状每帧变**（CPU 蒙皮、软体、编辑器改 mesh、粒子重建）：顶点缓冲切
  `USAGE_DYNAMIC` 按需 Map 上传；并须给 GeometryCache 顶点路径补 **modified 判定**（现在
  顶点打包只看 key、不看 Data 变化；索引路径已有 modified 重建）。大 mesh 全 CPU 重传是反模式。
- 纹理运行时更新：走 `images_dirty` 重建（现成），高频再评估 `UpdateData` 通道。
- 约束：CPU 打包/上传放主线程"预热/预填"段（worker 只读），与并行录制兼容。

**状态**：未规划、未排期（先记档，实施随 E3-s 槽通道成熟后评估）。

