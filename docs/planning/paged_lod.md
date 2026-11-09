# PagedLOD / External 实现设计（B.3 —— OSGB 对接前置）

> **性质**：**实现设计**（`roadmap_v8.md` B.3；用户拍板 2026-10-28："`PagedLOD`/`External` 现在要实现，
> 下一步对接 OSGB"）。
> **参考（做好参考）**：`osg::LOD` / `osg::PagedLOD` / `osgDB::DatabasePager`（OSGB 的原生体系）＋
> `vsg::LOD` / `vsg::PagedLOD`（1.1.16 源码，作对照）。**asg 对齐 OSG 的多级语义**，不抄 VSG 的 2 级简化
> （OSGB 是多级瓦片树）。
> **拍板**：加载**异步** · 范围**双留**（距离 + 屏幕像素）· `External` **重写**。

## 1. 分层（先机制、后解析）

| 层 | 组件 | 域 | 说明 |
|---|---|---|---|
| 场景图 | `LOD` | nodes | 多级 `[min,max]` range + `center/radius` + `RangeMode`；**选择语义** |
| 场景图 | `PagedLOD` | nodes | `LOD` 派生 + 每级文件名 + `databasePath` + 帧号超时卸载 |
| 运行时 | `DatabasePager` | app/backend | 每帧按相机距离/屏幕像素**加载·卸载**瓦片（异步） |
| 插件 | OSGB ReaderWriter | io（下一步） | `asg::read("x.osgb")` → 场景图 |

**为什么分两层**：机制层是通用的（瓦片是 `.gltf` 也能用，只换 ReaderWriter）；解析层（OSGB）是下一步的大头。

## 2. `LOD` 节点（对齐 `osg::LOD`）

```cpp
// nodes/lod.h
enum class CenterMode : std::uint8_t
{
    BoundingSphereCenter = 0, // 默认：用 bound.center
    UserDefinedCenter = 1,
};
enum class RangeMode : std::uint8_t
{
    DistanceFromEyePoint = 0, // 默认：相机到 center 的世界距离
    PixelSizeOnScreen = 1,    // 物体在屏幕上的像素占比（OSGB 倾斜摄影惯用）
};

struct LodChild
{
    float min_range = 0.0f;
    float max_range = 1.0f;
    ref_ptr<Node> node;
};

class LOD : public Inherit<Group, LOD>
{
public:
    dsphere bound;                       // center + radius（视锥剔除 + 距离计算）
    CenterMode center_mode = BoundingSphereCenter;
    RangeMode range_mode = DistanceFromEyePoint;
    std::vector<LodChild> children;

    void add_child(ref_ptr<Node> node, float min_range, float max_range);
    // 选择：给定相机 eye + 视口（屏幕像素模式需要 fov/高度），返回**至多一个**子节点。
    Node* select(double distance, double screen_height) const;
};
```

**关键取舍**：

- `Inherit<Group, LOD>`（不是 `Node`）：`LOD` 要能当普通容器遍历（`Group::traverse` 走全部 children），
  但选择语义由**收集期**读 `range_mode` 决定 —— 对齐 OSG（`osg::LOD : public osg::Group`）。
- **多级**（`vector<LodChild>`）：OSGB 每棵瓦片树有多级 LOD；VSG 的 `array<Child,2>` 表达不了。
- `bound` 用 `dsphere`（双精度）：倾斜摄影坐标大（米级/经纬度），float 会抖。
- `PixelSizeOnScreen` 的计算口径对齐 OSG：
  `pixel_size = distance / radius * screen_height / (2 * tan(fov/2))`，取 `screen_height` 与 fov 由相机给。

## 3. `PagedLOD` 节点（对齐 `osg::PagedLOD`）

