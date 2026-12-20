#!/bin/bash
# Compile in a fresh temporary directory. Never install, open, authorize or sign the host.
set -euo pipefail
cd "$(dirname "$0")"
out="$(mktemp -d "${TMPDIR:-/tmp}/easylink-camera.XXXXXX")"
cc -std=c11 -Wall -Wextra -Werror Tests/policy.c -o "$out/policy"
"$out/policy"

if [[ "$(uname -s)" != Darwin ]]; then
  echo 'Only portable frame policy tested. Apple SDK build requires macOS 13+ and Xcode.'
  exit 0
fi
xcodebuild -version
xcrun swiftc -version
sdk="$(xcrun --sdk macosx --show-sdk-path)"
target="$(uname -m)-apple-macosx13.0"
cflags=(-std=c11 -O2 -Wall -Wextra -isysroot "$sdk" -target "$target" -fblocks)
frameworks=(-framework CoreMediaIO -framework CoreMedia -framework CoreVideo
            -framework Foundation -framework CoreFoundation)
swiftflags=(-swift-version 5 -sdk "$sdk" -target "$target" -O -Xlinker -no_adhoc_codesign)
for src in Shared/Frame.c Extension/Trust.c Host/Writer.c; do
  xcrun clang "${cflags[@]}" -c "$src" -o "$out/$(basename "$src" .c).o"
done
xcrun libtool -static -o "$out/libEasyLinkCameraWriter.a" "$out/Writer.o" "$out/Frame.o"
xcrun clang "${cflags[@]}" -g -fsanitize=address,undefined -fno-omit-frame-pointer \
  Tests/pixels.c Host/Writer.c Shared/Frame.c "${frameworks[@]}" -o "$out/pixels"
result=0
"$out/pixels" || result=1

app="$out/EasyLinkCameraHost.app/Contents"
ext="$app/Library/SystemExtensions/io.easylinklabs.easylink.CameraHost.Camera.systemextension/Contents"
mkdir -p "$app/MacOS" "$ext/MacOS"
for path in Host/Host.entitlements Extension/Camera.entitlements Host/Info.plist Extension/Info.plist; do
  plutil -lint "$path"
done
sed -e 's/$(DEVELOPMENT_TEAM)/UNSIGNED/g' Host/Info.plist > "$app/Info.plist"
sed -e 's/$(DEVELOPMENT_TEAM)/UNSIGNED/g' -e 's/$(TeamIdentifierPrefix)/UNSIGNED./g' \
  Extension/Info.plist > "$ext/Info.plist"
xcrun swiftc "${swiftflags[@]}" -module-name EasyLinkCamera -import-objc-header Extension/Bridge.h \
  Extension/Camera.swift Extension/main.swift "$out/Frame.o" "$out/Trust.o" \
  "${frameworks[@]}" -framework Security -o "$ext/MacOS/EasyLinkCamera" || result=1
xcrun swiftc "${swiftflags[@]}" -module-name EasyLinkCameraHost -import-objc-header Host/Writer.h \
  Host/main.swift "$out/libEasyLinkCameraWriter.a" "${frameworks[@]}" \
  -framework AppKit -framework SystemExtensions -o "$app/MacOS/EasyLinkCameraHost" || result=1
if [[ "$result" -ne 0 ]]; then exit 1; fi

for bundle in "$app" "$ext"; do
  exe="$(plutil -extract CFBundleExecutable raw "$bundle/Info.plist")"
  test -x "$bundle/MacOS/$exe"
  test "$(plutil -extract EasyLinkTeamID raw "$bundle/Info.plist")" = UNSIGNED
  xcrun otool -L "$bundle/MacOS/$exe"
done
echo "PASS compile-only macOS bundles and writer library at $out"
