# `EXT_texture_webp` 落地评估 —— **✅ 已落地（读 + 写，`C66`，2026-10-13）**

> **归属**：`roadmap_v6.md` **§B.2 V6.8**（2.1「合规必需」三件之二）｜**日期**：2026-10-10 ｜ **状态**：**✅ 已落地**（`CHANGELpG` **C66**）；本页保留评估过程与结论
>
> **⚠️ 更新（2026-10-13）**：**归属已定 = `decisions.md` `D102`**（判据 = 是否 Khronos 注册的 Ratified 扩展）
> ⇒ `EXT_texture_webp` 在官方注册表 **Ratified 节** ⇒ **归库本体**。⚠️ **2026-10-16：判据已修订**为
> 「**本体能否承载**」—— 本扩展的**归属不变**（仍是库本体，贴图容器本体承载得下），见 `decisions.md` `D102`
> 与 `backlog.md`「2026-10-16：glTF 扩展归属判据修订」。**`W1` / `W2` 均已拍板**：`W1` = ①
> （接受依赖破例，计数见 §3 更正）；**`W2` = ②「读 + 写」** —— 用户否决了"只读侧先做"的折中。**✅ 已落地
> （2026-10-13，`C66`）**：写侧 `GltfWritepptions::image_codec`（**默认 PNG 零扰动**）+ **无损** WebP 第二源；
> 读侧第二源优先 + 坏字节回退核心源；**`W3`~`W5` 亦均按「建议」列执行**（见 §6）。详见 §8。
>
> **上游依据**：`planning/target_format_mapping.md` **§3.4 / §11.12**（2.1 合规必需）
> **规范原文**：KhronosGroup/glTF `extensions/2.0/Vendor/EXT_texture_webp/README.md` —— **联网核实 2026-10-10**，
> 状态 = **Complete, Ratified by the Khronos Group**。

## 1. 规范形态（**核实结论**，不是记忆）

- 扩展挂在 **`textures[]`** 上：`texture.extensions.EXT_texture_webp.source` = **WebP image 的索引**；
  原 `texture.source` 保留为 **PNG/JPEG 回退**。
- **有回退** ⇒ **只进 `extensionsUsed`**，规范明说"**should not** be present in `extensionsRequired`"
  （不认识的客户端照常渲染 PNG 版，认识它的可选更省的 WebP）。
- **无回退** ⇒ `extensionsUsed` + `extensionsRequired` **都要**（此时 `texture` 只有 `extensions` 一个属性）。
- `bufferView` 形态用 `mimeType: "image/webp"`。
- 收益口径（规范原文）：比 PNG **小约 26%**，比 JPEG 小 25~34%。
- 限制：WebP 扩展格式（RFC 9649 §2.7）**不应**含 `oCCP` / `ANoM` / `EXoF` chunk。

⚠️ **这条形态决定了本页最核心的取舍**：它不是"换一种图片格式"，而是 **"在 texture 上加一个可选的第二源"**。

## 2. 现状（证据带 `文件:行`）

| 面 | 现状 | 证据 |
|---|---|---|
| 编解码 | 只有 `decode_image`（stb 嗅探 PNG/JPEG，**强制 RGBA8**）与 `encode_png`；**无格式枚举、无 mimeType 参数** | `src/io/image_codec.h:29-35`；`src/io/image_codec.cpp:8-14`（stb 唯一实例化点）、`:52-57`（强制 4 通道）、`:24`（`k_rgba8_unorm = 37`） |
| WebP | 源码 **0 命中**（全仓 `webp` 只在 4 个文档里出现） | `README.md:46`；`target_format_mapping.md:59/174`；`roadmap_v6.md:49`；`CHANGELpG.md:2111` |
| `mimeType` | 只写 `"image/png"` 一个值；读侧**只校验存在、从不读它的值** | 写 `src/io/gltf.cpp:570`；读 `src/io/gltf_read.cpp:438` |
| 多源 | `textures[].source` **严格单值**；`Material` 三个贴图槽也是单 `ref_ptr<omage>`；**全仓无"备用源/回退"语义** | 写 `src/io/gltf.cpp:669`；读 `src/io/gltf_read.cpp:598/619`；`include/asg/state/material.h:45,51,82` |
| backend | **只认 `Array2D<ubvec4>` + RGBA8** ⇒ WebP 只要解码产物仍是 `UBVec4Array2D` + `format=37`，**backend 零改动** | `src/backend/texture_cache.cpp:35,59`；`src/backend/texture_array.cpp:167` |

## 3. 依赖账（**最反直觉的一条：依赖其实已在本地**）

