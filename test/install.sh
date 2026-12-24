#!/usr/bin/env bash
# SPDX-License-Identifier: MIT
# Install via the Files UI on a fresh emulator, with the normal default apps.
set -euo pipefail
board=${1:-el71}
app=$PWD
name=agave-$board
mkdir -p "$app/tmp/data-$board"
cp "${PACKAGE:-agave.pkg89}" "$app/tmp/data-$board/agave.pkg89"
cd "$FW"
emu(){ .venv/bin/python tools/emu/emu.py "$@"; }
send(){ emu serial "$name" --send "fw89 $1\\r"; }
expect(){ emu wait "$name" --serial "$1" --timeout "${2:-90}"; }
.venv/bin/python tools/fw89.py flash --board "$board" --debug --no-samples \
    --data-dir "$app/tmp/data-$board" --out "$app/tmp/$board.bin"
emu start "$name" --device "siemens-$board" --flash "$app/tmp/$board.bin" --serial --rw
expect 'fw89_main: bus OK'
sleep 5
send 'test-cfg trace=1'
send 'files open /data/agave.pkg89'
expect 'files: OK'
sleep 1
emu shot "$name" "$app/tmp/$board-options.png"
emu key "$name" down:110
sleep .6
emu key "$name" f1:110
sleep 1
emu shot "$name" "$app/tmp/$board-install.png"
emu key "$name" f1:110
expect 'store: agave installed' 240
sleep 2
send 'files open /app/bin/agave.elf'
expect 'agave: paint'
