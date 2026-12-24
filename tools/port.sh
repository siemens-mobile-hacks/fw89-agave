#!/usr/bin/env bash
# SPDX-License-Identifier: MIT
set -eu
cp ../src/port.cpp src/src/webcore/platform/network/curl/ResourceHandleManagerCurl.cpp
sed -i 's/^    WebCore::Frame \* mainframe(void);/public: WebCore::Frame * mainframe(void); private:/' src/src/webview/WebView.h
sed -i '781,803d' src/src/webview/WebEngine.cpp
sed -i '/^ImageDecoder\* createDecoder/,/^}/c\
#include "PhoneImage.h"\
ImageDecoder* createDecoder(const Vector<char>\& data) { return data.size() >= 4 ? new PhoneImage : nullptr; }
' src/src/webcore/platform/picasso/ImageSourcePS.cpp
cp ../src/image.h src/src/webcore/platform/picasso/PhoneImage.h
