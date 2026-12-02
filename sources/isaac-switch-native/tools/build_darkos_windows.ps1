# Native Windows build of the dArkOS / AISLPC RG52 Mini port.
#
# No Docker and no WSL: Ghidra, Emscripten, Python and Zig run on Windows, and
# Zig cross-compiles the host and the lifted code to aarch64-linux-gnu against
# the arm64 libraries that tools/fetch_arm64_libs.py unpacks from Debian.
#
#   powershell -ExecutionPolicy Bypass -File tools\build_darkos_windows.ps1 `
#       -Exe  "$HOME\isaac-ng.unpacked.exe" `
#       -Game "E:\SteamLibrary\steamapps\common\The Binding of Isaac Rebirth"
#
# -CheckOnly runs the pipeline's preflight (paths, disk, memory, the
# executable's hash) without starting the build.
#
# Tools, all portable (no admin rights, no installers):
#   D:\tools\jdk-21*                     Temurin JDK 21         (Ghidra needs 21+)
#   D:\tools\ghidra_12.1.2_PUBLIC        Ghidra 12.1.2
#   D:\tools\emsdk                       emsdk with 6.0.5 activated
#   D:\tools\zig\zig.exe                 Zig 0.17.1
#   D:\tools\venv314                     Python 3.14 venv with pypcode 4.0.1,
#                                        capstone, pefile, psutil, brotli,
#                                        zopfli, pillow
# Override any of them with the matching environment variable (JDK_HOME,
# GHIDRA_HOME, EMSDK, ZIG, PYTHON).
param(
    [Parameter(Mandatory = $false)][string]$Exe = "",
    [Parameter(Mandatory = $false)][string]$Game = "E:\SteamLibrary\steamapps\common\The Binding of Isaac Rebirth",
    [Parameter(Mandatory = $false)][string]$Work = "",
    [Parameter(Mandatory = $false)][string]$Upstream = "",
    [Parameter(Mandatory = $false)][string]$Dist = "",
    [Parameter(Mandatory = $false)][int]$Jobs = 0,
    [switch]$CheckOnly
)

$ErrorActionPreference = "Stop"
$Repo = Split-Path -Parent $PSScriptRoot
if (-not $Work)     { $Work = Join-Path (Split-Path -Parent $Repo) "isaac-build" }
if (-not $Upstream) { $Upstream = Join-Path (Split-Path -Parent $Repo) "isaac-upstream" }
if (-not $Dist)     { $Dist = Join-Path $Repo "dist_darkos_rg52mini" }
if (-not $Exe)      { $Exe = Join-Path (Split-Path -Parent $Repo) "input\isaac-ng.unpacked.exe" }
if ($Jobs -le 0)    { $Jobs = [Math]::Max(1, [Environment]::ProcessorCount - 1) }

$Tools = if ($env:ISAAC_TOOLS) { $env:ISAAC_TOOLS } else { "D:\tools" }
$Python = if ($env:PYTHON) { $env:PYTHON } else { Join-Path $Tools "venv314\Scripts\python.exe" }
$Jdk = if ($env:JDK_HOME) { $env:JDK_HOME } else { (Get-ChildItem $Tools -Directory -Filter "jdk-21*" | Select-Object -First 1).FullName }
$Ghidra = if ($env:GHIDRA_HOME) { $env:GHIDRA_HOME } else { (Get-ChildItem $Tools -Directory -Filter "ghidra_12*" | Select-Object -First 1).FullName }
$Emsdk = if ($env:EMSDK) { $env:EMSDK } else { Join-Path $Tools "emsdk" }
$Zig = if ($env:ZIG) { $env:ZIG } else { Join-Path $Tools "zig\zig.exe" }
$Sysroot = Join-Path $Repo "sysroot-arm64\sysroot"
$Venv = Split-Path -Parent $Python

function Die($text) { Write-Host "error: $text" -ForegroundColor Red; exit 1 }
function Step($text) { Write-Host ""; Write-Host "== $text" -ForegroundColor Cyan }

