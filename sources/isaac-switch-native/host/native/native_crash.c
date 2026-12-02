/* Crash reporter for the native host.
 *
 * A lifted guest access outside 0 .. ISAAC_HOST_BASE_VA hits the PROT_NONE
 * tail of the 4 GiB reservation and the kernel raises SIGSEGV with no other
 * trace: the shell prints "Segmentation fault" and the log stops mid-boot
 * (the archive mount, round 100). This handler prints what identifies the
 * site -- the fault address and, if it is inside the window, the guest VA it
 * names, the host PC with its nearest symbol, the register image of the last
 * call into the host (recomp_last_cpu), the guest stack's return addresses
 * and a host backtrace -- then exits 139.
 *
 * Only write(2) and dladdr() are used: the fault may have happened inside
 * malloc or stdio, so fprintf/fflush could deadlock. SA_RESETHAND means a
 * fault inside the dump kills the process immediately instead of looping. */
#define _GNU_SOURCE
#include <dlfcn.h>
#include <fcntl.h>
#include <signal.h>
#include <stdint.h>
#include <stdlib.h>
#include <string.h>
#include <ucontext.h>
#include <unistd.h>
#ifdef __GLIBC__
#include <execinfo.h>
#endif

#include "isaac_host.h"

extern struct CpuState *recomp_last_cpu;

/* The dump goes to fd 2 and, when the launcher set ISAAC_CRASH_LOG, to its own
 * file: the launcher's tee can lose the last pipe buffer when the process dies,
 * and a file is what the user can copy off the card. */
static int g_logfd = -1;
static char g_log_path[256] = "crash.txt";

static void out(const char *s, size_t n) {
    if (g_logfd >= 0) {
        const char *p = s;
        size_t m = n;
        while (m) {
            ssize_t r = write(g_logfd, p, m);
            if (r <= 0) break;
            p += (size_t)r;
            m -= (size_t)r;
        }
    }
    while (n) {
        ssize_t r = write(2, s, n);
        if (r <= 0) return;
        s += (size_t)r;
        n -= (size_t)r;
    }
}
static void outs(const char *s) { out(s, strlen(s)); }
static void hexv(uint64_t v) {
    char b[19];
    b[0] = '0'; b[1] = 'x';
    for (int i = 0; i < 16; i++) {
        unsigned d = (unsigned)((v >> (60 - 4 * i)) & 0xfu);
        b[2 + i] = (char)(d < 10 ? '0' + d : 'a' + d - 10);
    }
    out(b, sizeof b);
}
static void hex32(uint32_t v) {
    char b[11];
    b[0] = '0'; b[1] = 'x';
    for (int i = 0; i < 8; i++) {
        unsigned d = (v >> (28 - 4 * i)) & 0xfu;
        b[2 + i] = (char)(d < 10 ? '0' + d : 'a' + d - 10);
    }
    out(b, sizeof b);
}
static void decu(unsigned v) {
    char b[11];
    int i = 10;
    b[i] = 0;
    do { b[--i] = (char)('0' + v % 10u); v /= 10u; } while (v);
    outs(b + i);
}

static const char *sig_name(int sig) {
    switch (sig) {
    case SIGSEGV: return "SIGSEGV";
    case SIGBUS:  return "SIGBUS";
    case SIGILL:  return "SIGILL";
    case SIGFPE:  return "SIGFPE";
    case SIGABRT: return "SIGABRT";
    default:      return "signal";
    }
}
static const char *code_name(int sig, int code) {
    if (sig == SIGSEGV || sig == SIGBUS) {
        switch (code) {
        case SEGV_MAPERR: return "MAPERR (nothing mapped there)";
        case SEGV_ACCERR: return "ACCERR (mapped, wrong permissions)";
        default: break;
        }
    }
    if (sig == SIGABRT) return "abort()";
    return "?";
}
/* Which part of the guest address space a VA belongs to, or NULL for a host
 * address outside the window. */
