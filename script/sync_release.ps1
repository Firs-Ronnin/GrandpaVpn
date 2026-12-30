# Attach verified files without editing a release or replacing its existing assets.
[CmdletBinding()]
param(
    [Parameter(Mandatory)][string]$Tag,
    [Parameter(Mandatory)][string]$Version,
    [Parameter(Mandatory)][string]$Commit,
    [Parameter(Mandatory)][string]$Directory,
    [string]$Repository = $env:GITHUB_REPOSITORY
)
$ErrorActionPreference = 'Stop'
if ($Version -notmatch '^[0-9]+\.[0-9]+\.[0-9]+$' -or ($Tag -replace '^v', '') -cne $Version) {
    throw 'Tag and build version differ'
}
if ($Repository -notmatch '^[\w.-]+/[\w.-]+$' -or $Commit -notmatch '^[0-9a-f]{40}$') {
    throw 'Invalid repository or build commit'
}
if (!$env:GH_TOKEN) { throw 'A GitHub token is required' }
$headers = @{ Authorization = "Bearer $env:GH_TOKEN"; Accept = 'application/vnd.github+json' }
$api = "https://api.github.com/repos/$Repository"

function Get-ReleaseItems([string]$Path) {
    for ($page = 1; ; $page++) {
        $items = Invoke-RestMethod -Headers $headers -Uri "$api/${Path}?per_page=100&page=$page"
        foreach ($item in $items) { $item }
        if ($items.Count -lt 100) { break }
    }
}

$base = "GrandpaVpn-$Version-windows-x64"
$files = @("$base-setup.exe", "$base.zip", "GrandpaVpn-$Version-source.zip")
$sums = "$base-SHA256SUMS.txt"
$lines = @(Get-Content -LiteralPath (Join-Path $Directory $sums))
if ($lines.Count -ne $files.Count) { throw 'Unexpected checksum manifest' }
$hashes = @{}
foreach ($file in $files + $sums) {
    $item = Get-Item -LiteralPath (Join-Path $Directory $file)
    if (!$item.Length -or $item.LinkType) { throw "Invalid release file $file" }
    $hash = (Get-FileHash -LiteralPath $item.FullName -Algorithm SHA256).Hash
    if ($file -ne $sums -and $lines -notcontains "$hash  $file" -and $lines -notcontains "$hash *$file") {
        throw "SHA-256 mismatch for $file"
    }
    $hashes[$file] = "sha256:$hash"
}

# The list endpoint includes unpublished drafts for a token with contents:write.
$matchesForTag = @(Get-ReleaseItems 'releases' | Where-Object { $_.tag_name -ceq $Tag })
if ($matchesForTag.Count -gt 1) { throw "Multiple releases for $Tag" }
$remote = Invoke-RestMethod -Headers $headers -Uri "$api/commits/tags/$Tag"
if ($remote.sha -ne $Commit) { throw 'Tag was moved during the build' }
if ($matchesForTag.Count) {
    $release = $matchesForTag[0]
} else {
    $body = @{ tag_name = $Tag; name = "GrandpaVpn $Version"; draft = $true; generate_release_notes = $true }
    $release = Invoke-RestMethod -Method Post -Uri "$api/releases" -Headers $headers -ContentType 'application/json' -Body ($body | ConvertTo-Json)
}

$id = [long]$release.id
if ($id -le 0 -or $release.tag_name -cne $Tag) { throw 'Unexpected release returned by GitHub' }
$existing = @{}
foreach ($asset in Get-ReleaseItems "releases/$id/assets") { $existing[$asset.name] = $asset }
$missing = @($files + $sums | Where-Object { !$existing.ContainsKey($_) })
if ($missing.Count) {
    if ($release.immutable) { throw "The release for $Tag is immutable" }
    # A rebuild can differ byte-for-byte. Never attach a checksum list for different binaries.
    foreach ($file in $files + $sums) {
        if (!$existing.ContainsKey($file)) { continue }
        $asset = $existing[$file]
        if ($asset.state -ne 'uploaded' -or $asset.digest -ne $hashes[$file]) {
            throw "Existing $file does not match this build. No files replaced. Use the original build artifacts."
        }
    }
    foreach ($file in $missing) {
        $uri = "https://uploads.github.com/repos/$Repository/releases/$id/assets?name=$file"
        $uploaded = Invoke-RestMethod -Method Post -Uri $uri -Headers $headers -ContentType 'application/octet-stream' -InFile (Join-Path $Directory $file)
        if ($uploaded.state -ne 'uploaded' -or $uploaded.name -cne $file -or $uploaded.digest -ne $hashes[$file]) {
            throw "GitHub did not confirm the upload of $file"
        }
        Write-Host "Attached $file"
    }
}
$status = if ($release.draft) { 'draft' } else { 'published release' }
$summary = "[$Tag]($($release.html_url)) ($status) — $($missing.Count) files added, $($files.Count + 1 - $missing.Count) already present."
Write-Host $summary
if ($env:GITHUB_STEP_SUMMARY) { $summary >> $env:GITHUB_STEP_SUMMARY }
