#!/usr/bin/env bash
# SPDX-License-Identifier: MIT
set -euo pipefail
cd "$1"
flags=(-mcpu=arm926ej-s -mthumb -Os -I nx -ffunction-sections -fdata-sections -D__NuttX__)
arm-none-eabi-gcc "${flags[@]}" -c ../src/{jump.S,support.c}
arm-none-eabi-g++ "${flags[@]}" -I nx/cxx -fno-exceptions -c runtime.cpp
cc=arm-none-eabi-gcc
libgcc=$($cc -mcpu=arm926ej-s -mthumb -print-libgcc-file-name)
libm=$($cc -mcpu=arm926ej-s -mthumb -print-file-name=libm.a)
arm-none-eabi-ar x "$libgcc" _thumb1_case_{sqi,uqi,shi,uhi,si}.o _clzdi2.o _ctzsi2.o
arm-none-eabi-ld -r --force-group-allocation --gc-sections -T ../tools/engine.ld \
 $(printf -- '-u macross_%s ' initialize view_create view_resize view_load_html view_update view_reflow event_dispatch view_set_position view_get_contents_size view_set_rendering_mode get_config set_config view_get_position) \
 -u setjmp -u longjmp -u ag_activate -u ag_style -u ag_links -u ag_timer_due -u ag_loading -u ag_image_done -u ag_image_links -u ag_limit -o core.o --start-group ON/libagave.a ps/libpicasso2_sw.a jump.o runtime.o support.o quickjs-*/*.o "$libm" _thumb1_case_*.o _clzdi2.o _ctzsi2.o --end-group
arm-none-eabi-objcopy $(printf -- '--redefine-sym %s ' malloc=ag_malloc calloc=ag_calloc realloc=ag_realloc free=ag_free strdup=ag_strdup malloc_size=ag_size abort=ag_abort __assert=ag_assert) core.o renderer.o
