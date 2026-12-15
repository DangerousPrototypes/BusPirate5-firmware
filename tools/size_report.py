#!/usr/bin/env python3
# Copyright (c) 2026 Bus Pirate (http://buspirate.com)
# SPDX-License-Identifier: MIT
"""
Compare the memory use of two firmware builds and print it as Markdown.

For each .elf file found in both folders it prints:
- the FLASH and RAM use, and that of any other region that changed, counted
  the way the linker's --print-memory-usage counts it, from the section
  headers of the .elf and the region table of its .elf.map;
- the symbols whose size changed in RAM and the other writable regions,
  from arm-none-eabi-nm, with the source file and line where they are
  defined.

The CMake workflow runs it on each pull request and adds the report to the
summary page of the run:

    python3 tools/size_report.py base/build/src build/src --base-src base --pr-src .

The two folders hold the .elf files and their .elf.map files. --base-src and
--pr-src name the source trees of the two builds, so that a symbol keeps the
same file name in both.

The workflow size_comment.yaml then posts the report on the pull request with
tools/size_comment.py, which accepts only the lines this script writes: a
change to those lines needs the same change to its patterns.
"""

import argparse
import glob
import os
import posixpath
import re
import subprocess
import sys
from collections import defaultdict, namedtuple

Region = namedtuple("Region", "name origin length writable")
Symbol = namedtuple("Symbol", "name size where")

# Rows of the symbol table; the rest is counted in one line.
MAX_SYMBOL_ROWS = 50

# GCC adds ".<n>" to the name of a function-scope static, and the number can
# change when another static is added to the same file.
STATIC_SUFFIX = re.compile(r"\.\d+$")


def run(cmd):
    # stderr is not captured, so the error of a failing tool reaches the log.
    return subprocess.run(cmd, check=True, stdout=subprocess.PIPE, text=True).stdout


def read_regions(map_path):
    """The rows of the "Memory Configuration" table of a GNU ld map file."""
    regions = []
    with open(map_path, encoding="utf-8", errors="replace") as f:
        for line in f:
            if line.startswith("Memory Configuration"):
                break
        for line in f:
            fields = line.split()
            if not fields or fields[0] == "Name":
                continue
            if fields[0] == "*default*" or line.startswith("Linker script"):
                break
            attributes = fields[3] if len(fields) > 3 else ""
            regions.append(Region(fields[0], int(fields[1], 16), int(fields[2], 16),
                                  "w" in attributes.split("!")[0]))
    if not regions:
        raise ValueError(f"{map_path}: no Memory Configuration table")
    return regions


def region_of(regions, address):
    for r in regions:
        if r.origin <= address < r.origin + r.length:
            return r
    return None


def region_use(objdump, elf, regions):
    """Bytes used in each region, as ld's --print-memory-usage counts them.

    ld counts from the start of the region to the end of the last section
    placed in it; this takes the highest end, the same thing for linker
    scripts that place sections in address order. A section counts in the
    region of its run address (VMA) and, when it is loaded from another
    region, also in the region of its load address (LMA): .data takes RAM
    and also FLASH, where its initial values are stored.
    """
    end = {r.name: r.origin for r in regions}
    for line in run([objdump, "-h", "-w", elf]).splitlines():
        # Idx Name Size VMA LMA File-off Algn Flags
        fields = line.split(None, 7)
        if len(fields) < 8 or not fields[0].isdigit() or "ALLOC" not in fields[7]:
            continue
        if "THREAD_LOCAL" in fields[7] and "LOAD" not in fields[7]:
            continue  # .tbss takes no room in the region
        size, vma, lma = (int(x, 16) for x in fields[2:5])
        run_region = region_of(regions, vma)
        if run_region:
            end[run_region.name] = max(end[run_region.name], vma + size)
        load_region = region_of(regions, lma)
        if "LOAD" in fields[7] and load_region and load_region != run_region:
            end[load_region.name] = max(end[load_region.name], lma + size)
    return {r.name: end[r.name] - r.origin for r in regions}


def norm_path(path):
    return posixpath.normpath(path.replace("\\", "/"))


def source_file(location, roots):
    """Split '/abs/src/foo.c:12' into ('src/foo.c', '12'), relative to a source root."""
    path, sep, line = location.rpartition(":")
    if not sep or not line.isdigit():
        path, line = location, ""
    path = norm_path(path)
    for root in roots:
        if path.startswith(root + "/"):
            return path[len(root) + 1:], line
    return path, line


def ram_symbols(nm, elf, regions, roots):
    """Sized symbols in the writable regions, keyed by region, name and file."""
    ram = [r for r in regions if r.writable]
    symbols = defaultdict(list)
    for line in run([nm, "-S", "-l", elf]).splitlines():
        text, _, location = line.partition("\t")
        fields = text.split()
        if len(fields) != 4:
            continue  # no size
        address, size, name = int(fields[0], 16), int(fields[1], 16), fields[3]
        region = region_of(ram, address)
        if size == 0 or not region:
            continue
        path, number = source_file(location, roots) if location else ("", "")
        where = f"{path}:{number}" if number else path
        symbols[(region.name, STATIC_SUFFIX.sub("", name), path)].append(Symbol(name, size, where))
    return symbols


def changed_symbols(base, pr):
    """(key, base symbols, PR symbols) for each name and file whose sizes differ."""
    changes = []
    for key in base.keys() | pr.keys():
        before, after = base.get(key, []), pr.get(key, [])
        if sorted(s.size for s in before) != sorted(s.size for s in after):
            changes.append((key, before, after))
    return changes


