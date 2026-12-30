param([string] $Qt = "$PSScriptRoot/../Qt")
$ErrorActionPreference = 'Stop'
$root = (Resolve-Path "$PSScriptRoot/..").Path
$qtBin = (Resolve-Path "$Qt/bin").Path
Push-Location $root
try {
    New-Item -ItemType Directory -Force build | Out-Null
    & "$qtBin/lupdate.exe" include/ui/simple src/ui/simple -I . -locations none -no-obsolete -ts build/simple.ts
    if ($LASTEXITCODE) { throw 'lupdate failed' }
    [xml]$source = Get-Content build/simple.ts -Encoding utf8 -Raw
    [xml]$ru = Get-Content res/translations/ru_RU.ts -Encoding utf8 -Raw
    $count = 0
    foreach ($context in $source.TS.context) {
        $catalog = $ru.TS.context | Where-Object name -CEQ $context.name
        foreach ($message in $context.message) {
            $translated = @($catalog.message | Where-Object source -CEQ $message.source)
            if ($translated.Count -ne 1 -or $translated[0].translation -isnot [string] -or
                [string]::IsNullOrWhiteSpace($translated[0].translation) -or
                $translated[0].translation -ceq $message.source) {
                throw "Missing or unfinished Russian translation in $($context.name) for $($message.source)"
            }
            $count++
        }
    }
    foreach ($name in 'Grandpa::Panel', 'Grandpa::Window', 'Grandpa::Controller') {
        if ($source.TS.context.name -cnotcontains $name) { throw "Missing translation context $name" }
    }
    Write-Output "Russian translations checked: $count"
} finally {
    Pop-Location
}
