#!/usr/bin/env bash
# SPDX-License-Identifier: MIT
# Called from make in a new scratch directory. All edits apply only to the pinned source.
set -euo pipefail
rev=d118acdc14e219e99d3ec948596a326b38584da0
mkdir src shim
if [[ -n ${AGAVE_SOURCE:-} ]]; then
	# Explicit local source override, including a modified release source tree.
	cp -R "$AGAVE_SOURCE/." src/
else
	if [[ -n ${AGAVE_ARCHIVE:-} ]]; then
		cp "$AGAVE_ARCHIVE" agave.tar.gz
	else
		curl -fsSL "https://codeload.github.com/onecoolx/agave/tar.gz/$rev" -o agave.tar.gz
	fi
	echo 'a577b05c034d6556a2e451dd2754a52fc9d04bc1421532e17234ebb47f059fae  agave.tar.gz' | sha256sum -c -
	tar xf agave.tar.gz -C src --strip-components=1
fi
for p in picasso curl; do
	mkdir "$p"
	tar xf src/packages/"$p"-[0-9]* -C "$p" --strip-components=1
done
python3 -c "import tarfile; tarfile.open('src/packages/quickjs-2024-01-13.tar.xz').extractall(filter='data')"
ln -s ../picasso/include shim/picasso
cp "$here/assert.h.in" shim/assert.h
cp "$here/runtime.cpp.in" runtime.cpp
# Port the hosted build to static libraries and NuttX types.
cp src/packages/patchs/quickjs-*/quickjs.h quickjs-2024-01-13/
cp src/packages/patchs/quickjs-*/quickjs_posix.c quickjs-2024-01-13/quickjs.c
sed -i '/3rdparty.cmake/d;/test\/test.cmake/d;s/BUILD_SHARED_LIBS ON/BUILD_SHARED_LIBS OFF/' src/CMakeLists.txt
sed -i '/^add_dependencies/,$d' src/src/src.cmake
sed -i 's/-fPIC//g' src/build/configs.cmake
sed -i 's/^unsigned CString::length/uint32_t CString::length/' src/src/webcore/platform/CString.cpp
sed -i 's/ENABLE(FILESYSTEM) \&\& PLATFORM(UNIX)/ENABLE(FILESYSTEM)/' src/src/webcore/platform/filesystem/FileSystemPOSIX.cpp
sed -i 's/\bERROR\b/XPATH_ERROR_TOKEN/g' src/src/webcore/buildQJS/XPathGrammar.cpp
# OPT_USE_QJS=OFF leaves unguarded script calls and JS source lists upstream.
# Use the local FW89 font in memory. No font directory, external fonts or network.
sed -i '/include (.*src\/src.cmake)/i include (${CMAKE_CURRENT_LIST_DIR}/third_party/freetype.cmake)' picasso/CMakeLists.txt
sed -i '120c\    extern const unsigned char fw_font[], fw_end[]; int32_t error = FT_New_Memory_Face(m_impl->library, fw_font, fw_end-fw_font, 0, \&m_impl->font);' picasso/src/font/font_adapter_freetype2.cpp
cat >picasso/src/font/font_load_freetype2.cpp <<'CPP'
// SPDX-License-Identifier: MIT
#include "common.h"
#include "picasso_private.h"
#include <ft2build.h>
#include FT_FREETYPE_H
static FT_Library lib;
namespace picasso { FT_Library _get_ft_library(){return lib;} }
bool platform_font_init(){return FT_Init_FreeType(&lib)==0;}
void platform_font_shutdown(){FT_Done_FreeType(lib);}
CPP
cat >font.S <<'ASM'
// SPDX-License-Identifier: MIT
.section .rodata.fwfont,"a"
.balign 4
.global _ZN7picasso7fw_fontE, _ZN7picasso6fw_endE
_ZN7picasso7fw_fontE:
.incbin "assets/fonts/sans-regular.ttf"
_ZN7picasso6fw_endE:
ASM
ln -s "$root/assets" assets
arm-none-eabi-gcc -mcpu=arm926ej-s -mthumb -c font.S
sed -i '/^#define CONFIG_ATOMICS/d;s/tm.tm_gmtoff/0/' quickjs-2024-01-13/quickjs.c
