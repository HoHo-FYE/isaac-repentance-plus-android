# 阶段 14：XInput → ButtonAction 按钮位掩码修复

## 改了什么

### 1. `native_window_sdl.c` — 控制器按钮位掩码直写

**问题**：游戏的 `Input.IsButtonPressed` / `Input.IsButtonTriggered` 对所有按钮永远返回 false，导致 DSS 弹窗（Fiend Folio 成就选择）按 A 无反应。

**根因链**（通过 PE 索引反汇编追踪）：

1. `Input.IsButtonPressed(ButtonAction, ControllerIndex)` → `vtable[0x74]`（`0xa3b180`）
2. `ControllerIndex=0` 被映射为 `-2`，`vtable[0x28]`（`0xa3a570`）用 `controller[0xc]` 与之比较——但 `controller[0xc]` 是递增计数器（0,1,2…），**永远不等于 -2**，查找失败
3. 即使找到控制器，`GetButtonValue`（`0xa39500`）读 `controller[0x20]`（按钮位掩码）——但轮询代码只写 `device[0x1c]`（字节数组），**`controller[0x20]` 从未被填充**
4. `TranslateButton`（`0xa3cb60`）的映射表全 0（VID/PID 查表失败因为 `XInputGetBaseBusInformation` 未实现），`ButtonAction` 翻译失败

**修复**（在 `isaac_native_pad_state` 每次轮询时）：

- 从全局输入管理器（`0xc80068`）读控制器列表，取 `entry[0]`（控制器对象）
- 将 XInput 按键字**重映射**为 ButtonAction 位序写入 `controller[0x20]`
- 置 `controller[8] |= 0x20` 让 `TranslateButton` 跳过空映射表
- 写 `controller[0xc] = -2` 让 `IsButtonPressed(4, 0)` 的查找能匹配

**按键映射**：

| XInput bit | 按钮 | ButtonAction bit |
|---|---|---|
| 0 | DPad Up | 2 (ACTION_UP) |
| 1 | DPad Down | 3 (ACTION_DOWN) |
| 2 | DPad Left | 0 (ACTION_LEFT) |
| 3 | DPad Right | 1 (ACTION_RIGHT) |
| 4 | Start | 15 (ACTION_START) |
| 5 | Back | 14 (ACTION_SELECT) |
| 6 | L3 | 10 (ACTION_LEFTSTICK) |
| 7 | R3 | 13 (ACTION_RIGHTSTICK) |
| 8 | LB | 8 (ACTION_LEFTBUMPER) |
| 9 | RB | 11 (ACTION_RIGHTBUMPER) |
| 12 | A | 4 (ACTION_SHOOTDOWN) |
| 13 | B | 5 (ACTION_SHOOTRIGHT) |
| 14 | X | 6 (ACTION_SHOOTLEFT) |
| 15 | Y | 7 (ACTION_SHOOTUP) |

### 2. `host/patches/0014-flush-dirty-on-background.patch` — 后台 flush

在 `host_shims_fs.c` 加 `isaac_fs_flush_dirty()`：遍历所有已打开且已写入的文件句柄，调 `fs_persist` 立即落盘。`native_window_sdl.c` 在 `SDL_APP_WILLENTERBACKGROUND` / `DIDENTERBACKGROUND` / `TERMINATING` 时调用它，防止 force-kill 丢失 fwrite 已产生但 fclose 未提交的 mod 存档数据。

### 3. `golem.lua`（设备端，不入 git）— GolemPoolData 防御 + SaveSaveData

- `MC_POST_GAME_STARTED` 的 `else` 分支加 nil 检查（续章不再崩）
- 回调末尾加 `FiendFolio.SaveSaveData()` 确保 `GolemPoolData` 立即落盘

## 为什么

游戏的 XInput → ButtonAction 映射链存在多处缺口（回调 NULL、映射表空、控制器 ID 不匹配），导致 Lua 层 `Input.IsButtonPressed` 完全读不到按键。虚拟手柄的 XInput 状态是正确的（pad log 确认 `pad 1000`），但游戏内部没把它传到 Lua。

## 如何验证

1. 真机启动游戏，DSS 弹窗（Fiend Folio 成就选择）出现
2. 按虚拟 A 键 → `Input.IsButtonPressed(4, 0)` 应返回 true
3. DSS-INPUT 调试日志出现 `p0=true`
4. 弹窗确认生效，进入选人界面

## 遗留项

- `Input.IsButtonPressed` 的 ControllerIndex 映射（0→-2）与控制器 ID 的不匹配是游戏代码层面的奇怪设计，目前用 `controller[0xc] = -2` 绕过
- 弹窗选项的**直接触控**（点哪个选哪个）尚未实现，需要 DSS 渲染层配合
- 调试日志（`fix:` / `DSS-INPUT`）待清理
