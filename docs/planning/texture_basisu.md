# `KHR_texture_basisu`（KTX2 / Basis Universal）落地评估 —— **✅ 已落地（读 + 写）**

> **归属**：`roadmap_v6.md` **§B.2 `V6.8`**（2.1「合规必需」三件之三）｜**日期**：2026-10-13 ｜ **状态**：**✅ 已落地**，`CHANGELOG` **C67**
>
> **归属依据**：`decisions.md` **`D102`**（判据 = 是否 Khronos 注册的 Ratified 扩展）⇒ `KHR_texture_basisu`
> 在官方注册表 **Ratified 节** ⇒ **归库本体**（与 `EXT_texture_webp` 同一处置，见 `planning/texture_webp.md`）。
> ⚠️ **2026-10-16：判据已修订**为「**本体能否承载**」（本扩展**归属不变**），见
> `backlog.md`「2026-10-16：glTF 扩展归属判据修订」。
>
> **上游依据**：`planning/target_format_mapping.md` **§3.6**
> **规范原文**：KhronosGroup/glTF `extensions/2.0/Khronos/KHR_texture_basisu/README.md` —— **联网核实 2026-10-13**，
> 状态 = **Complete, Ratified by the Khronos Group**。

## 1. 规范形态（核实结论）：与 WebP **同构**，但有**一处关键差异**

| | `EXT_texture_webp` | `KHR_texture_basisu` |
|---|---|---|
| 第二源 | `texture.extensions.EXT_texture_webp.source` | `texture.extensions.KHR_texture_basisu.source` |
| 核心 `texture.source` | PNG / JPEG **回退** | PNG / JPEG **回退** |
| 有回退 | 只进 `extensionsUsed`，**不进** `extensionsRequired` | 同左 |
| ⚠️ **无回退** | 不推荐 | **允许**：核心 `source` **必须省略**，两个列表**都进** |
| 载荷 | WebP（有损 / 无损） | **仅** ETC1S+BasisLZ 或 UASTC（+ Zstd） |
| `mimeType` | `image/webp` | `image/ktx2` |
| 尺寸 | 无限制 | ⚠️ **`pixelWidth` / `pixelHeight` 必须是 4 的倍数** |
| DFD | 无 | ⚠️ **色彩数据 ⇒ BT709 + SRGB；非色彩 ⇒ UNSPECIFIED + LINEAR** |
| mip | — | **SHOULD** 带完整金字塔（**非 MUST**） |

⚠️ 「无回退」那条决定了**读侧**的口径：**"支持该扩展" = 必须认得"没有核心 `source`"的形态**。
不认的后果不是"少一张贴图"，而是该类文件因 `extensionsRequired: ["KHR_texture_basisu"]` 被读器
**整份拒读**（本仓 `is_supported_extension` 的行为，实测）—— 这正是"无条件支持"要防的那一件事。

## 2. 依赖账：**已在位，且不需要 `basisu` 端口**

- 包名 **`Ktx`**（`KtxConfig.cmake`）、目标 **`KTX::ktx`**（**不是** `ktx::ktx`）。已在 vcpkg manifest 与
  `src/CMakeLists.txt`（PRIVATE）里 ⇒ **本次零新增依赖**。
- ✅ **不需要 `basisu` 端口**：`KTX_FEATURE_WRITE` 是 ktx target 的 **PUBLIC** 编译定义，与
  `BASISD_SUPPORT_KTX2=1` 同块（源码注释原话 "to compile the encoder"）⇒ `ktx.lib` 自带
  **UASTC / ETC1S 的编 + 解码**，写侧无需另拉编码器。
- ⚠️ **不是 header-only**（与 stb 不同）⇒ 要链接；运行时 DLL 由 `$<TARGET_RUNTIME_DLLS:asg>` 自动部署。
- 本机版本 **4.4.2**（源码树在 `.vcpkg/buildtrees/ktx/src/v4.4.2-*`）。⚠️ **查 libktx 的 API 所有权必须读这份
  源码**：装出来的 `include/ktx.h` **注释被精简过**（例：`WriteToMemory` 的所有权说明在 install 头里没有）。

## 3. 动手前的探针（三个未知，全部实测 · 30 分钟）

