# MSAA 语义（四端实测）

> **性质**：一次性**实测**数据（非设计文档）。工具：`asg_verification/msaa_probe/`。
> **为什么测**：`planning/msaa.md` §4 把四件事列为 v6 `V6.4`（批次 4 首项）动手前的未知 ——
> ① `RGBA8_UNORM_SRGB` 靶上的 MSAA resolve **在哪个空间平均**（线性 / 编码）？四端是否一致？
> ② 多采样**深度靶 + DSV** 四端能否建出、MSAA 下深度测试是否生效？
> ③ **窗口路径**（默认 FBO / 交换链后备缓冲）上的 sRGB resolve 是否也一致（DG 自认的坏区）？
> ④ **读回口径**：`render_to_image` 的 staging 是单采样 ⇒ 上 MSAA 必须插 resolve；resolve 后读回的
>    像素与"1× 直渲"在**非边缘区域**是否**逐位一致**（若不一致 ⇒ **既有对拍基线全要重建**）？
> 在事实到手之前，四者都只能是猜测（①若四端不一致，四端对拍会**必然红**，且症状是"只有边缘像素不同"，极难定位）。
>
> - 日期：**2026-10-13**
> - 环境：NVIDIA GeForce RTX 4070 Laptop GPU；Windows
>   · D3D12：shader model **6_7** ｜ GL：**OpenGL 4.4**（NVIDIA **560.94**）｜ VK：API **1.3.280**、驱动 **48.376.0**
> - Diligent：`F:\03_WORKSPACE\Clion\.github_codes\DiligentEngine`（master 基线，`DILIGENT_INSTALL_DIR`）
> - 复现：`msaa_probe -m d3d12|gl|vk|webgpu --msaa 4`（D3D11 已于 2026-11-23 移除）
> - **本表已固化为回归断言**：`ctest -C Debug -L gpu -R gpu_msaa`（**8** 条 = `P1`/`P2` 离屏 4 条 + `P3` 窗口路径 4 条，见 `asg_verification/CMakeLists.txt`）。
>   任一端若把 resolve 挪到编码空间（或 GL 的 `FRAMEBUFFER_SRGB` 失效）、或不再支持多采样深度靶，
>   这些用例会**主动报警** → 回来复核本文件与 `planning/msaa.md` §4。

## 0. 方法与可信度

| 探针 | 几何与读回 | 为什么这样设计 |
|---|---|---|
| **`P1`** | `RGBA8_UNORM_SRGB` 靶 + MSAA 4×；**清成黑** + 只画"左下三角"（斜边 = 过屏幕中心的对角线）⇒ 斜边像素被**部分覆盖** ⇒ resolve 必出**中间值**；resolve → 非 MSAA 靶 → staging → `Map` → **全图扫描** | 判据**位置无关**：取"非 `0`/`255` 像素的**均值**"与阈值 **158** 比。依据 sRGB 为**凹函数** ⇒ `sRGB(mean) > mean(sRGB)`；且**逐覆盖率 k 都有** `L(k) > E(k)`（k=1/4: 137 vs 64；2/4: 188 vs 128；3/4: 225 vs 191，间隙 ≥34）⇒ **任意覆盖率分布下** `mean_linear > mean_encoded` **恒成立**。可判别、不受 GL 回读行序翻转影响 |
| **`P2`** | `RGBA8_UNORM` + `D32_FLOAT` **`SampleCount = 4`** 颜色/深度靶 + DSV；同一**全屏**三角形**两次绘制：先近（z=0.3，红）后远（z=0.7，蓝）**，深度 `LESS` + 写；读回中心 1/2 区域 | ⚠️ **顺序敏感正是判别力所在**：深度生效 ⇒ 远的被剔除 ⇒ **全红**；深度失效 ⇒ 后画的覆盖 ⇒ **全蓝**。（反序"先远后近"两种情况全是红，测不出任何东西） |
| 基线 | **`P2-base`** 用 1 采样跑同一套"先近后远" | **守探针自身**：基线若错，说明探针逻辑有问题，MSAA 的结论一律不可信 |
| **`P3`** | **窗口路径**：开真实窗口 + 交换链（`RGBA8_UNORM_SRGB`）→ 建 MSAA 4× 靶 → resolve 到**交换链后备缓冲**（GL 端即**默认 FBO 0**）→ `CopyTexture(后备缓冲→staging)` → `Map` → **同 `P1` 判据**；另跑一条 1× 基线 | 目的地从"离屏单采样纹理"换成"**默认 FBO / 后备缓冲**"—— 这是 DG 自认的坏区（issue **#124**）。1× 基线守"窗口读回链"本身。`--window` 才跑 |
| **`P4`** | **读回口径**：同一 `P1` 几何跑**两遍** —— ① 1× **直接**渲到单采样 sRGB 靶 → 读回（= 今天的 `render_to_image`）；② 4× 渲到多采样靶 → **resolve 到同一单采样靶** → 读回（= 上 MSAA 后的 `render_to_image`）；**逐像素比对** | 直接回答"**上 MSAA 后既有对拍基线要不要重建**"。判据：差异必须**只**落在几何边缘（对角线两侧 ~2 px 带内）+ 占比 ≤ **2%**。几何在图像空间是 `u+v=0` 或 `u−v=0` 之一（取决于该端 y 翻转）⇒ 判据对两条对角线**取最小距离**，天然与翻转无关 |
| **`P4-window`** | `P4` 的**窗口路径版**：同样是"1× 直渲读回 vs 4× resolve 后读回"的逐像素比对，但 resolve 的**落地对象**是**交换链后备缓冲**（GL 端即默认 FBO 0）；**复用 `P3` 已有的 1× 读回 + 同一次开窗运行** | `P4` 与 `P4-window` 的差别**只有落地对象**（普通纹理 / 后备缓冲）⇒ 后者补上 `P3` 那条路的**读回口径**。开销与用例数都为零 ⇒ 就地加固既有 `*_window` 用例（`§4.2`） |

