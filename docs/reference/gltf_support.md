# glTF 支持清单（核心规范 + 扩展）

> **性质**：**事实速查** —— asg **当前**对 glTF 2.0 / 2.1 的支持面（能吃什么、不能吃什么、缺的靠什么补）。
> **与相邻文档的分工**：
> - **本页** = 现状清单（支持 / 暂不支持 / 边界）；
> - `planning/target_format_mapping.md` = 能力映射与分期（逐项 1/2/3 期 + 深坑评估）—— **细节以它为准**；
> - `planning/roadmap_v6.md` = 排期；`decisions/backlog.md` = 未决项与**触发条件**；
> - `decisions/decisions.md` **`D102`**（⚠️ 2026-10-16 修订）= 扩展**归属判据**（默认归库本体）。
> **快照日期**：2026-10-16（源码 = 现行 `HEAD`；Khronos 注册表 = 同日联网核）。
> **图例**：✅ 已支持｜🟡 部分 / 有前提｜❌ 不支持

## 1. 一句话结论

**读侧覆盖面明显大于写侧**：读能吃 **External / GLB v2 / Embedded data URI** 三容器 + 量化 / `sparse` / 交错 / Draco / meshopt + **12 个扩展**；写侧只产 External / Embedded / Binary 三容器 + **6 个扩展**（**一律只进 `extensionsUsed`**）。
**明确不读**：动画 / 蒙皮 / morph / `TANGENT` / `TEXCOORD_1+` / 正交相机 / 点线图元。

---

## 2. 核心规范

### 2.1 容器与 buffer

| 项 | 读 | 写 | 备注 |
|---|---|---|---|
| `.gltf` + 旁路 `.bin` | ✅ | ✅ | 写侧 `container = External`（默认） |
| `.glb`（**v2**） | ✅ | ✅ | 容器嗅探按 `glTF` 魔数 |
| Embedded Data URI（`;base64,`） | ✅ | ✅ | 读侧**百分号编码**不认（fail-closed） |
| 2.1 `Packaged`（虚拟 `files`） | ❌ | ❌ | 写侧显式拒绝；见 `roadmap_v6.md` `V6.10` |
| **GLB v3**（64 位容器） | ❌ | ❌ | 读 / 写均拒绝；`V6.10` |
| 多 `buffers[]` | ✅ | 🟡 | 读侧逐个解析，但**仅 0 号**可用 GLB BIN chunk |
| `byteLength` 越界 / `byteOffset` 越界 | ❌ 拒绝 | — | 两级判定 |

### 2.2 几何与顶点（`accessors` / `bufferViews` / `meshes`）

| 项 | 读 | 写 | 备注 |
|---|---|---|---|
| `componentType`（BYTE / UBYTE / SHORT / USHORT / UINT / FLOAT） | ✅ | 🟡 | 写侧属性仅 **FLOAT**、索引仅 **USHORT / UINT** |
| `type`（SCALAR / VEC2 / VEC3 / VEC4） | ✅ | 🟡 | 写侧属性仅 VEC2 / VEC3 / **VEC4**（后者**只**用于逐实例 `ROTATION`，`C104`） |
| `normalized` 反量化 | ✅ | ❌ | 写侧量化属 `V6.8` ③（无消费者） |
| `sparse` accessor | ✅ | ❌ | 补丁索引越界 ⇒ 拒绝 |
| 交错属性（`byteStride`） | ✅ | ❌ | 读侧缺省 = 紧凑 |
| `VEC4` 顶点色 | 🟡 | ❌ | 读侧**取前三分量**（alpha 丢弃） |
| 属性集 | 🟡 | 🟡 | 读：`POSITION` / `NORMAL` / `TEXCOORD_0` / `COLOR_0`；**`TANGENT`、`TEXCOORD_1+` 不读**（TBN 走 `ddx/ddy`，`planning/normal_ao.md` `B` 路线）｜写：`POSITION` / `NORMAL` / `TEXCOORD_0` / `COLOR_0` |
| `mode` | 🟡 | ❌ | 读：`TRIANGLES` + `STRIP`/`FAN` 三角面片化；`0~3`（点 / 线）**跳过**。写：恒 TRIANGLES，不写该键 |
| 多 `primitives` | ✅ | ✅ | 读：逐个建 `Geometry`，>1 包一层 `Group`；多 primitive 的 `extras` 无 1:1 落点 ⇒ 忽略 + warn |
| 缺 `NORMAL` 补法线 | ✅ | — | `GltfReadOptions::missing_normal` = `None`(默认) / `Smooth` / `Flat` |
| `KHR_draco_mesh_compression` 几何 | ✅ | ❌ | 属性 + 拓扑在 Draco 流内 |
| `EXT_meshopt_compression` 视图 | ✅ | ❌ | `bufferView` 级透明解压 |