探针留在 `.ai_scratch/ktx_probe/`（不入库）。

| # | 未知 | 实测结果 |
|---|---|---|
| **A** | UASTC + Zstd + DFD 色彩空间能否过 libktx **自己的** `CHECK_GLTF_BASISU` 读回 | ✅ 四个组合（色彩/非色彩 × ±Zstd）全部 `load=0 / needsTranscoding=1 / transcode=0`；`colorModel = 166`(UASTC)；色彩档 `SRGB + BT709`、非色彩档 `LINEAR + UNSPECIFIED` |
| **B** | ⚠️ 规范只 **SHOULD** 带完整 mip 金字塔 —— libktx 的检查会不会**按 MUST 拒**？ | ✅ **不拒** ⇒ **不必生成 mip 链**。这是本轮最大的成本风险，解除后写侧成本不翻倍 |
| **C** | 同输入两次编码是否逐字节一致 | ✅ 一致（`threadCount = 1` + 不开 RDO）⇒ 可断言"产物稳定" |
| 附带 | 非 4 倍数的尺寸 | libktx **编得出**，但按扩展规则校验的读器读回**即拒** ⇒ 写侧 fail-closed **是必需的、不是保守** |
| 附带 | UASTC 往返保真度 | 4×4 样图**逐通道最大偏差 1/255** ⇒ 容差判据能定得很紧（判据取 ≤2） |

## 4. 落地设计

### 4.1 读侧（无条件支持）

- 编解码层：`decode_image` 按 **KTX2 魔数**（12 字节 `«KTX 20»\r\n\x1A\n`）分流到 `decode_ktx2`；用
  `KTX_TEXTURE_CREATE_CHECK_GLTF_BASISU_BIT` 让 libktx **按该扩展的规则**校验后加载，再
  `TranscodeBasis(KTX_TTF_RGBA32)` 转成与其它格式一致的 RGBA8。
- glTF 层：第二源解析泛化为 `kSecondSourceExtensions = {KHR_texture_basisu, EXT_texture_webp}`
  —— **basisu 排在前面**（它是两者里唯一可能"独占来源"的那个）；`kSupportedExtensions` 收编之
  （否则 `extensionsRequired` 含它的文件被整份拒读，见 §1）。
- **回退的触发条件是"解码返回 nullptr"**，不是"JSON 字段齐不齐"：第二源坏字节**不得**丢贴图。

### 4.2 写侧（显式开启，默认 PNG 零扰动）

- `GltfImageCodec` 增 `Ktx2` 档（**默认 `Png`**）；`build_image_impl` 由 `bool webp` 改为**三态**。
- **同图双出**：核心 `source` 仍是 PNG（回退），第二源是 KTX2 ⇒ **只进 `extensionsUsed`**、
  **不进 `extensionsRequired`**；`build_texture` 的扩展名随档位取（`second_source_extension()`）。
- 编码档 = **UASTC + Zstd**：`ktxBasisParams{structSize, uastc=TRUE, threadCount=1, uastcFlags=DEFAULT}`
  → `CompressBasisEx` → `DeflateZstd`。
- ⚠️ **`color_data` 进去重键**：同一张 `Image` 作**色彩**用途（baseColor / emissive）与**非色彩**用途
  （normal / MR / occlusion）时必须**各占一条** KTX2，否则复用到的 DFD 与用途不符
  （`texture_of` 因此多一个参数，只有 KTX2 档真正用它）。
- **序列化的所有权**（与 WebP **不同**）：`ktxTexture2_WriteToMemory` 返回的字节用 **`malloc` 分配、
  调用方负责释放**（libktx `lib/writer2.c` 的函数注释与实现都是证）⇒ `std::free` 之后**照旧**要
  `ktxTexture2_Destroy`（后者管纹理对象与 `pData`，**不含**这块字节）。WebP 那边则是必须 `WebPFree`。

## 5. 判据（2026-10-13 实跑）

