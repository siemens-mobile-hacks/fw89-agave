#!/usr/bin/env bash
# SPDX-License-Identifier: MIT
set -eu
app=$PWD
board=${1:-el71}
name=agave-$board
cd "$FW"
py=.venv/bin/python
emu(){ "$py" tools/emu/emu.py "$@"; }
emu stop "$name" >/dev/null 2>&1 || true
"$py" tools/fw89.py flash --board "$board" --debug --package "${PACKAGE:-$app/agave.pkg89}" --out "$app/tmp/$board.bin"
emu start "$name" --device siemens-$board --flash "$app/tmp/$board.bin" --serial --rw
emu wait "$name" --serial 'fw89_main: bus OK' --timeout 90
sleep 4
emu serial "$name" --send 'fw89 test-cfg trace=1\r'
for key in kp_enter up left kp_enter kp_enter; do
    emu key "$name" "$key:110"
    sleep .45
done
emu wait "$name" --serial 'agave: paint' --timeout 60
