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
- **真机空场景验证待做**（本机当前无 adb 设备接入）：需在 Android 17 / 8e5 设备上 `adb install isaac-smoke.apk`，启动后 logcat 应依次出现 GL_VENDOR/GL_VERSION、OpenAL device、heartbeat、`empty scene done: frames=1800 audio=1`。

## 遗留项

- T4 的真机验收未完成——设备接入后补跑并更新此文档。
- T5 起把 `smoke_main.c` 替换为游戏入口（`libisaac.so` 的 main 驱动 + guest/ 资源布局）。
