# 阶段 13：选人闪退——未提升函数 0x0042e3e0（2026-12-03）

## 现象

挂载 5 个 mod 后，选完人物（开局生成第一间房）立即闪退。

## 根因

日志链路（`log.txt` / `crash.txt`）：

```
[odsa] Room 1.2(Start Room) / Spawn Entity Type(6) Variant(19) ...
[isaac][TRAP] indirect call to 0x0042e3e0 from 0x008a60ba resolves to neither
              a host shim nor a lifted function. It is inside the image, so
              the function was not lifted.
[isaac] reason: unresolved indirect call
FORTIFY: pthread_mutex_lock called on a destroyed mutex   ← 退出流程的伴生噪音
```

引擎经函数指针调用 0x0042e3e0，但该函数**从未被提升（lift）**，派发表无条目 →
TRAP → `isaac_shutdown` 退出。mod 挂载后开局路径才走到这个调用（同类案例：
上游 round 86b 的 `Isaac.GetCostumeIdByPath`）。

**为什么孤儿扫描漏掉它**：`orphan_starts.py` 的候选要求"前一条指令是 int3 填充"，
而 0x0042e3e0 紧贴在前一函数（0x0042e3c0..0x0042e3e0）之后、无填充，被
`no_pad` 规则剔除（本次扫描报 `no int3 before it: 22`）。

函数本体（PE 索引反汇编）就两行：`mov eax, dword ptr [ecx + 0x1340]; ret`——
典型的 MSVC 外置一行访问器（地址被取用但无直接调用者）。

## 修复（上游 sanctioned 流程：missing_fns.c）

`mkdispatch.py` 会扫描 `host/src/missing_fns.c` 的手写 `sub_*` 实现自动生成派发条目
（其注释记录的 0x00aca3d0 就是同款）。因此：

1. `host/patches/0013-missing-fn-42e3e0.patch`：向 `missing_fns.c` 追加
   `sub_0042e3e0`（按 guest-callee ABI 转录：读 `[ecx+0x1340]` → EAX，`rc_ret` 弹返回地址）；
2. 重新生成派发表（work 目录，lift 树）：
   ```
   cd sources/isaac-build/upstream
   python scripts/recomp/lift/mkdispatch.py --dir output/recomp/lift/gu --exe tools/isaac-ng.unpacked.exe
   ```
   → `dispatch_tbl.c` 新增 `0x0042e3e0` 条目（实测 entries 27852）。
   **注意**：mkdispatch 读的是 upstream 树的 missing_fns.c；fresh lift 树需先把
   patch 0013 应用到该副本再跑此命令（本 work 树已生成并保留）。
3. `build_native.py` 的 prepare_sources 每次构建把 0013 打到 out/src → 编译生效。

## 如何验证

- 真机：挂载 5 个 mod（1164 文件）→ 主菜单 NEW RUN → 选人 → 进房，
  日志 `TRAP|STOPPING` 计数 **0**，游戏持续运行（tick 647+，17ms/帧）；
- 构建侧：0013 对 pristine 应用干净（dry-run），patch 路径重编通过。

## 遗留项

- 同类"未提升函数"若再出现：先看 TRAP 的目标地址 → `dump` 反汇编（PE 索引）→
  按 missing_fns.c 模式补实现 → 重跑 mkdispatch → 重编。两行访问器一类的都可手转录；
  大函数才需要走完整 re-lift（functions.jsonl + 8 阶段构建）。
- FORTIFY "destroyed mutex" 是 shutdown 的二次现象（工作线程在 exit(1) 期间锁了
  已销毁的锁），根因修掉后不再触发，无需单独处理。
