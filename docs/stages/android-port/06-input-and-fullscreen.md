# 阶段 06：真机输入与全屏铺满（2026-12-03）

## 本阶段做了什么

### A. 输入（T6：虚拟手柄 + 实体手柄）

- 新增 `host/native/native_touchpad.c|h`：屏幕虚拟手柄（动态左摇杆 + A/B/X/Y 菱形 + L1/R1 + Start），原子量发布并合成进 `isaac_native_pad_state` 的 XInput 状态；GL 覆盖层画在 blit 之后，VAO 独立、完整保存/恢复 GL 状态（program/VAO/VBO/viewport/blend 四因子/depth/cull），不污染游戏画面（曾因状态泄漏花屏）。
- `native_window_sdl.c`：
  - 触控事件接入覆盖层；触控 Y 轴按 XInput 约定取反（`sy = -(ay*32767)`，+ 为上）；
  - 修"一直按着下方向键"：`Android Accelerometer` 被 SDL 当 joystick 打开（0 按键、3 轴、Y 轴钉死 -32767），`js_open` 拒绝 0 按键设备（"a sensor, not a pad"），`pad_scan` 逐个尝试，避免被拒设备挡住真手柄；
  - 鼠标 hover 不再拖动虚拟摇杆：只有按住按钮的 motion 计入；见过真触控后永久忽略鼠标通道。
- `game_main.c`：stdout/stderr tee 到 `<files>/log.txt`（Android 默认丢弃）；`ISAAC_TOUCHPAD=1` 开关覆盖层。

### B. 真机全屏铺满（"全屏不生效"修复）

- 问题：真机 2608×1200（2.173:1），游戏固定 960×540（16:9）FBO + 宿主等比 blit → 左右各约 237px 黑边（信箱）。MuMu 是 16:9 看不出来，真机才暴露。
- 引擎点缩放 `floor(min(h/240, w/400))`（patch 0008 注释，0x969f40）在 h=540 时恒为 scale 2（270 点高），**宽度可自由加宽而不改缩放**——加宽 surface 即 PC 超宽视野（587×270 点），黑边消失。
- `host/patches/0008-native-fullscreen-view.patch`：surface 尺寸不再写死 960×540，改读 `ISAAC_NATIVE_SURFACE=<w>x<h>`（缺省 960×540，最低 800×480）；`ISAAC_NATIVE_FULLSCREEN_VIEW` 钳制上限随之改为 surface。
- `native_gl.c`：`SURFACE_W/H` 改为同一环境变量的运行时值，FBO、pbuffer、`isaac_native_drawable_size` 钳制、Switch crop 全部一致。
- `game_main.c`：**启动时自动获取手机屏幕**——`SDL_Init(SDL_INIT_VIDEO)` + `SDL_GetCurrentDisplayMode`，按横屏宽高比推导 surface（高 540 保住 270 点，宽 = 540×宽高比 取偶，钳 [960,1440]），setenv 后引擎窗口与 FBO 同步变宽。任何机型自适应；无 Java 改动、无按机型写死分辨率。
- `native_window_sdl.c`：fbo probe 缓冲改按需 malloc（surface 可变大）。

## 如何验证

- 真机 2509FPN0BC（SM8850 / Adreno 840 / 2608×1200）：
  - log.txt：`[isaac][ui] surface is 1174x540`、`[native][sdl] … surface 1174x540, drawable 2608x1200`、`[native][gl] … window 1174x540`；全屏请求 1281×720 被应答为 1174×540（SetWindowPos 路径）；
  - 截图 `sources/isaac-build/r11.png`：画面铺满 2608×1200，HUD（红心/数值/地图）贴屏幕真实左右缘，无信箱黑边（右缘暗区是游戏自身暗角，非黑边）；
  - 帧时间 16–17ms/帧（≈60fps），与改前一致——surface 加宽 22% 像素无可测 GPU 代价；
  - Xbox 手柄识别（`controller: Xbox Series Controller`），实机一局进行中（Room 4.25、道具拾取、房间切换均正常）。
- MuMu（1920×1080，16:9）：推导结果恰为 960×540，行为与改前一致，无回归。

## 遗留项

- T6 验收剩余：当前一局打完后**杀进程重启验证存档保留**（saves/ 下 persistentgamedata1-3.dat、gamestate1.dat、options.ini 已在写入）。
- 游戏内 Options→Fullscreen 在 Android 仍是无操作（未设 FULLSCREEN_VIEW 时全屏/窗口同一 surface）；若要主机式"缩放视图"（852×480 那种），需再做视口裁剪 blit。
- 调试日志清理：native_touchpad 的 dbg、native_window_sdl 的 key down 日志（均带 60 条上限，可留可删）。
- 真机 16KB 页/高刷差异项补测（阶段 04 遗留）。
