#!/usr/bin/env python3
"""Turn prof.txt (ISAAC_PERF_SAMPLES=1) into a per-function table.

The port samples the program counter 200 times a second and writes
"<pc> <tid>" per line, with a "# base ..." header, to prof.txt. The shipped
binary is a non-PIE ET_EXEC (base 0), so those numbers are direct virtual
addresses. This script reads the binary's own .symtab -- the darkos build keeps
it, so the lifted functions are named sub_XXXXXXXX and the host ones have
their C names -- and reports where the samples landed.

    python symbolize_prof.py isaac.aarch64 prof.txt
    python symbolize_prof.py isaac.aarch64 prof.txt --max 0 --csv prof.csv

No external tools: the ELF64 symbol table is parsed here, so it runs on
Windows with the same Python that built the port.
"""
from __future__ import annotations

import argparse
import bisect
import collections
import struct
import sys
from pathlib import Path

SHT_SYMTAB = 2
STT_FUNC = 2


def read_functions(path: Path) -> list[tuple[int, int, str]]:
    """Return (address, size, name) for every function in .symtab, sorted."""
    data = path.read_bytes()
    if data[:4] != b"\x7fELF":
        raise SystemExit(f"{path}: not an ELF file")
    if data[4] != 2 or data[5] != 1:
        raise SystemExit(f"{path}: need a 64-bit little-endian ELF")
    (shoff,) = struct.unpack_from("<Q", data, 0x28)
    shentsize, shnum, _shstrndx = struct.unpack_from("<HHH", data, 0x3A)
    sections = []
    for i in range(shnum):
        off = shoff + i * shentsize
        (_name, typ, _flags, _addr, offset, size, link, _info, _align, entsize) = \
            struct.unpack_from("<IIQQQQIIQQ", data, off)
        sections.append((typ, offset, size, link, entsize))

    out = []
    for typ, offset, size, link, entsize in sections:
        if typ != SHT_SYMTAB or not entsize:
            continue
        stroff = sections[link][1]
        for j in range(size // entsize):
            o = offset + j * entsize
            (st_name, st_info, _other, _shndx, st_value, st_size) = \
                struct.unpack_from("<IBBHQQ", data, o)
            if (st_info & 0xF) != STT_FUNC or st_value == 0:
                continue
            start = stroff + st_name
            end = data.find(b"\0", start)
            name = data[start:end].decode("ascii", "replace")
            out.append((st_value, st_size, name))
    out.sort()
    return out


def elf_is_exec(path: Path) -> bool:
    """True for ET_EXEC: a non-PIE binary, so a sample's PC is already its VA."""
    with path.open("rb") as f:
        head = f.read(20)
    if head[:4] != b"\x7fELF":
        raise SystemExit(f"{path}: not an ELF file")
    return struct.unpack_from("<H", head, 16)[0] == 2


def read_samples(path: Path) -> tuple[int, list[tuple[int, int]]]:
    """Return (base, [(pc, tid), ...])."""
    base = 0
    out: list[tuple[int, int]] = []
    for line in path.read_text(encoding="utf-8", errors="replace").splitlines():
        line = line.strip()
        if not line:
            continue
        if line.startswith("#"):
            # "# base %lx": the writer prints %lx, so the digits are hex with
            # no 0x prefix. int(x, 0) would read "1000000" as decimal.
            parts = line.replace(",", " ").split()
            for k, word in enumerate(parts):
                if word.lower() == "base" and k + 1 < len(parts):
                    try:
                        base = int(parts[k + 1], 16)
                    except ValueError:
                        base = 0
            continue
        parts = line.split()
        try:
            pc = int(parts[0], 16)
        except (ValueError, IndexError):
            continue
        tid = 0
        if len(parts) > 1:
            try:
                tid = int(parts[1], 10)
            except ValueError:
                tid = 0
        out.append((pc, tid))
    return base, out


def read_maps(path: Path) -> list[tuple[int, int, str]]:
    """Return (start, end, module) for the executable mappings of the run.

    native_window_sdl.c writes prof.maps next to prof.txt: one
    "start-end path" per executable region. PCs outside the binary are in a
    shared library (libmali, libc, ...) and only these mappings say which.
    """
    out = []
    for line in path.read_text(encoding="utf-8", errors="replace").splitlines():
        line = line.strip()
        if not line or line.startswith("#"):
            continue
        parts = line.split(None, 1)
        if not parts:
            continue
        rng = parts[0].split("-")
        if len(rng) != 2:
            continue
        try:
            start, end = int(rng[0], 16), int(rng[1], 16)
        except ValueError:
            continue
        out.append((start, end, parts[1].strip() if len(parts) > 1 else "(anon)"))
    out.sort()
    return out


def read_symbol_dump(path: Path) -> list[tuple[int, str]]:
    """Read `nm -D --defined-only lib.so` output into (address, name)."""
    syms = []
    for line in path.read_text(encoding="utf-8", errors="replace").splitlines():
        parts = line.split(None, 2)
        if len(parts) < 3:
            continue
        try:
            addr = int(parts[0], 16)
        except ValueError:
            continue
        syms.append((addr, parts[2]))
    syms.sort()
    return syms


def main(argv=None) -> int:
    ap = argparse.ArgumentParser(description=__doc__,
                                 formatter_class=argparse.RawDescriptionHelpFormatter)
    ap.add_argument("binary", type=Path)
    ap.add_argument("profile", type=Path)
    ap.add_argument("--max", type=int, default=40,
                    help="rows to print; 0 prints every symbol (default 40)")
    ap.add_argument("--csv", type=Path, help="also write symbol,count,percent,offset")
    ap.add_argument("--rate", type=float, default=200.0,
                    help="sampling rate in Hz, for the elapsed-time estimate (default 200)")
    ap.add_argument("--tid", type=int, default=None,
                    help="only this thread's samples (see the per-thread table)")
    ap.add_argument("--threads", action="store_true",
                    help="only print the per-thread summary")
    ap.add_argument("--maps", type=Path, default=None,
                    help="prof.maps written by the same run: name the library a PC belongs to")
    ap.add_argument("--sym", action="append", default=[], metavar="MODULE=FILE",
                    help="`nm -D --defined-only lib.so` output for that module "
                         "(repeatable; FILE may also be the local .so)")
    args = ap.parse_args(argv)

    # Which shared object each sample landed in. Module names come from the
    # run's own /proc/self/maps, so a 0x7f... PC becomes "libmali" instead of
    # an unreadable number.
    modules: list[tuple[int, int, str]] = read_maps(args.maps) if args.maps else []
    module_bins = {m.split("=", 1)[0]: Path(m.split("=", 1)[1])
                   for m in args.sym if "=" in m}
    syms_by_module: dict[str, list[tuple[int, str]]] = {}
    for name, path in module_bins.items():
        syms_by_module[name] = read_symbol_dump(path)

    def module_of(pc: int):
        for start, end, name in modules:
            if start <= pc < end:
                return start, end, name
        return None

    funcs = read_functions(args.binary)
    if not funcs:
        raise SystemExit(f"{args.binary}: no function symbols (was it stripped?)")
    base, raw = read_samples(args.profile)
    if not raw:
        raise SystemExit(f"{args.profile}: no samples")
    # The shipped darkos binary is ET_EXEC: the PCs are already virtual
    # addresses and the "# base" header (dladdr's dli_fbase, the first
    # mapping at 0x1000000) must NOT be subtracted. Only a PIE needs it.
    exec_like = elf_is_exec(args.binary)
    shift = 0 if exec_like else base
    samples = collections.Counter(pc for pc, tid in raw
                                  if args.tid is None or tid == args.tid)
    if not samples:
        raise SystemExit(f"{args.profile}: no samples for tid {args.tid}")
    per_thread = collections.Counter(tid for _, tid in raw)

    # Split the samples by the object they landed in. A PC inside a library is
    # not "past the last symbol" of the game -- it is 80% of the profile, and
    # the module name is what says whether the driver or the game owns it.
    by_module: collections.Counter[str] = collections.Counter()
    own: collections.Counter[int] = collections.Counter()
    for pc, n in samples.items():
        hit = module_of(pc)
        if hit is None or Path(hit[2]).name == args.binary.name:
            own[pc] += n
        else:
            by_module[hit[2]] += n
    total_all = sum(samples.values())
    if by_module and not args.threads:
        print(f"binary  : {args.binary}")
        print(f"profile : {args.profile}  (base {base:#x}, "
              f"{'ET_EXEC: PCs are virtual addresses, base not subtracted' if exec_like else 'PIE: base subtracted'})")
        print(f"samples : {total_all}  ~{total_all / args.rate:.1f} s of CPU at {args.rate:g} Hz")
        print("threads : " + "  ".join(f"{tid}={n} ({100.0 * n / sum(per_thread.values()):.0f}%)"
                                       for tid, n in per_thread.most_common()))
        print()
        print("where the CPU was:")
        for name, n in by_module.most_common():
            print(f"{100.0 * n / total_all:6.2f}  {n:9d}  {Path(name).name}")
        print(f"{100.0 * sum(own.values()) / total_all:6.2f}  {sum(own.values()):9d}  {args.binary.name}")
        print()
        # Resolve the hottest library symbols when a dump was provided.
        for name, n in by_module.most_common():
            syms = None
            for key, table in syms_by_module.items():
                if key in name or Path(key).name in name:
                    syms = table
                    break
            if not syms:
                continue
            starts = [a for a, _ in syms]
            lo = next(s for s, e, p in modules if p == name)
            hits: collections.Counter[str] = collections.Counter()
            for pc, c in samples.items():
                hit = module_of(pc)
                if hit is None or hit[2] != name:
                    continue
                off = pc - lo
                i = bisect.bisect_right(starts, off) - 1
                hits[syms[i][1] if i >= 0 else f"[+0x{off:x}]"] += c
            if hits:
                print(f"top in {Path(name).name}:")
                for sym, c in hits.most_common(10):
                    print(f"{100.0 * c / n:6.2f}  {c:9d}  {sym}")
                print()
        if args.threads:
            return 0

    addrs = [f[0] for f in funcs]
    total = sum(own.values())
    hits: collections.Counter[str] = collections.Counter()
    offsets: dict[str, collections.Counter[int]] = collections.defaultdict(collections.Counter)
    for pc0, n in own.items():
        pc = pc0 - shift
        i = bisect.bisect_right(addrs, pc) - 1
        if i < 0:
            name = "[below the first symbol]"
        else:
            addr, size, sym = funcs[i]
            name = sym if (pc - addr) < size or size == 0 else f"[past {sym}]"
        hits[name] += n
        if i >= 0:
            offsets[name][pc - funcs[i][0]] += 1

    if not by_module:
        print(f"binary  : {args.binary}")
        print(f"profile : {args.profile}  (base {base:#x}, "
              f"{'ET_EXEC: PCs are virtual addresses, base not subtracted' if exec_like else 'PIE: base subtracted'})")
        print(f"samples : {total}  ~{total / args.rate:.1f} s of CPU at {args.rate:g} Hz")
        if len(per_thread) > 1:
            print("threads : " + "  ".join(f"{tid}={n} ({100.0 * n / sum(per_thread.values()):.0f}%)"
                                           for tid, n in per_thread.most_common()))
        print()
    if not total:
        return 0
    print(f"in {args.binary.name}: {total} samples ({100.0 * total / total_all:.1f}% of the run)")
    width = max([len(n) for n in hits] + [8])
    shown = hits.most_common(args.max if args.max > 0 else None)
    print(f"{'%':>6}  {'samples':>9}  {'symbol':<{width}}  hottest offset")
    for name, n in shown:
        if name.startswith("["):
            hot = ""
        else:
            off, _ = offsets[name].most_common(1)[0]
            hot = f"+0x{off:x}"
        print(f"{100.0 * n / total:6.2f}  {n:9d}  {name:<{width}}  {hot}")

    if args.csv:
        with args.csv.open("w", encoding="utf-8", newline="") as f:
            f.write("symbol,samples,percent,hottest_offset\n")
            for name, n in hits.most_common():
                off = ""
                if not name.startswith("[") and offsets[name]:
                    off = f"0x{offsets[name].most_common(1)[0][0]:x}"
                f.write(f"{name},{n},{100.0 * n / total:.3f},{off}\n")
        print(f"\nwrote {args.csv}")
    return 0


if __name__ == "__main__":
    sys.exit(main())