static const char *guest_region(uint32_t va) {
    if (va < ISAAC_IMAGE_BASE) return "below the image";
    if (va < ISAAC_IMAGE_END) return "the image (.text/.rdata/.data of the PE)";
    if (va >= ISAAC_TEB_VA && va < ISAAC_TEB_VA + 0x2000u) return "the fake TEB";
    if (va >= ISAAC_TLS_ARRAY_VA && va < ISAAC_TLS_BLOCK_VA) return "the TLS array";
    if (va >= ISAAC_TLS_BLOCK_VA && va < ISAAC_TLS_BLOCK_VA + ISAAC_TLS_BLOCK_SIZE) return "the TLS block";
    if (va >= ISAAC_MODULE_BASE && va < ISAAC_HANDLE_BASE) return "a module handle";
    if (va >= ISAAC_HANDLE_BASE && va < ISAAC_HANDLE_BASE + 0x10000u) return "a kernel handle";
    if (va >= ISAAC_STACK_TOP_VA - ISAAC_STACK_SIZE && va <= ISAAC_STACK_TOP_VA) return "the guest stack";
    if (va >= ISAAC_HEAP_VA && va < ISAAC_HEAP_VA + ISAAC_HEAP_SIZE) return "the guest heap arena";
    if (va >= ISAAC_GUARD_VA && va < ISAAC_HOST_BASE_VA) return "the guard page";
    if (va >= ISAAC_HOST_BASE_VA) return "ABOVE the mapped guest map (a wild pointer)";
    return "an unused part of the map";
}

static void symbolize(uintptr_t pc) {
    Dl_info di;
    if (dladdr((void *)pc, &di) && di.dli_sname) {
        outs("  ");
        outs(di.dli_sname);
        outs("+");
        hexv(pc - (uintptr_t)di.dli_saddr);
        outs("\n");
    }
}

/* Return addresses on the guest stack, between the last spilled ESP and the
 * stack top. Reads are guarded: the snapshot may be stale, so an address
 * outside the guest map is skipped rather than faulted on again. */
static void guest_stack(uint32_t esp) {
    unsigned shown = 0;
    if (esp < ISAAC_STACK_TOP_VA - ISAAC_STACK_SIZE || esp > ISAAC_STACK_TOP_VA) {
        outs("[crash]   (the spilled ESP is not inside the guest stack)\n");
        return;
    }
    for (uint32_t a = esp & ~3u; a + 4u <= ISAAC_STACK_TOP_VA && shown < 24; a += 4u) {
        uint32_t v = *(const uint32_t *)(recomp_mem_base + a);
        if (v < ISAAC_IMAGE_BASE || v >= ISAAC_IMAGE_END) continue;
        /* the dword before a return address is the call that pushed it */
        uint8_t op5 = *(const uint8_t *)(recomp_mem_base + (v - 5u));
        uint8_t op2 = *(const uint8_t *)(recomp_mem_base + (v - 2u));
        if (op5 != 0xe8 && op2 != 0xff) continue;
        outs("[crash]   call site ");
        hex32(v);
        outs("\n");
        ++shown;
    }
    if (!shown) outs("[crash]   (no call-shaped return addresses found)\n");
}

