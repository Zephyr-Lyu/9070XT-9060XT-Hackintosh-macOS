#!/bin/sh
# Builds bin/AdobeWatch from watch.swift (x86_64, macOS 13+). The binary is kept in the repository so a fresh macOS without the
# Command Line Tools can install it.
set -e
cd "$(dirname "$0")"
swiftc -O -target x86_64-apple-macos13.0 watch.swift -o bin/AdobeWatch
codesign --force --sign - bin/AdobeWatch
echo "built bin/AdobeWatch"
