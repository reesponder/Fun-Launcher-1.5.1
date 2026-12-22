param([string]$Compiler = 'clang++.exe', [string]$OutputPath = $PSScriptRoot)
$ErrorActionPreference = 'Stop'
$clang = (Get-Command $Compiler -CommandType Application -ErrorAction Stop | Select-Object -First 1).Source
$out = [IO.Directory]::CreateDirectory([IO.Path]::GetFullPath($OutputPath)).FullName
$mod = Join-Path $PSScriptRoot 'mod'
$sdk = Join-Path $mod 'vendor\VISE09\VISE-Offline-Luau-0.1.0-windows-x64\include'
$stage = Join-Path $out ('.fun-build-' + [Guid]::NewGuid().ToString('N'))
try {
    & (Join-Path $mod 'Build.ps1') -ClangPath $clang -OutputPath $stage
    foreach ($name in 'FunArrival','RouteTrial') {
        & $clang --target=x86_64-w64-windows-gnu -std=c++20 -O2 -Wall -Wextra -static -shared "-I$sdk" (Join-Path $mod "$name.cpp") -o (Join-Path $stage "$name.asi")
        if ($LASTEXITCODE) { throw "Failed to build $name." }
    }
    [IO.Directory]::CreateDirectory((Join-Path $out 'payload\plugins')) | Out-Null
    foreach ($name in 'DoorBreach','Fun','FunArrival','RouteTrial') {
        Copy-Item -LiteralPath (Join-Path $stage "$name.asi") -Destination (Join-Path $out "payload\plugins\$name.asi") -Force
    }
    Copy-Item -LiteralPath (Join-Path $stage 'DoorBreach.exe') -Destination $out -Force
    if ($out -ne $PSScriptRoot) {
        [IO.Directory]::CreateDirectory((Join-Path $out 'payload\scripts')) | Out-Null
        foreach ($name in 'vise.ini','scripts/FunGarage.luau','plugins/FunStartingLocations.tsv') {
            Copy-Item -LiteralPath (Join-Path $PSScriptRoot "payload/$name") -Destination (Join-Path $out "payload/$name") -Force
        }
    }
    $files = [ordered]@{}
    foreach ($name in 'plugins/Fun.asi','plugins/DoorBreach.asi','plugins/FunArrival.asi','plugins/RouteTrial.asi','plugins/FunStartingLocations.tsv','scripts/FunGarage.luau','vise.ini') {
        $files[$name] = (Get-FileHash -LiteralPath (Join-Path $out "payload/$name")).Hash
    }
    $files['DoorBreach.exe'] = (Get-FileHash -LiteralPath (Join-Path $out 'DoorBreach.exe')).Hash
    [IO.File]::WriteAllText((Join-Path $out 'payload-manifest.json'), ($files | ConvertTo-Json))
} finally {
    if ([IO.Directory]::Exists($stage) -and (Split-Path -Parent ([IO.Path]::GetFullPath($stage))) -eq $out -and (Split-Path -Leaf $stage) -match '^\.fun-build-[0-9a-f]{32}$') { Remove-Item -LiteralPath $stage -Recurse -Force }
}
