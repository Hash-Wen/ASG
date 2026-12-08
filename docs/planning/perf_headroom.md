# 性能余量评估：还有 100 倍吗？/ Performance Headroom

> **性质**：评估页（「评估 → 拍板 → 动手」的前两步），**不改产品代码**。
>
> **口径**（2026-12-08 与用户确认）：维度 = **CPU 提交吞吐** / **GPU 帧时间** / **资源加载与上行**；
> 基线 = **当前实测**；产出 = **评估结论**（瓶颈拆解 + 可达倍数区间 + 100x 判定）。
>
> **一句话结论**：**三个维度都达不到 100×**。唯一"看起来成立"的读法是把 **Debug 构建**当分母 ——
> 而其中约 **38×** 只是构建配置差异（Debug 校验 + 未优化），不是效率提升。
> 现实余量：CPU 提交 **2~4×（保守）/ 15~35×（GPU-driven，破四端契约）**，
> GPU 帧时间 **2~5×**（**量级判断，无 GPU 计时实测**），加载**增量** **3~6×**（IBL 单项 **~50~80×**，一次性）。

---

## 1. 结论先行

### 1.1 三维度判定

| 维度 | 本次实测（Release，1280×720） | 现实可达上限 | 100×？ | 证据等级 |
|---|---|---|---|---|
| **CPU 提交** | **0.74~1.9 µs/draw**（明细 §3.1） | 保守 **2~4×**；激进 **15~35×**（GPU-driven + multi-draw，破四端契约） | **否** | 实测 + 结构推算 |
| **GPU 帧时间** | **无实测锚点**（帧率被 240 Hz vblank 限制，见 §4） | **2~5×**（剔除 + 状态排序 + LOD + 降 overdraw）；极端场景 ~10× | **否** | **纯推算（无 GPU timestamp）** |
| **加载增量** | ToyCar **≈150 ms**（5.8 MB 模型）；IBL 首帧 **53~86 ms** | **3~6×**；IBL 磁盘缓存单项 **~50~80×** | **否** | 实测 + 分项推算 |

> 「加载增量」= 相对"引擎已初始化 + IBL 已烘"的**模型加载增量**（§5.2），不是进程端到端 934 ms。

### 1.2 三条判定（为什么不是 100×）

1. **CPU 提交已经不是瓶颈**：Release 实测 0.74 µs/draw；一帧至少受 **240 Hz 刷新周期（4.17 ms）** 约束
   ⇒ CPU 提交只占帧预算 **≈26%**（1.10 / 4.17）。即便压到 0，帧时间也只能降到 vblank 下限。
   历史文档 10.8~13.7 µs/draw 不可作为分母（§2.2）。
2. **GPU 受像素流水线限制**：100× ⇒ 整帧 47.6 µs ⇒ **每像素 51.6 ps**（1280×720 = 921,600 px）。
   2 GHz 的 GPU 单周期是 **500 ps** ⇒ 等于要求每像素在 **1/10 个时钟周期**内完成全部着色与写回。
   这个论证不依赖具体带宽型号，**零着色也不可能**。
3. **加载受 IO + 单线程解码限制**：100× ⇒ 5.83 MB + 8 张 PNG 在 **1.5 ms** 内读盘、解码、上传
   （≈3.9 GB/s 且零解码成本）；单张 1024² PNG 的 stb 解码本身就在 ms 量级 ⇒ 差一个数量级。

---

## 2. 口径与基线（先校正分母，再谈倍数）

### 2.1 计时边界

本文 CPU 提交数字 = `ModernPath::render_frame` 的 bench 段
（`src/backend/modern_path.cpp:817` → `:982`）。**在"关阴影、未开 `ASG_SHADOW_DEBUG`"的前提下**，
该段 = 「写槽 + 逐 draw 提交 + `Flush`」；**不含**预热/资源上行（阶段 1a'~1f）、IBL 烘焙、蒙皮、tonemap、`Present`。

⚠️ 该段的实际内容随开关变化（开阴影时还包括 `prepare_shadow_params` / `record_shadow_pass` /
靶切换 / `transition_to_readable`，`modern_path.cpp:869-888`；`ASG_SHADOW_DEBUG=1` 时还有一次
**深度读回**（`:894-927`，会 `WaitForIdle`））。

