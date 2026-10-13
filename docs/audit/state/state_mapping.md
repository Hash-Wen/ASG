# state 域能力总清单（材质 / PBR 切片）

**基线**：asg 2026-09-15 工作区（**未提交**；含 v5 G2 多光源 + G3 IBL/天空盒 + 采样器寻址模式修复），HEAD = `8098780`。
**参照**：① glTF 2.0 规范（客观标准）② VSG 形态（`planning/capability_plan.md` §1.3；VSG 无 PBR，只取形态）。
**图例**（同 `audit/core/README.md` §6）：✅ 完整 · 🟡 部分/形态差异 · ➖ 无对应（有意）· ❌ 无对应且属缺失。
**证据**：`文件:行` 为审计当日实测位置；本表**动代码时须同步对应行**。

## 1. 材质输入（PBR 链）

| 能力项 | 参照（glTF 2.0） | 现状 | 证据 | 门禁覆盖 |
|---|---|---|---|---|
| baseColor 贴图 + 系数 | `baseColorTexture` / `baseColorFactor` | ✅ | `include/asg/state/material.h:28,32`；序列化 `src/state/material.cpp:111-117,135-140` | `gpu_rg_*`（t0/t4）|
| emissive 贴图 + 系数 + **强度** | `emissiveTexture` / `emissiveFactor` / **扩展 `KHR_materials_emissive_strength`** | ✅ **已落地**（2026-10-10 C52：强度标量 + 材质级扩展写/读 + 官方校验器用例） | `material.h:53,55`；`material.cpp`；`io/gltf.cpp` / `io/gltf_read.cpp` | `gpu_t1mr` · `gltf_external_validate_emissive` |
| metallic / roughness **系数** | `metallicFactor` / `roughnessFactor` | ✅ | `material.h:50,52`；`material.cpp:126-127` | `gpu_t1mr` + `gpu_t1_params_*` |
| metallic-roughness **贴图**（G=roughness / B=metallic） | `metallicRoughnessTexture` | ✅ | `material.h:55`；桥候选型 `pls_data_bridge/src/assimp_reader_writer.cpp:169-170` | `gpu_t1mr`（真 MR 贴图唯一用例）|
| doubleSided | `doubleSided` | ✅ | `material.h:67` → PSO CullMode（GL 走着色器层 `discard`，`gl_backend.md` §8.10） | 全部 `gpu_*`（`--views 3` 三方位：0°/120°/240°）|
| **法线贴图（normal map）** | `normalTexture`（+ `scale`） | ✅ **已落地**（2026-10-12 C62：**原生 glTF 读器** → 材质 → GL 第 5 条 array + `ATTRIB12` / 现代端 SRB + 槽 → `B` 路线 TBN） | `include/asg/state/material.h`（`normal_image` / `normal_scale`）；`src/state/material.cpp`（读写 + `compare`）；`src/io/gltf_read.cpp` / `gltf.cpp`；`resources/shaders/asg_tbn.hlsli`（`ASG_DDY` 分端） | `gpu_normal_diff` · `gltf_external_validate_normal` · `gpu_rg_toycar_*`（ToyCar 自带 **2 张**法线图） |
| 切线 / bitangent（TBN 基础） | `TANGENT`（vec4，w=手性） | ❌ **仍不做**（取 `B` 路线：屏幕导数推 TBN ⇒ 零顶点带宽、不读 `TANGENT`） | `planning/normal_ao.md` **§3**（`A` vs `B`）+ **§8**（明确不做：自算切线）；`N1` 已拍板 ① | — （`B` 的正确性由 `gpu_normal_diff` 四端对拍守住） |
| **AO / occlusion** | `occlusionTexture` + `occlusionStrength` | ✅ **已落地**（2026-10-12 C60：**只乘环境 / 间接光项**） | `material.h`（`occlusion_image` / `occlusion_strength`）；`material_util.h::occlusion_factor()`；PS `lerp(1, tex.r, strength)`（直接光不乘，glTF 语义） | `gpu_ao_diff` · `gpu_ao_asset` · `gltf_external_validate_occlusion` |
| clearcoat | `KHR_materials_clearcoat` | ❌ | 全仓 `CLEARCOAT` **0 命中** | 无 |
| ior / specular | `KHR_materials_ior` / `KHR_materials_specular` | ❌ | **F0 硬编码 0.04**（`record.hlsl:137`；`resources/shaders/asg_abi.hlsli` 同 —— ⚠️ 旧名 `pls_abi.hlsli` 已随 PLS→ASG 改名，行号亦已漂移） | 无 |

## 2. 透明 / alpha

