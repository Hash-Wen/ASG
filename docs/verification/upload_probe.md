# 资源上行：线程安全 / 成本（四端实测）—— v6 `V6.3` 的 `P0` 硬前置

> **性质**：一次性**实测**数据（非设计文档）。工具：`asg_verification/upload_probe/`。
> **为什么测**：`decisions/backlog.md` P1-5 与 `planning/roadmap_v6.md` 的 `V6.3` 行把「线程安全上行
> 通道 + 驻留预算 / 回收」定为 v6 能力线项，而 `src/backend/` 的现状是**零 mutex**、上传为**首帧
> 一次性**、缓存键**存裸指针**。动手前必须先回答**只能实测、不能推断**的一件事：
> **`IRenderDevice::CreateBuffer` / `CreateTexture` 能否在多个工作线程上并发调用？**
> —— 它决定「路线 A（只并行 CPU 侧准备）」与「路线 B（连资源创建也放 worker）」的取舍。
> DG 的接口文档**从不承诺**这一点：它只保证 deferred context 用于「命令录制」
> （`DiligentCore/README.md`），并为多线程环境另加了 `IShaderResourceBinding::InitializeStaticResources()`
> （`ReleaseHistory.md`）—— 说明 DG 对线程敏感但边界明确。
>
> - 日期：2026-10-13
> - 环境：NVIDIA GeForce RTX 4070 Laptop / 驱动 **560.94**；Windows
> - Diligent：`F:\03_WORKSPACE\Clion\.github_codes\DiligentEngine`（master 基线，`DILIGENT_INSTALL_DIR`）
> - 复现：`upload_probe -m d3d11|d3d12|gl|vk [--threads 4] [--ops 16]`
> - **本表已固化为回归断言**：`ctest -C Debug -L gpu -R gpu_upload`（**5** 条，含 1 条 `WILL_FAIL` 元断言）。
>   若将来 DG 在某端把资源创建改成依赖 context / 全局锁，或 GL 的 context 语义变化，这些用例会
>   **主动报警** → 回来复核本文件与 `V6.3` 的路线选择。

## 0. 方法与可信度

每次「上行」（op）= **1 个顶点缓冲**（4096 顶点 × 32 B = 128 KB，`USAGE_IMMUTABLE` + 初始数据）
+ **1 张纹理**（256² RGBA8 全 mip 链 ≈ 341 KB，CPU 侧 box-filter 生成，`BIND_SHADER_RESOURCE`）。
默认 **4 线程 × 16 op = 64 op ≈ 30 MB**。

- **P1 / P2 = 真读回校验**：并发创建完成后，把每个缓冲 `CopyBuffer`、每张纹理 `CopyTexture`（第 0 级）
  搬进 staging → `Map` → **缓冲逐字节 / 纹理逐像素**比对。内容指纹按 payload 索引生成（R 通道 = 索引、
  G/B = 坐标）⇒ 既能抓"丢对象"，也能抓"内容被踩坏 / 串对象"。
  ⚠️ 只看"没崩"**不算过**（与 `msaa_probe` 同一口径）。
- **自证（探针自身可信度）**：`P1-serial-baseline` / `P2-serial-content` —— 主线程串行创建同一批资源并
  读回。它们必须过，否则"并发档没问题"这个结论本身不可信（读回链或创建本身就坏）。**进自判**。
- **P3 计时口径**：只测**提交侧墙钟**（不含 GPU 执行完成时间）—— 对"主线程被卡多久"这个问题而言，
  提交侧才是被移除的阻塞。三档工作量完全一致；每档前后 `Flush + WaitForIdle` 使 GPU 队列静默
  （⚠️ 这是实测教训：不静默时 D3D12 的分配器状态跨轮留存，第 2/3 档计时被污染，曾测出 `0.80x` 的
  荒谬值）；`timed` 负载先**预热一遍**再计时（否则首轮付缺页代价，两档路线显得虚高）。

## 1. 结论（四端实测，2026-10-13）

一代表运行（`--threads 4 --ops 16`，`total_ops=64`）：

| 后端 | P1 串行基线 | P1 并发创建 | P2 内容完好 | P4 deferred 上传 | 路线 A 加速比 | 路线 B 加速比 |
|---|---|---|---|---|---|---|
| D3D11 | ok（27.53 ms） | **ok**（64/64；IMMUTABLE 22.64 ms / DEFAULT 7.72 ms） | ok | ok | **2.23~2.51x** | **2.41~3.68x** |
| D3D12 | ok（136.44 ms） | **ok**（64/64；IMMUTABLE 33.73 ms / DEFAULT 32.37 ms） | ok | ok | **1.28~1.62x** ⚠️ 最低 | **1.75~3.01x** |
| Vulkan | ok（16.68 ms） | **ok**（64/64；IMMUTABLE 10.17 ms / DEFAULT 8.49 ms） | ok | ok | **2.05~2.31x** | **2.68~2.69x** |
| **OpenGL** | ok（21.34 ms） | ⚠️ **结构性不可行**（跳过） | 跳过 | ⚠️ 不可行（无 deferred context） | **1.57~2.64x** | ⚠️ **不可行**（跳过） |