**探针自身的坑（已修，记此以警后来）**：`P2` 第一版用了**半屏**三角形却按"全屏"统计 ⇒ 未覆盖区的**清屏黑**被 `analyze_p2` 判成"非红非蓝" ⇒ **四个后端同时以完全相同的方式 FAIL**。
⇒ 教训：**"探针自判 FAIL"要先怀疑探针** —— 尤其当多端失败方式完全一致、且基线也失败时。

## 1. `P1` 结论：sRGB 靶上的 MSAA resolve **四端都在线性空间**（一致）

| 后端 | 中间值像素数 | 均值 | 判定 | 直方图（值 : 个数） |
|---|---|---|---|---|
| D3D11 | 128 | **188.00** | **linear** | `188 : 128` |
| D3D12 | 128 | **188.00** | **linear** | `188 : 128` |
| **OpenGL** | 128 | **181.00** | **linear** | `137 : 64`、`225 : 64` |
| Vulkan | 128 | **188.00** | **linear** | `188 : 128` |

**判读**：

1. **四端一致，全部线性空间平均** ⇒ `RGBA8_UNORM_SRGB` 上**不存在**"某端按编码字节平均"的分歧
   ⇒ `planning/msaa.md` §3.5.5 **发现 A**（DG 的 GL 后端在设备初始化时一次性 `glEnable(GL_FRAMEBUFFER_SRGB)`，
   而 resolve 走的 `glBlitFramebuffer` **不碰**该状态）**被实测确认**，`P1` 的风险解除。
2. 换算验证：斜边过半覆盖 ⇒ 线性 `0.5` → sRGB 编码 **188**（D3D11/D3D12/VK 全部命中该值）；
   若走编码空间应为 **128** ⇒ 判定区间干净，无"含糊"地带。
3. **GL 的均值 181 ≠ 188，不是偏差而是采样点布局不同**（见 §2）—— 但两者同落线性侧，判定不受影响。

## 2. 意外收获：**GL 的 MSAA 采样点布局与 D3D/VK 不同** ⚠️

直方图直接把这件事摊开了：

| 后端 | 出现的覆盖率 | 中间值 |
|---|---|---|
| D3D11 / D3D12 / Vulkan | **只有 `2/4`** | `188` × 128 |
| **OpenGL** | **只有 `1/4` 与 `3/4`**（`2/4` 一个都没有） | `137` × 64、`225` × 64 |

**判读**：中间值像素数（128）四端相同，但**覆盖率谱**不同 ⇒ **MSAA 的采样点位置（sample locations）是 per-backend 的**。

**⇒ 对 `V6.4` 判据设计的直接输入（重要）**：

