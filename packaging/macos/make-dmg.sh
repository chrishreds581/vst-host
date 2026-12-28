#!/bin/bash
# Usage: make-dmg.sh <VST3 Host.app> <output.dmg>
# Signs ad hoc by default. For a build that opens without a Gatekeeper warning, set
#   SIGN_IDENTITY   "Developer ID Application: ..."
#   NOTARY_PROFILE  a profile saved with `xcrun notarytool store-credentials`
set -euo pipefail
app="$1"; dmg="$2"
here="$(cd "$(dirname "$0")" && pwd)"
stage="$(mktemp -d)"
trap 'rm -rf "$stage"' EXIT

ditto "$app" "$stage/$(basename "$app")"
target="$stage/$(basename "$app")"
if [ -n "${SIGN_IDENTITY:-}" ]; then
  codesign --force --deep --timestamp --options runtime --entitlements "$here/entitlements.plist" --sign "$SIGN_IDENTITY" "$target"
else
  codesign --force --deep --entitlements "$here/entitlements.plist" --sign - "$target"
fi
codesign --verify --strict "$target"

ln -s /Applications "$stage/Applications"
cp "$here/../../docs/INSTALL.md" "$stage/How to install.txt"
mkdir -p "$(dirname "$dmg")"; rm -f "$dmg"
# hdiutil sometimes reports "Resource busy" on shared build machines
for attempt in 1 2 3 4 5; do
  hdiutil create -volname "VST3 Host" -srcfolder "$stage" -fs HFS+ -format UDZO -ov "$dmg" && break
  [ "$attempt" = 5 ] && exit 1
  sleep 5
done

if [ -n "${NOTARY_PROFILE:-}" ]; then
  xcrun notarytool submit "$dmg" --keychain-profile "$NOTARY_PROFILE" --wait
  xcrun stapler staple "$dmg"
fi