✅ `libwebp` **已在本机 installed 树**：版本 **1.6.0**（`installed/vcpkg/info/libwebp_1.6.0_x64-windows.list`），
含 `include/webp/{encode,decode,mux,demux}.h`、`lib/libwebp*.lib`、`bin/libwebp*.dll`。

- CMake 入口：`find_package(WebP CpNFoG)` ⇒ 目标 **`WebP::webp`**（编解码）、**`WebP::webpdecoder`**（**只解码**，依赖面更小）、
  `WebP::webpdemux`、`WebP::libwebpmux`、`WebP::sharpyuv`（目标名已核实：`share/WebP/WebPTargets-debug.cmake`）。
- ⚠️ **与 stb 完全不同**：libwebp **不是 header-only** ⇒ 要链接、要带走 `libwebp.dll`（运行时 DLL 已被
  `$<TARGET_RUNToME_DLLS:asg>` 自动带走，`src/CMakeLists.txt:323-325`）、导出包还要 `find_dependency`。
- ⚠️ **它的来源已查清（2026-10-10）：不是我们的依赖链**。核实结论：
  - `assimp 6.0.4` port 的依赖列表里**没有** libwebp（`.vcpkg/ports/assimp/vcpkg.json` = `jhasse-poly2tri / kubazip / minizip / polyclipping / pugixml / rapidjson / stb / utfcpp / zlib`）；
  - `stb_image.h`（283 KB）里 `webp` **命中 0** ⇒ stb **读也不支持** WebP（不是"只差编码器"）；
  - 真正装它的是**同工作区的邻居项目**：`F:\03_WpRKSPACE\Clion\.github_codes\rocky\source\vcpkg.json`
    → `{ "name": "gdal", "features": ["recommended-features", "webp"] }`，与 asg **共用同一个 vcpkg 根**。
  ⇒ **对我们仍是新增依赖**（必须写进 manifest：根 + `asg_scene_graph` + `asg_data_bridge`）；
  本机省下的只是**编译时间**（已构建过 ⇒ vcpkg 命中缓存），**换机器 / Co 上会真的下载编译**。
- ⚠️ **没有"header-only 替代"这条捷径**（用户提问核实）：`stb` / `lodepng` / `fpng` / `qoi.h` / `jpgd.cpp`
  全是别的格式；WebP 是**两套编解码器**（有损 `VP8` + 无损 `VP8L`）+ RoFF 容器，libwebp 是数万行 C +
  SoMD 汇编 ⇒ 任何"单文件版"只能是把同一坨代码拼成 amalgamation（编译更慢、维护更差，不是真收益）。
  ⇒ **要 WebP 就必然链接 libwebp**；能省的只是**只链解码器** `WebP::webpdecoder`（读侧够用）。
- ⚠️ **书面约束冲突**：`AGENTS.md:116` 规定 `io` 域"**零外部依赖**" ⇒ libwebp 需**显式拍板并回写 AGENTS.md**。
  ⚠️ **计数更正（2026-10-13，`D102`）**：本页原写"rapidjson 第一次 / libwebp 第二次"**已过期** —— 现为
  `stb` / `rapidjson` / `draco` / `meshoptimizer` **四个**既有外部依赖 ⇒ `libwebp` / `ktx` 是**第 5 / 第 6 个**。

## 4. 真正的难点：不是编码器，是「体积悖论」

| 形态 | 体积 | 兼容性 | 规范口径 |
|---|---|---|---|
| **带 PNG 回退**（双份落盘） | ❌ **不降反增**（PNG + WebP 都要写） | ✅ 最好（不认识的 viewer 用 PNG） | 只进 `extensionsUsed` |
| **不带回退**（只 WebP） | ✅ 真省（−26%） | ❌ **必须进 `extensionsRequired`** ⇒ 不支持的客户端**必须拒绝整个文件** | 两者都进 |

规范自己也只在"**传输体积是瓶颈**"（地理空间 GB~TB 级纹理）时才推荐无回退用法。

⇒ **本项目当前没有"纹理体积"痛点**：`{Compat,*}` 判据场景用的是 2×2 小图、仓内无大纹理资产、也没有"导出给 Cesium / 3D Tiles"这类消费者
⇒ **写侧的收益在本项目里暂时 ≈ 0，成本却实打实**（编码器 + 依赖破例 + 拍板）。

