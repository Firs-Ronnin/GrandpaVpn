# No credentials or network. Exercise the same upload code as the release job.
$ErrorActionPreference = 'Stop'
$directory = Join-Path $PSScriptRoot '../build/release-fixtures'
$null = New-Item -ItemType Directory -Force $directory
$params = @{
    Directory = $directory
    Version = '0.3.0'
    Tag = 'v0.3.0'
    Commit = 'a' * 40
    Repository = 'example/fixture'
}
$base = 'GrandpaVpn-0.3.0-windows-x64'
$names = @("$base-setup.exe", "$base.zip", 'GrandpaVpn-0.3.0-source.zip')
$manifest = "$base-SHA256SUMS.txt"
$names | ForEach-Object {
    $path = Join-Path $directory $_
    Set-Content -LiteralPath $path -Value "fixture $_"
    $separator = if ($_ -like '*.exe') { ' *' } else { '  ' }
    (Get-FileHash -LiteralPath $path).Hash.ToLowerInvariant() + $separator + $_
} | Set-Content -LiteralPath (Join-Path $directory $manifest)

$fixture = @{ commit = $params.Commit; release = $null; assets = @{}; drafts = 0; uploads = 0 }
function Invoke-FixtureRequest($Method, $Uri, $Headers, $ContentType, $Body, $InFile) {
    $api = 'https://api.github.com/repos/example/fixture'
    if (!$Method -and $Uri -eq "$api/commits/tags/v0.3.0") { return @{sha = $fixture.commit} }
    if (!$Method -and $Uri -eq "$api/releases?per_page=100&page=1") {
        if ($fixture.release) { return ,@($fixture.release) }
        return ,@()
    }
    if (!$Method -and $Uri -eq "$api/releases/42/assets?per_page=100&page=1") {
        return ,@($fixture.assets.Values)
    }
    if ($Method -eq 'Post' -and $Uri -eq "$api/releases" -and !$fixture.release) {
        $draft = $Body | ConvertFrom-Json -AsHashtable
        if (!$draft.draft -or !$draft.generate_release_notes -or $draft.tag_name -cne $params.Tag) { throw 'Incorrect draft' }
        $draft.id = 42
        $fixture.release = $draft
        $fixture.drafts++
        return $draft
    }
    if ($Method -eq 'Post' -and $InFile) {
        $name = Split-Path $InFile -Leaf
        if ($Uri -cne "https://uploads.github.com/repos/example/fixture/releases/42/assets?name=$name" -or
            $fixture.assets.ContainsKey($name)) { throw "Invalid upload or overwrite of $name" }
        $hash = (Get-FileHash -LiteralPath $InFile).Hash.ToLowerInvariant()
        $fixture.assets[$name] = @{name = $name; digest = "sha256:$hash"; state = 'uploaded'}
        $fixture.uploads++
        return $fixture.assets[$name]
    }
    throw "Unexpected API request $Method $Uri"
}

function Test-ReleaseSync([string]$ExpectedFailure) {
    Set-Alias -Name Invoke-RestMethod -Value Invoke-FixtureRequest -Scope Local
    try { & "$PSScriptRoot/../script/sync_release.ps1" @params } catch {
        if ($ExpectedFailure -and $_.Exception.Message.StartsWith($ExpectedFailure)) { return }
        throw
    }
    if ($ExpectedFailure) { throw "Expected $ExpectedFailure" }
}

$originalToken = $env:GH_TOKEN
$originalSummary = $env:GITHUB_STEP_SUMMARY
try {
    $env:GH_TOKEN = 'fixture'
    $env:GITHUB_STEP_SUMMARY = $null
    Test-ReleaseSync
    Test-ReleaseSync
    if ($fixture.drafts -ne 1 -or $fixture.uploads -ne 4) { throw 'Duplicate draft or upload' }
    $fixture.assets.Remove($manifest)
    Test-ReleaseSync
    if ($fixture.uploads -ne 5 -or !$fixture.release.draft) { throw 'Draft repair failed' }
    $fixture.release = @{id = 42; tag_name = $params.Tag; draft = $false; body = 'Keep this description'}
    $fixture.assets.Clear()
    Test-ReleaseSync
    if ($fixture.uploads -ne 9 -or $fixture.drafts -ne 1 -or $fixture.release.draft -or
        $fixture.release.body -ne 'Keep this description') { throw 'Published release repair failed' }
    $fixture.assets.Remove($names[1])
    $fixture.release.immutable = $true
    Test-ReleaseSync 'The release for'
    $fixture.release.immutable = $false
    $fixture.assets[$names[0]].digest = 'sha256:other'
    Test-ReleaseSync 'Existing'
    $fixture.commit = 'b' * 40
    Test-ReleaseSync 'Tag was moved'
    Add-Content -LiteralPath (Join-Path $directory $names[1]) -Value corrupted
    Test-ReleaseSync 'SHA-256 mismatch'
    if ($fixture.uploads -ne 9) { throw 'Unexpected upload' }
    Write-Host 'Release sync tests passed'
} finally {
    $env:GH_TOKEN = $originalToken
    $env:GITHUB_STEP_SUMMARY = $originalSummary
}