本次两组场景均**未开阴影**（`shadow_map_size = 0`，块内默认）。
另：阴影趟**只在单线程分支录制**（`record_shadow_pass` 全仓仅在 `render_frame` 的 `else` 分支调用，
`modern_path.cpp:880`；`record_parallel` 不录阴影）⇒ **开阴影时 t0 与 t4 的口径不可比**。

### 2.2 历史基线不可比（本轮最重要的口径修正）

`docs/verification/perf_slot_channel.md` 记录的 10.8 / 13.7 µs/draw、1600 draw = 17.28 / 21.97 ms、
1500 draw = 9.2 ms —— 这些数字**既不是今天 Debug 的量级，也不是 Release 的量级**：

- 今天**同机同场景** Debug：1500 draw **42.1 ms**（t0）/ **25.7 ms**（t4）；1600 draw **53~56 ms**；
- Release：1500 draw **1.10 ms**（t0）/ **1.74 ms**（t4）；1600 draw **3.0~3.1 ms**。

⇒ 拿历史表当分母会把「构建配置差异 + 机器差异」误算成「架构优化空间」。
**本文一律以 2026-12-08 的 Release 实测为分母**；历史表只作趋势参考，不复制其数值。

### 2.3 本轮为什么要动验证工具（唯一代码改动）

v7 `C20` 把 `ASG_BENCH` 环境变量收进了配置块 `RenderSettings::bench`，但 `mt_stress` / `scene_diff`
都没有配置链入口 ⇒ 上述数字**根本测不出来**。故给两个验证工具各加一个 `--bench`
（默认 `false` = 块内默认值，**构造性零扰动**）：

- `asg_verification/mt_stress/main.cpp`：默认构造 `RenderSettings` 后只改 `bench`（其余跟随块内默认值）；
- `asg_verification/scene_diff/main.cpp`：与 `--repeat N` 配合（满 30 帧输出一次窗口均值）。

**产品代码一行未改。** 原始日志在 `.ai_scratch/perf_eval/*.log`（过程产物，不入库）。

---

## 3. CPU 提交链路

### 3.1 实测（2026-12-08，本机，Release，1280×720）

口径：每 30 帧输出一个窗口均值，取**末 5 个窗口的中位数**（`n` = 采样窗口数）。

| 场景 | 后端 | worker | ms/帧 | µs/draw | n |
|---|---|---|---|---|---|
| `mt_stress --count 1500`（**同材质**） | Vulkan | 0 | **1.10** | **0.74** | 84 |
| `mt_stress --count 1500` | Vulkan | 4 | 1.74 | 1.16 | 81 |
| `mt_stress --count 1500` | D3D12 | 0 | 1.44 | 0.96 | 62 |
| `mt_stress --count 1500` | D3D12 | 4 | 1.50 | 1.00 | 66 |
| `mt_stress --count 1500` | OpenGL | 0 | 1.17 | 0.78 | 85 |
| `mt_stress --count 10000` | Vulkan | 0 | 8.16 | 0.82 | 23 |
| `mt_stress --count 10000` | Vulkan | 4 | **5.14** | 0.51 | 25 |
| `scene_diff --scene grid --grid 40 --repeat N`（**每 draw 独立材质**，1600 draw / 跨 7 槽块） | D3D12 | 0 | **3.0~3.1** | **1.9** | 3~5 |

> 同配置重复运行波动 **~10%**（`rel_vk_1500_t0` 复验 1.22 ms vs 1.10 ms）⇒ **只看量级**，不比较 0.1 ms 级差异。
>
> `scene_diff` 必须带 `--repeat ≥ 30`（`repeat` 默认 1；bench 满 30 帧才输出一次），
> 本文用 `--repeat 120`。Debug 对照用 `--repeat 180`（Debug 单帧更慢，需要更长窗口越过预热）。

**Debug 同机对照**（量化构建配置的影响）：

| 场景 | 后端 | t0 | t4 | Debug / Release（t0） |
|---|---|---|---|---|
| `mt_stress 1500` | Vulkan | **42.1 ms**（28.1 µs/draw） | 25.7 ms（1.64×） | **≈38×** |
| `scene_diff grid 40` | D3D12 | 53~56 ms（33~35 µs/draw） | 未测 | **≈18×** |