def binary_size(n):
    """256 KiB, 16 MiB: the largest binary unit that divides n."""
    for shift, unit in ((30, "GiB"), (20, "MiB"), (10, "KiB")):
        if n and n % (1 << shift) == 0:
            return f"{n >> shift} {unit}"
    return f"{n} B"


def signed(n):
    return f"{n:+d}" if n else "0"


def report(base_dir, pr_dir, roots, nm, objdump):
    def elfs(folder):
        return {os.path.basename(p): p for p in sorted(glob.glob(os.path.join(folder, "*.elf")))}

    base_elfs, pr_elfs = elfs(base_dir), elfs(pr_dir)
    for folder, found in ((base_dir, base_elfs), (pr_dir, pr_elfs)):
        if not found:
            return f"No .elf file in {folder}: nothing to compare.\n"
    names = sorted(base_elfs.keys() & pr_elfs.keys())
    out = []
    for only, side in ((pr_elfs.keys() - base_elfs.keys(), "PR"),
                       (base_elfs.keys() - pr_elfs.keys(), "base")):
        if only:
            out.append(f"Only in the {side}, not compared: {', '.join(sorted(only))}.\n")
    if not names:
        return "\n".join(out)

    measured = []
    for name in names:
        sides = []
        for elf in (base_elfs[name], pr_elfs[name]):
            regions = read_regions(elf + ".map")
            sides.append((regions, region_use(objdump, elf, regions),
                          ram_symbols(nm, elf, regions, roots)))
        (base_regions, base_use, base_syms), (regions, pr_use, pr_syms) = sides
        # A region that only the base has gets a row too, with no PR value.
        names_in_pr = {r.name for r in regions}
        regions = regions + [r for r in base_regions if r.name not in names_in_pr]
        measured.append((name[:-len(".elf")], regions, base_use, pr_use,
                         changed_symbols(base_syms, pr_syms)))

    # FLASH and RAM always; another region on every target once it changed on one.
    changed = {r.name for _, regions, base_use, pr_use, _ in measured
               for r in regions if base_use.get(r.name) != pr_use.get(r.name)}
    out.append("| Target | Region | Base (bytes) | PR (bytes) | Change | PR use |")
    out.append("|---|---|--:|--:|--:|--:|")
    unchanged = set()
    for target, regions, base_use, pr_use, _ in measured:
        for r in regions:
            if r.name not in ("FLASH", "RAM") and r.name not in changed:
                unchanged.add(r.name)
                continue
            before, after = base_use.get(r.name), pr_use.get(r.name)
            both = before is not None and after is not None
            percent = (f"{100.0 * after / r.length:.2f}% of {binary_size(r.length)}"
                       if after is not None and r.length else "")
            out.append(f"| {target} | {r.name} | {'-' if before is None else before} | "
                       f"{'-' if after is None else after} | {signed(after - before) if both else '-'} | "
                       f"{percent} |")
    if unchanged:
        out.append(f"\n{', '.join(sorted(unchanged))} did not change.")

    symbol_rows = defaultdict(list)
    for target, _, _, _, changes in measured:
        for (region, _, path), old, new in changes:
            label = ", ".join(f"`{n}`" for n in sorted({s.name for s in old + new}))
            where = (new or old)[0].where if len(old) <= 1 and len(new) <= 1 else path
            row = (label, region, where or "-", sum(s.size for s in old), sum(s.size for s in new))
            symbol_rows[row].append(target)

    out.append("\n#### RAM symbols that changed size\n")
    if not symbol_rows:
        out.append("None.")
        return "\n".join(out) + "\n"
    # Largest changes first, growth or shrink, so the row limit drops the smallest.
    rows = sorted(symbol_rows.items(), key=lambda kv: (-abs(kv[0][4] - kv[0][3]), kv[0][3] - kv[0][4], kv[0]))
    out.append("| Symbol | Region | Defined in | Base (bytes) | PR (bytes) | Change | Targets |")
    out.append("|---|---|---|--:|--:|--:|---|")
    for (label, region, where, before, after), targets in rows[:MAX_SYMBOL_ROWS]:
        shown_targets = "all" if len(targets) == len(names) else ", ".join(targets)
        out.append(f"| {label} | {region} | {where} | {before} | {after} | "
                   f"{signed(after - before)} | {shown_targets} |")
    hidden = len(rows) - MAX_SYMBOL_ROWS
    if hidden > 0:
        out.append(f"\nThe {hidden} rows with the smallest changes are not shown." if hidden > 1
                   else "\nThe row with the smallest change is not shown.")
    return "\n".join(out) + "\n"


def main():
    parser = argparse.ArgumentParser(description=__doc__.split("\n\n")[0].strip())
    parser.add_argument("base_dir", help="folder with the .elf and .elf.map files of the base build")
    parser.add_argument("pr_dir", help="folder with the .elf and .elf.map files of the PR build")
    parser.add_argument("--base-src", default=None, help="source tree of the base build")
    parser.add_argument("--pr-src", default=None, help="source tree of the PR build")
    parser.add_argument("--nm", default="arm-none-eabi-nm", help="nm of the ARM toolchain")
    parser.add_argument("--objdump", default="arm-none-eabi-objdump", help="objdump of the ARM toolchain")
    args = parser.parse_args()

    roots = [norm_path(os.path.abspath(r) if os.path.exists(r) else r)
             for r in (args.base_src, args.pr_src) if r]
    roots.sort(key=len, reverse=True)
    try:
        sys.stdout.write(report(args.base_dir, args.pr_dir, roots, args.nm, args.objdump))
    except (OSError, ValueError, subprocess.CalledProcessError) as e:
        sys.exit(f"size_report: {e}")


if __name__ == "__main__":
    main()
