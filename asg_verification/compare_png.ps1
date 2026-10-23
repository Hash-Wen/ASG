# compare_png.ps1 —— 两张 PNG 的像素差（v7 `V7.5`：蒙皮"绑定姿态恒等门"的判据载体）
#
# 为什么需要它：`cmake -E compare_files` 只能判"逐位相同"，而绑定姿态下
# `M_j = inv(mesh)·joint·IBM` 因浮点误差只有 **1 LSB** 差异（实测 max=1）⇒ 必须按**阈值**判。
#
# 用法：
#   powershell -File compare_png.ps1 -A a.png -B b.png [-MaxDiff 2] [-MinBigPct 1]
#   -MaxDiff   ：允许的最大单像素差（默认 2）；超过 ⇒ 退出码 1
#   -MinBigPct ：要求"差值 > 8 的像素"占比**至少**这么多（默认 0 ⇒ 不要求）
#                用于反向判据（"必须明显不同"，如"动画时刻 vs 绑定姿态"）
# 输出：`[compare] max=N big=P% mean=M`（门禁靠 PASS_REGULAR_EXPRESSION 抓这行）
param(
    [Parameter(Mandatory = $true)][string]$A,
    [Parameter(Mandatory = $true)][string]$B,
    [int]$MaxDiff = 2,
    [double]$MinBigPct = 0.0
)

Add-Type -AssemblyName System.Drawing

if (-not (Test-Path $A)) { Write-Error "[compare] missing '$A'"; exit 2 }
if (-not (Test-Path $B)) { Write-Error "[compare] missing '$B'"; exit 2 }

$ia = [System.Drawing.Bitmap]::FromFile((Resolve-Path $A).Path)
$ib = [System.Drawing.Bitmap]::FromFile((Resolve-Path $B).Path)

if ($ia.Width -ne $ib.Width -or $ia.Height -ne $ib.Height) {
    Write-Error ("[compare] size mismatch: {0}x{1} vs {2}x{3}" -f $ia.Width, $ia.Height, $ib.Width, $ib.Height)
    exit 2
}

$max = 0
$sum = 0.0
$big = 0.0
$count = [double]($ia.Width * $ia.Height)

for ($y = 0; $y -lt $ia.Height; ++$y) {
    for ($x = 0; $x -lt $ia.Width; ++$x) {
        $pa = $ia.GetPixel($x, $y)
        $pb = $ib.GetPixel($x, $y)
        $dr = [Math]::Abs($pa.R - $pb.R)
        $dg = [Math]::Abs($pa.G - $pb.G)
        $db = [Math]::Abs($pa.B - $pb.B)
        $d = [Math]::Max($dr, [Math]::Max($dg, $db))
        if ($d -gt $max) { $max = $d }
        if ($d -gt 8) { $big += 1.0 }
        $sum += $d
    }
}

$ia.Dispose()
$ib.Dispose()

$bigPct = 100.0 * $big / $count
$mean = $sum / $count
Write-Output ("[compare] max={0} big={1:F2}% mean={2:F3}" -f $max, $bigPct, $mean)

$ok = $true
if ($max -gt $MaxDiff) { $ok = $false; Write-Output ("[compare] FAIL: max {0} > allowed {1}" -f $max, $MaxDiff) }
if ($MinBigPct -gt 0.0 -and $bigPct -lt $MinBigPct) {
    $ok = $false
    Write-Output ("[compare] FAIL: big {0:F2}% < required {1:F2}%" -f $bigPct, $MinBigPct)
}
if (-not $ok) { exit 1 }
exit 0