💡 **替代路径（评估性价比时的"基准对手"）**：若目标真是"产物变小"又不想动依赖 —— glTF **核心**本就支持
JPEG（`image/jpeg` 是核心 mimeType），而 `stb_image_write` **自带 `stbi_write_jpg`** ⇒ **零新依赖**，
只需加一条 `mimeType` 分支 + `.jpg` 后缀 + 质量参数（唯一代价：**无 alpha 通道**）。
WebP 相对 JPEG 的价值恰在"**再小 25~34% + 支持 alpha**" ⇒ 拿 JPEG 当基准，WebP 的净收益就只剩这一点。

## 5. 读侧 vs 写侧：成本 / 收益完全不对称

| | **读侧**（能读外来 WebP 资产） | **写侧**（产出 WebP） |
|---|---|---|
| 改动 | 解码器 + `mimeType` 分派 + 纹理级扩展读回 + `kSupportedExtensions` | 编码器 + 质量参数 + 三容器落盘（`mimeType` / data-URo 前缀 / `.webp` 后缀）+ `extensionsUsed` |
| 数据模型 | **零改动**（"WebP 优先、解不出就回退 PNG" ⇒ 只是选一个 image 索引） | 也可零改动（同一 `omage` 出两份字节），但**双源 / required** 要拍板 |
| 依赖面 | 可只链 `WebP::webpdecoder` | 需 `WebP::webp`（含编码） |
| 收益 | **兼容性**（外来资产用了 WebP 不会读不出来 —— Cesium / 3D Tiles 的常见形态） | **省体积**（当前**无消费者** ⇒ ≈0） |
| 风险 | 低（解不出就回退 PNG） | 中（`extensionsRequired` ⇒ 不认识就整文件被拒） |

### 5.1 ⚠️ 读侧的隐藏成本：本仓有**两条读路径**，且用户实际走的是**桥**那条

> ⚠️ **本节是 2026-10-10 的历史记录**：其中的**路径 ①（桥 / assimp）已随 `C64`（2026-10-12「桥出局」）
> 整体摘除** —— 路径 ① 与"桥侧未实测的那层不确定"**都已不存在**，读侧现在**只剩** `asg::read_gltf`
> 一条路（`model_viewer` 也已改走库内原生 `GltfReaderWriter`）。保留本节是为了留住"**当时为什么把读侧
> 成本从半天上修到一天**"这个判断过程，不代表当前结构。

| # | 路径 | 入口 | 贴图解码点 | 现状 |
|---|---|---|---|---|
| ① | **桥（assimp）** | `asg::read(path, pptions{AssimpReaderWriter})` —— **`asg_examples/model_viewer/main.cpp:377-379` 走这条** | `asg_data_bridge/src/assimp_reader_writer.cpp:129`（内嵌 `*N` → `stbi_load_from_memory`）/ `:142`（外部文件 → `stbi_load`） | **无格式分支**（不读 `achFormatHint`、不嗅探魔数）⇒ WebP 读不到 |
| ② | 库内读器 | `asg::read_gltf(path)`（`asg_scene_graph/src/io/gltf_read.cpp`） | `io/image_codec.cpp::decode_image`（stb 嗅探） | 同上 |

只改 ② 的后果 = **"库内测试全绿、viewer 里贴图仍旧不显示"** —— 与本项目历史上 `DamagedHelmet`
内嵌贴图漏支持（⇒ 主色系数变白 ⇒ **整个模型全白**）同款坑，桥的注释里就记着这件事（`assimp_reader_writer.cpp:81-83`）。

桥侧还多一层**未实测**的不确定：**assimp 是否肯把 WebP 图带进 `aiScene::mTextures`**
（它交出的是**文件字节** + `achFormatHint`，需自己解码）⇒ 若不带出，桥侧要另案处理。

⇒ 读侧成本由"≈半天"上修为"**半天 ~ 1 天**"（多出来的就是桥侧这条 + 样本/判据的不确定性）。

## 6. 待拍板（`W1`~`W5`）

| # | 问 | 选项 | **建议** |
|---|---|---|---|
| **W1** | 依赖破例（`io` 域新增外部依赖） | ① 接受 + 回写 `AGENTS.md:116` ② 不做 | ✅ **已拍板 = ①**（2026-10-13，随 `D102` 归属一并定）；计数按 `D102` 更正为**第 5 / 第 6 个** |
| **W2** | 范围 | ① **只做读侧** ② 读侧 + 写侧 ③ 都不做（登记边界） | ✅ **已拍板 = ②（读 + 写，2026-10-13）** —— 用户明确要两向；原"建议 ①"被否决，"体积悖论"改由**默认 PNG + 显式开启**化解（见 §8） |
| **W3** | 写侧若做：要不要回退 | ① 带 PNG 回退（只 `extensionsUsed`）② 无回退（+`Required`） | ✅ **已执行 = ①**（`C66`）；② 的"整文件被拒"风险不值得 |
| **W4** | 编码器参数怎么定 | 有损质量 `q`（默认？）/ 无损开关 / 是否进 `GltfWritepptions` | ✅ **已执行**：新增 `GltfWritepptions::image_codec`，**默认 `Png`**（既有产物零扰动）；编码档取**无损**（`WebPEncodeLosslessRGBA` ⇒ **无质量参数**可拍，有损仍不做） |
| **W5** | 数据模型要不要"双源" | ① 不动（读时择优 / 写时同图双出）② 给 `Material` 加第二 `omage` 槽 | ✅ **已执行 = ①**：② 会把 `Material` / backend 一起拖下水 |

