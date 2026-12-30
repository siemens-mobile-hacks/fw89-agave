#!/usr/bin/env bash
# SPDX-License-Identifier: MIT
# Called from make in a new scratch directory. All edits apply only to the pinned source.
set -euo pipefail
mkdir src shim
if [[ -n ${AGAVE_SOURCE:-} ]]; then
	# Explicit local source override, including a modified release source tree.
	cp -R "$AGAVE_SOURCE/." src/
else
	cp "${AGAVE_ARCHIVE:-$here/../vendor/agave.tar.gz}" agave.tar.gz
	if [[ -n ${AGAVE_ARCHIVE:-} ]]; then
		echo 'a577b05c034d6556a2e451dd2754a52fc9d04bc1421532e17234ebb47f059fae  agave.tar.gz' | sha256sum -c -
	else
		echo '2b146af70c2e998bc6cf045695c3b85aad79d0a1d9148141a49c7b9a7130fc08  agave.tar.gz' | sha256sum -c -
	fi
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
# Use the native FW89 glyphs. Keep only Picasso’s platform-independent font descriptors.
sed -i '/^#define CONFIG_ATOMICS/d;s/tm.tm_gmtoff/0/' quickjs-2024-01-13/quickjs.c
