# Runs host/build_all.py with the toolchain environment of
# tools/build_darkos_windows.ps1 (which is used for the preflight only).
# Written because the pipeline's stages start `python` by name and must get the
# venv, not the system interpreter.
param(
    [string]$Exe = "D:\aZATI\AI\chats\project1\input\isaac-ng.unpacked.exe",
    [string]$Game = "D:\aZATI\AI\chats\project1\game-19717",
    [string]$Work = "D:\aZATI\AI\chats\project1\isaac-build-rg52",
    [int]$Jobs = 8
)

$ErrorActionPreference = "Stop"
$Repo = Split-Path -Parent $PSScriptRoot
$Tools = "D:\tools"
$Python = Join-Path $Tools "venv314\Scripts\python.exe"
$Jdk = (Get-ChildItem $Tools -Directory -Filter "jdk-21*" | Select-Object -First 1).FullName
$Ghidra = (Get-ChildItem $Tools -Directory -Filter "ghidra_12*" | Select-Object -First 1).FullName
$Emsdk = Join-Path $Tools "emsdk"
$Sysroot = Join-Path $Repo "sysroot-arm64\sysroot"
$Upstream = "D:\aZATI\AI\chats\project1\isaac-upstream"

$gitUsrBin = "C:\Program Files\Git\usr\bin"
$emsdkNode = (Get-ChildItem (Join-Path $Emsdk "node") -Directory | Where-Object { $_.Name -ne "node_modules" } | Select-Object -First 1).FullName

$env:PATH = (@((Split-Path -Parent $Python), (Join-Path $Jdk "bin"), (Join-Path $Ghidra "support"),
               (Join-Path $Emsdk "upstream\emscripten"), $emsdkNode, $gitUsrBin) -join ";") + ";" + $env:PATH
$env:JAVA_HOME = $Jdk
$env:GHIDRA_HOME = $Ghidra
$env:EMSDK = $Emsdk
$env:EM_CONFIG = Join-Path $Emsdk ".emscripten"
$env:CC = Join-Path $Repo "tools\bin\zigcc.exe"
# zigcc.exe resolves the compiler from ZIG (it has no other way to find Zig;
# "zig" alone is not on PATH here).
$env:ZIG = Join-Path $Tools "zig\zig.exe"
$env:ZIG_TARGET = "aarch64-linux-gnu"
$env:ISAAC_DARKOS_ARCH = "-mcpu=cortex_a53+crc"
$env:ISAAC_DARKOS_SYSROOT = $Sysroot
# pypcode keeps one native translation per decoded instruction. Unbounded, a
# single 0x30000-byte lift bucket grows to ~20 GB of commit and parallel buckets
# fail with MemoryError; 20000 entries keeps a bucket near 1.1 GB with the same
# output (verified byte-identical on a full bucket).
$env:ISAAC_DECODE_CACHE = "20000"
$env:ISAAC_SKIP_LIFT_PATCHES = @(
  "0x00aa27b0", "0x00aa27f6", "0x00a678d1",
  "0x00a67435", "0x00a676fd", "0x00a67571", "0x009d9d59",
  "0x00a2b5c2", "0x00a2b5c8", "0x00a2b5c7-reentry",
  "REENTRY 0x00a2b5c8", "REENTRY 0x00a2b5e1",
  "0x00a26fb0-probe", "0x00a26fe0-probe", "0x00a26fb0-probe-fix", "0x00a26fb0-probe2",
  "0x00a7b7f0", "0x00a7b7dc", "0x00a7b806"
) -join ","
$env:ZIG_GLOBAL_CACHE_DIR = Join-Path $Tools "zig-cache"
$env:ZIG_LOCAL_CACHE_DIR = Join-Path $Tools "zig-cache-local"

Write-Host "python -> $((Get-Command python).Source)"
& python -c "import sys; print('python -c ->', sys.executable)"

& $Python (Join-Path $Repo "host\build_all.py") --profile darkos --jobs $Jobs `
    --exe $Exe --game $Game --work $Work --upstream-src $Upstream
exit $LASTEXITCODE