> **MSAA 档的四端**逐像素**对拍 `max=0` 在原理上不可能实现** —— 差异不是来自几何或着色，
> 而是来自**采样点布局**这一硬件/后端属性。⇒ 四端互拍**只能**走"超限占比"阈值（沿用跨实现档 ≤2%），
> 且**边缘像素的差异量级本身会随覆盖率谱变化**（本例同一场景 GL 出 137/225、其余端出 188）。

此前该结论只是**推测**（"MSAA 本就改边缘像素"），本表给了**量化证据**。

## 3. `P2` 结论：多采样深度靶 + DSV **四端可用**，MSAA 下深度测试**正确生效**

| 后端 | `P2-msaa-depth-create` | `P2-msaa-depth-occlusion`（MSAA 4×） | `P2-base-occlusion`（1× 基线） |
|---|---|---|---|
| D3D11 | **ok** | **ok**（red 2048 / blue 0 / other 0） | ok |
| D3D12 | **ok** | **ok**（同上） | ok |
| OpenGL | **ok** | **ok**（同上） | ok |
| Vulkan | **ok** | **ok**（同上） | ok |

**判读**：

1. `D32_FLOAT` + `SampleCount = 4` + `BIND_DEPTH_STENCIL` 四端**均能创建**，DSV 正常、PSO 接受 `DSVFormat = D32` + `SmplDesc.Count = 4`（无 DG 错误）。
2. **MSAA 下深度测试确实生效**（先近后远 ⇒ 远的被剔除 ⇒ 全红）⇒ 生产路径"颜色靶 + 深度靶同采样数"的前提成立。
3. **深度不需要 resolve** —— 本探针全程未对深度做 `ResolveTextureSubresource`，四端均正常
   ⇒ 与 `planning/msaa.md` §3.5.1（VSG 仅在"需读回深度"时才建单采样深度靶）与 §3.5.2（DG 官方建多采样深度靶但从不 resolve）**三条独立证据一致**。
4. GL 端**没有**出现 FBO 不完整 / 采样数不匹配之类的问题 ⇒ `planning/msaa.md` §4 的 `P2`（原本担心的"GL 的 FBO 完整性"）**风险解除**。

## 4. `P3` 结论：**窗口路径（默认 FBO / 交换链后备缓冲）同样是线性空间**（四端一致）

工具：`msaa_probe --window -m <backend> --msaa 4`（2026-10-13）。与 `P1` 同判据，但把 MSAA resolve 的
目的地换成**交换链后备缓冲**（GL 端即**默认 FBO 0**）—— 这正是 DG 在源码里自己注明的坏区
（`DeviceContextGLImpl::CommitDefaultFramebuffer`："sRGB conversion control for default framebuffers
is totally broken"，issue **#124**，见 `planning/msaa.md` §3.5.5 发现 B）。

| 后端 | 1× 基线中间值数（应 0） | MSAA 4× 中间值数 | 均值 | 判定 | 直方图（值 : 个数） |
|---|---|---|---|---|---|
| D3D11 | 0 | 200 | **188.00** | **linear** | `188 : 200` |
| D3D12 | 0 | 200 | **188.00** | **linear** | `188 : 200` |
| **OpenGL** | 0 | 280 | **182.00** | **linear** | `137 : 120`、`188 : 40`、`225 : 120` |
| Vulkan | 0 | 200 | **188.00** | **linear** | `188 : 200` |

**判读**：

1. **窗口路径与离屏（`P1`）结论完全一致：四端全在线性空间平均**（D3D11/D3D12/VK 全 `188`；GL 出
   `1/4`+`3/4` 混合覆盖率、均值 `182`，与 `P1` 的 `181` 同族）⇒ **DG 自认的"默认 FBO 的 sRGB 控制
   坏区"（issue #124）在这条路径上未表现为色彩空间错**。`planning/msaa.md` 的 `P3` 风险**解除**。
2. 1× 基线四端均为"无中间值"（边缘只有 0/255）⇒ "resolve → `CopyTexture(后备缓冲→staging)` →
   `Map`"这条**窗口读回链**本身是通的 —— 结论可信（这是探针的自我守门项）。
3. GL 端 `FRAMEBUFFER_SRGB`（`CommitDefaultFramebuffer` 里按 RT0 格式特判的那段）在
   `glBlitFramebuffer` 路径上**没有**引入二次编码（否则中间值会退化到 `221` 附近）。
