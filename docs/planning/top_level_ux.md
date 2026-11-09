# 顶层可用性审核（B.5 —— U-1 / U-2 / U-3）

> **性质**：**审核页**（`roadmap_v8.md` B.5，主线三「产品形态」）。
> **用户拍板**："审核可以先行（产出评估结论），**动手改造要等对照数据**"（`api_ergonomics.md` §5：
> LOC 对照 + "必须知道才能跑"清单 + 用基线做改造后复测）。
> **上游**：`api_ergonomics.md`（#1~#11 摩擦点）、`roadmap_v8.md` §B.5、本页引用的各示例源码。

## 1. 结论先行

| # | 审核项 | 现状一句话 | 结论 / 建议 |
|---|---|---|---|
| U-1 | 顶层 Viewer 使用方式 | `viewer` 与 `model_viewer` 两个二进制分裂；`set_view` 两重载；**只有 `View` 能挂灯** | 收敛成**一条**"怎么看"的路径；`asg::show` 已是第一刀，建议补 `set_view(camera, scene, lights)` |
| U-2 | 自带 demo 示例 | 5 个示例**都是验收示例**，角色未定、命名不统一 | 定角色（教程 / 功能演示 / 工具）→ 删/并/补；与 H-2 合并设计 |
| U-3 | 默认 Viewer 浏览工具 | **无统一工具**；`model_viewer` 最接近（`-m`/`<gltf>`/`-q`），但定位是示例 | 升级/收敛出 `asg-viewer`（对标 DG `GLTFViewer`），**等对照后再动手** |

## 2. U-1 顶层 Viewer 使用方式

### 现状（源码实况）

- **两个二进制**：`viewer`（226 行，M5 验收：三角形 + 阴影 demo，`-m` + `--msaa`）与
  `model_viewer`（555 行，D5 验收：glTF 加载 + 动画 + `-q` 四端对比）。新手**不知道该跑哪个**。
- **`asg::show` 已加**（`app/quickstart.{h,cpp}`，第一刀）：一行入口，相机 / 灯光 / Esc / 轨道 / 后端
  全默认。`checker_texture` 已由 111 行降到 96 行并改用 `show`。
- **`Viewer::set_view` 两个重载**：`set_view(view)` 与 `set_view(camera, scene)`；且 **只有 `View` 能挂灯**
  （`add_light` 在 `View` 上）——`set_view(camera, scene)` 内部建 View 但用户看不到怎么挂灯。
- **`asg::show` 的相机是固定默认值**（eye `(1.6,1.2,2.6)` 看 `(0,0.5,0)`），不自动适配场景物体
  （`model_viewer` 那套"AABB→包围球→自动适配"约 30 行**没进** `show`）。

### 差距（对齐 `api_ergonomics.md`）

| 摩擦点 | 现状 | 与 U-1 的关系 |
|---|---|---|
| #5 `set_view` 双载 + 只有 View 能挂灯 | 文档未点明 | 建议 `set_view(camera, scene, lights)` 便捷重载 |
| #9 `create_*` 不能带位姿、位置要手包 `MatrixTransform` | 本会话登记 | 与 U-1"最小可跑"相关（示例仍要写 MatrixTransform） |
| #11 `asg::show` 相机写死、不自动适配 | 本会话登记 | U-1 的"第一屏"体验直接受它影响 |

### 建议（不动手，等对照）

1. **收敛一条路径**：明确"看模型 → `model_viewer`；最小 demo → `asg::show`"，`viewer` 的三角形/阴影
   改成一个 `shadows` 功能示例（U-2 处理）。
2. **补 `set_view(camera, scene, lights)`**：让"挂灯"在便捷入口可见，不用碰 View 内部。
3. **把包围球自动适配收进 `show`**（`add_default_lights` / `add_trackball` 同款可关开关）。
   ⚠️ 这三条都属"改 API 面"，**按 §5 要等对照数据**才动。

## 3. U-2 自带 demo 示例

### 现状（5 个示例，全部是"验收示例"）

| 示例 | 定位（源码注释） | 规模信号 |
|---|---|---|
| `checker_texture` | C5 验收：程序化棋盘格贴图盒子（**已用 `asg::show`**） | ~96 行 |
| `viewer` | M5 验收：三角形 + 阴影 demo（`-m` / `--msaa`） | ~226 行 |
| `model_viewer` | D5 验收：glTF 加载 + 动画 + `-q` 四端对比 | ~555 行 |
| `instancing` | 实例化 demo（`--gpu-cull` / `--instances` 等） | ~437 行 |
| `data_bridge_demo` | 数据桥（assimp 导入 OBJ 等非 glTF） | — |

### 差距

- **角色不清**：每个都是"某里程碑的验收"，不是"教你怎么用"。没有"第一个该跑的入门示例"。
- **命名不统一**：`viewer`（其实是三角形 demo）vs `model_viewer`（才是真·查看器）—— 名字反直觉。
- **覆盖不全**：阴影 / 动画·蒙皮 / morph / 色调映射 / 环境·IBL / 多后端对比，散落在各验收示例里，
  没有一个"一个示例讲一个能力主题"的清晰映射（H-2 的目标正是这个）。

### 建议（与 H-2 合并设计）

1. **定角色**：`quickstart`（最小 5 行）/ `model_viewer`（看 glTF）/ `功能示例`（阴影、动画、morph、
   IBL、实例化、多后端对比，各一个）/ `工具`（`asg-viewer`，见 U-3）。
2. **改名**：`viewer` → `shadows`（或并入功能示例），让"看模型"只有 `model_viewer` 一个入口。
3. **补入门示例**：一个"`asg::show` + `create_box` + 一条 `MatrixTransform`"的最小可跑（≈ 15 行）。

## 4. U-3 默认 Viewer 浏览工具

### 现状

- **无统一工具**。`model_viewer` 最接近（`-m` 后端 / `<model.gltf>` 路径 / `-q` 四端对比 / `--msaa`
  / `--env` HDR / `--threads`），但它的注释明确写"D5 验收示例"。
- 对标物：Diligent 官方 `GLTFViewer`（开任意 glTF + 交互 + 后端切换）。

### 建议（等对照）

把 `model_viewer` 升级 / 收敛成 **`asg-viewer`**：开任意 glTF、内置场景（地面/网格）、四端对比、
阴影/动画/色调映射开关。**这是"产品形态"的最直接落点**，但按 §5 要等对照基准（LOC / 前置知识清单）
才能量化"到底简化了多少"。

## 5. 与既有决策的关系

- **不碰 API 面**：本页只产出"现状 + 差距 + 建议"，**不动代码**。任何改 `set_view` / `show` 默认 /
  示例重构，都须先做 `api_ergonomics.md` §5 的对照（LOC + 前置知识清单 + 基线复测）。
- **复用已有资产**：`asg::show`（第一刀）已把"窗口基本可用"变成默认，U-1/U-2 的改进是在它之上继续，
  不是从零。
- **H-2 与 U-2 是同一件事的两面**：U-2 定"示例该有哪些角色"，H-2 补"每个角色覆盖哪个能力主题"，
  排期时合并，不做两套。
