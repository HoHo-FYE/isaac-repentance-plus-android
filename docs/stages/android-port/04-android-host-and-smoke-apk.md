# 阶段 04：Android 宿主层与空场景 APK（2026-12-03）

## 本阶段做了什么

- 工具链补齐：Android SDK cmdline-tools + platform-tools + build-tools 37.0.0 + platforms;android-37.0（Android 17 = API 37）；JAVA_HOME 修正为 `C:\Program Files\Java\jdk-21.0.12.1`。
- 依赖库构建（`.tools/build_android_deps.py`，NDK r27c toolchain + CMake/Ninja）：
  - SDL2 2.26.5 → `libSDL2.so`（arm64-v8a）；打补丁把废弃的 `ALooper_pollAll` 换成 `ALooper_pollOnce`（NDK r27 头文件已将其标记 unavailable）；
  - OpenAL Soft 1.23.1 → `libopenal.so`（`ALSOFT_REQUIRE_AAUDIO=ON`，Android 17 音频走 AAudio）；
  - CMake 4.x 与 SDL2 的 `cmake_minimum_required(3.0)` 冲突，以 `-DCMAKE_POLICY_VERSION_MINIMUM=3.5` 放行。
- **16 KB 页对齐**（Android 17 设备硬性要求）：三个 .so（libSDL2/libopenal/libmain）与 `libisaac.so` 的 LOAD 段全部改为 `max-page-size=16384`（readelf 确认 Align=0x4000）；`build_native.py` android profile 的 ld 标志已固化该设置。
- 宿主层源码（入库）：
  - `host/android/smoke_main.c` — 空场景入口 `SDL_main`：SDL2 窗口 + GLES3 上下文 + OpenAL 440 Hz 提示音 + 生命周期事件（background/foreground）+ 1800 帧心跳日志（logcat tag `IsaacPort`），30 秒后干净退出；
  - `host/android/MainActivity.java` — 继承 SDLActivity，按依赖序加载 SDL2/openal/main；
  - `host/android/AndroidManifest.xml` — minSdk 26 / targetSdk 37，横屏、无额外权限（除 VIBRATE）、`extractNativeLibs=true`；
  - `host/android/build_apk.py` — 无 Gradle 打包：clang→libmain.so，javac+d8→classes.dex，aapt2 link manifest，zip 合入 arm64-v8a 三库，zipalign + apksigner（debug keystore 自签）。
- 产物：`.tools/android-apk/isaac-smoke.apk`（4.9 MB），`apksigner verify` 通过。

## 如何验证

- `llvm-readelf -l`：三个 .so 的 LOAD Align 均为 0x4000（16 KB）。
- `apksigner verify --print-certs`：签名有效。
- **MuMu 模拟器验收通过**（x86_64 Android 15，ARM 转译执行 arm64 库；Android 17 真机验收按约定后补）：
  - `adb install` → `am start com.isaacrebirth.port/.MainActivity` 成功；
  - 窗口/渲染：SDL 建窗 1920x1080，`GL_VENDOR=Qualcomm GL_VERSION=OpenGL ES 3.2`；
  - 音频：`OpenAL device=OpenAL Soft, 440 Hz tone playing`；
  - 完整运行：`empty scene done: frames=1800 audio=1`（30 秒无崩溃干净退出）；
  - 生命周期（KEYCODE_SLEEP/WAKEUP 触发）：`onPause → lifecycle: enter background → onStop`，随后 `onStart → onResume → lifecycle: enter foreground`，恢复后心跳帧继续推进。
  - 注：MuMu 的 HOME 键不产生前台切换，覆盖式启动也不会 pause 活动中的 Activity；休眠/唤醒是本环境下最可靠的生命周期触发方式。

## 遗留项

- Android 17 真机（8e5）复验待做——本次验收在 MuMu（Android 15 / x86_64 + ARM 转译）完成，真机差异点（原生 arm64、16 KB 页、高刷屏）需在设备接入后补测。
- T5 起把 `smoke_main.c` 替换为游戏入口（`libisaac.so` 的 main 驱动 + guest/ 资源布局）。
