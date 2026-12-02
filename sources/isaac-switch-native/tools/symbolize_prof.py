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
    args = ap.parse_args(argv)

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

    addrs = [f[0] for f in funcs]
    total = sum(samples.values())
    hits: collections.Counter[str] = collections.Counter()
    offsets: dict[str, collections.Counter[int]] = collections.defaultdict(collections.Counter)
    for pc0, n in samples.items():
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

    print(f"binary  : {args.binary}")
    print(f"profile : {args.profile}  (base {base:#x}, "
          f"{'ET_EXEC: PCs are virtual addresses, base not subtracted' if exec_like else 'PIE: base subtracted'})")
    print(f"samples : {total}  ~{total / args.rate:.1f} s of CPU at {args.rate:g} Hz")
    if len(per_thread) > 1:
        print("threads : " + "  ".join(f"{tid}={n} ({100.0 * n / sum(per_thread.values()):.0f}%)"
                                       for tid, n in per_thread.most_common()))
    if args.threads:
        return 0
    print()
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
