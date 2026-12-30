#!/bin/bash
# Git Bash on Windows. The staged tree was checked by script/check_windows.ps1.
set -euo pipefail
cd "$(dirname "$0")/.."
if [[ ${1:-} != windows || ! ${2:-} =~ ^[0-9]+\.[0-9]+\.[0-9]+(-dev\.[0-9a-f]{8})?$ ]]; then
    echo "usage: bash script/pack_release.sh windows X.Y.Z[-dev.SHA8]" >&2
    exit 2
fi
version="$2"
base="GrandpaVpn-$version-windows-x64"
out="$PWD/deployment"
stage="$out/windows-amd64"
iscc="$PWD/build/checks/inno-6.7.3/tools/ISCC.exe"
# Neither ZIP nor installer may inherit files from an earlier packaging run.
test -d "$stage"
test ! -e "$out/$base.zip"
test ! -e "$out/$base-setup.exe"
pwsh -NoProfile -File script/get_iscc.ps1
(
    cd "$stage"
    7z a -tzip -mx=5 -bd -bso0 "$out/$base.zip" .
    7z t -bd -bso0 "$out/$base.zip"
)
MSYS_NO_PATHCONV=1 "$iscc" /Q "/DAppVersion=$version" "/DNumericVersion=${version%%-*}" "$(cygpath -aw script/windows_installer.iss)"
test -s "$out/$base-setup.exe"
(
    cd "$out"
    sha256sum "$base.zip" "$base-setup.exe" > "$base-SHA256SUMS.txt"
)
