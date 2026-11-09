# OSGB 读取评估（引 OSG · 单列库形态）

> **性质**：**评估页**（`roadmap_v8.md` B.3 的解析层；用户 2026-10-29 拍板"引 OSG"）。
> **参考**：`vsg-dev/osg2vsg`（OSG → VSG 的单向 adapter，架构范本）、`osgDB::readRefNodeFile`、OSG 3.6.5 源码。
> **样本**：`D:\01_GEO_DATA\04_OSGB\黄陵\Data`（ContextCapture 倾斜摄影，`Tile_+NNN_+NNN/*.osgb` + `.dasinfo`）。

## 1. 结论先行（回应用户的"编译复杂度 / 体积 / 单列"顾虑）

| 问题 | 结论 |
|---|---|
| 单列项目能不能注册到桥？ | **能**。`asg::ReaderWriter` 是公共抽象基类，`IoOptions::add()` 是公共 API ⇒ 独立库继承 `ReaderWriter` + 用户 `add()` 即可，**不需要进主库** |
| 引 OSG 会不会拖垮主库编译？ | **不会**。OSG 只在独立库 `asg_osgb` 编译；主库 `asg_scene_graph` **零 OSG 依赖** |
| 不用 OSGB 的用户要不要背 OSG？ | **不要**。不构建/不链接 `asg_osgb` 即可（可选组件） |
| 代价 | 多一个目标（`asg_osgb`）+ 用户显式 `add()` 注册 + `DatabasePager` 加一个注册入口 |

**结论：单列库 `asg_osgb` 是正解**——既引了 OSG（复用其成熟解析），又不污染主库。

## 2. 为什么"单列项目能注册到桥"

```
asg::ReaderWriter（公共基类，include/asg/io/reader_writer.h，ASG_API）
        ▲ 继承
ReaderWriterOSGB（在 asg_osgb 独立库里）
        │ 实例
IoOptions::add(ref_ptr<ReaderWriter>)   ← 公共 API（io_options.h）
        │
asg::read("x.osgb", options) → 遍历 options->reader_writers → ReaderWriterOSGB::read()
```

**关键**：`ReaderWriter` 是纯接口（`read/write` 虚函数），**不是** asg 主库内部私有类。任何链接了 asg 公共头的库都能实现它。注册动作在**用户侧**（`options->add(...)`），不在库内部。

## 3. 架构（主库零 OSG）

```
asg_scene_graph（主库）
   └─ 不依赖 OSG；已有 GltfReaderWriter / PagedLOD / DatabasePager

asg_osgb（独立库/仓，可选）
   ├─ 依赖：asg 公共接口 + OSG（osgDB + osgdb_osg 插件）
   ├─ ReaderWriterOSGB : asg::ReaderWriter
   │     read(.osgb) → osgDB::readRefNodeFile(file) → osg::Node
   │                → 映射（osg::Node → asg::Node）
   └─ 映射层：图像 / 状态 / 几何 / 场景图（见 §5）

用户程序
   auto options = IoOptions::create();
   options->add(GltfReaderWriter::create());
   options->add(ReaderWriterOSGB::create());   // 来自 asg_osgb
   asg::read("Tile.osgb", options);
```

### `DatabasePager` 的配套（小改）

`DatabasePager` 现在内部 `options_` 只注册了 `GltfReaderWriter`。要让分页加载 `.osgb`，需加一个入口：

```cpp
void DatabasePager::add_reader_writer(ref_ptr<ReaderWriter> rw) { options_->add(std::move(rw)); }
```

Viewer/示例启动时 `pager.add_reader_writer(ReaderWriterOSGB::create())` 即可。**这是"单列库"唯一的库内改动（很小）**。

## 4. OSG 体积 / 编译复杂度隔离

| 顾虑 | 现状 / 对策 |
|---|---|
| OSG 体积大（几十 MB） | 只在 `asg_osgb` 里；OSG 的 dll/`osgdb_osg` 插件随该库部署，主库 exe 不带 |
| 编译慢 | `asg_osgb` 独立编译；主库 CI 不构建它（可选开关 `ASG_BUILD_OSGB`） |
| vcpkg 拉 OSG 影响主链 | `asg_osgb` 自带 `vcpkg.json`（`open-scene-graph`），或主 `vcpkg.json` 加但只该目标链接 |
| 插件路径（`osgdb_osg.dll`） | `asg_osgb` 初始化时设 `OSG_LIBRARY_PATH`（或 `osgDB::Registry` 的库路径），把插件定位到部署目录 |

## 5. 映射层范围（照 `osg2vsg` 的分层，目标换成 asg）

| 层 | OSG → asg | 首期 |
|---|---|---|
| 图像 | `osg::Image` → `asg::Image`（含 origin 翻转、像素格式） | ✅ |
| 状态 | `osg::StateSet`/`Material` → `asg::Material`/`Sampler`（双面/混合/纹理） | ✅ 子集 |
| 几何 | `osg::Geometry`（DrawArrays/DrawElements*）→ `asg::Geometry`（顶点/索引/UV/法线） | ✅ |
| 场景图 | `Group`/`Geode`/`MatrixTransform`/`LOD`/`PagedLOD` → asg 对应 | ✅ |
| 不做（首期） | 文字/粒子/动画/RTT/ClipNode/复杂 StateSet 扩展 | ❌ 跳过 + warn |

**`PagedLOD` 是 asg 的优势**：osg2vsg 要把 osgb→vsgb 两遍式落盘（VSG 的 PagedLOD 只认 vsgb）；**asg 的 `PagedLOD.filename` 直接指 `.osgb`**（`DatabasePager` 调 `asg::read`），**不需要转 vsgb、不落盘**。

## 6. 分步（建议）

1. **步 1**：`asg_osgb` 骨架 + `ReaderWriterOSGB`（`read` → `osgDB::readRefNodeFile` → 只映射 `Group`/`Geode`/`Geometry` 最小子集），能读出第一个瓦片的三角网；
2. **步 2**：补状态层（材质/纹理/双面/混合）；
3. **步 3**：`PagedLOD`/`LOD` 映射 + `DatabasePager::add_reader_writer`，跑通"近加载/远卸载"；
4. **步 4**：覆盖率提升（按样本实测缺什么补什么）。

## 7. 风险

| 风险 | 说明 |
|---|---|
| OSG 插件路径 | `osgdb_osg.dll` 必须在 `osgDB::Registry` 能找到；否则 `readRefNodeFile` 返回空 |
| OSG 版本/ABI | 固定 3.6.5；不同版本的序列化差异由 OSG 自己处理（我们只吃 `osg::Node`） |
| 映射覆盖 | 倾斜摄影的 `StateSet` 可能含未映射属性（`PolygonMode`/`TexEnv` 等）⇒ 首期跳过 + warn，画面可能不完全一致 |
| 线程安全 | `osgDB::readRefNodeFile` 在 `DatabasePager` 的 worker 上调用 ⇒ 需确认 OSG 的线程安全（osgDB 读不同文件一般可并行，但共享 Registry 需注意） |

## 8. 与既有决策的关系

- **不碰主库**：`asg_scene_graph` 零 OSG 依赖，`vcpkg.json` 主清单不加 OSG。
- **复用已做能力**：`PagedLOD`/`LOD`/`DatabasePager` 本会话已落地，`ReaderWriterOSGB` 接上即可。
- **参考 `osg2vsg`**：那是"OSG → 另一套场景图"的官方范本，映射分层直接借鉴（目标从 vsg 换成 asg）。
