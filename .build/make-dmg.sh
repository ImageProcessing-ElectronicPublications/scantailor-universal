#!/bin/bash
# Usage: make-dmg.sh <version>
# The CI and the release workflow call this script, so that both make the same dmg in packages/.
set -euo pipefail
PKG_VERSION="$1"
cd "$(dirname "$0")/.."
app=$(find build -maxdepth 4 -name 'scantailor-universal.app' -type d | head -1)
cli=$(find build -maxdepth 4 -name 'scantailor-universal-cli' -type f -perm -u+x | head -1)
test -n "$app" && test -n "$cli"
stage=dmg/ScanTailor\ Universal
mkdir -p "$stage"
cp -R "$app" "$stage/ScanTailor Universal.app"
# The CLI goes into the bundle, so that macdeployqt gives it the same libraries as the GUI.
cp "$cli" "$stage/ScanTailor Universal.app/Contents/MacOS/"
macdeployqt="$(brew --prefix qt@6)/bin/macdeployqt"
"$macdeployqt" "$stage/ScanTailor Universal.app" -executable="$stage/ScanTailor Universal.app/Contents/MacOS/scantailor-universal-cli" -always-overwrite
# Apple Silicon starts only signed code, and macdeployqt changes the files, so sign the bundle again without an identity.
codesign --force --deep --sign - "$stage/ScanTailor Universal.app"
"$stage/ScanTailor Universal.app/Contents/MacOS/scantailor-universal-cli" --help > /dev/null
# A library path to Homebrew works only on the build machine, so the bundle must have its own copies.
libs=$(otool -L "$stage/ScanTailor Universal.app/Contents/MacOS/"*)
if grep -E '/opt/homebrew|/usr/local/(opt|Cellar)' <<< "$libs"; then exit 1; fi
.build/pdf-smoke.sh "$stage/ScanTailor Universal.app/Contents/MacOS/scantailor-universal-cli"
ln -s /Applications "$stage/Applications"
mkdir -p packages
hdiutil create -volname "ScanTailor Universal $PKG_VERSION" -srcfolder "$stage" -ov -format UDZO "packages/scantailor-universal-$PKG_VERSION-macos-arm64.dmg"
