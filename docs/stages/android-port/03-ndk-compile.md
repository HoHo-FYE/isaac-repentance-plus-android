# 阶段 03：Android NDK 编译链接入（2026-12-03）

## 本阶段做了什么

- 下载并解包 Android NDK r27c（745 MB）到 `.tools/android-ndk-r27c`（工具目录，不入库）。
- `host/build_native.py` 新增 `android` profile（对照上游 `darkos` profile）：
  - 编译器改用 NDK clang（`--target=aarch64-linux-android26`，API 26 起，arm64-v8a）；
  - 全部对象 `-fPIC`，链接为共享库 `libisaac.so`（APK 侧 JNI 加载形态）；
  - SDL2/AL 头文件取自已有的 Debian arm64 sysroot，但用 `-idirafter` 挂载（并补 multiarch 路径 `usr/include/aarch64-linux-gnu`，SDL_config.h 的包装头指向那里），避免 glibc 头遮蔽 bionic；
  - 链接只带 NDK 自带的 `-lEGL -lGLESv2 -llog -lz -lm`；SDL2/OpenAL 留作未定义符号，由 T4 的 .so 运行期解析（readelf 确认 341 个 UND 符号含 SDL_*、OpenAL）。
- 修复 bionic 兼容点：`host/native/native_mem.c` 的 `execinfo.h`/`backtrace()` 加 `__GLIBC__` 守卫（bionic 的 backtrace 需 API 33；crash 处保留 abort 与错误信息）。
- 复用阶段 02 的提升产物（`sources/isaac-build/upstream` 的 39 个 lifted TU），跑通 `build_native.py --profile android`：

```
compile: 133 of 133 objects out of date → ok
link: out/browsing-android/android/libisaac.so (151.9 MB)
```

## 如何验证

- `llvm-readelf -h`：ELF64 / DYN / AArch64（arm64-v8a 共享对象）。
- `llvm-nm -D --defined-only`：`main`、`isaac_native_main`、`isaac_run_main`、`isaac_boot_call_main`、`isaac_native_mem_init` 均已导出。
- `llvm-nm -D --undefined-only`：SDL_CreateWindow、SDL_GL_*、SDL_GameController* 等为 UND —— 符合「SDL2/OpenAL 由 T4 的 .so 在运行期解析」的设计。
- 编译链接零错误（首轮唯一失败是 SDL_config.h 的 multiarch 包装头找不到，补 include 路径后全绿）。

## 遗留项

- T3 完成；下一步 T4：Android 宿主层（SDL2 for Android + OpenAL Soft/AAudio 编成 .so，JNI Activity，GLES3 上下文与生命周期），目标是 APK 在 Android 17 真机跑通空场景。
- NDK 内 `_real_SDL_config.h` 依赖 Debian sysroot 的 multiarch 目录——T4 若改用 SDL2 官方 Android 构建，可整体移除对 Debian sysroot 头文件的依赖。
