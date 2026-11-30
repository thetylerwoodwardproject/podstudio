#!/bin/bash
# Wraps the PodStudio binary into PodStudio.app and zips it. Apple silicon won't run unsigned native code at all, so the bundle gets an
# ad-hoc signature (no Developer ID, so macOS still asks you to approve it once). This is the minimal M1 version; the full bundle
# (icon, licenses, bundled noise reduction and MP3 encoder, dmg) comes with the release milestone.
#
#   make-app-bundle.sh <PodStudio binary> <version> <revision> <output folder>
set -euo pipefail
BIN="$1"; VERSION="$2"; REVISION="$3"; OUT="$4"
APP="$OUT/PodStudio.app"

rm -rf "$APP"
mkdir -p "$APP/Contents/MacOS" "$APP/Contents/Resources"
cp "$BIN" "$APP/Contents/MacOS/PodStudio"
chmod +x "$APP/Contents/MacOS/PodStudio"

cat > "$APP/Contents/Info.plist" <<PLIST
<?xml version="1.0" encoding="UTF-8"?>
<!DOCTYPE plist PUBLIC "-//Apple//DTD PLIST 1.0//EN" "http://www.apple.com/DTDs/PropertyList-1.0.dtd">
<plist version="1.0">
<dict>
  <key>CFBundleName</key><string>PodStudio</string>
  <key>CFBundleDisplayName</key><string>PodStudio</string>
  <key>CFBundleIdentifier</key><string>io.github.thetylerwoodwardproject.PodStudio</string>
  <key>CFBundleExecutable</key><string>PodStudio</string>
  <key>CFBundlePackageType</key><string>APPL</string>
  <key>CFBundleShortVersionString</key><string>${VERSION}</string>
  <key>CFBundleVersion</key><string>${REVISION}</string>
  <key>LSMinimumSystemVersion</key><string>12.0</string>
  <key>NSHighResolutionCapable</key><true/>
  <key>NSPrincipalClass</key><string>NSApplication</string>
  <key>NSMicrophoneUsageDescription</key><string>PodStudio records your voice from the microphone.</string>
</dict>
</plist>
PLIST

codesign --force --sign - "$APP"
codesign --verify --strict "$APP"
(cd "$OUT" && rm -f PodStudio-macos.zip && ditto -c -k --keepParent PodStudio.app PodStudio-macos.zip)
echo "built $APP and $OUT/PodStudio-macos.zip"
