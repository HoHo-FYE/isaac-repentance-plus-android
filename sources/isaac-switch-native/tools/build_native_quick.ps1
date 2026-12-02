# build_native_quick.ps1 -- rebuild only the aarch64 binary, without Ghidra
# and without the lift.
#
# The first full run (tools\build_darkos_windows.ps1) leaves the translated
# game code in isaac-upstream\output\ and the object files in
# <Work>\out\browsing-native\. This script reuses both, so after editing
# host\native\*.c, the GL glue or host\darkos\Isaac Repentance.sh it takes about
# 10 seconds; a full recompile (new flags or compiler, 125 objects) is ~4 min.
#
#   powershell -ExecutionPolicy Bypass -File tools\build_native_quick.ps1
#
# Defaults match build_darkos_windows.ps1:
#   Work     = <sources>\isaac-build
#   Upstream = <sources>\isaac-upstream
#   Out      = <Work>\out\browsing-native
#   result   = <Out>\darkos-nosteam\isaac.aarch64
#
# Options:
#   -Work <dir>      work directory of the first full run
#   -Upstream <dir>  isaac-upstream checkout (holds output\recomp\lift\gu)
#   -Out <dir>       where objects and the binary go
#   -Sysroot <dir>   sysroot-arm64\sysroot
#   -Cc <exe>        tools\bin\zigcc.exe
#   -Zig <exe>       zig.exe (Zig 0.17.1)
#   -Python <exe>    python.exe (3.10+; the Ghidra packages are not needed here)
#   -Jobs <n>        parallel compiles, default cores-1
#   -Steam           build the Steam variant (default: --no-steam)
param(
    [string]$Work     = "",
    [string]$Upstream = "",
    [string]$Out      = "",
    [string]$Sysroot  = "",
    [string]$Cc       = "",
    [string]$Zig      = "",
    [string]$Python   = "",
    [int]$Jobs        = 0,
    [switch]$Steam
)

$ErrorActionPreference = "Stop"

$Repo    = Split-Path -Parent $PSScriptRoot          # sources\isaac-switch-native
$Sources = Split-Path -Parent $Repo                  # sources
if (-not $Work)     { $Work     = Join-Path $Sources "isaac-build" }
if (-not $Upstream) { $Upstream = Join-Path $Sources "isaac-upstream" }
if (-not $Out)      { $Out      = Join-Path $Work "out\browsing-native" }
if (-not $Sysroot)  { $Sysroot  = Join-Path $Repo "sysroot-arm64\sysroot" }
if (-not $Cc)       { $Cc       = Join-Path $Repo "tools\bin\zigcc.exe" }
if (-not $Zig)      { $Zig      = if ($env:ZIG) { $env:ZIG } else { "D:\tools\zig\zig.exe" } }
if (-not $Python)   { $Python   = if ($env:PYTHON) { $env:PYTHON } else { "D:\tools\venv314\Scripts\python.exe" } }
if ($Jobs -le 0)    { $Jobs     = [Math]::Max(1, [Environment]::ProcessorCount - 1) }

function Die($text) { Write-Host "error: $text" -ForegroundColor Red; exit 1 }

$builder = Join-Path $Repo "host\build_native.py"
if (-not (Test-Path $builder))  { Die "$builder not found" }
if (-not (Test-Path $Cc))       { Die "$Cc not found" }
if (-not (Test-Path $Sysroot))  { Die "$Sysroot not found" }
if (-not (Test-Path (Join-Path $Upstream "output\recomp\lift\gu"))) {
    Die ("$Upstream has no output\recomp\lift\gu -- run the full pipeline " +
         "(tools\build_darkos_windows.ps1) first, it translates the game and creates it")
}
if (-not (Test-Path $Python))   { Die "$Python not found" }

# `patch` is required: build_native.py re-copies the upstream host sources and
# applies patches\*.patch on every build. It ships with Git for Windows.
$env:PATH = "C:\Program Files\Git\usr\bin;" + $env:PATH
if (-not (Get-Command patch -ErrorAction SilentlyContinue)) {
    Die "patch.exe not found (install Git for Windows)"
}

$env:CC                   = $Cc
$env:ZIG                  = $Zig
$env:ZIG_TARGET           = "aarch64-linux-gnu"
$env:ISAAC_DARKOS_ARCH    = "-mcpu=cortex_a53+crc"
$env:ISAAC_DARKOS_SYSROOT = $Sysroot

$variant = if ($Steam) { "darkos" } else { "darkos-nosteam" }
$nro = Join-Path $Out "$variant\isaac.aarch64"
$cli = @($builder, "--profile", "darkos", "--upstream", $Upstream,
         "--out", $Out, "--jobs", "$Jobs")
if (-not $Steam) { $cli += "--no-steam" }

Write-Host "== building $nro"
& $Python @cli
if ($LASTEXITCODE) { Die "build_native.py exited with $LASTEXITCODE" }

if (-not (Test-Path $nro)) { Die "no binary at $nro" }
$f = Get-Item $nro
$h = (Get-FileHash $nro -Algorithm SHA256).Hash.ToLower()
Write-Host ("== done: {0} bytes, SHA-256 {1}" -f $f.Length, $h)
Write-Host "   copy it over ports\isaac_repentance\isaac.aarch64 on the card"
