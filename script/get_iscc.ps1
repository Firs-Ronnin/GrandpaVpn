# Use the same compiler on the runner and locally, without installing it on the machine.
$ErrorActionPreference = 'Stop'
$checks = Join-Path $PSScriptRoot '../build/checks'
$zip = Join-Path $checks 'innosetup.zip'
$compiler = Join-Path $checks 'inno-6.7.3'
$expected = 'F780898E402FF80612CC8D9FCB8C6E02932BD1CB4C900FFDAA31F9341CFB49F4'
New-Item -ItemType Directory -Force $checks | Out-Null
if (!(Test-Path -LiteralPath $zip)) {
    curl.exe -fsSL --retry 3 'https://api.nuget.org/v3-flatcontainer/tools.innosetup/6.7.3/tools.innosetup.6.7.3.nupkg' -o $zip
    if ($LASTEXITCODE) { throw 'Inno Setup download failed' }
}
if ((Get-FileHash -LiteralPath $zip -Algorithm SHA256).Hash -ne $expected) {
    throw "Unexpected Inno Setup package checksum in $zip"
}
Expand-Archive -LiteralPath $zip -DestinationPath $compiler -Force
foreach ($file in 'ISCC.exe', 'ISCmplr.dll') {
    $sig = Get-AuthenticodeSignature -LiteralPath (Join-Path $compiler "tools/$file")
    if ($sig.Status -ne 'Valid' -or $sig.SignerCertificate.Subject -notmatch 'CN=Pyrsys B\.V\.,') {
        throw "Unexpected compiler signature on $file ($($sig.Status))"
    }
}
