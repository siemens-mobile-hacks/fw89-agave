#!/usr/bin/env bash
# SPDX-License-Identifier: MIT
set -euo pipefail
cmake -S picasso -B ps -G Ninja \
    -DCMAKE_BUILD_TYPE=MinSizeRel \
    -DCMAKE_SYSTEM_NAME=Generic \
    -DCMAKE_TRY_COMPILE_TARGET_TYPE=STATIC_LIBRARY \
    -DCMAKE_C_COMPILER=arm-none-eabi-gcc \
    -DCMAKE_CXX_COMPILER=arm-none-eabi-g++ \
    -DCMAKE_C_FLAGS="-mcpu=arm926ej-s -mthumb -Os -ffunction-sections -fdata-sections -I$PWD/nx -D__NuttX__" \
    -DCMAKE_CXX_FLAGS="-mcpu=arm926ej-s -mthumb -Os -fno-threadsafe-statics -fpermissive -fno-exceptions -fno-rtti -fno-sized-deallocation -ffunction-sections -fdata-sections -I$PWD/nx -D__NuttX__" \
    -DOPT_FREE_TYPE2=ON \
    -DOPT_INTERNAL_FREETYPE=ON -DBUILD_SHARED_LIBS=OFF \
    -DOPT_LOW_MEMORY=ON \
    -DOPT_SYSTEM_MALLOC=ON $(printf -- '-DOPT_%s=OFF ' EXTENSIONS TESTS DEMOS FORMAT_ABGR FORMAT_ARGB FORMAT_RGBA FORMAT_RGB FORMAT_BGR FORMAT_RGB555)
ninja -C ps -j12 -k1
flags="-mcpu=arm926ej-s -mthumb -mfloat-abi=soft -w -fno-pic -ffunction-sections -fdata-sections -Os -I$PWD/quickjs-2024-01-13 -I$PWD/picasso/include -I$PWD/curl/include -I$PWD/shim -I$PWD/nx/cxx -I$PWD/nx -D__NuttX__"
mode=$1
cmake -S src -B $mode -G Ninja \
    -DCMAKE_BUILD_TYPE=MinSizeRel \
    -DCMAKE_SYSTEM_NAME=Generic \
    -DCMAKE_TRY_COMPILE_TARGET_TYPE=STATIC_LIBRARY \
    -DCMAKE_C_COMPILER=arm-none-eabi-gcc \
    -DCMAKE_CXX_COMPILER=arm-none-eabi-g++ \
    -DCMAKE_C_FLAGS="$flags" \
    -DCMAKE_CXX_FLAGS="$flags -fno-threadsafe-statics -fpermissive" \
    -DOPT_USE_QJS=$mode $(printf -- '-DOPT_%s=OFF ' HTTPCACHE COOKIES FILECOOKIE WEB_STORAGE FETCH WEB_SOCKETS PNG_SUPPORT JPEG_SUPPORT GIF_SUPPORT FTPDIR XML XSLT BIG5_SUPPORT GBK_SUPPORT GB2312_SUPPORT EUCJP_SUPPORT EUCKR_SUPPORT SHIFTJIS_SUPPORT) >$mode.config
ninja -C "$mode" -j16
(
cd quickjs-2024-01-13
sources=(libregexp.c libunicode.c cutils.c)
if [[ $mode == ON ]]; then sources+=(quickjs.c libbf.c); else sources+=(../../src/regex.c); fi
arm-none-eabi-gcc -mcpu=arm926ej-s -mthumb -ffunction-sections -fdata-sections -Os \
	-I../nx -D__NuttX__ -D_GNU_SOURCE -fpermissive -DCONFIG_VERSION='"2024-01-13"' \
	-DCONFIG_BIGNUM -c "${sources[@]}"
)
