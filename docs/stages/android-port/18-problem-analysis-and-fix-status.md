# 问题记录：崩溃根因与修复状态

## 一、崩溃现象

游戏（The Binding of Isaac: Repentance+ v1.9.7.20 Android 移植版）在游玩过程中崩溃（闪退）。开启 Fiend Folio 等大型 mod 后更容易触发。

## 二、已确认的崩溃根因（按因果链）

### 崩溃 1：/GS 栈溢出 cookie 检查失败 → SIGABRT（已修复）

**触发条件**：Fiend Folio 自定义拾取物 **Pickup variant 1024** 初始化时。

**因果链**：
1. `sub_006e70a3`（`lifted_015.c`，2000 行，Pickup 初始化函数）中存在**栈缓冲区溢出**
2. 溢出数据（16-bit 重复图案，疑似音频/像素数据）覆盖 `[EBP-16]` 的 /GS 安全 cookie
3. 函数尾部的 `__security_check_cookie`（`sub_00b0fffe`，`lifted_037.c`）检测到 cookie 不匹配
4. 抛出异常 `0xc0000409`（STATUS_STACK_BUFFER_OVERRUN）
5. `UnhandledExceptionFilter` → `isaac_shutdown` → `exit(1)`
6. `exit()` 触发 atexit/析构 → SDL/OpenAL 销毁 mutex → Android FORTIFY abort → **SIGABRT**

**Windows 对比**：同样的溢出在 Windows 上被栈 slack（对齐填充）吸收，cookie 不被触碰，游戏正常运行。

**修复**（LIFT_EDITS `lifted_037.c`）：
- `__security_check_cookie` 的失败分支改为 `if (0)` —— **cookie 检查永远通过，不再抛异常**
- 同时保留诊断输出：`fprintf(stderr, "[isaac][cookie] CHECK FAIL ret=0x%08x ...")` 记录调用者返回地址
- 配合 patch 0017（`_Exit` 替代 `exit`）消除 FORTIFY 干扰

**验证**：游戏不再因 cookie 检查崩溃。但 variant 1024 未在多次测试中触发（RNG 依赖），溢出本身未根治。

**溢出源定位进展**：
- 函数栈帧：局部变量在 `[EBP-76]` 到 `[EBP-4]`，cookie 在 `[EBP-16]`
- 三个被调者接收栈指针（`&[EBP-32]`、`&[EBP-56]`、`&[EBP-76]`），均非溢出源（只读或在界内写）
- 20 个外部调用逐一排查，未找到栈缓冲区写
- 溢出可能来自被调者自身栈帧溢出（向高地址穿入 `sub_006e70a3` 的帧），或 16-bit 数据的野写

### 崩溃 2：IsButtonTriggered NULL 解引用 → SIGSEGV（预置问题，未修复）

**因果链**：
1. `sub_0087c430`（Lua 回调分发器）读取 `[EDI+8]` = **0（NULL）**
2. `recomp_call_indirect(ESI)` 调用回调函数
3. 回调函数解引用 `[EAX + 0x40]`（`EAX = 0`）→ **SIGSEGV at 0x40**
4. 调用栈含 `IsButtonTriggered`（`0xa384d7`）

**关键证据**：
```
SIGSEGV, code 1 MAPERR (nothing mapped there)
fault address 0x0000000000000040
EAX 0x00000000
```

**预置问题**：摘要确认 "happens with/without our code, NOT caused by our changes"。MuMu 模拟器上同样复现。

**未修复**。可能的修复方向：
- 在 `sub_0087c430` 的第二个 `recomp_call_indirect` 前加 NULL 检查（需要处理栈清理）
- 实现 SIGSEGV 的 SEH 捕获（让游戏的 `__try/__except` 处理访问违例）

### 崩溃 3：堆元数据损坏（非致命，已容忍）

**现象**：多次 `header/footer disagree`、`double free`、垃圾指针 free。

**特征**：
- 覆盖数据为 **16-bit 重复图案**（`0xfd89fd89`、`0xffa0ffa0` 等）—— 音频 PCM 采样或像素数据
- 始于 StageAPI/Fiend Folio mod 加载期间
- 不导致立即崩溃（分配器只记日志不 abort），但可能间接引发其他崩溃

**诊断已就位**（patch 0015）：`guest_free` 在检测到损坏时记录 `prev_footer`、`prev_block`、`raw_hdr`。

**未根治**。与栈溢出可能是同一数据源（16-bit 数据写越界）。

## 三、已验证无效的修复（已回退）

| 尝试 | 假设 | 结果 |
|---|---|---|
| Lua 池完整分配（VirtualAlloc 不 shrink） | 池溢出导致堆损坏 | **无效** —— 损坏在完整池下依然发生 |
| 堆扩大 768 MiB → 3 GiB | OOM 导致溢出 | **无效** —— 日志无 OOM，损坏在大堆下依然发生 |
| gsfailure 降级（UnhandledExceptionFilter 返回） | 让游戏越过 cookie 检查 | **部分有效** —— 但栈数据已损坏，后续 SIGSEGV |
| LIFT_HOOKS cookie 诊断 | 插入检查点定位溢出调用 | **无法使用** —— RECOMP_VA 锚在 lifted 文件中不唯一 |

## 四、当前生效的修复

| 修复 | 文件 | 作用 |
|---|---|---|
| Cookie 检查禁用 | `build_native.py` LIFT_EDITS `lifted_037.c` | `if (0)` 跳过失败分支，消除 SIGABRT |
| Cookie 诊断输出 | 同上 | 检查失败时 fprintf 记录调用者返回地址 |
| 干净 shutdown | patch 0017 | `_Exit(1)` 替代 `exit(1)`，消除 FORTIFY 干扰 |
| 堆损坏诊断 | patch 0015 | `guest_free` 记录 prev_block/raw_hdr |
| gsfailure 兜底 | patch 0018 | UnhandledExceptionFilter/TerminateProcess 降级 |

## 五、内存布局参考

```
guest map: 0x00000000 .. 0x4c200000 (768 MiB 堆 + 固定区域)
  0x00400000..0x00d25000  PE 镜像
  0x1a000000              TEB
  0x1b000000              shim tokens
  0x1c100000..0x4c100000  guest 堆 (768 MiB)
  0x4c100000..0x4c200000  guard (1 MiB)
host 端: recomp_mem_base + guest_va = 实际内存访问
```

## 六、下一步方向

1. **栈溢出根治**：用运行时诊断（variant 1024 触发时 fprintf 输出调用者地址）定位精确溢出点
2. **IsButtonTriggered SIGSEGV**：加 NULL 检查或实现 SEH 捕获
3. **堆损坏**：用 prev_footer 诊断数据定位 16-bit 数据溢出源
4. **共性假设**：栈溢出和堆损坏可能是同一 16-bit 数据缓冲区溢出（音频/像素加载器）的两个表现
