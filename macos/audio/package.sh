#!/bin/bash
# Build a component package in a staging directory. Never execute an installer.
set -euo pipefail
if [[ $# != 2 && $# != 5 ]]; then
  echo 'Usage: package.sh BUILD_DIR OUT_DIR [TEAM_ID APPLICATION_IDENTITY INSTALLER_IDENTITY]' >&2
  exit 2
fi
[[ "$(uname -s)" == Darwin ]] || { echo 'Requires macOS and Xcode.' >&2; exit 1; }
id=io.easylinklabs.easylink.microphone.driver
package=io.easylinklabs.easylink.microphone.pkg
name=EasyLinkMicrophone.driver
location=/Library/Audio/Plug-Ins/HAL
team=''
if [[ $# == 5 ]]; then
  team="$3"
  [[ "$team" =~ ^[A-Z0-9]{10}$ && -n "$4" && "$4" != '-' && -n "$5" && "$5" != '-' ]] || exit 2
fi
input="$(cd "$1" && pwd -P)/$name"
[[ -d "$input" && ! -L "$input" ]] || exit 1
mkdir -p "$2"
out="$(cd "$2" && pwd -P)"
dest="$out/EasyLinkMicrophone.pkg"
[[ ! -e "$dest" && ! -L "$dest" ]] || { echo 'Use a fresh output directory.' >&2; exit 1; }
tmp="$(mktemp -d "$out/.mic.XXXXXX")"
trap 'rm -rf "$tmp"' EXIT
mkdir "$tmp/root"
driver="$tmp/root/$name"
ditto --norsrc "$input" "$driver"
info="$driver/Contents/Info.plist"
version="$(python3 - "$driver" "$tmp/components.plist" "$id" "$team" <<'PY'
from pathlib import Path
import plistlib, re, sys
driver = Path(sys.argv[1])
if any(p.is_symlink() for p in driver.rglob('*')):
    raise ValueError('Refusing symlinks inside HAL package')
info = plistlib.loads((driver/'Contents/Info.plist').read_bytes())
if (info['CFBundleIdentifier'] != sys.argv[3] or info['EasyLinkTeamID'] != sys.argv[4] or
        info['CFBundleExecutable'] != 'EasyLinkMicrophone' or
        not re.fullmatch(r'[0-9]+(?:\.[0-9]+){0,2}', info['CFBundleVersion'])):
    raise ValueError('Rebuild the driver with a matching team and version')
components = [dict(RootRelativeBundlePath=driver.name,
                   BundleIsRelocatable=False, BundleIsVersionChecked=True,
                   BundleHasStrictIdentifier=True, BundleOverwriteAction='upgrade')]
Path(sys.argv[2]).write_bytes(plistlib.dumps(components))
print(info['CFBundleVersion'])
PY
)"
# A permissive build-machine umask must not leave the installed driver
# group-writable. Only change the staged copy after rejecting symlinks.
chmod -R go-w "$driver"
plutil -lint "$info" "$tmp/components.plist"
xcrun lipo "$driver/Contents/MacOS/EasyLinkMicrophone" -verify_arch arm64 x86_64
for license in LICENSE LICENSE.apple2012 LICENSE.apple2020; do
  test -f "$driver/Contents/Resources/libASPL/$license"
done
if [[ $# == 5 ]]; then
  codesign --force --timestamp --options runtime --sign "$4" "$driver"
  codesign --verify --strict --all-architectures -R="anchor apple generic and identifier \"$id\" and certificate leaf[subject.OU] = \"$team\" and certificate leaf[field.1.2.840.113635.100.6.1.13] exists" "$driver"
fi
pkgbuild --root "$tmp/root" --install-location "$location" --ownership recommended \
  --component-plist "$tmp/components.plist" --identifier "$package" --version "$version" \
  "$tmp/component.pkg"
candidate="$tmp/component.pkg"
if [[ $# == 5 ]]; then
  productsign --sign "$5" --timestamp "$candidate" "$tmp/signed.pkg"
  candidate="$tmp/signed.pkg"
  pkgutil --check-signature "$candidate" > "$tmp/signature"
  grep -Eq "1\\. Developer ID Installer: .*\\($team\\)" "$tmp/signature"
else
  echo 'Unsigned validation package, no writer team configured. Do not install or distribute.'
fi
# Inspect the final package, not just its input plist. No script hooks,
# relocation or files outside the one designated plugin bundle.
pkgutil --expand "$candidate" "$tmp/check"
pkgutil --payload-files "$candidate" > "$tmp/payload.txt"
python3 - "$tmp" "$name" "$location" "$package" <<'PY'
from pathlib import Path, PurePosixPath
import sys, xml.etree.ElementTree as ET
root = Path(sys.argv[1])
package = ET.parse(root/'check/PackageInfo').getroot()
if (package.get('install-location') != sys.argv[3] or package.get('identifier') != sys.argv[4]
        or package.find('scripts') is not None or (root/'check/Scripts').exists()
        or package.find('relocate/bundle') is not None):
    raise ValueError('Unexpected installer settings')
files = [PurePosixPath(line) for line in (root/'payload.txt').read_text().splitlines()]
for path in files:
    if path.parts and (path.parts[0] != sys.argv[2] or '..' in path.parts):
        raise ValueError('Unexpected package payload')
if PurePosixPath(sys.argv[2], 'Contents/MacOS/EasyLinkMicrophone') not in files:
    raise ValueError('Missing HAL executable')
PY
mv "$candidate" "$dest"
echo "$dest"
