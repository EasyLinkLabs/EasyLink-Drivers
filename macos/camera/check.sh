#!/bin/bash
# No host app launch, extension registration, signing identity or device access.
set -euo pipefail
cd "$(dirname "$0")"
out="$(mktemp -d "${TMPDIR:-/tmp}/easylink-camera.XXXXXX")"
trap 'rm -rf "$out"' EXIT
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
for src in Shared/Frame.c Host/Writer.c; do
  xcrun clang "${cflags[@]}" -c "$src" -o "$out/$(basename "$src" .c).o"
done
xcrun libtool -static -o "$out/libEasyLinkCameraWriter.a" "$out/Writer.o" "$out/Frame.o"
xcrun clang "${cflags[@]}" -g -fsanitize=address,undefined -fno-omit-frame-pointer \
  Tests/pixels.c Host/Writer.c Shared/Frame.c "${frameworks[@]}" -o "$out/pixels"
"$out/pixels"
bash build-extension.sh "$out"
ext="$out/io.easylinklabs.easylink.Camera.systemextension"
test "$(plutil -extract EasyLinkTeamID raw "$ext/Contents/Info.plist")" = UNSIGNED
test ! -e "$ext/Contents/embedded.provisionprofile"
xcrun otool -L "$ext/Contents/MacOS/EasyLinkCamera"
# A temporary ad-hoc signature must not satisfy the distribution requirement.
codesign --force --sign - "$ext"
codesign --verify --strict --all-architectures "$ext"
if codesign --verify -R='anchor apple generic and identifier "io.easylinklabs.easylink.Camera"' "$ext" 2>/dev/null; then
  echo 'Unexpectedly trusted an ad-hoc signature.' >&2
  exit 1
fi
echo 'PASS universal extension, writer library and ad-hoc signature rejection.'
