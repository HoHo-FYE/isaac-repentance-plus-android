@echo off
setlocal EnableDelayedExpansion

:: ============================================================================
:: Isaac Repentance+ Android Build Script
::
:: Usage: build_android.bat [game_dir]
::   game_dir: Directory containing isaac-ng.exe and resources/
::            If not specified, a folder selection dialog will appear
::
:: Pipeline: Game files -> static recompile -> apply patches -> package APK
:: ============================================================================

set "SCRIPT_DIR=%~dp0"
set "REPO=%SCRIPT_DIR%"
set "TOOLS=%REPO%.tools"
set "BUILD_OUT=%REPO%build"
set "UPSTREAM=%BUILD_OUT%\browsing-port\repo"
set "NATIVE_OUT=%BUILD_OUT%\browsing-android"

:: Tool paths (relative to script)
set "TOOLS=%REPO%sources\isaac-switch-native\.tools"
set "BUILD_OUT=%REPO%build"
set "UPSTREAM=%BUILD_OUT%\browsing-port\repo"
set "NATIVE_OUT=%BUILD_OUT%\browsing-android"

:: Tool paths
set "NDK=%TOOLS%\android-ndk-r27c"
set "SDK=%TOOLS%\android-sdk"
set "JDK=C:\Program Files\Java\jdk-21.0.12.1"
set "PYTHON=python"

:: Check tools
echo.
echo ========================================
echo   Isaac Repentance+ Android Build Tool
echo ========================================
echo.

:: Check NDK
if not exist "%NDK%\toolchains\llvm\prebuilt\windows-x86_64\bin\clang.exe" (
    echo [ERROR] Android NDK not found
    echo   Path: %NDK%
    echo   Please download android-ndk-r27c to .tools\
    pause
    exit /b 1
)

:: Check SDK
if not exist "%SDK%\platforms\android-37.0\android.jar" (
    echo [ERROR] Android SDK not found
    echo   Path: %SDK%
    echo   Please download Android SDK to .tools\
    pause
    exit /b 1
)

:: Check JDK
if not exist "%JDK%\bin\javac.exe" (
    echo [ERROR] JDK 21 not found
    echo   Path: %JDK%
    pause
    exit /b 1
)

echo [OK] Tool check passed
echo.

:: ============================================================================
:: 1. Select game directory
:: ============================================================================
if "%~1" neq "" (
    set "GAME_DIR=%~1"
    goto :check_game
)

:: Show folder selection dialog (browse all drives)
echo Please select game directory (containing isaac-ng.exe and resources\)...
echo.
set "GAME_DIR="
for /f "delims=" %%i in ('powershell -Command "Add-Type -AssemblyName System.Windows.Forms; $d = New-Object System.Windows.Forms.FolderBrowserDialog; $d.Description = 'Select Game Directory'; $d.ShowNewFolderButton = $false; $d.RootFolder = 'MyComputer'; if ($d.ShowDialog() -eq 'OK') { $d.SelectedPath }"') do set "GAME_DIR=%%i"

if "%GAME_DIR%"=="" (
    echo [ERROR] No game directory selected
    pause
    exit /b 1
)

:check_game
echo Game directory: %GAME_DIR%
echo.

:: Check game files
if not exist "%GAME_DIR%\isaac-ng.exe" (
    echo [ERROR] isaac-ng.exe not found
    pause
    exit /b 1
)
if not exist "%GAME_DIR%\resources\packed" (
    echo [ERROR] resources\packed\ directory not found
    pause
    exit /b 1
)

echo [OK] Game files check passed
echo.

:: ============================================================================
:: 2. Prepare upstream checkout
:: ============================================================================
echo [1/5] Preparing upstream checkout...
echo.

