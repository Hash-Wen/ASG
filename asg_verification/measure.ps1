# measure.ps1 -- trusted measurement harness (v7 M7, 2026-10-21)
#
# Why: cross-backend pixel comparison is our judgement criterion, but the same source
# produced DIFFERENT numbers across runs. Root cause: `cmake --build` was started in the
# background and "done" was inferred from the launcher process exiting, which is NOT
# synchronized with cl.exe/msbuild -> we sometimes measured a STALE binary. That silently
# invalidates every A/B conclusion.
#
# Rules (all three are mandatory):
#   1. build SYNCHRONOUSLY, abort on non-zero exit code;
#   2. run every scene TWICE, the max/blob fingerprint must match character by character;
#   3. mismatch => mark UNRELIABLE, that scene's numbers must not be used.
#
# Usage:
#   powershell -ExecutionPolicy Bypass -File asg_verification\measure.ps1
#   powershell -ExecutionPolicy Bypass -File asg_verification\measure.ps1 -Scenes normal,materials
#
# NOTE: keep this file ASCII-only. Windows PowerShell 5.1 reads .ps1 as ANSI unless a BOM
# is present, so non-ASCII text turns into mojibake and breaks parsing.

param(
    [string[]]$Scenes = @("normal", "materials", "toycar"),
    [string]$BuildDir = ".build",
    [string]$Config = "Debug",
    [string]$Backends = "vk,gl",
    [int]$Views = 1
)

# Native tools write warnings to stderr; with "Stop" PowerShell turns those into a
# terminating NativeCommandError and aborts the run. Keep it non-terminating and check
# $LASTEXITCODE explicitly instead.
$ErrorActionPreference = "Continue"
$repo = Split-Path -Parent $PSScriptRoot
Set-Location $repo

Write-Host "=== [1/3] synchronous build (asg + scene_diff) ===" -ForegroundColor Cyan
$t0 = Get-Date
& cmake --build $BuildDir --config $Config --target asg scene_diff 2>&1 |
    Select-String -Pattern "error C|error LNK|\.vcxproj ->" | ForEach-Object { $_.Line.Trim() }
if ($LASTEXITCODE -ne 0) {
    Write-Host "BUILD FAILED (exit=$LASTEXITCODE) - refusing to measure" -ForegroundColor Red
    exit 1
}
$exe = Join-Path $repo "$BuildDir\bin\$Config\scene_diff.exe"
if (-not (Test-Path $exe)) {
    Write-Host "missing $exe" -ForegroundColor Red
    exit 1
}
$exeTime = (Get-Item $exe).LastWriteTime
Write-Host ("build ok ({0:N1}s), exe timestamp = {1:HH:mm:ss}" -f ((Get-Date) - $t0).TotalSeconds, $exeTime)

function Get-Fingerprint([string]$scene)
{
    $out = & $exe --scene $scene --backends $Backends --views $Views 2>&1
    $line = $out | Where-Object { $_ -match "cross-impl" } | Select-Object -First 1
    if ($null -eq $line) { return "NO-OUTPUT" }
    $m = [regex]::Match($line, "max=(\d+).*?maxblob=(\d+)\(([\d.]+)%")
    if (-not $m.Success) { return "UNPARSED: " + $line.Trim() }
    return ("max={0} blob={1} blobpct={2}" -f $m.Groups[1].Value, $m.Groups[2].Value, $m.Groups[3].Value)
}

Write-Host ""
Write-Host "=== [2/3] double-run check ===" -ForegroundColor Cyan
$rows = @()
foreach ($scene in $Scenes)
{
    # Warm-up: the first run right after a build can differ (shader/PSO warm-up). Discard it,
    # otherwise a transient first-run state is reported as UNRELIABLE.
    $null = Get-Fingerprint $scene
    $a = Get-Fingerprint $scene
    $b = Get-Fingerprint $scene
    $ok = ($a -eq $b)
    $rows += [pscustomobject]@{ Scene = $scene; Run1 = $a; Run2 = $b; Stable = $(if ($ok) { "OK" } else { "UNRELIABLE" }) }
    if ($ok) {
        Write-Host ("{0,-12} OK          {1}" -f $scene, $a) -ForegroundColor Green
    } else {
        Write-Host ("{0,-12} UNRELIABLE  run1: {1}" -f $scene, $a) -ForegroundColor Red
        Write-Host ("{0,-12}             run2: {1}" -f "", $b) -ForegroundColor Red
    }
}

Write-Host ""
Write-Host "=== [3/3] summary ===" -ForegroundColor Cyan
$bad = @($rows | Where-Object { $_.Stable -ne "OK" })
if ($bad.Count -eq 0) {
    Write-Host "all stable - numbers from this run are trustworthy" -ForegroundColor Green
    exit 0
}
Write-Host ("{0} scene(s) not reproducible - do NOT use them for A/B conclusions" -f $bad.Count) -ForegroundColor Red
exit 2
