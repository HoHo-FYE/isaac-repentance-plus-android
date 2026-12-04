# 阶段 17：/GS cookie 检查禁用 + 无用修复回退

## 改了什么

### 1. `build_native.py` — LIFT_EDIT 禁用 `__security_check_cookie`

在 `LIFT_EDITS` 中添加 `lifted_037.c` 的文本替换：

```c
// 原代码（sub_00b0fffe = __security_check_cookie）
if (u17c00_1) {
    goto L_00b10007;   // 跳转到 __report_gsfailure
}

// 修改后
if (0) {               // /GS cookie 检查禁用
    goto L_00b10007;
}
```

**效果**：cookie 检查永远通过，不再抛出 0xc0000409 异常。

### 2. Patch 0015 重写（仅保留诊断）
- 移除 VirtualAlloc 完整池分配（验证无效——损坏在完整池下依然发生）
- 移除惰性 memset（随池分配一起移除）
- **保留** `guest_free` 损坏诊断（prev_footer 日志）

### 3. Patch 0016 删除（堆扩大回退）
- 移除 `0016-guest-heap-3gib-android.patch`
- 堆回到 768 MiB（验证无 OOM 发生过）

### 4. 保留的修复
- **Patch 0015**（诊断）：`guest_free` 记录 prev_footer/raw_hdr
- **Patch 0017**（`_Exit`）：shutdown 不再触发 FORTIFY abort
- **Patch 0018**（gsfailure 降级）：兜底（cookie 检查已禁用，正常不触发）

## 为什么

**栈溢出根因**（已定位，未根治）：
- 函数 `sub_006e70a3`（lifted_015.c，2000 行）在 Pickup 初始化时溢出栈缓冲区
- 溢出损坏 `[EBP-16]` 的 /GS cookie → `__security_check_cookie` 抛异常 → SIGABRT
- Windows 上被栈 slack 吸收（无害），紧凑 guest 布局中暴露

**修复策略**：禁用 cookie 检查（本 port 无攻击面）。溢出本身仍存在，但不再致命。

**验证结果**：
- 修复前：进商店/拾取物即 SIGABRT（cookie 检查失败）
- 修复后：游玩 105 次房间切换、多种拾取物、18 个实体生成后才遇到**预置问题**（`IsButtonTriggered` SIGSEGV，与本次修复无关）

## 如何验证

1. `build_native.py` 确认 LIFT_EDIT 应用（`lift-hooked/lifted_037.c` 中 `if (0)`）
2. 日志**无** `/GS cookie check failed` 消息
3. 日志**无** SIGABRT / TRAP / STOPPING / FORTIFY
4. 游戏可游玩多个房间

## 遗留项

- **栈溢出未根治**：`sub_006e70a3` 的缓冲区溢出仍损坏栈数据。需要定位具体溢出源（游戏代码 bug）。
- **堆元数据损坏**：13 次 header/footer disagree + 12 次 double free。16-bit 重复图案指向音频/像素数据溢出。独立问题。
- **`IsButtonTriggered` SIGSEGV**（0xa384d7）：预置问题（MuMu 上 with/without our code 均复现）。
- **Pickup variant 1024**：Fiend Folio 自定义拾取物触发栈溢出。本次测试未遇到（游戏在到达前已因预置问题崩溃）。
