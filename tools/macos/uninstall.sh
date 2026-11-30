#!/bin/sh
# Removes what install.sh added.
set -eu
label="com.odditlab.kbdbridge.timesync"
launchctl bootout "gui/$(id -u)/$label" 2>/dev/null || true
rm -f "$HOME/Library/LaunchAgents/$label.plist"
rm -rf "$HOME/Library/Application Support/KbdBridge/KbdBridgeTimeSync.app"
rmdir "$HOME/Library/Application Support/KbdBridge" 2>/dev/null || true
echo "Removed. To also remove the Bluetooth permission: System Settings > Privacy & Security > Bluetooth."
