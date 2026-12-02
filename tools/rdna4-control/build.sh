#!/bin/sh
# Builds "RDNA4 Control.app" next to this script (Swift + SwiftUI, macOS 13+). Usage: sh build.sh [install-dir]
set -eu
cd "$(dirname "$0")"
APP="build/RDNA4 Control.app"
rm -rf build; mkdir -p "$APP/Contents/MacOS" "$APP/Contents/Resources"
swiftc -O -parse-as-library -swift-version 5 -target x86_64-apple-macos14.0 -framework IOKit -framework SwiftUI -framework Charts -framework CoreMedia -framework VideoToolbox \
  -o "$APP/Contents/MacOS/RDNA4Control" Driver.swift Model.swift Views.swift
cp Info.plist "$APP/Contents/Info.plist"
codesign --force --sign - "$APP"
echo "built $APP"
if [ $# -ge 1 ]; then rm -rf "$1/RDNA4 Control.app"; cp -R "$APP" "$1/"; echo "installed in $1"; fi
