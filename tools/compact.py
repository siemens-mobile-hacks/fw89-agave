# SPDX-License-Identifier: MIT
"""Drop local C++ names from the package, retaining the full ELF for debugging."""
from pathlib import Path
import struct
import subprocess
import sys
import tempfile

source, target = sys.argv[1:]
with tempfile.TemporaryDirectory() as tmp:
    elf = Path(tmp) / "app.elf"
    data = bytearray(Path(source).read_bytes())
    if data[:6] != b"\x7fELF\x01\x01":
        raise ValueError("expected little-endian ELF32")
    offset, = struct.unpack_from("<I", data, 32)
    stride, count = struct.unpack_from("<HH", data, 46)
    for i in range(count):
        section = struct.unpack_from("<10I", data, offset + stride * i)
        if section[1] == 2:  # SHT_SYMTAB, sh_info indexes the first non-local
            for j in range(section[7]):
                struct.pack_into("<I", data, section[4] + section[9] * j, 0)
    elf.write_bytes(data)
    # Let binutils rebuild .strtab and prune unreferenced local symbols.
    subprocess.run(["arm-none-eabi-objcopy", "-x", elf, target], check=True)
if Path(target).stat().st_size > 4 << 20:
    raise ValueError("exceeds FW89's 4 MiB program file limit")
