# ---------------------------------------------------------------------------
# 一键上手（Windows）：检查前置 → 配置 → 构建 → 快速验证。
#
# 用法（在仓根）：
#     .\scripts\bootstrap.ps1                 # Debug + 跑 [core] 冒烟测试
#     .\scripts\bootstrap.ps1 -Config Release
#     .\scripts\bootstrap.ps1 -SkipTests      # 只构建
#
# 前置（脚本会逐项检查，缺什么报什么）：
#   1. Visual Studio 2022，且装了「使用 C++ 的桌面开发」工作负载
#   2. 环境变量 VCPKG_ROOT 指向 vcpkg 根（含 scripts/buildsystems/vcpkg.cmake）
#   3. Diligent 的 install 产物：环境变量 DILIGENT_INSTALL_DIR（可选 —— 未设时由顶层
#      CMakeLists 回退到「仓根相邻布局」，仍找不到会给出明确报错）
#
# 为什么需要 Diligent 的预编译 install：它不在 vcpkg 里（见 docs/decisions/decisions.md D99）。
# 这是新机器上手最不友好的一步，所以脚本把它单独检查、单独报错。
# ---------------------------------------------------------------------------
[CmdletBinding()]
param(
    [ValidateSet('Debug', 'Release')][string]$Config = 'Debug',
    [switch]$SkipTests
)

$ErrorActionPreference = 'Stop'

function Write-Step {
    param([string]$Text)
    Write-Host "`n=== $Text" -ForegroundColor Cyan
}

function Stop-WithError {
    param([string]$Text)
    Write-Host "`nERROR: $Text" -ForegroundColor Red
    exit 1
}

$root = Split-Path -Parent $PSScriptRoot
if (-not (Test-Path (Join-Path $root 'CMakeLists.txt'))) {
    Stop-WithError "脚本应放在 <repo>/scripts/ 下；当前解析出的仓根是 ${root}"
}

Write-Step '1/5 检查前置'

# --- Visual Studio 2022 + C++ 工作负载 -------------------------------------
$vswhere = "${env:ProgramFiles(x86)}\Microsoft Visual Studio\Installer\vswhere.exe"
if (-not (Test-Path $vswhere)) {
    Stop-WithError '未找到 vswhere.exe ⇒ 需要安装 Visual Studio 2022（含 C++ 桌面开发工作负载）'
}
$vsPath = & $vswhere -latest -products '*' -requires Microsoft.VisualStudio.Component.VC.Tools.x86.x64 -property installationPath
if (-not $vsPath) {
    Stop-WithError '找到 Visual Studio 但缺少 C++ 工具链 ⇒ 请在安装器里勾选「使用 C++ 的桌面开发」'
}
Write-Host "  Visual Studio : ${vsPath}"

# --- vcpkg ----------------------------------------------------------------
if (-not $env:VCPKG_ROOT) {
    Stop-WithError 'VCPKG_ROOT 未设置。示例：$env:VCPKG_ROOT = "D:\vcpkg"（建议设为系统环境变量）'
}
$toolchain = Join-Path $env:VCPKG_ROOT 'scripts/buildsystems/vcpkg.cmake'
if (-not (Test-Path $toolchain)) {
    Stop-WithError "VCPKG_ROOT 无效：找不到 ${toolchain}（vcpkg 是否已 bootstrap？）"
}
Write-Host "  vcpkg         : $env:VCPKG_ROOT"

# --- Diligent install -----------------------------------------------------
if ($env:DILIGENT_INSTALL_DIR) {
    if (-not (Test-Path $env:DILIGENT_INSTALL_DIR)) {
        Stop-WithError "DILIGENT_INSTALL_DIR 指向的目录不存在：$env:DILIGENT_INSTALL_DIR"
    }
    Write-Host "  Diligent      : $env:DILIGENT_INSTALL_DIR"
}
else {
    Write-Host '  Diligent      : 未设置 DILIGENT_INSTALL_DIR（将由顶层 CMakeLists 回退到仓根相邻布局）' -ForegroundColor Yellow
}

Push-Location $root
try {
    Write-Step '2/5 配置（cmake --preset default → .build/）'
    # 若这里报 FetchContent / git 相关错误：说明第三方拉取失败（离线或被墙），
    # 不是工程配置问题。可先试：
    #   cmake -S . -B .build -DFETCHCONTENT_UPDATES_DISCONNECTED=ON
    cmake --preset default
    if ($LASTEXITCODE -ne 0) {
        Stop-WithError '配置失败（见上方 CMake 输出）'
    }

    Write-Step "3/5 构建（${Config}）"
    cmake --build .build --config $Config -j
    if ($LASTEXITCODE -ne 0) {
        Stop-WithError '构建失败（见上方 MSVC 输出）'
    }

    if (-not $SkipTests) {
        Write-Step '4/5 冒烟测试（asg_tests [core]）'
        $exe = Join-Path $root ".build\bin\$Config\asg_tests.exe"
        & $exe '[core]'
        if ($LASTEXITCODE -ne 0) {
            Stop-WithError '冒烟测试失败'
        }
    }
    else {
        Write-Step '4/5 冒烟测试（已跳过：-SkipTests）'
    }

    Write-Step '5/5 完成'
    $binDir = Join-Path $root ".build\bin\$Config"
    Write-Host "  可执行文件目录 : ${binDir}"
    Write-Host '  看一个模型     : .\.build\bin\<Config>\model_viewer.exe asg_scene_graph\tests\assets\InterpolationTest\glTF\InterpolationTest.gltf'
    Write-Host '  看一份 OSGB    : .\.build\bin\<Config>\osgb_probe.exe <tile-dir 或 Data 目录>'
    Write-Host '  全量单测       : 逐组跑 asg_tests（[core] [nodes] [io] [app] [config]），见 CONTRIBUTING.md 第 2 节'
    Write-Host '  GPU 四端对拍   : ctest --test-dir .build -C <Config> -L gpu --output-on-failure'
}
finally {
    Pop-Location
}