### 2.3 图片 / 采样器 / 纹理

| 项 | 读 | 写 | 备注 |
|---|---|---|---|
| `images` 三承载 | ✅ | ✅ | 外部文件 / 自身 data URI / `bufferView` + `mimeType`（**mimeType 必填**） |
| 像素格式 | 🟡 | 🟡 | 统一 **RGBA8**；解码按**魔数**分流（WebP / KTX2 / 其余 stb） |
| `samplers`（mag/min filter、wrap S/T） | ✅ | ✅ | 枚举**白名单**校验；mipmap 变体降级为非 mipmap + warn；W 轴按 U 处理 |
| `textures` 第二源 | ✅ | ✅ | `KHR_texture_basisu` → `EXT_texture_webp` → 核心 `source` **回退**（解码失败也回退） |
| 每材质多采样器 | ❌ | — | 材质只挂一个采样器，冲突保留先取到的 + warn |

### 2.4 材质

| 字段 | 读 | 写 |
|---|---|---|
| `pbrMetallicRoughness`（`baseColorFactor` / `metallicFactor` / `roughnessFactor` / `baseColorTexture` / `metallicRoughnessTexture`） | ✅ | ✅ |
| `emissiveFactor` / `emissiveTexture` | ✅ | ✅ |
| `normalTexture`(+`scale`) | ✅ | ✅（`scale ≠ 1` 且非 NaN 才写，**负值照写**） |
| `occlusionTexture`(+`strength`) | ✅ | ✅（`strength ≠ 1` 且合法才写） |
| `doubleSided` | ✅ | ✅ |
| `alphaMode` / `alphaCutoff` | ✅ | ✅（未知串 ⇒ OPAQUE + warn；`cutoff = 0.5` 不写） |
| `extras` | ✅ | ✅ | D94 通道；保留键 `_asg_uuid`（`Native` 档） |
| 自定义 shader / 各向异性 | — | ❌ 忽略 + warn |
| `clearcoat` / `ior` / `specular` / `transmission` / `volume` / `iridescence` / `anisotropy` / `dispersion` | ❌ | ❌ | 见 §3.2 |

### 2.5 场景图 / 节点 / 相机

| 项 | 读 | 写 | 备注 |
|---|---|---|---|
| `nodes` 变换 | ✅ | ✅ | `matrix` **或** TRS；同时出现按 `matrix` + warn；写侧非恒等才写 |
| `children` / `mesh` 引用 | ✅ | ✅ | 叶子带 `children` ⇒ 忽略 + warn；环检测在册 |
| `scenes[]` / `scene` | ✅ | ✅ | 读写均支持；写侧产**单根** scene；多根读侧包一层 `Group` |
| `cameras[]` | 🟡 | 🟡 | **仅对称 `perspective`**；读侧 `zfar` 必填（缺 ⇒ 忽略该相机）、写侧正交 / 偏心 / 抖动跳过 |
| 动画 / 蒙皮 / morph | ❌ | ❌ | 源码无解析分支，见 `include/asg/io/gltf.h:222` |
| `KHR_node_visibility`（节点显隐） | ✅ | ✅ | `visible=false` ⇔ 清 `mask_visible`；`Node::mask` **其余 63 位不落盘** |
| `EXT_mesh_gpu_instancing`（实例化，**节点级**） | 🟡 | 🟡 | 见 §3.1：读侧**展开**成 N 个 `MatrixTransform`（数据无损、画面正确）；写侧**反向折叠**（≥ 2 个"单子节点且同几何"的变换）。⚠️ **读侧仍产出展开形态**（N 次提交）：`asg::InstancingNode`（`C105`）+ 四端 GPU 实例化渲染（`C106`/`C107`）已就绪，但 glTF 读器**尚未接** `InstancingNode` 产出 —— "读侧产 `InstancingNode`（含自定义 shader 回退策略）"是后续项，见 `planning/instancing.md` §10 |

---

## 3. 扩展清单

### 3.1 已支持