### 3.2 成本归因（每个 draw 到底做了什么）

单线程路径：`modern_path.cpp:933-960` 逐块写槽 → 逐 draw 调 `draw_item`（`:1331-1537`）。

| 调用 | 频率 | 位置 | 归因 |
|---|---|---|---|
| `SetPipelineState` | **仅 PSO 变化** | `:1437-1441` | 已去重 |
| 槽 offset 绑定（`GetVariableByName` + `SetBufferOffset`） | 每 draw（块内有备忘） | `:1444` / `modern_pipeline.cpp:1462-1478` | 首绑/换块才真正 `Set` |
| `CommitShaderResources` | **每 draw 无条件** | `:1481` | **无 SRB 去重**；D3D12 上即换 descriptor heap / root table |
| `SetVertexBuffers(0,…)` | 每 draw | `:1485-1486` | 独立几何 = 独立 VB |
| `SetIndexBuffer` | 每 draw | `:1504` | 独立索引缓冲 |
| `DrawIndexed` / `Draw` | 每 draw | `:1525` / `:1535` | 一次一个 draw |
| `write_slot_block` | **每块一次**（256 槽） | `:940` / `modern_pipeline.cpp:1429-1442` | 已批量化，非逐 draw |

两个可直接读出的事实：

- **同材质 vs 独立材质差 ≈0.9 µs/draw**（D3D12 同后端：0.96 → 1.9）。⚠️ 两个数**不同源**
  （`mt_stress` 同工具 1500 draw vs `scene_diff` 跨 7 槽块 1600 draw），差里混入了后端缓存命中率、
  槽块数与几何来源 ⇒ 只能当作**量级参考**，不是受控 A/B。缺的受控实验 = 同场景只切材质共享性。
- 槽数据写入**已经**是每块一次 `UpdateBuffer`，不是热点；早期"逐 draw 重绑使成本翻倍"的形态已不存在。

### 3.3 分档倍数（每档都标注前提与证据类型）

| 档 | 改造项 | 可期倍数（相对 0.74~1.9 µs/draw） | 前提 | 证据 |
|---|---|---|---|---|
| **保守** | ① `CommitShaderResources` **逐 draw 去重**（相同 SRB 连续 draw 只提交一次）② 相同 VB/IB 连续 draw 不重复 `Set*` | 同材质 1.0~1.2×；**独立材质 1.5~2×** | 不改渲染架构；四端全适用。⚠️ 排序**已**按材质指针聚簇（`record_traversal.cpp:174-179`），缺的是"提交去重"而非"排序"本身 | **实测差值为量级依据**（§3.2） |
| **中** | ③ 几何合并进大 VB/IB（draw args 用 `baseVertex`）+ ④ per-draw 数据保持单 SSBO 绑定 | 累计 **2~4×** | 需引入 draw-args 记录层 | 结构推算（未实测） |
| **激进** | ⑤ **multi-draw indirect + GPU-driven**（一次 indirect 提交全帧 draw） | **15~35×**（≈20~50 ns/draw） | 必须放弃四端逐像素对拍（§7）。⚠️ **基建部分已有**：`gpu_cull.h` 的 cull CS + args CS + `DrawIndexedIndirect`（V7.2，`--gpu-cull`，四端生效，默认关），但**仅覆盖 `InstancingNode` + 索引几何** | 结构推算（未实测） |

> **为什么激进档也到不了 100×**：0.74 µs/draw 的 100× = **7.4 ns/draw**。
> 即便 GPU-driven，CPU 侧仍需"遍历 + 写间接参数"（`DrawIndexedIndirect` 参数 = **5×uint32 = 20 B**，
> `gpu_cull.h:18-20`），成熟引擎该值约 20~50 ns/draw ⇒ 上限在 15~35×。

### 3.4 并行录制：收益取决于 draw 数与构建配置

| 场景 | 单线程 | 4 worker | 结论 |
|---|---|---|---|
| `mt_stress 1500`，Release | 1.10 ms | **1.74 ms** | **负收益**（deferred list 封装 + spawn/join 盖过收益） |
| `mt_stress 1500`，Release，D3D12 | 1.44 ms | 1.50 ms | 基本持平 |
| `mt_stress 10000`，Release | 8.16 ms | **5.14 ms** | **1.59×** |
| `mt_stress 1500`，**Debug** | 42.1 ms | **25.7 ms** | **1.64×** |

