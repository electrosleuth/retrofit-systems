#!/usr/bin/env python3

# This post-build script reports Flash and RAM usage for an RP2040 firmware ELF.
#
# It computes actual usage from the ELF's program headers (LOAD segments) rather than
# from named sections, so it stays correct regardless of linker script changes:
#   - Flash usage is the sum of on-disk (FileSiz) bytes of LOAD segments whose physical
#     address (PhysAddr/LMA) lands in flash. This includes code/rodata as well as the
#     flash-resident initial values of initialised RAM variables (.data).
#   - RAM usage is the sum of in-memory (MemSiz) bytes of LOAD segments whose virtual
#     address (VirtAddr/VMA) lands in RAM. This includes .data, .bss, the reserved heap,
#     and the reserved per-core stacks.
#
# Usage/percentages are reported against the physical totals for the chip/board:
#   - Flash: a 16 Mbit (2 MiB) QSPI flash part
#   - RAM:   the RP2040's 264 KiB of internal SRAM
#
# RAM is additionally split into the FreeRTOS heap vs. everything else (statics, stacks,
# etc). FreeRTOS's heap_4 allocator (configAPPLICATION_ALLOCATED_HEAP == 0) just declares
# a plain static array `ucHeap[configTOTAL_HEAP_SIZE]`, so its exact size can be read
# straight out of the symbol table - no special linker support needed.
#
# A small history file (next to the ELF, in the build directory) is used to show the
# change in size since the previous build.

import argparse
import csv
import re
import subprocess
import sys
from datetime import datetime

# RP2040 fixed address ranges (XIP flash and internal SRAM base addresses)
RP2040_FLASH_BASE = 0x10000000
RP2040_RAM_BASE = 0x20000000

LOAD_LINE_RE = re.compile(
    r"^\s*LOAD\s+"
    r"(0x[0-9a-fA-F]+)\s+"  # Offset
    r"(0x[0-9a-fA-F]+)\s+"  # VirtAddr
    r"(0x[0-9a-fA-F]+)\s+"  # PhysAddr
    r"(0x[0-9a-fA-F]+)\s+"  # FileSiz
    r"(0x[0-9a-fA-F]+)"     # MemSiz
)

NM_LINE_RE = re.compile(r"^([0-9a-fA-F]+)\s+([0-9a-fA-F]+)\s+\S\s+(\S+)$")


def parse_load_segments(readelf, elf_path):
    """Returns a list of (virt_addr, phys_addr, filesz, memsz) for each LOAD segment."""
    try:
        output = subprocess.check_output(
            [readelf, "--wide", "-l", elf_path], universal_newlines=True
        )
    except (OSError, subprocess.CalledProcessError) as exc:
        sys.exit(f"firmware_size.py: failed to run '{readelf} --wide -l {elf_path}': {exc}")

    segments = []
    for line in output.splitlines():
        match = LOAD_LINE_RE.match(line)
        if not match:
            continue
        virt_addr, phys_addr, filesz, memsz = (int(g, 16) for g in match.groups()[1:])
        segments.append((virt_addr, phys_addr, filesz, memsz))

    if not segments:
        sys.exit(f"firmware_size.py: no LOAD segments found in {elf_path}")

    return segments


def find_symbol_size(nm, elf_path, symbol_name):
    """Returns the size (in bytes) of a symbol, or None if nm isn't available or it's absent."""
    try:
        output = subprocess.check_output([nm, "-S", elf_path], universal_newlines=True)
    except (OSError, subprocess.CalledProcessError):
        return None

    for line in output.splitlines():
        match = NM_LINE_RE.match(line.strip())
        if match and match.group(3) == symbol_name:
            return int(match.group(2), 16)

    return None


def compute_usage(segments, flash_base, flash_size, ram_base, ram_size):
    flash_used = 0
    ram_used = 0
    for virt_addr, phys_addr, filesz, memsz in segments:
        if flash_base <= phys_addr < flash_base + flash_size:
            flash_used += filesz
        if ram_base <= virt_addr < ram_base + ram_size:
            ram_used += memsz
    return flash_used, ram_used


HISTORY_FIELDS = [
    "timestamp", "flash_used_bytes", "flash_total_bytes",
    "ram_used_bytes", "ram_total_bytes", "heap_used_bytes",
]


def _to_int(value):
    try:
        return int(value)
    except (TypeError, ValueError):
        return None


def read_last_history_entry(history_path):
    """Returns the last recorded row as a dict of ints (heap_used may be None), or None."""
    try:
        with open(history_path, "r", newline="") as f:
            rows = list(csv.DictReader(f))
    except FileNotFoundError:
        return None

    if not rows:
        return None

    last = rows[-1]
    flash_used = _to_int(last.get("flash_used_bytes"))
    ram_used = _to_int(last.get("ram_used_bytes"))
    if flash_used is None or ram_used is None:
        return None

    return {
        "flash_used": flash_used,
        "ram_used": ram_used,
        "heap_used": _to_int(last.get("heap_used_bytes")),  # column may be absent/blank
    }