```cpp
// nodes/paged_lod.h
struct PagedLodChild : LodChild
{
    std::string filename; // 该级 node 为 null 时，从 database_path + filename 加载
};

class PagedLOD : public Inherit<LOD, PagedLOD>
{
public:
    std::string database_path;                  // prepend 到 filename
    std::uint32_t children_that_cannot_expire = 1; // 通常高分辨率级不被卸载（OSG 同名字段）
    bool disable_external_file_load = false;

    // 运行时（mutable，由 DatabasePager 维护）
    mutable std::uint64_t frame_last_traversal = 0;
    mutable std::atomic<RequestStatus> request_status{RequestStatus::NoRequest};
    mutable ref_ptr<Node> pending;              // 加载中的占位
};
```

**与 VSG 的差异**（VSG 是 2 级 + 单 filename + `highResActive`）：asg 走 OSG 的**多级 + 每级文件名**，
因为 OSGB 的 `PagedLOD` 就是 `addChild(node, min, max, filename)` 的多级形态。

## 4. `DatabasePager`（运行时调度）

**位置**：`Viewer::run` 的每帧循环里，`render_frame` **之前**（对齐 OSG 的 `DatabasePager::updateSceneGraph`）。

**每帧流程**：

1. **收集** PagedLOD（从 `View` 低开销遍历，缓存到列表）。
2. 对每个 PagedLOD：算相机距离（或屏幕像素）→ 选"当前应显示的级" → `frame_last_traversal = frame_index`。
3. **按需加载**：该级 `node == nullptr` 且 `filename` 非空 → 投递异步任务（线程池）；状态 `Reading`。
4. **合并**：工作线程 `asg::read(database_path + filename)` 完成 → 主线程把结果挂到该级 `node`；状态 `NoRequest`。
5. **超时卸载**：`frame_index - frame_last_traversal > inactive_age`（默认 3 帧）且不属于
   `children_that_cannot_expire` ⇒ 卸该级 `node`（释放内存），保留 `filename` 以便重载。

**线程安全**：加载在 worker 线程（只读文件、建独立场景图），合并/卸载只在**主线程**（避免与收集/录制竞争）。

**异步不卡帧**：OSGB 瓦片动辄几 MB，同步加载必卡；异步 + 每帧最多合并 N 个（可配额度）。

## 5. `External` 重写

现有 `External`（`core/external.h`）是"双文件往返（ID 区间表 + 外链本体）"，**零消费者**，且与 glTF 2.1
External Assets（`files` + `externalAssets` + node.`externalAsset` 索引）**不同构**（仓内已判"很可能重写"）。

**重写口径**：
- 首期**不单独做 External**——`PagedLOD` 的 `database_path + filename` 已覆盖"外部文件引用"这一件事。
- `External` 类**保留但降级**为"通用外部引用容器"（无消费者前不接渲染路径），或后续按 2.1 External Assets
  重写（那是独立的"跨文件资产"能力，与 PagedLOD 的"瓦片分页"是两件事）。

## 6. 与 OSGB 的对接（下一步）

| OSGB（OSG） | asg |
|---|---|
| `osg::PagedLOD`（`center/radius/min/max/filename`） | `PagedLOD`（`bound/range/filename`） |
| `osgDB::DatabasePager` | `DatabasePager` |
| `.osgb` 二进制文件 | `asg::read` 经 **OSGB ReaderWriter**（下一步，自研 OSG 二进制解析 or 引 osg 库） |

**对接点**：OSGB ReaderWriter 读出的 `PagedLOD` 子树，直接映射成 asg 的 `PagedLOD`（不含几何重建，
由 ReaderWriter 建 `Geometry`）。**这是下一步的大工程**，本步只保证机制层可用（用 `.gltf` 瓦片自测）。

## 7. 分步（本步范围）

- **步 1**：`LOD` 节点（纯数据 + 选择语义 + `Bound`）；
- **步 2**：`PagedLOD` 节点（`LOD` 派生 + 每级文件名 + `database_path` + 运行时状态）；
- **步 3**：`DatabasePager`（收集 + 按需异步加载 + 超时卸载）；
- **步 4**（下一步）：OSGB ReaderWriter。

**判据**：步 1~3 完成后，用 `.gltf` 瓦片（`PagedLOD` 每级指向一个 `.gltf`）验证"靠近加载、远离卸载"；
OSGB 对接留待步 4。