- `ctest -LE gpu` **21/21 全绿**（含 11 条 external）。
- `[gltf]` 两个新用例（**426 断言**）：
  - **双出结构**：`images = [PNG, KTX2(色彩), KTX2(非色彩)]`（这条正好验证 `color_data` 去重维度）、
    `textures[].source` 都指 PNG、`extensions.KHR_texture_basisu.source` 各指一条 KTX2、两个 `.ktx2`
    的 **12 字节魔数**、`extensionsUsed == ["KHR_texture_basisu"]`、**无 `extensionsRequired`**；
  - **往返容差**（UASTC 有损 ⇒ 逐通道 ≤2）+ **读侧偏好**（破坏回退仍正确 ⇔ 读的确实是第二源）
    + **读侧回退**（破坏第二源仍**像素精确** ⇔ 真的退回了 PNG）+ **尺寸 fail-closed**（2×2 ⇒ 只留 PNG、
    不产 `.ktx2`、不声明该扩展）+ **默认档零扰动**。
- ⚠️ **本档不进 `external` 门禁**：官方校验器对 `KHR_texture_basisu` 只报 **1 条 Info**
  （"not supported by the validator"）、**Errors 仍 0** ⇒ 它**不真解码** KTX2 载荷（与 WebP 不同），
  拿不到"载荷合法"的外部证据。**自断言的合规代理 = 本仓读侧的 `decode_ktx2`**：它用 libktx 的
  `CHECK_GLTF_BASISU` 校验后加载 —— **规则来自 libktx、不是我们自编** ⇒ "往返读得进来"即
  "写出的 KTX2 满足扩展约束"（4 倍数宽高 / DFD 色彩空间 / orientation / swizzle）。

## 6. 边界与未做（诚实记录）

- **无回退形态不产**：写侧**永远**带 PNG 回退（省体积的代价是"不认该扩展的加载器必须拒绝整个文件"，
  不值得）。将来若要做，**先得把 `GltfWriteOptions::extensions_required` 接上** —— 该字段至今
  **从未被消费**（写侧全文无 `extensionsRequired` 输出），是个死配置。
- **不生成 mip 金字塔**：规范只是 SHOULD，实测不被拒（§3 `B`）。等出现"GPU 直接采 mip"的消费者再说。
- **体积悖论沿用 `C66` 的解法**：带 PNG 回退 ⇒ 同图双出 ⇒ 体积只增不减；由"默认 PNG + 显式开启"化解。
- **有损不可逆**：UASTC 有损 ⇒ 该档判据只能是"尺寸 + 容差"，**永远不能**沿用逐字节断言。

## 7. 实测踩到的问题（都已修）

1. **读侧必崩**：第二源循环里对**缺失键**取 rapidjson `operator[]`（basisu 坏掉 → 回退去查
   `EXT_texture_webp` → 该键不存在 ⇒ assert/abort）。修法：`HasMember` 前置判断。⚠️ 这条**只有
   "第二源坏掉"的回退路径才触发** ⇒ 靠本轮新增的破坏性判据才抓到。
2. **测试被 keep-output 模式污染**：外部门禁设 `ASG_TEST_OUTPUT_DIR`（保留产物给校验器）时
   `cleanup()` 退化为**空操作** ⇒ 同一用例里**前一个 SECTION** 写的 `.ktx2` 残留 ⇒
   "本档不产 `.ktx2`"断言假红（**手动跑全绿、门禁 12 条全红**，差别只在这个环境变量）。
   修法：起始清理改**无条件 `std::filesystem::remove`**。
3. **既有编译错误**：`decode_ktx2` 把 `ktxTexture2*` 传给了泛型宏 `ktxTexture_GetImageOffset`
   （只接受 `ktxTexture*`）⇒ 改用带类型声明的 `ktxTexture2_GetImageOffset`。**该段此前从未编译通过**
   （`ktx` 接入与读侧代码同批落地、尚未构建过）。

## 8. 结论

- **成本**：读侧接线 ≈ 半小时；写侧编码器 + 接线 ≈ 1 天；判据 + 文档 ≈ 1 天 ⇒ **约 2 天**（含探针），
  且**零新增依赖**、**无新决策**（形态与 WebP 同构、体积悖论沿用同一解法）。
- **与 `V6.8` 的关系**：三件"合规必需"里 `KHR_mesh_quantization` 读侧 ✅ / 写侧 ❌（无消费者）、
  `EXT_texture_webp` ✅（`C66`）、`KHR_texture_basisu` ✅（本页，`C67`）。
