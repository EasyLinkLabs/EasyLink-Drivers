#!/bin/bash
# Build an isolated camera extension. Only the signed main app can request activation.
set -euo pipefail
if [[ $# != 1 && $# != 4 ]]; then
  echo 'Usage: build-extension.sh OUT_DIR [TEAM_ID APPLICATION_IDENTITY EXTENSION_PROFILE]' >&2
  exit 2
fi
[[ "$(uname -s)" == Darwin ]] || { echo 'Requires macOS and Xcode.' >&2; exit 1; }
id=io.easylinklabs.easylink.Camera
team=UNSIGNED
if [[ $# == 4 ]]; then
  team="$2"
  [[ "$team" =~ ^[A-Z0-9]{10}$ && -n "$3" && "$3" != '-' && -f "$4" ]] || exit 2
fi
mkdir -p "$1"
out="$(cd "$1" && pwd -P)"
dest="$out/$id.systemextension"
[[ ! -e "$dest" && ! -L "$dest" ]] || { echo 'Use a fresh output directory.' >&2; exit 1; }
tmp="$(mktemp -d "$out/.extension.XXXXXX")"
trap 'rm -rf "$tmp"' EXIT
ext="$tmp/$id.systemextension"
mkdir -p "$ext/Contents/MacOS"
if [[ $# == 4 ]]; then
  cp "$4" "$ext/Contents/embedded.provisionprofile"
  security cms -D -i "$ext/Contents/embedded.provisionprofile" -o "$tmp/profile.plist"
fi
cd "$(dirname "$0")"
python3 - "$team" "$id" "$tmp" "$ext" <<'PY'
import datetime, pathlib, plistlib, sys
team, identifier = sys.argv[1:3]
tmp, bundle = map(pathlib.Path, sys.argv[3:])
def template(name):
    template = pathlib.Path("Extension", name).read_bytes()
    return plistlib.loads(template.replace(b"$(TeamIdentifierPrefix)", (team+".").encode())
                          .replace(b"$(DEVELOPMENT_TEAM)", team.encode()))
info = template("Info.plist")
rights = template("Camera.entitlements")
if (info['CFBundleIdentifier'] != identifier or
        info['CMIOExtension']['CMIOExtensionMachServiceName'] != team + '.' + identifier):
    raise ValueError("Unexpected camera ID")
if team != 'UNSIGNED':
    profile = plistlib.loads((tmp/'profile.plist').read_bytes())
    allowed = profile['Entitlements']
    key = 'com.apple.application-identifier'
    group = team + '.io.easylinklabs.easylink'
    if (team not in profile['TeamIdentifier'] or
            allowed.get(key) != team + '.' + identifier or
            group not in allowed.get('com.apple.security.application-groups', []) or
            profile['ExpirationDate'] <= datetime.datetime.now(datetime.timezone.utc).replace(tzinfo=None) or
            allowed.get('com.apple.security.get-task-allow') or allowed.get('get-task-allow')):
        raise ValueError("A matching distribution profile and shared App Group are required")
    rights[key] = allowed[key]
    rights['com.apple.developer.team-identifier'] = team
(bundle/'Contents/Info.plist').write_bytes(plistlib.dumps(info))
(tmp/'rights.plist').write_bytes(plistlib.dumps(rights))
PY
sdk="$(xcrun --sdk macosx --show-sdk-path)"
for arch in arm64 x86_64; do
  target="$arch-apple-macosx13.0"
  for src in Shared/Frame.c Extension/Trust.c; do
    xcrun clang -std=c11 -O2 -Wall -Wextra -isysroot "$sdk" -target "$target" -fblocks \
      -c "$src" -o "$tmp/$(basename "$src" .c).o"
  done
  xcrun swiftc -swift-version 5 -sdk "$sdk" -target "$target" -O -Xlinker -no_adhoc_codesign \
    -module-name EasyLinkCamera -import-objc-header Extension/Bridge.h \
    Extension/Camera.swift Extension/main.swift "$tmp/Frame.o" "$tmp/Trust.o" \
    -framework CoreMediaIO -framework CoreMedia -framework CoreVideo -framework Foundation \
    -framework CoreFoundation -framework Security -o "$tmp/camera-$arch"
done
exe="$ext/Contents/MacOS/EasyLinkCamera"
xcrun lipo -create "$tmp/camera-arm64" "$tmp/camera-x86_64" -output "$exe"
xcrun lipo "$exe" -verify_arch arm64 x86_64
plutil -lint "$ext/Contents/Info.plist" "$tmp/rights.plist"
if [[ $# == 4 ]]; then
  codesign --force --sign "$3" --timestamp --options runtime --entitlements "$tmp/rights.plist" "$ext"
  codesign --verify --strict --all-architectures -R="anchor apple generic and identifier \"$id\" and certificate leaf[subject.OU] = \"$team\" and certificate leaf[field.1.2.840.113635.100.6.1.13] exists" "$ext"
else
  echo 'Unsigned build for validation only. Do not embed or activate.'
fi
mv "$ext" "$dest"
echo "$dest"
