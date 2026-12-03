# 阶段 05：游戏内容接入与无 root 文件布局（2026-12-03）

## 本阶段做了什么

- `host/android/game_main.c`（新增，替代 smoke_main 作为 `libmain.so` 的入口）：
  - `SDL_main(argc, argv)` 接收 MainActivity 传入的应用私有目录（`getExternalFilesDir()`，argv[1]）；
  - 以 `setenv` 复刻 dArkOS 启动脚本的环境块：`ISAAC_SAVE_DIR=<files>/saves`、`ISAAC_NATIVE_WINDOW=1`、`ISAAC_NATIVE_MODS=1`、`ISAAC_GAMECONTROLLERDB=<files>/gamecontrollerdb.txt`（绝对路径，游戏会 chdir）、`ISAAC_NATIVE_SHOT_DIR`、`ISAAC_CRASH_LOG`、`ISAAC_LOG_TIME`；
  - 调用 `isaac_native_main(4, {isaac, <files>/isaac.segs.bin, <files>/guest, main})` —— 与 `IsaacRepentance.sh` 末行的参数完全一致。
- `MainActivity.java`：`getLibraries()` 改为 `SDL2, openal, isaac, main`（libisaac.so 参与加载），`getArguments()` 传入应用私有目录。
- `build_apk.py`：`libmain.so` 链接 `libisaac.so`（T3 产物），APK 打包四个 arm64 库（约 51.7 MB）。
- 修复 dlopen 失败（本阶段第一个真 bug）：`dlopen failed: cannot locate symbol "alDeleteBuffers" referenced by libisaac.so`。Android 的 dlopen 只从被加载库自身的依赖链解析未定义符号——先把 libSDL2/libopenal load 进程并不帮助后加载的 libisaac.so。修法：`build_native.py` android profile 的链接加上 `-lSDL2 -lopenal`（`-L .tools/android-deps/lib`），让 DT_NEEDED 正确记录（readelf 确认 9 条 NEEDED）。
- 游戏资源部署（本阶段用 adb 直推，T7 改为 APK 内首次解压）：`guest/`（22 文件 1.08 GB）、`isaac.segs.bin`、`gamecontrollerdb.txt` 推到 `/sdcard/Android/data/com.isaacrebirth.port/files/`（MuMu 无 root 可写）。

## 如何验证（MuMu 模拟器）

- 启动后 logcat：`game: segs=...`、`game: guest=...`，OpenAL 后端初始化（opensl）；
- 开场动画正常渲染 → 按键跳过 → **主菜单到达**（标题 The Binding of Isaac: Repentance+ Online，PRESS START，1920×1080 截图确认）；
- 存档写入应用私有目录：`<files>/saves/documents/my games/binding of isaac repentance+/persistentgamedata1.dat`、`persistentgamedata2.dat`（4,118 字节，按 START 后出现）——资源读、存档写均在 `/Android/data/<pkg>/files/` 下，无 root、无额外权限。

## 遗留项

- MuMu 多显示器：游戏跑在 display 4619827144452474627（mumuscreen003，1920×1080），screencap 需 `-d` 指定该 ID，默认 display 截到的是桌面。
- 输入（T6）：虚拟手柄/实体手柄完整游玩一局 + 杀进程重启存档保留，待做。
- 游戏内提示音未验证（T6 一并覆盖）；OpenAL 走 opensl 后端（MuMu 的 Android 15 无 AAudio 权限路径属正常，真机预期走 AAudio）。
- T7：把 guest/ 从 adb 直推进一步为 APK assets 首次解压（S2.5）。