foreach ($pair in @(@("python", $Python), @("java", (Join-Path $Jdk "bin\java.exe")),
                    @("ghidra", (Join-Path $Ghidra "support\analyzeHeadless.bat")),
                    @("emcc", (Join-Path $Emsdk "upstream\emscripten\emcc.exe")), @("zig", $Zig))) {
    if (-not (Test-Path $pair[1])) { Die "$($pair[0]) not found at $($pair[1]); see the paths at the top of this script" }
}
if (-not (Test-Path (Join-Path $Ghidra "Ghidra"))) { Die "$Ghidra does not look like a Ghidra release" }

# The tools the pipeline starts by name (`python`, `node`, `emcc`, `patch`).
$gitUsrBin = "C:\Program Files\Git\usr\bin"
$emsdkNode = (Get-ChildItem (Join-Path $Emsdk "node") -Directory | Where-Object { $_.Name -ne "node_modules" } | Select-Object -First 1).FullName
$env:PATH = (@($Venv, (Join-Path $Jdk "bin"), (Join-Path $Ghidra "support"),
               (Join-Path $Emsdk "upstream\emscripten"), $emsdkNode, $gitUsrBin) -join ";") + ";" + $env:PATH
if (-not (Get-Command patch -ErrorAction SilentlyContinue)) { Die "patch.exe not found (install Git for Windows or put its usr\bin on PATH)" }
if (-not (Get-Command node -ErrorAction SilentlyContinue)) { Die "node not found (Node.js is needed by the Ghidra export scripts)" }

$env:JAVA_HOME = $Jdk
$env:GHIDRA_HOME = $Ghidra
$env:EMSDK = $Emsdk
$env:EM_CONFIG = Join-Path $Emsdk ".emscripten"
$env:CC = Join-Path $Repo "tools\bin\zigcc.exe"
$env:ZIG_TARGET = "aarch64-linux-gnu"
$env:ZIG = $Zig
$env:ISAAC_DARKOS_ARCH = "-mcpu=cortex_a53+crc"
$env:ISAAC_DARKOS_SYSROOT = $Sysroot
$env:ZIG_GLOBAL_CACHE_DIR = Join-Path $Tools "zig-cache"
$env:ZIG_LOCAL_CACHE_DIR = Join-Path $Tools "zig-cache-local"
if (-not (Test-Path $env:CC)) { Die "$($env:CC) is missing: build it with 'zig cc -target x86_64-windows-gnu -O2 -o tools\bin\zigcc.exe tools\zigcc.c'" }

if (-not (Test-Path (Join-Path $Upstream "scripts\recomp"))) {
    Step "cloning the upstream sources"
    New-Item -ItemType Directory -Force $Upstream | Out-Null
    git -C $Upstream init -q
    git -C $Upstream fetch -q --depth 1 https://github.com/xreamm1/the-browsing-of-isaac 22be498c60aad2f8abcf010cd408422385fb58a3
    git -C $Upstream checkout -q FETCH_HEAD
    if ($LASTEXITCODE) { Die "could not clone the upstream sources" }
}

# The Dockerfile does the same: the toolkit pins the hash of upstream's own
# build, while the addresses in this repository belong to 1.9.7.17's image.
$pe = Join-Path $Upstream "scripts\decomp\tools\pe.py"
$text = Get-Content -LiteralPath $pe -Raw
if ($text -match 'EXPECTED_SHA256 = "1FBA9A37') {
    $text = $text -replace 'EXPECTED_SHA256 = "1FBA9A37BCEBF9276C9A80372E8C4DCAD59C8F652D2FD41727B396DCDCD6B89C"', 'EXPECTED_SHA256 = "B4743967F3D31050F7B4222E42AC6BEAE6A0B7850B1F1ADAAC07EF7B94D01EC8"'
    [IO.File]::WriteAllText($pe, $text, (New-Object System.Text.UTF8Encoding($false)))
    Write-Host "pe.py: pinned the 1.9.7.17 image hash"
}