4. ⚠️ **采样点布局差异（§2）在窗口路径同样存在**（GL 出 `137/188/225`，其余端全是 `188`）⇒
   窗口路径的 MSAA 档四端**同样不能**逐像素 `max=0` 对拍（与 §2 的结论一致、非新问题）。

### 4.1 探针暴露的两条**实现硬约束**（生产实现必须照做）

> 这两条**不是** DG 的 bug，而是"交换链 / 默认 FBO"这条路固有的：DG 的交换链 `SwapChainDesc` 没有
> 采样字段（见 `planning/msaa.md` §2 结论 ①）⇒ MSAA 只能在**自建靶**上做，于是就有了这些问题。

1. **D3D 端多采样颜色靶必须建 `TYPELESS` + 显式 sRGB RTV 视图 + resolve 时显式指定 sRGB 格式。**
   D3D 的**交换链图像本身不是 sRGB**（sRGB 只在 RTV 视图上，见 `SwapChainD3D11Impl::CreateRTVandDSV`
   的 `RTVDesc.Format = ColorBufferFormat`），而 `ResolveSubresource` 要求源/目标格式精确相同或
   typeless（`VerifyResolveTextureSubresourceAttribs`）⇒ 直接拿 `RGBA8_UNORM_SRGB` 的 MSAA 靶 resolve
   到后备缓冲会**直接报错**（D3D11 实测：`source (RGBA8_UNORM_SRGB) and destination
   (RGBA8_UNORM) ... must match exactly or be compatible typeless formats`）。
   DG 官方 `Tutorial17_MSAA` 的正解：靶建 **`TEX_FORMAT_RGBA8_TYPELESS`** + RTV 视图用 sRGB +
   `ClearValue.Format = SRGB`，并且 **`ResolveTextureSubresourceAttribs::Format` 必须显式填 SRGB**
   —— 否则 DG 会按**目标**的 `RGBA8_UNORM` 解析（`DeviceContextD3D11Impl::ResolveTextureSubresource`
   的 typeless 分支取的是目标格式）⇒ **退化为编码空间平均（中间值 `128`）**。
   VK / GL 的交换链图像**本就是 sRGB**，无需 typeless（KHR/原生 sRGB 交换链格式）。
2. **读回 staging 的格式必须与后备缓冲纹理格式一致**（`CopyTexture` 不做格式转换）：
   D3D 端后备缓冲纹理是 `RGBA8_UNORM`，GL / VK 端是 `RGBA8_UNORM_SRGB`。

> ⚠️ 另有一处**探针对生产配置的有意偏离**：为让 VK 能把后备缓冲当 copy 源，探针给交换链 `Usage`
> 显式加了 `SWAP_CHAIN_USAGE_COPY_SOURCE`（默认只有 `RENDER_TARGET`）。该位不影响 sRGB 语义，
> **生产实现不需要**它。

### 4.2 窗口路径的读回口径（`P4-window-*`，2026-10-13）

**为什么要在窗口路径把 `P4` 再跑一遍**：`§5` 的 `P4` 是"多采样靶 → resolve 到**普通纹理** → 读回"，
而窗口路径是"多采样靶 → resolve 到**交换链后备缓冲**（GL 端即默认 FBO 0）→ `CopyTexture` → `Map`"
—— 正是 `§4` 那条 DG 自认坏区（issue **#124**）的路。**resolve 的落地对象不同**，两条路各自需要证据。
判据与 `§5` 完全相同（差异只许落在对角线两侧 ~2 px 内 + 占比 ≤ 2%），几何也相同（清黑 + 左下三角）。
**复用 `P3` 已有的 1× 读回 + 同一次开窗运行 ⇒ 零额外渲染开销。**

工具：`msaa_probe --window -m <backend> --msaa 4`（窗口 240×240 = 57600 px；2026-10-13）。

| 后端 | `P3` 1× 基线中间值（应 0） | `P3` 4× 中间值 / 均值 | **`P4-window` 差异** | **离对角线 >2 px** | 最远距离 | 判定 |
|---|---|---|---|---|---|---|
| D3D11 | 0 | 200 / **188.00** | 200 / 57600（0.35%） | **0** | **0.20 px** | **非边缘逐位相同** |
| D3D12 | 0 | 200 / **188.00** | 200 / 57600（0.35%） | **0** | **0.20 px** | **非边缘逐位相同** |
| OpenGL | 0 | 280 / **182.00** | 280 / 57600（0.49%） | **0** | **0.29 px** | **非边缘逐位相同** |
| Vulkan | 0 | 200 / **188.00** | 200 / 57600（0.35%） | **0** | **0.20 px** | **非边缘逐位相同** |

