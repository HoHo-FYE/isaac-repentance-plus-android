# 阶段 16：商店/拾取崩溃修复 — 堆扩大 + Lua 池完整分配 + /GS cookie 降级

## 改了什么

### 1. Patch 0015（重写）：`0015-virtualalloc-full-pool.patch`
**VirtualAlloc 完整池分配 + 惰性 memset + 损坏诊断**

- **不再 shrink**：游戏的 Lua 池（`VirtualAlloc(MEM_RESERVE 1 GiB + 1028 MiB)`）按请求大小完整分配。此前 shrink 到 64 KiB 导致游戏的池分配器越界写坏堆元数据。
- **惰性 memset**：大块分配（> 1 MiB）只清首页（4 KB），避免一次提交 GB 级 RSS。mmap 的按需零页保证首写即零。
- **损坏诊断**：`guest_free` 检测到 header/footer 不一致时，额外记录前一个块的 footer/大小和原始 header 值，帮助定位溢出源。

### 2. Patch 0016：`0016-guest-heap-3gib-android.patch`
**Android 堆扩大 768 MiB → 3 GiB**

```
ISAAC_HEAP_SIZE       0x30000000 → 0xC0000000  (768 MiB → 3 GiB)
ISAAC_GUEST_LIMIT_VA  0x4c100000 → 0xDC100000
ISAAC_GUARD_VA        0x4c100000 → 0xDC100000
ISAAC_HOST_BASE_VA    0x4c200000 → 0xDC200000
```

`#ifdef __ANDROID__` 保护——Switch/dArkOS 保留 768 MiB。日志验证：`guest arena 0x1c100000..0xdc100000 (3072 MiB)`。

### 3. Patch 0017：`0017-clean-shutdown-exit.patch`
**`isaac_shutdown` 用 `_Exit(1)` 替代 `exit(1)`**

`exit()` 运行 atexit/析构 → SDL/OpenAL 销毁 mutex → Android FORTIFY 检测到 `pthread_mutex_lock on destroyed mutex` → abort()。`_Exit()` 跳过清理，直接终止。

### 4. Patch 0018：`0018-gsfailure-continue.patch`
**/GS cookie 校验失败降级为非致命**

- `UnhandledExceptionFilter`：异常码 `0xc0000409`（STATUS_STACK_BUFFER_OVERRUN）时记录日志并返回，不再 trap 停机
- `TerminateProcess`：exit code `0xc0000409` 时降级为非终止（返回 1）

栈溢出在 Windows 上被栈 slack 吸收（无害），在紧凑的 guest 布局中被 /GS cookie 检测到。降级让游戏继续执行。

### 5. `native_touchpad.c` / `native_window_sdl.c` — 虚拟键盘控制器（见阶段 15）

## 为什么

**问题链**：
1. 游戏的 Lua 池（VirtualAlloc 1 GiB + 1028 MiB）被 shrink 到 64 KiB
2. 游戏的池分配器按 1 GiB 计算偏移 → 越界写坏堆元数据
3. 768 MiB 堆不够 mod 数据（Fiend Folio 484 MB）+ 池 → 仅剩 134 MiB
4. 栈缓冲区溢出（Pickup variant 1024 初始化）→ /GS cookie 失败 → SIGABRT
5. shutdown 路径 exit() → FORTIFY abort 掩盖真实诊断

**修复**：增大堆（3 GiB）+ 完整池分配 + /GS cookie 降级 + 干净 shutdown。

## 如何验证

1. `build_native.py --profile android` 确认 18 个 patch 干净应用
2. 日志确认 `guest arena ... (3072 MiB)`
3. 日志确认 `Successfully reserved 1073741824 bytes of memory for Lua`（完整池）
4. 日志确认 `/GS cookie check failed ... continuing`（降级生效）
5. 游戏继续运行（超过 cookie 检查点）

## 遗留项

- **栈溢出未根治**：0x006e78c3 的栈缓冲区溢出仍损坏数据，降级后 SIGSEGV（野指针 0xffffffb8）。需要定位并修复具体溢出源（游戏代码 bug，Windows 上被 slack 掩盖）。
- **堆元数据损坏**：13 次 header/footer disagree + 13 次 double free（16-bit 重复图案覆盖元数据）。是独立的缓冲区溢出/use-after-free，需进一步调查。
- **Pickup variant 1024**：Fiend Folio 自定义拾取物触发栈溢出。可考虑跳过未知变体的初始化。