⇒ 历史文档"1500 draw ≈1.7×"**在 Debug 下可复现**（1.64×），但那是 Debug 放大后的比例；
Release 下 1500 draw 已无并行收益，crossover 在 **1500~10000 draw** 之间。
（`t4` 的窗口抖动明显大于 `t0`：VK 1500 的 5 个窗口在 1.36~2.54 之间 ⇒ 只取中位，不取均值。）

---

## 4. GPU 帧时间

**本节没有实测锚点，只有结构性论证。** 原因两条：① 无 GPU 时间戳查询
（`gpu_markers` 只插 `InsertDebugLabel`；profiler 集成 = `roadmap_v8.md` §B.10 **T-3**，未做）；
② `WindowTraits::vsync` **默认 `true`**（`window_traits.h:39`），本机显示器 **240 Hz**
⇒ 实测 ~210~240 fps 是 **vblank 限制**，不是 GPU 上限，**不能**用"帧时间 − CPU 提交"反推 GPU 时间。

能说的只有：

- **100× 的结构性下界**：整帧 47.6 µs ⇒ **51.6 ps/像素**。2 GHz GPU 单周期 500 ps
  ⇒ 每像素不足 1/10 个时钟周期。无论 GPU 型号如何，这都超出像素流水线的物理可能。
  （`mt_stress` / `grid` 是**全部可见、铺满屏幕**的场景，最终帧时间由像素着色主导。）
- **真实的性能缺口**（按可拿分的顺序）：
  ① **一般几何没有 CPU 视锥剔除**（只有 LOD 分支持有 frustum，`scene_collect.h:348-356`）；
  ② 排序已有 `(bin, bin_value, 材质指针)` 三级（`record_traversal.cpp:174-179`），
     但**没有 PSO 维度**、也没有"按 SRB 去重后批量提交"；
  ③ LOD 已实现（`nodes/lod.h`）但未在大场景启用；④ 无材质合并（`roadmap_v8.md` §B.8 P-2 未做）；
  ⑤ GPU 剔除只覆盖实例化路径（`gpu_cull.h`，默认关）。
- **2~5× 是量级判断，不是实测**：它假设剔除/排序能把"每像素着色量"降下来，
  而本文两个场景**剔除帮不上忙**（全部可见）⇒ 选场景会显著改变倍数；"大量不可见 draw"的极端场景
  可能到 ~10×，但**没有实测支撑**。

> 结论：GPU 侧 100× 不成立（这一条由 51.6 ps/像素的结构下界保证，与 vsync 无关）。
> "GPU 比 CPU 更值得优化"仍是合理方向，但**不能**用"占整帧 77%"这类数字支撑（该数字已作废）。

---

## 5. 资源加载与上行

### 5.1 四段拆解（代码事实）

| 段 | 现状 | 位置 |
|---|---|---|
| JSON 解析 | rapidjson `Parse()`，**非 in-situ**（字符串与 buffer 全拷贝） | `src/io/gltf_read.cpp:3453-3458`、`:570-572` |
| 图片解码 | stb，**逐 images[i] 串行**，io 域无任何并行 | `src/io/image_codec.cpp:193`、`gltf_read.cpp:1477-1483` |
| 资源上传 | 三段式；CPU 准备可并行，**GPU 创建固定在渲染线程**；**默认不分帧**（`upload_budget_per_frame = 0`） | `prep_pool.h:6-7,18-19`、`modern_path.cpp:566-568` |
| IBL 烘焙 | 自研 `IblCache`，首帧/换图时烘，**无磁盘缓存** ⇒ 每次进程启动重烘 | `src/backend/ibl_cache.cpp:723-726` |

### 5.2 实测

| 项 | 数字 | 方法 / 口径 |
|---|---|---|
| ToyCar **加载增量** | **≈150 ms**（`grid 1` 784 ms → `toycar` 934 ms，n=3 中位） | 进程 wall-clock 差。**已消掉**引擎初始化与双方各一次的 IBL 烘焙；未消掉 ToyCar 的 8 张图解码 + 上传 |
| ToyCar 资产规模 | 5.83 MB = **8 张 PNG（2.10 MB）** + 3.66 MB bin + 18 KB glTF | `asg_verification/assets/ToyCar` |
| IBL 首帧烘焙（Release，单次进程首帧） | VK **53.4 / 54.0 / 85.8 ms**（三轮）；D3D12 **74.0 ms**；GL **57.0 ms** | `[ibl][…] baked … in N ms` |