| 扩展 | 读 | 写 | 依赖 | 备注 |
|---|---|---|---|---|
| `KHR_lights_punctual` | ✅ | ✅ | — | 三型灯；读侧灯节点只认 TRS，`range` 不写，`AmbientLight` / 环境图**无落点** ⇒ 跳过 + warn |
| `KHR_materials_emissive_strength` | ✅ | ✅ | — | 值折进系数，不加顶点 / 槽位 |
| `KHR_node_visibility` | ✅ | ✅ | — | |
| `EXT_texture_webp` | ✅ | ✅ | `libwebp` | 写侧**无损**档；第二源 + PNG 回退 |
| `KHR_texture_basisu` | ✅ | ✅ | `ktx` | 编码 **UASTC + Zstd（有损）** ⇒ 往返只判尺寸 + 容差；宽高须 **4 的倍数**；无需 `basisu` 端口 |
| `KHR_draco_mesh_compression` | ✅ | ❌ | `draco` | |
| `EXT_meshopt_compression` | ✅ | ❌ | `meshoptimizer` | |
| `KHR_mesh_quantization` | ✅ | ❌ | — | 无独立解码，靠 accessor 通用反量化 |
| `KHR_texture_transform` | 🟡 | ❌ | — | **解析入库**（`Material` 上 7 个通道），**着色层未消费**（评估页 `planning/texture_transform.md`，待拍板 `TT1`~`TT4`） |
| `KHR_materials_unlit` | 🟡 | ❌ | — | 置 `Material::unlit`，着色层未消费 |
| `KHR_materials_sheen` | 🟡 | ❌ | — | 因子 / 贴图入库，着色层未消费 |
| `EXT_mesh_gpu_instancing` | 🟡 | 🟡 | — | v6 `V6.5` **步 1（路线 C）**：读侧按逐实例 `TRANSLATION`/`ROTATION`/`SCALE` **展开**成 N 个 `MatrixTransform`（消掉真实资产的"硬拒"）；**缺失属性 = 单位变换**；写侧**反向折叠**回扩展 + `extensionsUsed`。⚠️ 读侧**仍展开**（N 次提交）：`InstancingNode` 的四端渲染已就绪（`C106`/`C107`），但读器未产出它（见 §2 表）；`_COLOR_0` 等私货属性忽略 |

> 写侧扩展**全部进 `extensionsUsed`、一律不进 `extensionsRequired`**（写侧从不产出 `required`）；顺序固定字母序。

### 3.2 官方 **Ratified** 里我们**还不支持**的（2026-10-16 注册表快照）

| 扩展 | 缺口性质 |
|---|---|
| `KHR_materials_clearcoat` / `ior` / `specular` / `anisotropy` / `iridescence` / `dispersion` / `transmission` / `volume` | 材质模型扩展（现 F0 硬编码 0.04）；映射见 `target_format_mapping.md` §3.2 |
| `KHR_materials_variants` | 变体集（需交互层，`backlog.md` 方向性登记） |
| `KHR_animation_pointer` | 动画驱动（**前置 = 动画系统**，现完全不做） |
| `KHR_gaussian_splatting` | 高斯泼溅（3DGS 载体，新入 Ratified） |
| `KHR_interactivity` | 交互行为图（规范在独立文档） |
| `KHR_node_hoverability` / `KHR_node_selectability` | 节点可交互标注（需交互层） |
| `KHR_xmp_json_ld` | XMP 元数据（可用 `extras` 顶上，见 `target_format_mapping.md` §12） |
| `EXT_mesh_gpu_instancing` | ✅ **方案已定**（`V6.5`，`I1`~`I5` 2026-10-16 拍定）⇒ **仅差实现**：先跑 `I0` 探针，再按 `planning/instancing.md` §10 分期 |

### 3.3 其他注册表节（Multi-Vendor / In-progress）

| 节 | 项 | 状态 |
|---|---|---|
| Multi-Vendor | `EXT_lights_ies` / `EXT_lights_image_based` / `EXT_mesh_manifold` | ❌ 未做（asg 有 IBL 渲染，但 glTF **落盘**面缺，见 `target_format_mapping.md` §3.10） |
| In-progress | `KHR_physics_rigid_bodies` / `KHR_collision_shapes` / `KHR_materials_diffuse_transmission` / `KHR_materials_subsurface` / `KHR_texture_procedurals` / `KHR_texture_video` / `KHR_accessor_float64` / `KHR_audio_graph` 等 | ❌ 未做（**未批准不进**：`AGENTS.md` §1.6「无消费者不补」） |
| Vendor | `ADOBE_*` / `AGI_*` / `CESIUM_primitive_outline` / `MSFT_*`（lod、packing、texture_dds）/ `MPEG_*`（9 项）/ `NV_materials_mdl` / `GODOT_single_root` / `FB_geometry_metadata` / `GRIFFEL_bim_data` | ❌ 未做（厂商私有，按需再谈） |