static void handler(int sig, siginfo_t *si, void *vctx) {
    uintptr_t fault = (uintptr_t)(si ? si->si_addr : 0);
    uintptr_t base = (uintptr_t)recomp_mem_base;
    uintptr_t pc = 0;
    uint32_t lr = 0;
    g_logfd = open(g_log_path, O_WRONLY | O_CREAT | O_TRUNC, 0644);
#if defined(__aarch64__) && defined(__GLIBC__)
    ucontext_t *uc = (ucontext_t *)vctx;
    if (uc) {
        pc = (uintptr_t)uc->uc_mcontext.pc;
        lr = (uint32_t)uc->uc_mcontext.regs[30];
    }
#else
    (void)vctx;
#endif

    outs("\n[crash] ===================== fatal =====================\n");
    outs("[crash] ");
    outs(sig_name(sig));
    outs(", code ");
    decu((unsigned)(si ? si->si_code : 0));
    outs(" ");
    outs(code_name(sig, si ? si->si_code : 0));
    outs("\n[crash] fault address ");
    hexv(fault);
    outs("\n");
    outs("[crash] guest window base ");
    hexv(base);
    outs(", mapped 0x00000000..");
    hex32(ISAAC_HOST_BASE_VA);
    outs("\n");
    if (fault >= base && fault < base + (uintptr_t)ISAAC_HOST_BASE_VA) {
        uint32_t va = (uint32_t)(fault - base);
        outs("[crash]   -> guest VA ");
        hex32(va);
        outs(" (");
        outs(guest_region(va));
        outs(")\n");
    } else if (fault >= base) {
        uint32_t off = (uint32_t)(fault - base);
        outs("[crash]   -> window offset ");
        hex32(off);
        outs(" (");
        outs(guest_region(off));
        outs(")\n");
    }
    outs("[crash] host PC ");
    hexv(pc);
    outs("  LR ");
    hex32(lr);
    outs("\n");
    symbolize(pc);

    if (recomp_last_cpu) {
        const struct CpuState *c = recomp_last_cpu;
        outs("[crash] last host-call image: EIP ");
        hex32(c->EIP);
        outs(" ESP ");
        hex32(c->ESP);
        outs("\n[crash]   EAX ");
        hex32(c->EAX);
        outs(" ECX ");
        hex32(c->ECX);
        outs(" EDX ");
        hex32(c->EDX);
        outs(" EBX ");
        hex32(c->EBX);
        outs("\n[crash]   ESI ");
        hex32(c->ESI);
        outs(" EDI ");
        hex32(c->EDI);
        outs(" EBP ");
        hex32(c->EBP);
        outs("  (EIP = the caller of the last shim)\n");
        outs("[crash] guest stack from that ESP:\n");
        guest_stack(c->ESP);
    } else {
        outs("[crash] no register image (the fault was in host code before any shim call)\n");
    }
#ifdef __GLIBC__
    outs("[crash] host backtrace:\n");
    {
        void *bt[24];
        int n = backtrace(bt, 24);
        for (int i = 1; i < n; i++) {
            uintptr_t a = (uintptr_t)bt[i];
            outs("[crash]   ");
            hexv(a);
            symbolize(a);
        }
    }
#endif
    outs("[crash] ================================================\n");
    outs("[crash] last lines of the log before the fault are the Python-side echo;\n"
         "[crash] this dump is written by the guest process itself.\n");
    if (g_logfd >= 0) { close(g_logfd); g_logfd = -1; }
    _exit(139);
}

/* The alternate stack must start 16-byte aligned and be a multiple of 16 in
 * size: the kernel runs the handler on it, and an unaligned SP faults in the
 * handler's first stp -- with SA_RESETHAND the second fault kills the process,
 * which is exactly the bare "Segmentation fault" this reporter was meant to
 * replace. */
static char altstack[64 * 1024] __attribute__((aligned(16)));

void isaac_native_crash_install(void) {
    static int done;
    if (done) return;
    done = 1;
    const char *cp = getenv("ISAAC_CRASH_LOG");
    if (cp && *cp) {
        size_t k = strlen(cp);
        if (k >= sizeof g_log_path) k = sizeof g_log_path - 1;
        memcpy(g_log_path, cp, k);
        g_log_path[k] = 0;
    }
    struct sigaction sa;
    memset(&sa, 0, sizeof sa);
    sa.sa_sigaction = handler;
    sa.sa_flags = SA_SIGINFO | SA_RESETHAND | SA_ONSTACK;
    sigemptyset(&sa.sa_mask);
    stack_t ss;
    ss.ss_sp = altstack;
    ss.ss_size = sizeof altstack;
    ss.ss_flags = 0;
    sigaltstack(&ss, NULL);
    const int sigs[] = { SIGSEGV, SIGBUS, SIGILL, SIGFPE, SIGABRT };
    for (unsigned i = 0; i < sizeof sigs / sizeof sigs[0]; i++) sigaction(sigs[i], &sa, NULL);
    outs("[crash] reporter armed; dump goes to ");
    outs(g_log_path);
    outs("\n");
}