:: Clean old upstream directory
if exist "%UPSTREAM%" (
    echo   Cleaning old upstream directory...
    rmdir /s /q "%UPSTREAM%"
)
mkdir "%UPSTREAM%\output\recomp\lift\gu" 2>nul
mkdir "%UPSTREAM%\output\recomp\host" 2>nul
mkdir "%UPSTREAM%\tools" 2>nul

:: Copy game PE file
echo   Copying game PE file...
copy "%GAME_DIR%\isaac-ng.exe" "%UPSTREAM%\tools\isaac-ng.unpacked.exe" >nul
if errorlevel 1 (
    echo [ERROR] Failed to copy game file
    pause
    exit /b 1
)

:: Copy game resources
echo   Copying game resources...
xcopy /e /i /q "%GAME_DIR%\resources" "%UPSTREAM%\resources" >nul

:: Copy upstream tools
echo   Copying upstream tools...
if exist "%REPO%sources\isaac-build\upstream" (
    xcopy /e /i /q "%REPO%sources\isaac-build\upstream\scripts" "%UPSTREAM%\scripts" >nul 2>nul
    xcopy /e /i /q "%REPO%sources\isaac-build\upstream\tools" "%UPSTREAM%\tools" >nul 2>nul
)

echo [OK] Upstream checkout ready
echo.

:: ============================================================================
:: 3. Run upstream steps (lift + dispatch)
:: ============================================================================
echo [2/5] Running upstream steps (lift + dispatch)...
echo.

cd /d "%UPSTREAM%"
set "ISAAC_CALL_SLIM=0"
"%PYTHON%" "%REPO%sources\isaac-switch-native\host\upstream_steps.py" patch "%UPSTREAM%"
if errorlevel 1 (
    echo [ERROR] Upstream steps failed
    pause
    exit /b 1
)

echo [OK] Upstream steps completed
echo.

:: ============================================================================
:: 4. Compile native code
:: ============================================================================
echo [3/5] Compiling native code...
echo.

set "CC=%NDK%\toolchains\llvm\prebuilt\windows-x86_64\bin\clang.exe"

"%PYTHON%" "%REPO%sources\isaac-switch-native\host\build_native.py" --profile android --cc "%CC%" --upstream "%UPSTREAM%" --out "%NATIVE_OUT%"
if errorlevel 1 (
    echo [ERROR] Native compilation failed
    pause
    exit /b 1
)

echo [OK] Native compilation completed
echo.

:: ============================================================================
:: 5. Package APK
:: ============================================================================
echo [4/5] Packaging APK...
echo.

set "JAVA_HOME=%JDK%"
"%PYTHON%" "%REPO%sources\isaac-switch-native\host\android\build_apk.py"
if errorlevel 1 (
    echo [ERROR] APK packaging failed
    pause
    exit /b 1
)

echo [OK] APK packaging completed
echo.

:: ============================================================================
:: 6. Copy Chinese textures (optional)
:: ============================================================================
echo [5/5] Copying Chinese textures...
echo.

set "CN_TEXTURE=%REPO%resources\repentance_zh.a"
if not exist "%CN_TEXTURE%" (
    set "CN_TEXTURE=%GAME_DIR%\repentance_zh.a"
)

if exist "%CN_TEXTURE%" (
    echo   Found Chinese textures: %CN_TEXTURE%
    copy "%CN_TEXTURE%" "%TOOLS%\android-apk\repentance_zh.a" >nul
    echo [OK] Chinese textures copied to APK directory
) else (
    echo [!] Chinese textures not found, skipping
)
echo.

:: ============================================================================
:: Done
:: ============================================================================
echo ========================================
echo   Build Complete!
echo ========================================
echo.
echo APK file: %TOOLS%\android-apk\isaac-game.apk
echo.
echo Install command:
echo   adb install -r "%TOOLS%\android-apk\isaac-game.apk"
echo.
echo Push Chinese textures:
echo   adb push "%TOOLS%\android-apk\repentance_zh.a" /sdcard/Android/data/com.isaacrebirth.port/files/guest/resources/packed/
echo.
pause
