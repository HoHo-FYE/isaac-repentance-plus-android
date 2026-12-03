# Fetches the pinned CPython that tools/rg52_build.py runs on.
#
# Windows has no Python by default and pypcode ships one wheel per CPython
# version, so a known interpreter is downloaded once into <Tools>\python.
# The archive is a python-build-standalone "install_only" build; Windows'
# built-in bsdtar unpacks it.
#
#   powershell -ExecutionPolicy Bypass -File tools\bootstrap_python.ps1 -Tools .tools
param([string]$Tools = "")

$ErrorActionPreference = "Stop"
$ProgressPreference = "SilentlyContinue"

$Repo = Split-Path -Parent $PSScriptRoot
if (-not $Tools) { $Tools = Join-Path $Repo ".tools" }
$Tools = [IO.Path]::GetFullPath($Tools)

$Url = "https://github.com/astral-sh/python-build-standalone/releases/download/20261201/cpython-3.13.18%2B20261201-x86_64-pc-windows-msvc-install_only.tar.gz"
$Sha = "f8d22ea1ca7274e0f48910911c0082b5b0562b1dd254d1aafa56887a2b4eee10"
$Name = "cpython-3.13.18-install_only.tar.gz"

$Cache = Join-Path $Tools "cache"
New-Item -ItemType Directory -Force $Cache | Out-Null
$Archive = Join-Path $Cache $Name

function Get-Hash([string]$Path) {
    (Get-FileHash $Path -Algorithm SHA256).Hash.ToLower()
}

if (-not (Test-Path $Archive) -or (Get-Hash $Archive) -ne $Sha) {
    Write-Host "Downloading Python 3.13.18 (46 MB)..."
    $Part = "$Archive.part"
    Invoke-WebRequest -UseBasicParsing -Uri $Url -OutFile $Part
    if ((Get-Hash $Part) -ne $Sha) {
        Remove-Item $Part -Force
        throw "the Python archive has the wrong SHA-256"
    }
    Move-Item -Force $Part $Archive
}

$Tar = Join-Path $env:SystemRoot "System32\tar.exe"
if (-not (Test-Path $Tar)) { throw "Windows' tar.exe is missing (Windows 10 1803 or newer is needed)" }

$Tmp = Join-Path $Tools "python.tmp"
Remove-Item -Recurse -Force $Tmp -ErrorAction SilentlyContinue
New-Item -ItemType Directory -Force $Tmp | Out-Null
& $Tar -xzf $Archive -C $Tmp
if ($LASTEXITCODE) { throw "could not unpack $Archive" }

# The install_only archive holds a single top-level python\ directory.
$Inner = Join-Path $Tmp "python"
if (-not (Test-Path (Join-Path $Inner "python.exe"))) {
    $Found = Get-ChildItem $Tmp -Recurse -Filter python.exe | Select-Object -First 1
    if ($Found) { $Inner = $Found.DirectoryName }
}
if (-not (Test-Path (Join-Path $Inner "python.exe"))) { throw "python.exe is not in the archive" }

Remove-Item -Recurse -Force (Join-Path $Tools "python") -ErrorAction SilentlyContinue
Move-Item $Inner (Join-Path $Tools "python")
Remove-Item -Recurse -Force $Tmp

& (Join-Path $Tools "python\python.exe") -c "import sys; print('Python ' + sys.version.split()[0] + ' ready')"
if ($LASTEXITCODE) { throw "the downloaded Python does not start" }
