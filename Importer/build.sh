#!/bin/bash
set -euo pipefail
cd "$(dirname "$0")"
sdk=${1:-iphoneos}
case "$sdk" in
  iphoneos) target=arm64-apple-ios16.0; platform=iPhoneOS ;;
  iphonesimulator) target=arm64-apple-ios16.0-simulator; platform=iPhoneSimulator ;;
  *) exit 2 ;;
esac
mkdir -p out
work=$(mktemp -d "$PWD/out/build.XXXXXX")
trap 'rm -rf "$work"' EXIT
app="$work/Payload/ResourceKit.app"
mkdir -p "$app"
xcrun --sdk "$sdk" swiftc -O -parse-as-library -sdk "$(xcrun --sdk "$sdk" --show-sdk-path)" -target "$target" -module-name ResourceKit App.swift Library.swift -o "$app/ResourceKit"
cat > "$app/Info.plist" <<PLIST
<?xml version="1.0" encoding="UTF-8"?>
<plist version="1.0"><dict>
<key>CFBundleIdentifier</key><string>com.yifei.resourcekit</string>
<key>CFBundleExecutable</key><string>ResourceKit</string>
<key>CFBundleName</key><string>YiFei 资源助手</string>
<key>CFBundleDisplayName</key><string>YiFei 资源助手</string>
<key>CFBundleVersion</key><string>1</string>
<key>CFBundleShortVersionString</key><string>1.0</string>
<key>CFBundlePackageType</key><string>APPL</string>
<key>CFBundleSupportedPlatforms</key><array><string>$platform</string></array>
<key>MinimumOSVersion</key><string>16.0</string>
<key>UIDeviceFamily</key><array><integer>1</integer><integer>2</integer></array>
<key>UILaunchScreen</key><dict/>
<key>UIFileSharingEnabled</key><true/>
<key>LSSupportsOpeningDocumentsInPlace</key><true/>
<key>UISupportedInterfaceOrientations</key><array>
<string>UIInterfaceOrientationPortrait</string><string>UIInterfaceOrientationPortraitUpsideDown</string>
<string>UIInterfaceOrientationLandscapeLeft</string><string>UIInterfaceOrientationLandscapeRight</string>
</array>
</dict></plist>
PLIST
plutil -lint "$app/Info.plist"
if [[ $sdk = iphonesimulator ]]; then
  codesign -fs - "$app"
  xcrun simctl install booted "$app"
  xcrun simctl launch booted com.yifei.resourcekit
else
  codesign --remove-signature "$app/ResourceKit"
  (cd "$work" && zip -q -r YiFei-ResourceKit-1.0-unsigned.ipa Payload)
  mv "$work"/*.ipa out/
fi