成本拆分（串行档，主线程）：CPU 侧准备（interleave + box-filter mip）占比 **90.6% / 39.7% / 85.1% / 71.1%**
（D3D11 / D3D12 / VK / GL）—— **CPU 侧准备是四端共同的大头**，D3D12 例外（其资源创建本身占 ~60%）。

## 2. 判读

1. **D3D11 / D3D12 / Vulkan：并发创建可行**（两档 usage、64/64 句柄、内容逐字节逐像素正确）
   ⇒ 路线 B 在这三端**有实测依据**。
   ⚠️ **这是下限判据，不是"DG 线程安全"的证明** —— 竞态可能只是没被这次负载命中。真要放行路线 B，
   还须在 asg 侧做可重复的后台上行业（`V6.3` 自己的判据）。
2. ⚠️ **OpenGL 上路线 B 结构性不可行（不是 DG 的缺陷，是 GL 的语义）**：GL 的 context 只对
   **"使它 current 的那个线程"**有效（DG 建 GL 设备时就 current 在主线程上）⇒ 工作线程创建 GL 对象
   ⇒ GL 调用无效 ⇒ DG 的 GL 包装层断言 `Failed to initialize GL object`
   （`GLObjectWrapper.hpp`，实测 4 条并发路径全中）。
   ⇒ **GL 端只剩路线 A**。这是一条**必须进设计的约束**，不是可以绕过的实现细节。
3. **D3D12 是"路线 A 收益最小"的一端**：它的资源创建本身占串行总时间 ~60%，而路线 A **不并行化创建**
   ⇒ 只有 1.28~1.62x；路线 B 才能到 1.75~3.01x。**选路线时不能只看 CPU 侧占比**。
4. **P4：deferred context 可承担"数据搬运"**（三端录 `CopyBuffer` staging → DEFAULT，immediate 提交后
   读回正确）。⇒ 路线 B 的"数据搬运半"有现成机制；GL 无 deferred context（DG 既定：
   `NumDeferredContexts` 必须为 0），其搬运只能留在渲染线程。

## 3. 对 `V6.3` 的输入（路线取舍）

| 结论 | 依据 |
|---|---|
| **路线 A（CPU 侧准备并行 / 创建留渲染线程）是唯一四端通吃的形态** | GL 结构性只能走 A（§2.2）；A 在四端实测 1.28~2.64x |
| **路线 B 只在现代三端可用，且是 D3D12 上的主要收益来源** | §2.1 / §2.3 |
| 三个（可选）方向都已实测有据：`IThreadPool` 可用 / deferred context 可搬运 / 并发创建可行 | 本文件 + `Common/interface/ThreadPool.h` |
| ⇒ **设计目标 = 把"CPU 准备"与"GPU 创建"解耦**（前者可并行、后者按后端能力决定放哪） | 上三行 |
| ⚠️ 仍未测（`V6.3` 动手后才有结论）：**缓存生命周期契约**（裸指针键 → 稳定身份）与**驻留预算 / 回收** —— 本探针**不涉及** asg 缓存，只测 DG 的能力边界 | 本探针的范围声明 |

## 4. 探针自身踩过的两个坑（都是四端差异，值得记）

1. **deferred context 必须先 `Begin(ImmediateContextId)`** —— 不调则 `DeviceContextDesc::QueueType`
   是 `UNKNOWN`，**VK 后端**在第一条命令上直接断言 `Queue type is UNKNOWN`；
   **D3D11 是原生 deferred context、不调也能跑**。⇒ 只有四端实测才发现（`DeviceContext.h` 的
   `Begin` 文档写明了"must be called before any command"）。
2. **staging 缓冲只能 `MAP_FLAG_NONE`** —— `MAP_FLAG_DISCARD` 是给 `USAGE_DYNAMIC` 的"整块重写"语义
   用的，对 staging 用会被 **D3D11 断言拒绝**（`Failed to map buffer`）。
   ⚠️ 附带教训：DG 的 Debug 断言默认弹**模态对话框** ⇒ 无人应答即永久挂起（本次排障时把 4 次运行全部
   卡住、只能强杀）。探针已把 CRT 断言改道到 stderr（`_CrtSetReportMode`）—— **新探针建议照做**。

## 5. 复核触发条件

出现下列任一情况，回来重跑本探针并复核 §3 的路线选择：

- DG 升级 / 换基线（尤其**资源创建**路径与内存分配器的改动）；
- 某端出现"后台线程喂资源后画面错乱 / 偶发崩溃"（= 下限判据被现实打穿）；
- 想给 GL 打开路线 B（需要先在 GL 上让 context 对工作线程可用 —— 当前无此 API 途径）；
- `V6.3` 落地后需要把"并发创建可行"升级为"**asg 缓存契约下的**并发上行可行"（本探针**不覆盖**缓存）。