> ⚠️ `docs/verification/README.md` 里 **185~436 ms** 的 IBL 数字来自 **DiligentFX 版**（v5 G3 时期）；
> 现行自研 `IblCache` 的 Release 实测是上表。**不要混用**。

### 5.3 分档倍数（加载增量）

| 段 | 可期倍数 | 前提 | 证据 |
|---|---|---|---|
| IBL 磁盘缓存 | **~50~80×**（53~86 ms → ~1 ms 读盘） | 需资产版本键 + 三张图的落盘格式 | 实测耗时 + 推算 |
| 图片并行解码 | **4~8×**（8 核） | `PrepPool` 扩到解码段；stb 可重入 | 推算（Amdahl，**无分段计时**） |
| JSON in-situ | **1.1~1.3×** | 改 `ParseInsitu` + 打通 buffer 零拷贝 | 推算 |
| 上传（asg 层） | **未测** | ⚠️ **不得**用 `upload_probe` 的 1.28~3.68× 当作 asg 层收益（`mt_upload.md` §5.4 明文禁止：那是 DG 能力边界，asg 侧还受预热阶段结构性串行制约） | — |
| **合计（增量口径）** | **3~6×**（不含上传项；上传项待 asg 侧实测） | 受 IO 与主解析串行段钉死 | 推算 |

> 100× 增量 ⇒ 5.83 MB + 8 张 PNG 在 **1.5 ms** 内完成 ⇒ 3.9 GB/s 且零解码成本 ⇒ 结构性不可能。
> IBL 的 50~80× 是**单项**且**一次性**（不改善稳态帧率），与合计不可叠加。

---

## 6. 100× 判定矩阵

| 读法 | 分母 | 目标 | 成立？ | 说明 |
|---|---|---|---|---|
| CPU 提交，Release 口径 | 0.74 µs/draw | 7.4 ns/draw | **否** | 上限 20~50 ns/draw（连带写 20 B 间接参数） |
| CPU 提交，**Debug 口径** | 28.1 µs/draw | 0.28 µs/draw | **名义成立，实质不成立** | ≈38× 来自 Debug→Release |
| GPU 帧时间 | 整帧（受 vblank 约束） | 47.6 µs | **否** | 51.6 ps/像素，差 1~2 个数量级 |
| 加载**增量** | ~150 ms | 1.5 ms | **否** | IO + 解码串行段 |
| 加载单项（IBL 缓存） | 53~86 ms | ~1 ms | **是** | 一次性固定开销，不改善稳态帧率 |

**"唯一成立的读法"的完整算式**（诚实版）：
`Debug 28.1 µs/draw → Release 0.74 µs/draw（≈38×）→ GPU-driven 0.03 µs/draw（~25×）`
名义 **≈950×**，但 **≈38× 是构建配置**、**~25× 是破契约的架构改造**；
真正属于"效率工程"的只有后者，而它在 Release 基线上只值 **15~35×**。

---

## 7. 冲高倍数的契约代价

1. **multi-draw 的四端不对称**：D3D12（`ExecuteIndirect` 带 `MaxCommandCount`）与 Vulkan
   （`vkCmdDrawIndexedIndirectCount`）原生支持；GL 需 `ARB_multi_draw_indirect`（**DG GL 是否暴露未测**）；
   **WebGPU 无 multi-draw**。⇒ 一旦走 GPU-driven，**四端逐像素严格对拍（`max = 0`）只能降级为阈值档**，
   与 v4 F 系列建立的验收口径冲突。
2. **GL 不再有"顶点折入"差异**：v7 `M7` 起 `GlCompatPath` 已退役，**四端共用 `ModernPath`**；
   顶点缓冲只含 pos+uv+color+normal（stride 44），缓存键**不含**世界矩阵/材质
   （`geometry_cache_modern.h:5-8 / :47-48`）⇒ 几何合并在四端**结构相同**。
   ⚠️ `docs/README.md` 与 `planning/instancing.md` 里仍有"M7 之前"的旧结论，引用时注意时效。