**判读**：

1. **窗口路径与 `§5` 同结论：resolve 只改"部分覆盖"的边缘像素，非边缘逐位不变**（四端 `out_of_band = 0`；
   `worst_band` 0.20~0.29 px，远小于 2 px 带 ⇒ 余量充足）。
2. ⇒ `§5` 那条「**上 MSAA 后既有对拍基线不必重建**」**在交换链后备缓冲这条路上同样成立** ——
   此前只在离屏纹理上证过，现在它不再只是离屏的性质。
3. GL 的差异数 **280 > 其余端 200**、均值 **182.00 ≠ 188.00**：与 `§2` / `§4` 的**采样点布局差异同源**
   （GL 出 `1/4`+`3/4` 两种覆盖率 ⇒ 跨界像素更多），**不是偏差**，判定不受影响。
4. ⇒ `M1` 第二步（窗口路径生产落地）在**读回口径**上**无额外风险**；色彩空间（线性 / 编码）属性仍由
   `§4` 守（同一 DG API）。

**门禁落点（不新增用例）**：`P4-window-interior-identical` / `P4-window-edge-only` 两个键进既有的
`gpu_msaa_{d3d11,d3d12,gl,vk}_window` 的 `--expect`；其中 `P4-window-interior-identical` **同时进自判**
（`exit 1`）—— 非边缘逐位相同是**硬不变量**，破了就意味着"对拍基线口径被打破"，任何阈值都不该容忍，
故不依赖 `--expect` 也要守。`gpu` 组仍 **57** 条，4 条窗口用例合计 **≈2.3 s**
（对比：全量 57 条里最慢的 15 条是 `scene_diff` 四端 × 6 视角类用例，单条 14~19 s）。

## 5. `P4` 结论：**非边缘区域与 1× 逐位相同**（四端一致）⇒ **既有对拍基线不必重建**

工具：`msaa_probe -m <backend> --msaa 4`（`P4` 随离屏 `P1`/`P2` 一起跑；2026-10-13）。同 `P1` 几何，
1× **直渲** vs 4× **resolve 后读回**，逐像素比对。

| 后端 | 差异像素 / 总数 | 占比 | **离对角线 >2 px 的差异** | 差异离对角线最大距离 | 判定 |
|---|---|---|---|---|---|
| D3D11 | 128 / 8192 | 1.56% | **0** | **0.18 px** | **非边缘逐位相同** |
| D3D12 | 128 / 8192 | 1.56% | **0** | **0.18 px** | **非边缘逐位相同** |
| OpenGL | 128 / 8192 | 1.56% | **0** | **0.18 px** | **非边缘逐位相同** |
| Vulkan | 128 / 8192 | 1.56% | **0** | **0.18 px** | **非边缘逐位相同** |

**判读**：

1. **四端完全一致**（差异集大小与位置分布都相同）⇒ **resolve 只改边缘像素**，内部像素**逐位不变**。
2. ⇒ **`render_to_image` 插入 resolve 后，`sample_count=1` 档零扰动是构造性的；"上 MSAA 后的既有
   对拍基线"也只需接受"边缘像素按 MSAA 语义变化"** —— **不需要重建基线**。`V6.4` 落地的对拍判据
   因此可沿用：**1× 档逐位不变 + MSAA 档四端互拍走"超限占比"**（§2）。
3. 差异数 `128` 与对角线穿过的像素数吻合（128×64 图上斜边跨界像素 ≈ 128 个）；`0.18 px` 远小于
   2 px 带 ⇒ 判据余量充足，不会因抖动误报。
4. 为什么"必然逐位相同"：MSAA **未开 sample shading** ⇒ 每像素仍只在**像素中心**着色一次，全覆盖
   像素的所有采样取到同一个值 ⇒ resolve 出的字节与 1× 直渲一致。只有"部分覆盖"的边缘像素才会与
   背景线性平均（这正是 §1 里那些 `188` / `137` / `225` 的来源）。

## 5.1 生产路径（`V6.4` 落地）实测（2026-10-13，`C72`）

