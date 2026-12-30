# This test installs and removes the app in a disposable Windows runner account.
param([Parameter(Mandatory)][string]$Version)
$ErrorActionPreference = 'Stop'
if ($env:GITHUB_ACTIONS -ne 'true' -or $env:RUNNER_ENVIRONMENT -ne 'github-hosted') {
    throw 'The installation test requires a fresh GitHub-hosted Windows runner.'
}
$deployment = (Resolve-Path "$PSScriptRoot/../deployment").Path
$stage = Join-Path $deployment 'windows-amd64'
$base = Join-Path $deployment "GrandpaVpn-$Version-windows-x64"
$setup = "$base-setup.exe"
$install = Join-Path $env:LOCALAPPDATA 'Programs/GrandpaVpn'
$data = Join-Path $env:LOCALAPPDATA 'GrandpaVpn/config'
$registry = 'HKCU:\Software\GrandpaVpn'
$scratch = Join-Path $env:RUNNER_TEMP ("GrandpaVpn checks " + [guid]::NewGuid())
foreach ($path in $install, $data, $registry, $scratch, 'HKCU:\Software\Classes\grandpavpn') {
    if (Test-Path -LiteralPath $path) { throw "Expected a clean runner, found $path" }
}

function Invoke-SetupCheck([string]$Program, [string]$Step, [switch]$ExpectBlocked) {
    $log = Join-Path $scratch "$Step.log"
    $process = Start-Process -FilePath $Program -WindowStyle Hidden -Wait -PassThru -ArgumentList @(
        '/VERYSILENT', '/SUPPRESSMSGBOXES', '/NORESTART', "/LOG=`"$log`""
    )
    if (($process.ExitCode -eq 0) -eq $ExpectBlocked.IsPresent) {
        if (Test-Path -LiteralPath $log) { Get-Content -LiteralPath $log -Tail 30 }
        throw "$Step returned unexpected code $($process.ExitCode)"
    }
}

function Assert-Payload([string]$Folder) {
    foreach ($file in Get-ChildItem -LiteralPath $stage -File -Recurse -Force) {
        $relative = [IO.Path]::GetRelativePath($stage, $file.FullName)
        $target = Join-Path $Folder $relative
        if ((Get-FileHash -LiteralPath $target).Hash -ne (Get-FileHash -LiteralPath $file.FullName).Hash) {
            throw "Payload mismatch in $relative"
        }
    }
}

New-Item -ItemType Directory -Path $scratch | Out-Null
$zip = Join-Path $scratch 'zip'
Expand-Archive -LiteralPath "$base.zip" -DestinationPath $zip
Assert-Payload $zip
if ((Get-ChildItem $zip -File -Recurse -Force).Count -ne (Get-ChildItem $stage -File -Recurse -Force).Count) {
    throw 'ZIP contains unexpected files'
}

Invoke-SetupCheck $setup 'install'
Assert-Payload $install
if ((Get-ItemPropertyValue $registry InstallPath) -ne $install) { throw 'Incorrect installation path' }
$uninstaller = Join-Path $install 'unins000.exe'
$desktop = Join-Path ([Environment]::GetFolderPath('DesktopDirectory')) 'GrandpaVpn.lnk'
$shortcut = (New-Object -ComObject WScript.Shell).CreateShortcut($desktop)
if ($shortcut.TargetPath -ne (Join-Path $install 'GrandpaVpn.exe') -or $shortcut.Arguments) {
    throw 'The desktop shortcut must start the simple interface'
}
& "$PSScriptRoot/check_windows.ps1" -Package $install

# These are disposable markers. The application is never asked to open a fake database.
New-Item -ItemType Directory -Path $data -Force | Out-Null
$ids = Join-Path $data 'grandpa.ini'
$db = Join-Path $data 'throne.db'
Set-Content -LiteralPath $ids -Value 'subscription=17' -Encoding ascii
Set-Content -LiteralPath $db -Value ([guid]::NewGuid()) -Encoding ascii
$expected = (Get-FileHash -LiteralPath $ids, $db).Hash
function Assert-SettingsPreserved {
    if (Compare-Object $expected (Get-FileHash -LiteralPath $ids, $db).Hash) { throw 'User data changed' }
}

# Verify the installer refuses to replace files during an active session.
$marker = [Threading.Mutex]::new($false, 'Local\GrandpaVpn-BA12C185-3DA1-47C4-B67A-C510B8C67D0D')
try {
    Invoke-SetupCheck $setup 'busy' -ExpectBlocked
} finally {
    $marker.Dispose()
}
Assert-SettingsPreserved
Set-Content -LiteralPath (Join-Path $install 'QUICKSTART.txt') -Value 'old version'
Invoke-SetupCheck $setup 'update'
Assert-Payload $install
Assert-SettingsPreserved
# The association belongs to another portable copy. Uninstall must leave it intact.
$otherKey = 'HKCU:\Software\Classes\grandpavpn\shell\open\command'
$otherCommand = '"' + (Join-Path $scratch 'Portable/GrandpaVpn.exe') + '" --advanced "%1"'
New-Item -Path $otherKey -Force | Out-Null
Set-Item -LiteralPath $otherKey -Value $otherCommand

# Independent data directories exercise the broadcast without opening the test database or starting a VPN.
$clients = foreach ($mode in 'simple', 'headless') {
    $folder = Join-Path $scratch $mode
    $options = if ($mode -eq 'simple') { '-appdata' } else { '--headless --no-resume --api-listen off --data-dir' }
    $client = Start-Process -FilePath (Join-Path $install 'GrandpaVpn.exe') -WindowStyle Hidden -PassThru `
        -ArgumentList "$options `"$folder`""
    $running = Join-Path $folder 'config/logs/running.marker'
    $timer = [Diagnostics.Stopwatch]::StartNew()
    while (!(Test-Path -LiteralPath $running)) {
        if ($client.HasExited -or $timer.Elapsed.TotalSeconds -gt 30) { throw "$mode client failed to start" }
        Start-Sleep -Milliseconds 100
    }
    [pscustomobject]@{ Mode = $mode; Process = $client; Marker = $running }
}
foreach ($entry in $clients) {
    if ($entry.Process.HasExited) { throw "$($entry.Mode) client exited before uninstall" }
}
Invoke-SetupCheck $uninstaller 'uninstall'
foreach ($entry in $clients) {
    if (!$entry.Process.WaitForExit(5000) -or $entry.Process.ExitCode -ne 0 -or (Test-Path -LiteralPath $entry.Marker)) {
        throw "$($entry.Mode) client did not shut down cleanly"
    }
}
Assert-SettingsPreserved
if ((Get-Item -LiteralPath $otherKey).GetValue('') -ne $otherCommand) {
    throw 'Another copy lost its link association'
}
foreach ($path in $desktop, $uninstaller, (Join-Path $install 'GrandpaVpn.exe'), (Join-Path $install 'GrandpaVpnCore.exe')) {
    if (Test-Path -LiteralPath $path) { throw "Uninstall left $path" }
}
if ((Get-ItemProperty -LiteralPath $registry -ErrorAction SilentlyContinue).InstallPath) { throw 'Stale installation path' }
if (Get-ScheduledTask | Where-Object TaskName -Match '^GrandpaVpn (AutoRun|Core) ') { throw 'Unexpected scheduled task' }
Write-Output 'ZIP, clean install, busy check, update, user data and removal with two running clients passed'
