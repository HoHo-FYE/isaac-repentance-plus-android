# 阶段 15：虚拟键盘控制器布局

## 改了什么

### 1. `native_touchpad.c` — 键盘映射叠加层重绘

**问题**：虚拟控制器此前为 Xbox 手柄布局（A/B/X/Y/LB/RB），但游戏的 XInput → ButtonAction 映射链路断裂（press/release 回调注册地址错误），导致 `Input.IsButtonPressed` 永远返回 false。

**修复**：将虚拟控制器改为直接发送键盘事件（`isaac_input_key`），绕过 XInput 映射链路：

```
Esc  R                         ← 键盘事件
Spc  E        Q  LAlt          ← 键盘事件
[WASD]     Tab  Enter    [↑↓←→] ← 浮动摇杆（触摸时显示）
```

- **按钮** → 键盘事件（Esc/R/Spc/E/Q/LAlt/Tab/Enter）
- **左摇杆** → 8 方向 WASD（角度扇区捕捉，零死区）
- **右摇杆** → 方向键
- 摇杆跟随拇指（底座 = 触摸起点，旋钮 = 拇指位置），未触摸时隐藏

### 2. 其他修复
- Q 字形修正（`{0x7E, 0x41, 0x41, 0x51, 0x3E}`）
- 标签字体大小统一
- 浮动摇杆隐藏直到触摸
- 8 方向 WASD 角度扇区捕捉
- 零死区
- 摇杆像素偏移

## 为什么

XInput 映射链路在重编译后断裂（`0xc9ed44`/`0xc9ed30` 回调注册写入错误地址），而键盘路径（`isaac_input_key` → `msgq_push`）正常工作。键盘映射是最可靠的输入方案。

## 如何验证

1. 安装 APK 到 MuMu / 真机
2. 启动游戏，确认虚拟控制器显示键盘布局
3. 测试 WASD 移动、按钮触发（Esc/R/Spc/E/Q/LAlt/Tab/Enter）
4. 测试浮动摇杆（触摸屏幕两侧显示，跟随拇指）

## 遗留项

- 摇杆仅支持 8 方向（无模拟量输入）
- 按钮映射固定（不支持自定义）
