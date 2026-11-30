#!/usr/bin/env python3
"""Disassemble a Thumb range of the stock firmware dump.

Usage:
    python3 tools/disasm.py <start> <end>
    python3 tools/disasm.py 0x08012620 0x08012740

Reads the firmware image from the path given by DUMP env var, or
../smart_bs_backup.bin relative to the repo root by default.

Requires the `capstone` package (pip install capstone).
"""
import os
import sys

from capstone import Cs, CS_ARCH_ARM, CS_MODE_THUMB

BASE = 0x08000000

REPO_ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
DEFAULT_DUMP = os.environ.get(
    "DUMP",
    os.path.join(os.path.dirname(REPO_ROOT), "smart_bs_backup.bin"),
)


def main(argv):
    if len(argv) < 3:
        print(__doc__)
        return 2
    start = int(argv[1], 0)
    end = int(argv[2], 0)

    path = DEFAULT_DUMP
    if not os.path.exists(path):
        sys.stderr.write(f"dump not found: {path}\n")
        return 1

    with open(path, "rb") as f:
        data = f.read()

    md = Cs(CS_ARCH_ARM, CS_MODE_THUMB)
    md.detail = True
    for insn in md.disasm(data[start - BASE:end - BASE], start):
        print(f"{insn.address:08x}: {insn.mnemonic:8s} {insn.op_str}")
    return 0


if __name__ == "__main__":
    raise SystemExit(main(sys.argv))