3. **槽容量不是硬件上限**：`k_draw_item_slot_capacity = 16384`（256 槽 × 64 块，`draw_item.h:239-242`）
   是**配置常量**；v8 迁 `StructuredBuffer` 后块大小已不受 64 KB 限制（`draw_item.h:231-232`），
   v8 实测"16384 非瓶颈"（`roadmap_v8.md` §B.8 P-1）。GPU-driven 解决的是**逐 draw 提交**，不是容量。
4. **判据风险**：CPU 提交优化**没有画面差异** ⇒ 不能用截图/对拍证明收益，
   必须用「计时 + 提交次数」判据（同 `mt_upload.md` §5 的教训）。

---

## 8. 复现命令

```powershell
# 构建（Visual Studio 多配置：Release 与 Debug 共用 .build-full）
& 'E:/JetBrains/CLion/bin/cmake/win/x64/bin/cmake.exe' --build .build-full --config Release `
  --target mt_stress scene_diff --parallel 12

# CPU 提交（每 30 帧一行窗口均值；取末 5 个窗口中位）
.build-full/bin/Release/mt_stress.exe --count 1500 -m vk --threads 0 --bench
.build-full/bin/Release/mt_stress.exe --count 1500 -m vk --threads 4 --bench
.build-full/bin/Release/mt_stress.exe --count 10000 -m vk --threads 0 --bench

# 独立材质 + 跨槽块（1600 draw / 7 块）—— ⚠️ 必须 --repeat >= 30
.build-full/bin/Release/scene_diff.exe --scene grid --grid 40 --repeat 120 --backends d3d12 --bench

# Debug 对照：把上面的 Release 换成 .build-full/bin/Debug（scene_diff 用 --repeat 180）
```

> `mt_stress` 是开窗程序：采样够后手动关窗或强制结束；`scene_diff --repeat N` 是离屏、跑完自退。
> ⚠️ VK 离屏 `--repeat` 会累积 DG 动态堆（见 `scene_diff/main.cpp` 头注释）⇒ 吞吐量一律用 D3D12。
> ⚠️ 开窗程序的实测帧率受 **vsync（默认开）+ 显示器刷新率** 限制，**不要**用帧率反推 GPU 时间。

---

## 9. 未做 / 待实测（诚实边界）

| 项 | 现状 | 影响 |
|---|---|---|
| GPU 时间戳 | 无查询路径（T-3 未做） | GPU 侧全部为**推算**（§4） |
| 帧率口径 | `vsync` 默认开、本机 240 Hz ⇒ 帧率是 vblank 限制 | 不能反推 GPU 段；要测得先加 `--no-vsync` 或 timestamp |
| glTF 解析 / 解码计时点 | 无（只有加载增量的 wall-clock） | 加载分项倍数为**推算**（§5.3） |
| 阴影开启时的提交成本 | 未测；且阴影趟**只在单线程分支**录制 | 开阴影时 t0 / t4 不可比，且 t0 提交量约翻倍 |
| 并行录制的 crossover | 只测 1500 / 10000 两点 | 精确拐点未定 |
| GPU-driven 覆盖范围 | 基建已有但仅 `InstancingNode` + 索引几何 | 一般几何要扩 cull 与参数生成 |
| GL multi-draw 可用性 | 未测 | 决定 GPU-driven 能否四端统一 |

---

## 10. 与既有文档的关系

- CPU 提交 / 并行录制的**历史**数据与条件：`docs/verification/perf_slot_channel.md`（不复制其数值，只作趋势参考）；
- 上传探针（**DG 能力边界，非 asg 层收益**）：`docs/verification/upload_probe.md`；口径禁令见 `docs/planning/mt_upload.md` §5.4；
- 计时口径与门禁运行环境：`docs/verification/README.md` §6；
- 容量与槽常量：`src/backend/draw_item.h`；GPU 剔除现状：`src/backend/gpu_cull.h`；
- 若后续要落地，优先级建议（**未拍板**）：GPU 侧剔除/排序（缺口最实）→ 加载侧 IBL 磁盘缓存 + 并行解码
  （一次性收益明确）→ CPU 提交去重（最便宜）→ GPU-driven（最后，破契约）。
