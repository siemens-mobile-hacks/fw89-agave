#!/usr/bin/env bash
# SPDX-License-Identifier: MIT
set -eu
# OPT_USE_QJS=OFF leaves unguarded script calls and JS source lists upstream.
sed -i '/^add_library/i list(FILTER SOURCES EXCLUDE REGEX "/(bindings/qjs|core)/|/buildQJS/QJS")' src/src/src.cmake
cd src/src/webcore
sed -i '129s/mainFrame->/page->mainFrame()->/' history/CachedPage.cpp
sed -i '523d' html/HTMLTokenizer.cpp
sed -i '380s/.*/        (void)0;/;509s/.*/        (void)0;/;718,720d' loader/FrameLoader.cpp
sed -i '60d;348,354d;371,378d' page/Chrome.cpp
sed -i '297,298d;1186,1187d;1821,1823d;1999d;2027d' page/Frame.cpp
sed -i '143,145d' platform/RegularExpression.cpp
sed -i '614d' ../webview/WebView.cpp
sed -i '/gcController().garbageCollectSoon/d' history/CachedPage.cpp ../webview/WebView.cpp
# Keep libregexp independent of the VM, including the match return path.
sed -i '129,133c\    void *ctx = NULL;
s/#if ENABLE(QJS)/#if 1/
s/js_free(ctx, regex)/free(regex)/
s/GLOBAL()->utilContext/NULL/g' platform/RegularExpression.cpp
