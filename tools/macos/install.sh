#!/bin/sh
# Installs the time sync so it runs at login and every 10 minutes after that.
# Copies the app to ~/Library/Application Support/KbdBridge and adds a LaunchAgent for this user.
# Run build.sh first. Remove with uninstall.sh.
set -eu
cd "$(dirname "$0")"
label="com.odditlab.kbdbridge.timesync"
app="KbdBridgeTimeSync.app"
dest="$HOME/Library/Application Support/KbdBridge"
agent="$HOME/Library/LaunchAgents/$label.plist"
log="$HOME/Library/Logs/kbdbridge-timesync.log"

if [ ! -d "$app" ]; then
    echo "Run build.sh first: $app not found." >&2
    exit 1
fi

mkdir -p "$dest" "$HOME/Library/LaunchAgents"
rm -rf "$dest/$app"
cp -R "$app" "$dest/$app"

cat > "$agent" <<PLIST
<?xml version="1.0" encoding="UTF-8"?>
<!DOCTYPE plist PUBLIC "-//Apple//DTD PLIST 1.0//EN" "http://www.apple.com/DTDs/PropertyList-1.0.dtd">
<plist version="1.0">
<dict>
    <key>Label</key>
    <string>$label</string>
    <key>ProgramArguments</key>
    <array>
        <string>$dest/$app/Contents/MacOS/kbdbridge-timesync</string>
        <string>--quiet</string>
    </array>
    <key>RunAtLoad</key>
    <true/>
    <key>StartInterval</key>
    <integer>600</integer>
    <key>StandardErrorPath</key>
    <string>$log</string>
</dict>
</plist>
PLIST

launchctl bootout "gui/$(id -u)/$label" 2>/dev/null || true
launchctl bootstrap "gui/$(id -u)" "$agent"
echo "Installed. It runs now and every 10 minutes. Errors go to $log"
