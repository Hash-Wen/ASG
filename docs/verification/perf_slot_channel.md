# 性能数据：并行录制与槽位通道 / Deferred Recording & Slot Channel Performance

> **来源**：自 `CHANGELOG.md`（里程碑 E、v4 F.3）搬出（2026-09-12），数字逐字保留。
> 工具：`asg_verification/mt_stress`（并行录制基准）、`asg_verification/scene_diff --repeat N` + `PLS_BENCH=1`（吞吐）。
> ⚠️ 绝对值受机器/环境浮动影响（同一配置 `~10%` 波动属正常），**看趋势与量级，不要当硬指标**。
>
> ⚠️ **口径提示（2026-12-08）**：本文件数字是 **2026-09** 的历史基线，**不能直接当作"还剩多少优化空间"的分母** ——
> 同机复核显示 Debug/Release 差异达 **18~38×**，当前 Release 实测已降至 **0.74~1.9 µs/draw**
> （且 1500 draw 时并行录制为负收益）。现值、分档倍数与 100× 判定见 **`planning/perf_headroom.md`**。

## 里程碑 E：deferred 并行录制（2026-09-08）

**小场景**（`model_viewer` 15 mesh，`cpu_submit`）：`--threads 0` ≈ 0.42 ms、`--threads 1` ≈ 0.42 ms
（deferred 路线持平）、`--threads 4` ≈ 1.05 ms（spawn/join 主导，小场景倒挂属预期）。

**大场景压测**（`mt_stress`，程序化 N 个独立立方体 draw，Vulkan，`cpu_submit`）：

| count | threads 0 | threads 1 | threads 4 | threads 8 | 加速比（4 vs 0） |
|---|---|---|---|---|---|
| 1500 | ~9.2 ms | ~10.7 ms | ~5.4 ms | — | ~1.7× |
| 10000 | ~63 ms | — | ~34 ms | ~33.5 ms | ~1.9× |

- `threads 1` 慢于 `threads 0` ~15% = deferred 每帧 Begin/Finish/Execute list 封装开销（单线程无并行收益）；
- `threads 8` 与 `threads 4` 持平 → 并行 draw 在 4 worker 近饱和，剩余瓶颈为主线程串行
  `collect + 缓存 warm-up` 与 spawn/join。

**E3-v 复测**（材质参数路线改动后，Vulkan，count=1500，`cpu_submit`）：`threads0 ≈ 10.2 ms` /
`threads4 ≈ 5.9 ms`（加速比 ~1.73×，与 E.1 存档 ~1.7× 一致；绝对值 +~10% 属浮动——E3-b 仅首次打包
改动，非逐帧热点）。

## v4 F.3：槽位通道吞吐（2026-09-11）

**条件**：1280×720，CPU 提交 ms/帧，**稳态 10 帧均值**（`--repeat 40` + `PLS_BENCH=1`；
首 30 帧均值偏高，含几何/纹理缓存的惰性建立——只看稳态窗口）。

| 后端 | 256 draw（t=0） | 1600 draw（t=0） | 1600 draw（t=4） |
|---|---|---|---|
| D3D12 | 3.05 | 17.28 | 6.37 |
| Vulkan | 3.60 | 21.97 | 7.30 |

**换算**：单线程每 draw ≈ **10.8 µs**（D3D12）/ **13.7 µs**（VK）；4 worker 降至 ≈ **4.0 / 4.6 µs**
（**2.7~3.0×**）。

## 容量与代价（v4 F.3 结论）

- 容量：`k_draw_item_slots_per_block (256) × k_draw_item_max_blocks (64) = 16384` draw/路径
  （单块不可能大于 64KB——D3D11 constant buffer 硬上限）；超出即报错一次并截断；
  ⚠️ **2026-12-08 该括号已失效**：v8 迁 `StructuredBuffer` 后块大小不再受 64 KB 限制
  （`src/backend/draw_item.h:231-232`）⇒ 16384 是**配置常量**而非硬件上限（`roadmap_v8.md` §B.8 P-1「非瓶颈」）；
- **逐 draw 重绑的动态缓冲代价**：同场景（1600 draw）CPU 提交 **17.3 ms → 33.2 ms（约翻倍）** ⇒
  必须按「每帧 / 每 SRB / 每块只刷新一次」的备忘策略（见 `gl_backend.md` §8.9）。
