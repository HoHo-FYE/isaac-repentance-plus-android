@echo off
rem One-click build of the dArkOS / AISLPC RG52 Mini Isaac port.
rem
rem   build-rg52.cmd
rem   build-rg52.cmd --game "D:\SteamLibrary\steamapps\common\The Binding of Isaac Rebirth"
rem   build-rg52.cmd --game "..." --dist D:\out --check-only
rem
rem The game folder must contain isaac-ng.exe.unpacked.exe (see BUILDING.md
rem section 2). Everything else -- Python, the Python packages, Zig, Git and
rem GNU patch, the upstream sources, Lua and the arm64 libraries -- is fetched
rem into .tools on the first run and reused after that.
setlocal
set "ROOT=%~dp0"
if not "%RG52_TOOLS%"=="" (set "TOOLS=%RG52_TOOLS%") else (set "TOOLS=%ROOT%.tools")

if not exist "%TOOLS%\python\python.exe" (
  echo Fetching the pinned Python runtime...
  powershell -NoProfile -ExecutionPolicy Bypass -File "%ROOT%tools\bootstrap_python.ps1" -Tools "%TOOLS%"
  if errorlevel 1 (set "RC=1" & goto failed)
)

"%TOOLS%\python\python.exe" "%ROOT%tools\rg52_build.py" --tools "%TOOLS%" %*
set "RC=%ERRORLEVEL%"
if not "%RC%"=="0" goto failed
exit /b 0

:failed
if not defined RC set "RC=1"
echo.
echo The build stopped. The message above says why.
if not defined RG52_NO_PAUSE pause
exit /b %RC%
