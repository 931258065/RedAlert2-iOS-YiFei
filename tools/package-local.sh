#!/bin/bash
# Package an existing device build for private use. Does not sign or upload.
set -euo pipefail
app=${1:?Pass a Release-iphoneos .app directory}
out=${2:-YiFei-local.ipa}
[[ -d "$app" && "$app" == *.app && "$out" == *.ipa && ! -e "$out" ]] || { echo "Check input .app and choose a new .ipa path" >&2; exit 1; }
[[ "$(/usr/libexec/PlistBuddy -c 'Print :DTPlatformName' "$app/Info.plist")" == iphoneos ]] || { echo "Expected an iOS device build" >&2; exit 1; }
codesign --verify --deep --strict "$app"
tmp=$(mktemp -d)
trap 'rm -rf "$tmp"' EXIT
mkdir "$tmp/Payload"
ditto "$app" "$tmp/Payload/$(basename "$app")"
ditto -c -k --norsrc --keepParent "$tmp/Payload" "$tmp/package.zip"
unzip -tq "$tmp/package.zip"
mv -n "$tmp/package.zip" "$out"
shasum -a 256 "$out"
