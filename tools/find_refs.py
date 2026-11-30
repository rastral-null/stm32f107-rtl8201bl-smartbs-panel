#!/usr/bin/env python3
"""Find pc-relative LDR references into a literal-pool address range.

Useful to locate which function reads a set of constants that live in a
literal pool. Usage:

    python3 tools/find_refs.py <lo> <hi>

Reads the firmware image from DUMP env var or ../smart_bs_backup.bin.
Requires `capstone`.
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
    lo, hi = int(argv[1], 0), int(argv[2], 0)

    path = DEFAULT_DUMP
    if not os.path.exists(path):
        sys.stderr.write(f"dump not found: {path}\n")
        return 1
    with open(path, "rb") as f:
        data = f.read()

    md = Cs(CS_ARCH_ARM, CS_MODE_THUMB)
    md.detail = True
    for insn in md.disasm(data, BASE):
        if insn.mnemonic.startswith("ldr") and "[pc" in insn.op_str:
            addr = insn.address
            pc = (addr + 4) & ~3
            try:
                imm = int(insn.op_str.split("#")[1].split("]")[0], 0)
            except (IndexError, ValueError):
                continue
            target = pc + imm
            if lo <= target < hi:
                print(f"{insn.address:08x}: {insn.mnemonic} {insn.op_str} "
                      f"-> {target:08x}")
    return 0


if __name__ == "__main__":
    raise SystemExit(main(sys.argv))
