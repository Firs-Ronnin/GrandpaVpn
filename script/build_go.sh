#!/bin/bash
# Build the Windows x64 core using Git Bash. Keep the Go module name for upstream imports.
set -euo pipefail
cd "$(dirname "$0")/.."
export GOOS=windows GOARCH=amd64 CGO_ENABLED=0
source script/go_core.sh
tags="$CORE_DESKTOP_TAGS,with_purego,with_naive_outbound"
dest="$PWD/build/windows-core"
mkdir -p "$dest"

cd core
(cd gen && protoc -I . --go_out=. --go-grpc_out=. libcore.proto)
go test -tags "$tags" -ldflags "$CORE_LDFLAGS" ./internal/speedrank ./internal/rpc

# Use the DLLs shipped by the same module versions the core is linked against.
cronet=github.com/sagernet/cronet-go/lib/windows_amd64
go mod download github.com/sagernet/sing-tun "$cronet"
tun_dir=$(go list -m -f '{{.Dir}}' github.com/sagernet/sing-tun)
cronet_dir=$(go list -m -f '{{.Dir}}' "$cronet")
cp "$(cygpath -u "$tun_dir")/internal/wintun/amd64/wintun.dll" "$dest/"
cp "$(cygpath -u "$cronet_dir")/libcronet.dll" "$dest/"
cp "$(cygpath -u "$tun_dir")/internal/wintun/LICENSE.txt" "$dest/Wintun.txt"
cp "$(cygpath -u "$cronet_dir")/LICENSE" "$dest/Cronet.txt"
go build -trimpath -ldflags "$CORE_LDFLAGS" -tags "$tags" -o "$dest/GrandpaVpnCore.exe" .
