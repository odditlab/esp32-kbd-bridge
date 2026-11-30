#!/bin/sh
# Builds KbdBridgeTimeSync.app next to this script.
# macOS only lets a program use Bluetooth if it comes with an Info.plist that says why,
# so the command-line tool is wrapped in a small app bundle (it shows no window and no Dock icon).
set -eu
cd "$(dirname "$0")"
app="KbdBridgeTimeSync.app"
rm -rf "$app"
mkdir -p "$app/Contents/MacOS"
swiftc -O kbdbridge-timesync.swift -o "$app/Contents/MacOS/kbdbridge-timesync"
cp Info.plist "$app/Contents/Info.plist"
codesign --force --sign - "$app"
echo "Built $(pwd)/$app"