if (-not (Test-Path (Join-Path $Sysroot "usr\lib\aarch64-linux-gnu\libSDL2.so"))) {
    Step "fetching the arm64 headers and libraries from Debian"
    & $Python (Join-Path $Repo "tools\fetch_arm64_libs.py")
    if ($LASTEXITCODE) { Die "fetch_arm64_libs.py failed" }
    $khr = Join-Path $Sysroot "usr\include\KHR\khrplatform.h"
    if (-not (Test-Path $khr)) {
        New-Item -ItemType Directory -Force (Split-Path -Parent $khr) | Out-Null
        Invoke-WebRequest -UseBasicParsing -Uri "https://raw.githubusercontent.com/KhronosGroup/EGL-Registry/main/api/KHR/khrplatform.h" -OutFile $khr
    }
}

$common = @((Join-Path $Repo "host\build_all.py"), "--profile", "darkos", "--jobs", "$Jobs",
            "--exe", $Exe, "--game", $Game, "--work", $Work, "--upstream-src", $Upstream)
if ($CheckOnly) { $common += "--check-only" }

Step "running the pipeline (Ghidra takes most of the time)"
& $Python @common
if ($LASTEXITCODE) { Die "the pipeline stopped; the log is in $Work\logs" }

if ($CheckOnly) { exit 0 }

$sd = Join-Path $Work "out\sd-card"
$port = Join-Path $sd "ports\isaac_repentance"
if (-not (Test-Path (Join-Path $port "isaac.aarch64"))) { Die "the build left no binary in $port" }

# OpenAL is not guaranteed on dArkOS: carry the target's libopenal.so.1 and its
# DT_NEEDED closure (Debian links OpenAL against libsndio unconditionally).
$libs = Join-Path $port "libs.aarch64"
New-Item -ItemType Directory -Force $libs | Out-Null
$libMap = [ordered]@{
    "libopenal.so.1" = "libopenal.so.*"
    "libsndio.so.7.0" = "libsndio.so.*.*"
    "libbsd.so.0"     = "libbsd.so.0.*"
    "libmd.so.0"      = "libmd.so.0.*"
}
$libDir = Join-Path $Sysroot "usr\lib\aarch64-linux-gnu"
foreach ($name in $libMap.Keys) {
    $picked = Get-ChildItem $libDir -Filter $libMap[$name] |
              Where-Object { $_.Length -gt 4096 } | Select-Object -First 1
    if (-not $picked) { Die "missing $($libMap[$name]) in $libDir" }
    Copy-Item $picked.FullName (Join-Path $libs $name) -Force
}

Step "copying the SD card folder to $Dist"
Remove-Item -Recurse -Force $Dist -ErrorAction SilentlyContinue
New-Item -ItemType Directory -Force $Dist | Out-Null
Copy-Item (Join-Path $sd "*") $Dist -Recurse -Force

# The launcher must keep LF: the card is read by Linux.
$launcher = Join-Path $Dist "ports\Isaac Repentance.sh"
$bytes = [IO.File]::ReadAllBytes($launcher)
if ($bytes -contains 13) {
    $t = [Text.Encoding]::UTF8.GetString($bytes) -replace "`r`n", "`n"
    [IO.File]::WriteAllText($launcher, $t, (New-Object System.Text.UTF8Encoding($false)))
}

$elf = Join-Path $Dist "ports\isaac_repentance\isaac.aarch64"
$head = [IO.File]::ReadAllBytes($elf)[0..3]
if ([BitConverter]::ToString($head) -ne "7F-45-4C-46") { Die "$elf is not an ELF file" }

Step "done"
Write-Host "binary : $elf ($([Math]::Round((Get-Item $elf).Length / 1MB, 1)) MB)"
Write-Host "card   : copy the contents of $Dist to the root of the dArkOS card"
