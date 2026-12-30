# Check the actual files which will be archived. This does not start a VPN session.
param([string] $Package = "$PSScriptRoot/../deployment/windows-amd64")
$ErrorActionPreference = 'Stop'
$root = (Resolve-Path -LiteralPath $Package).Path
foreach ($file in @(
    'GrandpaVpn.exe', 'GrandpaVpnCore.exe', 'wintun.dll', 'libcronet.dll', 'LICENSE',
    'README.Throne.md', 'QUICKSTART.txt', 'licenses/Go.txt', 'licenses/Cpp.txt', 'licenses/Build.txt',
    'licenses/Wintun.txt', 'licenses/Cronet.txt', 'licenses/Go-modules.json',
    'rule-sets/Bypass_Russia', 'rule-sets/geoip-ru.srs', 'rule-sets/geosite-ru.srs',
    'rule-sets/geosite-category-ru.srs', 'rule-sets/geosite-ru-available-only-inside.srs',
    'rule-sets/geosite-ru-blocked.srs'
)) {
    $item = Get-Item -LiteralPath (Join-Path $root $file)
    if ($item.PSIsContainer -or !$item.Length) { throw "Missing or empty file: $file" }
}
foreach ($file in 'Throne.exe', 'ThroneCore.exe', 'updater.exe', 'config', 'grandpa.ini', 'throne.db') {
    if (Test-Path -LiteralPath (Join-Path $root $file)) { throw "Unexpected package entry: $file" }
}
foreach ($component in 'qtbase', 'qtsvg', 'qttranslations') {
    if (!(Get-ChildItem -LiteralPath (Join-Path $root 'licenses') -Filter "$component-*.spdx" -File)) {
        throw "Missing Qt component inventory: $component"
    }
}
foreach ($name in 'GrandpaVpn.exe', 'GrandpaVpnCore.exe', 'wintun.dll', 'libcronet.dll') {
    $reader = [IO.BinaryReader]::new([IO.File]::OpenRead((Join-Path $root $name)))
    try {
        if ($reader.ReadUInt16() -ne 0x5a4d) { throw "Invalid executable: $name" }
        $reader.BaseStream.Position = 0x3c
        $reader.BaseStream.Position = $reader.ReadUInt32()
        if ($reader.ReadUInt32() -ne 0x4550 -or $reader.ReadUInt16() -ne 0x8664) {
            throw "Expected an AMD64 PE file: $name"
        }
    } finally {
        $reader.Dispose()
    }
}

$client = Join-Path $root 'GrandpaVpn.exe'
$checkDir = Join-Path ([System.IO.Path]::GetTempPath()) ("GrandpaVpn-check-" + [guid]::NewGuid())
$report = & $client --check --data-dir $checkDir | Out-String
$code = $LASTEXITCODE
Write-Output $report
if ($code -ne 0 -or $report -notmatch '\[ OK \] core: .*GrandpaVpnCore\.exe') {
    throw "Packaged client did not confirm the core is working (exit $code)"
}
if ($report -notmatch '\[ OK \] translations: ru_RU') {
    throw 'Embedded Russian translation check failed'
}
if ($report -notmatch '\[ OK \] TLS:') { throw 'Qt TLS backend is unavailable' }