### 3.4 未注册但生态有共识的

| 项 | 状态 | 依据 |
|---|---|---|
| `EXT_texture_avif` | ❌ 未做｜**归属 = 库本体** | Khronos 注册表**五节零命中**，`extensions/2.0/Vendor/` 目录**也没有**（three.js 注释里的链接已 404）；但 three.js / Babylon.js / `glTF-Transform` 均实现 ⇒ **事实通用名，无规范文本**。支持需 `libavif`（+ `dav1d` 或 `aom`）。触发条件见 `decisions/backlog.md`「2026-10-13 图片容器类扩展的归属」§D |

---

## 4. 「用了桥（assimp）之后能支持什么」——**目前的答案是：不能**

两条口径必须分开（`decisions.md` `D102`，2026-10-16 修订）：

1. **glTF 扩展一律归库本体**（默认），不看是否 Ratified —— 所以**不存在"某个 glTF 扩展靠桥来支持"的情况**；桥重启也**不会**替你实现扩展。
2. 桥的地盘只剩**非 glTF 格式的多格式解析**：

| 能力 | 现状 | 恢复条件 |
|---|---|---|
| `.obj` / `.fbx` / `.dae` / `.3ds` / `.ply` / `.stl` 导入 | ❌ **桥已整体摘除**（`C64`，只剩占位仓、不产出 target） | 重启桥：见 `decisions/backlog.md`「2026-10-12：数据桥**已摘除**（`C64`）」的前置条 |
| 模型加载的正路 | ✅ 库内原生 `GltfReaderWriter`（**只吃 glTF**） | — |

> 即：**要新增格式 = 要么扩库内读器（glTF 家族），要么重启桥（非 glTF）**；扩展本身永远在库里做。

---

## 5. 依赖矩阵（glTF 路径）

| 依赖 | 职责 | 可见性 | 备注 |
|---|---|---|---|
| `rapidjson` | glTF JSON 层 + `extras` 桥 | **PUBLIC** | 唯一因 `extras.h` 签名而泄露的依赖 |
| `stb` | PNG / JPEG 编解码（+ HDR / PNG 落盘） | PRIVATE | header-only，**全项目唯一实例化点** `image_codec.cpp` |
| `libwebp` | `EXT_texture_webp` 编解码 | PRIVATE | 非 header-only ⇒ 要链接（DLL 自动部署） |
| `ktx`（libktx） | `KHR_texture_basisu`（KTX2 + UASTC / ETC1S） | PRIVATE | 无需 `basisu` 端口 |
| `draco` | `KHR_draco_mesh_compression` 解压（读） | PRIVATE | |
| `meshoptimizer` | `EXT_meshopt_compression` 解压（读） | PRIVATE | |

---

## 6. 验收与门禁（指针）

- **单测**：`asg_scene_graph/tests/io/gltf_test.cpp`，31 个 `[io][gltf]` 用例（往返 / 容器档位 / 纹理双源 / 量化 / `sparse` / 交错 / 三角面片化 …）。
- **外部判据**：官方 Khronos glTF-Validator（`external` 组 **13** 例：`gltf_external_validate*`、`_glb`、`_lights`、`_textures`、`_texture_webp`、`_embedded`、`_camera`、`_visibility`、`_emissive`、`_occlusion`、`_normal`、**`_instancing`**、`_negative`）；需顶层 `ASG_GLTF_VALIDATOR`。
- **门禁规模**：全量 **113**（`gpu` 90 + 非 GPU 23）—— 详见 `docs/verification/README.md` §6。

## 7. 权威源指针

| 想要的东西 | 去哪 |
|---|---|
| 逐项能力映射 / 分期 / 深坑 | `planning/target_format_mapping.md` |
| 排期与批次 | `planning/roadmap_v6.md`（`V6.8` 2.1 合规三件 / `V6.9` 材质贴图 / `V6.10` 容器 / `V6.11` 读侧补强） |
| 未决项与触发条件 | `decisions/backlog.md` |
| 扩展归属判据 | `decisions/decisions.md` **`D102`**（2026-10-16 修订） |
| 单扩展评估页 | `planning/texture_webp.md` · `texture_basisu.md` · `texture_transform.md` · `normal_ao.md` · `instancing.md` · `gltf_export_modes.md` |
| 源码 | `src/io/gltf_read.cpp`（读）· `src/io/gltf.cpp`（写）· `include/asg/io/gltf.h`（API 与选项） |
