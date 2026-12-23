#!/bin/bash
# The CI and the release workflow call this script in the MSYS2 shell, so that both make the same portable bundle.
set -euo pipefail
cd "$(dirname "$0")/.."

out=dist/scantailor-universal
# A second run on a local PC must not keep files of an older build in the bundle.
rm -rf "$out"
mkdir -p "$out"
cp build/src/app/scantailor-universal.exe build/src/app_cli/scantailor-universal-cli.exe "$out/"
find build -name '*.qm' -exec cp {} "$out/" \;

"$MINGW_PREFIX/bin/windeployqt6.exe" --release --no-compiler-runtime --dir "$out" "$out/scantailor-universal.exe"

# The compiler runtime and the libraries come from MSYS2, so the script copies each DLL that a file needs.
while :; do
    before=$(find "$out" -name '*.dll' | wc -l)
    find "$out" -name '*.exe' -o -name '*.dll' | while read -r f; do
        ldd "$f" | awk -v dir="$MINGW_PREFIX/" 'index($3, dir) == 1 { print $3 }'
    done | sort -u | while read -r dll; do
        [ -e "$out/$(basename "$dll")" ] || cp "$dll" "$out/"
    done
    [ "$(find "$out" -name '*.dll' | wc -l)" = "$before" ] && break
done
ls "$out"

# The PATH of MSYS2 can hide a missing DLL, so the test runs with the Windows system folders only.
PATH=/c/Windows/system32:/c/Windows "$out/scantailor-universal-cli.exe" --help > help.txt
grep -qi usage help.txt
rm help.txt