def append_history_entry(history_path, flash_used, flash_total, ram_used, ram_total, heap_used):
    is_new = False
    try:
        with open(history_path, "r"):
            pass
    except FileNotFoundError:
        is_new = True

    with open(history_path, "a", newline="") as f:
        writer = csv.DictWriter(f, fieldnames=HISTORY_FIELDS)
        if is_new:
            writer.writeheader()
        writer.writerow({
            "timestamp": datetime.now().isoformat(timespec="seconds"),
            "flash_used_bytes": flash_used,
            "flash_total_bytes": flash_total,
            "ram_used_bytes": ram_used,
            "ram_total_bytes": ram_total,
            "heap_used_bytes": heap_used if heap_used is not None else "",
        })


def format_diff(delta):
    if delta is None:
        return "(no previous build)"
    if delta == 0:
        return "no change"
    return f"{delta:+,} B"


def build_row(label, used, pct_of, previous_used, total_display=None):
    """Returns (label, used_str, total_str, pct_str, change_str) for one report row.

    `pct_of` is the denominator for the Used % column (e.g. the region's total for a
    top-level row, or that same region total again for a sub-row breakdown, so the
    sub-rows' percentages sum to their parent row's). `total_display` is what's shown
    in the Total column; pass None (the default) to leave it blank, e.g. for sub-rows
    where a separate "total" isn't meaningful.
    """
    pct = (used / pct_of) * 100.0 if pct_of else 0.0
    delta = None if previous_used is None else used - previous_used
    return (
        label,
        f"{used:,} B",
        f"{total_display:,} B" if total_display is not None else "",
        f"{pct:.2f}%",
        format_diff(delta),
    )


def print_report(name, rows):
    headers = ("Region", "Used", "Total", "Used %", "Change since last build")
    columns = list(zip(headers, *rows)) if rows else [[h] for h in headers]
    widths = [max(len(str(cell)) for cell in column) for column in columns]

    def format_line(cells):
        label, used, total, pct, change = cells
        label_w, used_w, total_w, pct_w, _ = widths
        return f"{label:<{label_w}}  {used:>{used_w}}  {total:>{total_w}}  {pct:>{pct_w}}  {change}"

    header_line = format_line(headers)
    title_line = f"Firmware size report: {name}"
    width = max(len(header_line), len(title_line))

    print("=" * width)
    print(title_line)
    print("-" * width)
    print(header_line)
    for row in rows:
        print(format_line(row))
    print("=" * width)


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--elf", required=True, help="Path to the built .elf file")
    parser.add_argument("--readelf", default="readelf", help="Path to the (cross) readelf binary")
    parser.add_argument("--nm", default="nm", help="Path to the (cross) nm binary, used for the heap breakdown")
    parser.add_argument("--heap-symbol", default="ucHeap",
                         help="Symbol for the statically-allocated FreeRTOS heap array (default: ucHeap, "
                              "as used by FreeRTOS's heap_4 allocator)")
    parser.add_argument("--name", default=None, help="Label for the report (defaults to the ELF filename)")
    parser.add_argument("--flash-bits", type=int, default=16 * 1024 * 1024,
                         help="Total QSPI flash size in bits (default: 16 Mbit)")
    parser.add_argument("--ram-bytes", type=int, default=264 * 1024,
                         help="Total internal RAM size in bytes (default: 264 KiB, RP2040 SRAM)")
    parser.add_argument("--history", required=True, help="Path to a CSV file used to track size over builds")
    args = parser.parse_args()

    flash_total = args.flash_bits // 8
    ram_total = args.ram_bytes
    name = args.name or args.elf

    segments = parse_load_segments(args.readelf, args.elf)
    flash_used, ram_used = compute_usage(
        segments, RP2040_FLASH_BASE, flash_total, RP2040_RAM_BASE, ram_total
    )
    heap_used = find_symbol_size(args.nm, args.elf, args.heap_symbol)
    other_used = None if heap_used is None else ram_used - heap_used

    previous = read_last_history_entry(args.history)
    previous_flash = previous["flash_used"] if previous else None
    previous_ram = previous["ram_used"] if previous else None
    previous_heap = previous["heap_used"] if previous else None
    previous_other = None
    if previous_heap is not None and previous_ram is not None:
        previous_other = previous_ram - previous_heap

    rows = [
        build_row("Flash", flash_used, flash_total, previous_flash, total_display=flash_total),
        build_row("RAM", ram_used, ram_total, previous_ram, total_display=ram_total),
    ]
    if heap_used is not None:
        rows.append(build_row("  - FreeRTOS heap", heap_used, ram_total, previous_heap))
        rows.append(build_row("  - Other (static)", other_used, ram_total, previous_other))

    print_report(name, rows)

    append_history_entry(args.history, flash_used, flash_total, ram_used, ram_total, heap_used)


if __name__ == "__main__":
    main()
