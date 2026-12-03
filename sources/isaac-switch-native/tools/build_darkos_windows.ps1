# Build the dArkOS / AISLPC RG52 Mini port.  This is the older entry point,
# kept for its named parameters; it now runs the same autopilot as
# build-rg52.cmd.  That autopilot fetches whatever is missing -- Python, the
# Python packages, Zig, Git and GNU patch, the upstream sources, Lua 5.3.3 and
# the arm64 Debian libraries -- into .tools (or ISAAC_TOOLS), so no Ghidra,
# Emscripten, Docker or WSL is needed any more.
#
#   powershell -ExecutionPolicy Bypass -File tools\build_darkos_windows.ps1 `
#       -Game "D:\SteamLibrary\steamapps\common\The Binding of Isaac Rebirth"
#
#   ... -CheckOnly     check the game, the executable, disk and memory, stop
#   ... -Work D:\...   the build's work folder (resumable)
#   ... -Dist D:\...   the finished card folder
#   ... -Jobs 8        override the memory-based job count
#   ... -Refresh       download the tools and the upstream sources again
#
# The executable is <Game>\isaac-ng.exe.unpacked.exe unless -Exe says
# otherwise.  It must be the PE image of a version listed in host/versions/
# (today v1.9.7.20); see BUILDING.md section 2.
param(
    [string]$Exe = "",
    [string]$Game = "",
    [string]$Work = "",
    [string]$Upstream = "",
    [string]$Dist = "",
    [int]$Jobs = 0,
    [switch]$CheckOnly,
    [switch]$Refresh
)

$ErrorActionPreference = "Stop"
$Repo = Split-Path -Parent $PSScriptRoot
$Launcher = Join-Path $Repo "build-rg52.cmd"
$arguments = @()
if ($Game)     { $arguments += @("--game", $Game) }
if ($Exe)      { $arguments += @("--exe", $Exe) }
if ($Work)     { $arguments += @("--work", $Work) }
if ($Upstream) { $arguments += @("--upstream", $Upstream) }
if ($Dist)     { $arguments += @("--dist", $Dist) }
if ($Jobs -gt 0) { $arguments += @("--jobs", "$Jobs") }
if ($CheckOnly) { $arguments += "--check-only" }
if ($Refresh)   { $arguments += "--refresh" }

$env:RG52_NO_PAUSE = "1"
& $Launcher @arguments
exit $LASTEXITCODE
