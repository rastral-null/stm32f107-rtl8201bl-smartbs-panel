#!/usr/bin/env python3
"""Embed a web asset into a C header (a byte array in .rodata / flash).

usage: embed_html.py INPUT OUTPUT SYMBOL

Writes:

    static const char SYMBOL[] = { 0x3c, ... , 0 };
    #define SYMBOL_LEN <bytes without the terminator>
"""

import sys


def main() -> int:
    if len(sys.argv) != 4:
        print(__doc__.strip(), file=sys.stderr)
        return 2

    src, dst, symbol = sys.argv[1], sys.argv[2], sys.argv[3]
    data = open(src, "rb").read()
    guard = symbol.upper() + "_H"

    with open(dst, "w", encoding="ascii") as f:
        f.write("/* generated from %s - do not edit */\n" % src)
        f.write("#ifndef %s\n#define %s\n\n" % (guard, guard))
        f.write("static const char %s[] = {\n" % symbol)
        for i in range(0, len(data), 16):
            chunk = ", ".join("0x%02x" % b for b in data[i:i + 16])
            f.write("  %s,\n" % chunk)
        f.write("  0x00\n};\n\n")
        f.write("#define %s_LEN %d\n\n" % (symbol.upper(), len(data)))
        f.write("#endif /* %s */\n" % guard)

    return 0


if __name__ == "__main__":
    sys.exit(main())
