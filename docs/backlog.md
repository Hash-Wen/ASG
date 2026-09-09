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

- VSG nodes 域有 `Transform`/`MatrixTransform`/`AbsoluteTransform`/`CoordinateFrame`，PLS nodes
  仅 `Node/Group/Geometry/geometry_builder`，**无矩阵变换节点**。
- 现状影响：拼场景靠直接改顶点数据（如 mt_stress 平移写死进顶点），模型层级带动矩阵、实例
  摆放等真实场景不便；对 E.4 光照（法线变换）与多实例化也是前置。
- 建议：作为独立小里程碑（scene transform）排期，与 E.3 材质解耦；形态参考
  vsg::MatrixTransform 的纯数据切片（Transform 持有 Matrix 字段，遍历期累乘）。
- **状态**：未规划、未排期（先记档）。