**与 §5 的区别**：§5 是 **DG 层探针**（自建管线、清黑 + 纯白三角、已知平台值与覆盖率 ⇒ 能逐像素判色彩空间）；
本节是**生产路径**（`asg::RenderEngine::initialize_offscreen(sample_count=4)` + `render_to_image` + `scene_diff`），
只能做**不依赖覆盖率**的判据（原因见 `planning/msaa.md` §6.1）。

工具：`scene_diff --scene {materials,toycar} --msaa {1,4}`（1280×720，四端）。

| 档 | `vk` vs `d3d12` | `vk` vs `d3d11` | **`vk` vs `gl`** | 备注 |
|---|---|---|---|---|
| **1×**（默认 / `--msaa 1`） | max=1 over(8)=0.0000% | max=1 | max=1 over(8)=**0.0000%** | 四端**逐位一致**（`gpu_rg_*` 长期守此） |
| **4×** | max=2 | max=2 | max=**94** over(8)=**0.1341%** | materials；toycar 同档 **0.1388%** |

**判读**：

1. **4× 档 `vk` vs `gl` 的差异不是缺陷，是 §2 那条结论的直接后果** —— GL 与 D3D/VK 的**采样点布局不同**
   ⇒ 同一几何的边缘像素覆盖率不同 ⇒ 平均值不同。`max=94` 集中在边缘，占比 `≈0.14%` 远低于跨实现档 `2%`。
2. **反过来可当"MSAA 真的生效"的指纹**：`1×` 档四端**逐位一致** ⇒ 若某端 MSAA 静默未生效（靶 / PSO 没按
   `N×` 建、resolve 没执行），它与另三端的差异会**塌回 ≈0**。故 `gpu_msaa_resolve` 用**下限判据**
   `--require-cross-over 0.02%`（实测 `0.134%` ⇒ 余量 ≈6.7×）；`gpu_msaa_resolve_floor_meta`（`WILL_FAIL`，
   下限设 `1%`）证明该判据**有牙齿**、不会退化成恒真。
3. **零扰动到字节**：`--msaa 1` 与不带该参数的 `materials_vk.png` **SHA256 完全相同**（`--views 1`）。
4. ⚠️ **色彩空间（线性 / 编码）在本节不做断言**（覆盖率未知 ⇒ 不可判别），该属性由 §1/§4 守（同一 DG API）。

**门禁落点**：`gpu_msaa_diff_materials` / `gpu_msaa_diff_toycar`（`--msaa 4 --views 3`，门禁环分辨率；四端互拍 ≤2%）+
`gpu_msaa_resolve`（指纹下限）+ `gpu_msaa_resolve_floor_meta`（元断言）。

## 5.2 窗口路径（生产引擎）实测（2026-10-13，`C75`）

**与 §4.2 的区别**：§4.2 是 **DG 层探针**（`msaa_probe --window`，能读回后备缓冲 ⇒ 有逐像素判据）；本节是
**生产引擎**的窗口路径（`asg::Viewer` + 配置链的 `"render"` 段 `sample_count`；`V6.16` `X6` 起
`WindowTraits::render_settings` 持 `ref_ptr<Settings>`），**没有读回通道**
⇒ 只有"是否真的开了"的启动指纹 + 无错，**没有逐像素判据**（明确接受的边界，见 `planning/msaa.md` §13 `5`）。

| 目标 | 命令 | 四端实测（D3D11 / D3D12 / Vulkan / OpenGL） |
|---|---|---|
| `viewer`（引擎窗口路径） | `viewer -m <backend> --msaa 4` | 均报 `info: [render_engine] window msaa targets initialized 1280x720 (msaa 4x)`，无 DG 错误 |
| `gl_minimal`（直连 DG，按 `P3` 自建靶） | `gl_minimal -m <backend> --msaa 4` | 均报 `MSAA effective = 4×` + `rendered frames OK (..., msaa=4×)`，无 DG 错误 |
| 非法档位 | `gl_minimal -m d3d11 --msaa {8,2}` | `--msaa N unsupported (only 1 / 4) => treating as 1x` ⇒ 生效值 `1×` |

**零扰动**：`--msaa 1`（或不带该参数）时窗口靶**根本不建**（`sample_count == 1` 是构造性短路）⇒
`use_fixed_target_` 仍为 `false`，渲染路径与上 MSAA 之前相同（**无 `window msaa targets initialized` 行
即是凭据**）；字节级零扰动由 §5.1 `3` 的 SHA256 断言在**离屏侧**硬守。

