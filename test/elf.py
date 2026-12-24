# SPDX-License-Identifier: MIT
"""Verify that packaging retained the target bytes, imports and relocation semantics."""
from pathlib import Path
import sys

sys.path.insert(0, str(Path(sys.argv[1]) / "tools/sdk"))
from elf32 import Elf


def contents(path):
    elf = Elf(Path(path).read_bytes())
    if path.name == "agave.elf":
        exports = {s.name for s in elf.symbols if s.defined}
        if build.name == "build-static":
            if any(name.startswith(("JS_", "__JS_")) for name in exports):
                raise SystemExit("JavaScript VM linked into static package")
        elif "JS_Eval" not in exports:
            raise SystemExit("missing JavaScript evaluator")
    sections = [(s.name, s.addr, s.size, s.data)
                for s in elf.sections if s.alloc or s.name.startswith(".fw89")]
    relocations = [(section, offset, kind, sym.shndx, sym.value, sym.type, sym.bind,
                    sym.name if sym.bind else "")
                   for section, rows in elf.relocations().items()
                   for offset, kind, sym in rows]
    print(path, len(relocations), "relocations,", len(elf.undefined()), "imports")
    return sections, relocations, elf.undefined()


build = Path(sys.argv[2])
if contents(build / "agave.elf") != contents(build / "small.elf"):
    raise SystemExit("ELF contents differ")