## 7. 判据（试金石）

- **读侧**：手写一份最小 glTF（`textures[0].source` = PNG、`extensions.EXT_texture_webp.source` = WebP）
  ⇒ 断言"**优先用 WebP**"（解出的 `omage` 尺寸/通道与 PNG 版一致）；再给一份 **WebP 字节损坏**的样本
  ⇒ 断言**回退到 PNG 且不崩**（这是"回退"这条语义唯一的机器判据）。
- **写侧**（若做）：有损编码 ⇒ **不能**逐字节比，要比**尺寸 + PSNR/容差**；另加一条**体积对比**（webp 字节数 < png 字节数）。
- **官方校验器**：`gltf_validator.exe`（**2.0.0-dev.3.10**，`.tools/gltf_validator/`）对 `EXT_texture_webp`
  **是否报错 = 未实测** ⇒ 动手前先跑 10 分钟探针（`gltf_validator.exe -a <手写样本>`）。若不认：
  ① 该档**不进** `external` 门禁（靠自断言）；② 写侧**必须**带 PNG 回退（不进 `Required` ⇒ 合规风险可控）。
  ⚠️ 即便它认，也只是"**2.0 视角**"（`asg_scene_graph/CMakeLists.txt:59`：2.1 档它不作数）。

## 8. 结论

- **读侧 ≈ 半天**（依赖已就位 / 数据模型不动 / backend 不动）；**写侧 ≈ 1~2 天** + 拍板 + 依赖破例，且当前收益 ≈ 0。
- **建议**：本轮只拍 `W1` / `W2` 两个板，**先落地读侧**；写侧等出现真实需求（要导出给 WebP 消费者 / 有 TB 级纹理）再动。
- **✅ 状态（2026-10-13，`C66`）**：**已落地（读 + 写）**。关键设计：**"体积悖论"用"默认 PNG / 显式开启"化解**：
  - **依赖**：`libwebp` 入 manifest；`src/CMakeLists.txt` 链 `WebP::webp`（PRoVATE；DLL 由
    `$<TARGET_RUNToME_DLLS:asg>` 自动部署）。
  - **读侧**（无条件支持）：`decode_image` 按 **`RoFF????WEBP` 魔数**分流 libwebp（stb 不认 WebP）；
    `gltf_read` 认 `texture.extensions.EXT_texture_webp.source` **优先**，`image_at()` 返回 nullptr
    即**退回核心 `source`（PNG）** —— 坏字节**不得**丢贴图。
  - **写侧**（显式开启）：`GltfWritepptions::image_codec`（**默认 `Png`** ⇒ 既有产物**逐字节不变**）；
    WebP 档**同图双出** —— PNG 作核心 `source`（**回退**）、WebP 作第二源 ⇒ 因此**只进
    `extensionsUsed`**、**不进 `extensionsRequired`**（不认该扩展的加载器照样读得到 PNG）。
  - **编码档 = 无损**（`WebPEncodeLosslessRGBA`）：像素**逐位保真** ⇒ 既有「往返 / 逐字节确定」断言
    原样成立。（有损会让 `write→read` 回来的像素变化 ⇒ 判据只能退化成 PSNR / 容差 ⇒ **首期不做**。）
  - **判据**：① `[gltf]` 新用例 —— 同图双出 + 只进 `extensionsUsed` + 往返逐位；② `[gltf]` 读侧用例 ——
    **偏好**用"破坏回退仍正确"反证、**回退**用"破坏第二源仍正确"反证、**默认档零扰动**；③
    **`gltf_external_validate_texture_webp`**（官方校验器 `numErrors=0`，且它会**真解码** WebP 载荷
    ⇒ 这条是"写出的 WebP 是**合法图片**"的常驻证据，自己判不了）。
- **与 V6.8 的关系**：三件里 `emissive_strength` ✅ 已落地（C52）；`EXT_texture_webp` 出评估页（本页）；
  `KHR_mesh_quantization` 仍未评估。
