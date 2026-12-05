@echo off
chcp 65001 >nul
setlocal EnableDelayedExpansion

:: ============================================================================
:: Isaac Repentance+ Android 构建脚本
:: 
:: 用法: build_android.bat [游戏目录]
::   游戏目录: 包含 isaac-ng.exe 和 resources/ 的目录
::            不指定则弹出目录选择对话框
::
:: 流程: 游戏文件 → 静态重编译 → 应用补丁 → 打包APK
:: ============================================================================

set "SCRIPT_DIR=%~dp0"
set "REPO=%SCRIPT_DIR%"
set "TOOLS=%REPO%\.tools"
set "BUILD_OUT=%REPO%\build"
set "UPSTREAM=%BUILD_OUT%\browsing-port\repo"
set "NATIVE_OUT=%BUILD_OUT%\browsing-android"

:: 工具路径（相对）
set "NDK=%TOOLS%\android-ndk-r27c"
set "SDK=%TOOLS%\android-sdk"
set "JDK=C:\Program Files\Java\jdk-21.0.12.1"
set "PYTHON=%TOOLS%\python\python.exe"
if not exist "%PYTHON%" set "PYTHON=python"

:: 检查工具
echo.
echo ========================================
echo   Isaac Repentance+ Android 构建工具
echo ========================================
echo.

:: 检查 NDK
if not exist "%NDK%\toolchains\llvm\prebuilt\windows-x86_64\bin\clang.exe" (
    echo [错误] 未找到 Android NDK
    echo   路径: %NDK%
    echo   请下载 android-ndk-r27c 到 .tools\ 目录
    pause
    exit /b 1
)

:: 检查 SDK
if not exist "%SDK%\platforms\android-37.0\android.jar" (
    echo [错误] 未找到 Android SDK
    echo   路径: %SDK%
    echo   请下载 Android SDK 到 .tools\ 目录
    pause
    exit /b 1
)

:: 检查 JDK
if not exist "%JDK%\bin\javac.exe" (
    echo [错误] 未找到 JDK 21
    echo   路径: %JDK%
    pause
    exit /b 1
)

echo [√] 工具检查通过
echo.

:: ============================================================================
:: 1. 选择游戏目录
:: ============================================================================
if "%~1" neq "" (
    set "GAME_DIR=%~1"
    goto :check_game
)

:: 弹出目录选择对话框
echo 请选择游戏目录（包含 isaac-ng.exe 和 resources\ 的目录）...
echo.
set "GAME_DIR="
for /f "delims=" %%i in ('powershell -Command "Add-Type -AssemblyName System.Windows.Forms; $d = New-Object System.Windows.Forms.FolderBrowserDialog; $d.Description = '选择游戏目录'; $d.ShowNewFolderButton = $false; if ($d.ShowDialog() -eq 'OK') { $d.SelectedPath }"') do set "GAME_DIR=%%i"

if "%GAME_DIR%"=="" (
    echo [错误] 未选择游戏目录
    pause
    exit /b 1
)

:check_game
echo 游戏目录: %GAME_DIR%
echo.

:: 检查游戏文件
if not exist "%GAME_DIR%\isaac-ng.exe" (
    echo [错误] 未找到 isaac-ng.exe
    pause
    exit /b 1
)
if not exist "%GAME_DIR%\resources\packed" (
    echo [错误] 未找到 resources\packed\ 目录
    pause
    exit /b 1
)

echo [√] 游戏文件检查通过
echo.

:: ============================================================================
:: 2. 准备 upstream 检出
:: ============================================================================
echo [1/5] 准备 upstream 检出...
echo.

:: 创建 upstream 目录
if exist "%UPSTREAM%" (
    echo   清理旧的 upstream 目录...
    rmdir /s /q "%UPSTREAM%"
)
mkdir "%UPSTREAM%\output\recomp\lift\gu" 2>nul
mkdir "%UPSTREAM%\output\recomp\host" 2>nul
mkdir "%UPSTREAM%\tools" 2>nul