| 能力项 | 参照 | 现状 | 证据 | 门禁覆盖 |
|---|---|---|---|---|
| 材质级 opacity / `baseColorFactor.a` | `baseColorFactor.a` | ✅ **MASK 档已消费** | `base_color_factor` 含 alpha 通道；GL 端把 `base_alpha` 折入 `ATTRIB10.y`（`vertex_layout.h:42-49` / `geometry_cache.cpp:186-189`）；现代端进 per-draw 槽 `g_alpha.y`（`draw_item.h:52-53` / `modern_pipeline.cpp:164-170`）；4 份 PS 用 `albedo.a * base_alpha` 做 clip/discard（`record.hlsl:130`、`record_ps_gl.hlsl:57-59`、`asg_ps_modern.hlsl:27-29`、`asg_ps_gl.hlsl:25-27`） | `gpu_alpha_mask*`（3 条：裁剪生效 / cutoff=0 零扰动 / 四端一致） |
| `alphaMode`（OPAQUE/MASK/BLEND） | `alphaMode` | ✅ **MASK 已落地 / BLEND 未做** | `Material` 字段（`material.h:90`）；读（`gltf_read.cpp:663-682`）/ 写（`gltf.cpp:747-764`）默认值 `OPAQUE` 不写；桥读 `AI_MATKEY_GLTF_ALPHAMODE`（`assimp_reader_writer.cpp:23` 含 gltf material 头、`254-281` 解析） | `tests/state/material_test.cpp`、`tests/io/gltf_test.cpp`、`gpu_alpha_mask*` |
| `alphaCutoff`（MASK / alpha test） | `alphaCutoff` | ✅ **MASK 已落地 / BLEND 未做** | `Material` 字段（`material.h:93`）/ 有效值 `effective_alpha_cutoff()`（`material_util.h:91-98`）；读（`gltf_read.cpp:685-689`）/ 写（`gltf.cpp:752-759`）默认值 `0.5` 对 MASK 不写；PS 按 `clip(albedo.a - cutoff)`，GL 用 `discard`（C7506 教训） | `tests/state/material_test.cpp`、`tests/io/gltf_test.cpp`、`gpu_alpha_mask*` |
| alpha blending（PSO 混合状态） | — | ✅ **已落地** | `modern_pipeline.cpp` / `scene_pipeline.cpp` 按 `[是否双面]×[是否透明]` 建 PSO；透明档 = `BlendDesc`（SrcAlpha/InvSrcAlpha）+ **关深度写** | `gpu_alpha_blend*` |
| 透明排序 | — | ✅ **已落地** | `record_traversal.cpp` 共享编排层 `sort_transparent_to_back()`：不透明项保持原相对顺序，透明项按视空间距离远→近排序（远先近后） | `gpu_alpha_blend*` |

## 3. 光照与带宽（本轮只登记状态）

| 能力项 | 参照 | 现状 | 证据 | 门禁覆盖 |
|---|---|---|---|---|
| 灯光**可放置**（位置/朝向由所在节点决定） | ① VSG `lighting/Light` | ✅ 已落地 | `decisions.md` **D88** | `gpu_lights_ab`（A/B：灯随变换必须**不同**）|
| 点 / 聚 / 平行光 + 多光源 | 前向光照常规 | ✅ 上限 **4/8/4** | `record.hlsl:152-208`；`record_ps_gl.hlsl:83-137`；`backend/light_array.h` | `gpu_lights`、`gpu_lights_ab` |
| IBL split-sum（irradiance / prefiltered / BRDF LUT） | — | ✅ | `resources/shaders/pls_ibl.hlsli:50-77`；`record.hlsl:111,146` | `gpu_ibl_{d3d11,d3d12,gl,vk}` |
| 材质参数**带宽约束**（GL 折入：per-draw 标量 **每值 +4 B/顶点** —— 即 `float` = +4 B、`float4` = +16 B；实例：`params` float4 = +16 B、`mr` float2 = +8 B、`mr_slice` float = +4 B） | — | ⚠️ 约束（**非能力**） | `src/backend/vertex_layout.h:28-38` + `planning/capability_plan.md:87` + `verification/uniform_cost.md` | — |

## 4. 与资产的一致性（静默偏差实例）

- `pls_data_bridge/resource/model/gltf/ToyCar/glTF/ToyCar.gltf` **明写了 `ToyCar_normal.png`**（`textures` 段）
  与 `ToyCar_clearcoat.png` —— **引擎不读** ⇒ 资产里有的东西被**静默丢弃**（不报错、只是画面更平）。
  与真实 glTF viewer 对比可直接看出 ⇒ 属"**静默偏差**"，须能从本表查到（这正是本表存在的理由）。
  - ✅ **法线那一半已闭合（2026-10-12 C62）**：ToyCar 的 **2 张** `normalTexture` 现已被读入并参与着色
    （GL 日志 `SceneNormalTextureArray (linear): 2 image(s) [1024x1024, 512x512]`），四端 6 视角一致。
  - ❌ **仍静默丢弃**：`ToyCar_clearcoat.png`（`KHR_materials_clearcoat`，见 §1 末两行 / `state_gaps.md` G-4）。