**围栏**：`gpu` 组 **57/57**（275.29 s，**无新增用例** —— 窗口路径无读回，不做假判据）+ 非 `gpu` **21/21**（9.05 s）。

## 6. 对 `planning/msaa.md` 的输入汇总

| 探针 / 项 | 原评级 | 实测后 | 依据 |
|---|---|---|---|
| `P1` sRGB resolve 语义 | 头号风险（"很可能分歧"→ 源码核查后降为"很可能一致"） | ✅ **已定论：四端线性、一致** | §1 |
| `P2` 多采样深度靶 | 风险（GL 的 FBO 完整性存疑） | ✅ **已定论：四端可用、深度测试生效、无需 resolve** | §3 |
| `P3` 窗口路径（默认 FBO）+ sRGB resolve | 风险⬆️（DG 自认坏区，issue #124） | ✅ **已定论：四端线性、与离屏一致**；另暴露**两条实现硬约束** | §4 / §4.1 |
| `P4` 读回口径（`1×` vs `4×`） | 未测（若内部像素也变 ⇒ **既有对拍基线全要重建**） | ✅ **已定论：非边缘区域逐位相同、四端一致** ⇒ **基线不必重建** | §5 |
| `P4-window` 窗口路径读回口径 | 原不在清单内（`P4` 只覆盖"resolve 到普通纹理"） | ✅ **已定论：交换链后备缓冲这条路上同样"非边缘逐位相同"**（四端 `out_of_band=0`）⇒ `M1` 第二步无额外风险 | §4.2 |
| 四端 MSAA 互拍的判据 | 推测"MSAA 会改边缘像素" | ⚠️ **量化确认**：采样点布局 per-backend ⇒ **`max=0` 不可能** | §2 |

## 7. 复核触发条件

- DG 升级 / GL 后端改动 `FRAMEBUFFER_SRGB` 相关逻辑（`RenderDeviceGLImpl.cpp` / `GLContextState.cpp`）
  ⇒ 复核 §1（线性空间结论）、§3（`P2` 可用性）；
- DG 改动**交换链 / 默认 FBO** 相关代码（`SwapChainD3D11Impl` / `SwapChainVkImpl` / `SwapChainGLBase`
  / `DeviceContextGLImpl::CommitDefaultFramebuffer`）⇒ 复核 §4 / §4.1（窗口路径结论 + 两条实现硬约束）；
- DG 改动 **resolve / 光栅化**相关代码，或门禁里 **`P4-interior-identical` 报警**（resolve 开始污染
  内部像素）⇒ 复核 §5（`P4` 结论 + "基线不必重建"的前提）；
- 更换 GPU 厂商（采样点布局是驱动/硬件属性）⇒ 复核 §2（覆盖率谱可能再变，直接影响对拍阈值）；
- 门禁 `gpu_msaa_{d3d11,d3d12,gl,vk}[_window]` 报警 ⇒ 先看本节前三条，再按 `docs/README.md` §5 的
  回写约定更新本文件；
- 门禁 **`gpu_msaa_resolve`** 报"差异塌回 1× 档"（低于 `0.02%` 下限）⇒ **先怀疑某端 MSAA 静默未生效**
  （靶 / PSO 没按 `N×` 建、resolve 没执行），**不要**先调门限 —— 复核 §5.1 判读 2；
- 门禁 **`gpu_msaa_{d3d11,d3d12,gl,vk}_window`** 报 **`P4-window-interior-identical` 自负失败**（自判，`exit 1`）
  ⇒ resolve 开始污染**非边缘**像素、或某端在**后备缓冲**这条路上多做/少做一次 sRGB 编码
  ⇒ **先怀疑"对拍基线口径被打破"**，逐条核对 §4.2 与 §5，再动阈值；
- 门禁 **`gpu_msaa_diff_*`** 的 `vk` vs `gl` 占比**长期高于 2%** ⇒ 复核 §5.1（该差异本应只在边缘、
  `≈0.14%` 量级），并回到 §2 看采样点布局是否变了；
- `gpu_msaa_resolve_floor_meta` **意外通过**（`WILL_FAIL` 用例本该失败）⇒ 说明下限判据**退化成恒真**
  （占比算错 / 下限被绕过）⇒ 复核 `scene_diff` 的 `--require-cross-over` 分支。
