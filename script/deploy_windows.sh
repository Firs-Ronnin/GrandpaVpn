#!/bin/bash
set -euo pipefail
cd "$(dirname "$0")/.."
dest=deployment/windows-amd64
mkdir -p deployment
# Refuse to mix a previous run with the package being tested.
mkdir "$dest"
cp build/GrandpaVpn.exe build/windows-core/{GrandpaVpnCore.exe,wintun.dll,libcronet.dll} "$dest/"
cp LICENSE README.Throne.md QUICKSTART.txt "$dest/"
mkdir "$dest/licenses"
cp build/windows-core/{Wintun,Cronet}.txt "$dest/licenses/"
cp Qt/sbom/{qtbase,qtsvg,qttranslations}-*.spdx "$dest/licenses/"
python script/collect_notices.py "$dest"
test -s build/ru_RU.qm
bash script/fetch_rulesets.sh "$dest/rule-sets" build/srslist.h
source script/go_core.sh
export GRANDPAVPN_RULESETS
GRANDPAVPN_RULESETS=$(cygpath -aw "$dest/rule-sets")
cd core
CGO_ENABLED=0 go test -count=1 -tags "$CORE_DESKTOP_TAGS,with_purego,with_naive_outbound" -ldflags "$CORE_LDFLAGS" ./internal/routecheck