:: 复制游戏 PE 文件
echo   复制游戏 PE 文件...
copy "%GAME_DIR%\isaac-ng.exe" "%UPSTREAM%\tools\isaac-ng.unpacked.exe" >nul
if errorlevel 1 (
    echo [错误] 复制游戏文件失败
    pause
    exit /b 1
)

:: 复制游戏资源
echo   复制游戏资源...
xcopy /e /i /q "%GAME_DIR%\resources" "%UPSTREAM%\resources" >nul

:: 复制 upstream 工具
echo   复制 upstream 工具...
if exist "%REPO%\sources\isaac-build\upstream" (
    xcopy /e /i /q "%REPO%\sources\isaac-build\upstream\scripts" "%UPSTREAM%\scripts" >nul
    xcopy /e /i /q "%REPO%\sources\isaac-build\upstream\tools" "%UPSTREAM%\tools" >nul 2>nul
)

echo [√] upstream 检出准备完成
echo.

:: ============================================================================
:: 3. 运行 upstream 步骤（lift + dispatch）
:: ============================================================================
echo [2/5] 运行 upstream 步骤 (lift + dispatch)...
echo.

cd /d "%UPSTREAM%"
set "ISAAC_CALL_SLIM=0"
"%PYTHON%" "%REPO%\sources\isaac-switch-native\host\upstream_steps.py" patch "%UPSTREAM%"
if errorlevel 1 (
    echo [错误] upstream 步骤失败
    pause
    exit /b 1
)

echo [√] upstream 步骤完成
echo.

:: ============================================================================
:: 4. 编译 native 代码
:: ============================================================================
echo [3/5] 编译 native 代码...
echo.

set "CC=%NDK%\toolchains\llvm\prebuilt\windows-x86_64\bin\clang.exe"

"%PYTHON%" "%REPO%\sources\isaac-switch-native\host\build_native.py" ^
    --profile android ^
    --cc "%CC%" ^
    --upstream "%UPSTREAM%" ^
    --out "%NATIVE_OUT%"
if errorlevel 1 (
    echo [错误] native 编译失败
    pause
    exit /b 1
)

echo [√] native 编译完成
echo.

:: ============================================================================
:: 5. 打包 APK
:: ============================================================================
echo [4/5] 打包 APK...
echo.

set "JAVA_HOME=%JDK%"
"%PYTHON%" "%REPO%\sources\isaac-switch-native\host\android\build_apk.py"
if errorlevel 1 (
    echo [错误] APK 打包失败
    pause
    exit /b 1
)

echo [√] APK 打包完成
echo.

:: ============================================================================
:: 6. 复制中文贴图（可选）
:: ============================================================================
echo [5/5] 复制中文贴图...
echo.

set "CN_TEXTURE=%GAME_DIR%\..\..\..\..\Steam\steamapps\common\The Binding of Isaac Rebirth\mods\cn_rep+_3568677664\repentance_zh.a"
if not exist "%CN_TEXTURE%" (
    set "CN_TEXTURE=%REPO%\resources\repentance_zh.a"
)

if exist "%CN_TEXTURE%" (
    echo   找到中文贴图: %CN_TEXTURE%
    copy "%CN_TEXTURE%" "%TOOLS%\android-apk\repentance_zh.a" >nul
    echo [√] 中文贴图已复制到 APK 目录
) else (
    echo [!] 未找到中文贴图，跳过
)
echo.

:: ============================================================================
:: 完成
:: ============================================================================
echo ========================================
echo   构建完成！
echo ========================================
echo.
echo APK 文件: %TOOLS%\android-apk\isaac-game.apk
echo.
echo 安装命令:
echo   adb install -r "%TOOLS%\android-apk\isaac-game.apk"
echo.
echo 推送中文贴图:
echo   adb push "%TOOLS%\android-apk\repentance_zh.a" /sdcard/Android/data/com.isaacrebirth.port/files/guest/resources/packed/
echo.
pause
