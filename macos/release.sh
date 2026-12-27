#!/bin/bash
# Builds build-mac/Slipblocks-<version>.dmg: signed, notarized and stapled.
# Needs a "Developer ID Application" certificate and notary credentials in the keychain, stored once with
#   xcrun notarytool store-credentials <profile> --apple-id <your Apple ID> --team-id <team>
# NOTARY_PROFILE names the profile. NOTARIZE=0 stops after signing.
set -euo pipefail
cd "$(dirname "$0")/.."
if [ -d /Applications/Xcode.app ]; then export DEVELOPER_DIR=/Applications/Xcode.app/Contents/Developer; fi
NOTARY_PROFILE="${NOTARY_PROFILE:-topwork}"
SIGN_ID="${SIGN_ID:-$(security find-identity -v -p codesigning | sed -n 's/.*"\(Developer ID Application[^"]*\)".*/\1/p' | head -1)}"
[ -n "$SIGN_ID" ] || { echo "No Developer ID Application certificate in the keychain." >&2; exit 2; }
VERSION="$(sed -n 's/^project(slipblocks VERSION \([0-9.]*\).*/\1/p' CMakeLists.txt)"
B=build-mac APP="build-mac/Slipblocks.app" DMG="build-mac/Slipblocks-$VERSION.dmg"
TMP="$(mktemp -d)"
trap 'rm -rf "$TMP"' EXIT

cmake -S . -B "$B" -G Ninja -DCMAKE_BUILD_TYPE=Release -DSTATIC_SDL=ON \
  "-DCMAKE_OSX_ARCHITECTURES=arm64;x86_64" -DCMAKE_OSX_DEPLOYMENT_TARGET=11.0
cmake --build "$B"
"$B/tests" levels/levels.txt

rm -rf "$APP"
mkdir -p "$APP/Contents/MacOS" "$APP/Contents/Resources" "$TMP/AppIcon.iconset"
cp "$B/slipblocks" "$APP/Contents/MacOS/"
sed "s/@VERSION@/$VERSION/" macos/Info.plist.in > "$APP/Contents/Info.plist"
"$B/slipblocks" --mac-icon "$TMP/icon.png"
for s in 16 32 128 256 512; do
  sips -z $s $s "$TMP/icon.png" --out "$TMP/AppIcon.iconset/icon_${s}x$s.png" >/dev/null
  sips -z $((s * 2)) $((s * 2)) "$TMP/icon.png" --out "$TMP/AppIcon.iconset/icon_${s}x$s@2x.png" >/dev/null
done
iconutil -c icns "$TMP/AppIcon.iconset" -o "$APP/Contents/Resources/AppIcon.icns"

if otool -L "$APP/Contents/MacOS/slipblocks" | grep -E '^\s' | grep -vE '^\s+(/usr/lib/|/System/)'; then
  echo "Linked to a library that other Macs don't have." >&2; exit 1
fi
codesign --force --options runtime --timestamp --sign "$SIGN_ID" "$APP"
codesign --verify --deep --strict "$APP"

mkdir "$TMP/dmg"
cp -R "$APP" "$TMP/dmg/"
ln -s /Applications "$TMP/dmg/Applications"
hdiutil create -quiet -volname Slipblocks -srcfolder "$TMP/dmg" -fs HFS+ -format UDZO -ov "$DMG"
codesign --force --timestamp --sign "$SIGN_ID" "$DMG"
echo "Signed $DMG"
[ "${NOTARIZE:-1}" = 1 ] || exit 0

xcrun notarytool submit "$DMG" --keychain-profile "$NOTARY_PROFILE" --wait --timeout 30m | tee "$TMP/log"
if ! grep -q "status: Accepted" "$TMP/log"; then
  id="$(awk '/^ *id:/ {print $2; exit}' "$TMP/log")"
  [ -n "$id" ] && xcrun notarytool log "$id" --keychain-profile "$NOTARY_PROFILE"
  exit 1
fi
xcrun stapler staple "$DMG"
spctl --assess --type open --context context:primary-signature -vv "$DMG"
echo "Ready: $DMG"
