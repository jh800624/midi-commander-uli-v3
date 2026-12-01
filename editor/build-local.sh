#!/bin/sh
set -eu
cd "$(dirname "$0")"
xcrun swift test
xcrun swift build -c release
app='dist/MIDICommanderULIEditor.app'
zip_path='dist/MIDICommanderULIEditor-macos.zip'
rm -rf "$app"
mkdir -p "$app/Contents/MacOS" "$app/Contents/Resources"
cp .build/release/MIDICommanderULIEditor "$app/Contents/MacOS/"
cat > "$app/Contents/Info.plist" <<'PLIST'
<?xml version="1.0" encoding="UTF-8"?>
<!DOCTYPE plist PUBLIC "-//Apple//DTD PLIST 1.0//EN" "http://www.apple.com/DTDs/PropertyList-1.0.dtd">
<plist version="1.0"><dict>
<key>CFBundleExecutable</key><string>MIDICommanderULIEditor</string>
<key>CFBundleIdentifier</key><string>com.uli.midicommander.editor</string>
<key>CFBundleName</key><string>MIDI Commander ULI Editor</string>
<key>CFBundlePackageType</key><string>APPL</string>
<key>CFBundleShortVersionString</key><string>3.1.0</string>
<key>LSMinimumSystemVersion</key><string>13.0</string>
</dict></plist>
PLIST
/usr/bin/codesign --force --sign - "$app"
/usr/bin/codesign --verify --strict "$app"
rm -f "$zip_path"
/usr/bin/ditto -c -k --sequesterRsrc --keepParent "$app" "$zip_path"
printf '%s\n' "完成：已測試、建置及封裝 $zip_path；未安裝 app，未對任何 MIDI 裝置寫入。"
