param([string]$ClangPath, [string]$OutputPath, [switch]$LiveProbes, [switch]$TestJournal, [switch]$NativeOnly)

$ErrorActionPreference = 'Stop'
$out = if ($OutputPath) { [IO.Path]::GetFullPath($OutputPath) } else { Join-Path $PSScriptRoot 'build' }
$sdk = Join-Path $PSScriptRoot 'vendor\VISE-Offline-Luau-0.1.0-windows-x64\include'
if (!(Test-Path -LiteralPath $sdk -PathType Container)) {
    $sdk = Join-Path $PSScriptRoot 'vendor\vise\include'
}
$localClang = Join-Path $PSScriptRoot '..\tools\llvm-mingw-20261202-ucrt-x86_64\bin\clang++.exe'
if ($ClangPath) {
    $clang = (Resolve-Path -LiteralPath $ClangPath).ProviderPath
} elseif (Test-Path -LiteralPath $localClang -PathType Leaf) {
    $clang = $localClang
} else {
    $compiler = Get-Command 'clang++.exe' -CommandType Application -ErrorAction SilentlyContinue
    if (!$compiler) { throw 'Provide the LLVM-MinGW clang++.exe path with -ClangPath.' }
    $clang = $compiler.Source
}
$csc = Join-Path $env:SystemRoot 'Microsoft.NET\Framework64\v4.0.30319\csc.exe'
New-Item -ItemType Directory -Path $out -Force | Out-Null
$defines = @()
if ($LiveProbes) { $defines += '-DDOORBREACH_LIVE_PROBES' }

& $clang --target=x86_64-w64-windows-gnu -std=c++20 -fms-extensions -O2 -Wall -Wextra -Werror -s -static -shared "-I$sdk" @defines `
    (Join-Path $PSScriptRoot 'DoorBreach.cpp') (Join-Path $PSScriptRoot 'expansion/Runtime.cpp') `
    (Join-Path $PSScriptRoot 'expansion/WorldMap.cpp') (Join-Path $PSScriptRoot 'expansion/Vehicle.cpp') `
    (Join-Path $PSScriptRoot 'expansion/Ammo.cpp') (Join-Path $PSScriptRoot 'expansion/Report.cpp') `
    (Join-Path $PSScriptRoot 'expansion/EntitySpawn.cpp') (Join-Path $PSScriptRoot 'expansion/Exchange.cpp') `
    (Join-Path $PSScriptRoot 'expansion/MarketGame.cpp') (Join-Path $PSScriptRoot 'expansion/Scanner.cpp') `
    -luser32 -o (Join-Path $out 'DoorBreach.asi')
if ($LASTEXITCODE) { throw 'Failed to build the VISE plugin.' }

$funSdk = Join-Path $PSScriptRoot 'vendor\VISE09\VISE-Offline-Luau-0.1.0-windows-x64\include'
# The VISE wardrobe routine is part of the upstream trainer library. Only the
# referenced appearance functions are linked into Fun.
$wardrobeObject=Join-Path $out 'vise-wardrobe.o'
& $clang --target=x86_64-w64-windows-gnu -std=c++20 -fms-extensions -O2 -ffunction-sections -fdata-sections "-I$funSdk" (Join-Path $PSScriptRoot 'vendor/VISE09/vise-menu/scarlett_runtime.cpp') -c -o $wardrobeObject
if ($LASTEXITCODE) { throw 'Failed to build VISE wardrobe support.' }
& $clang --target=x86_64-w64-windows-gnu -std=c++20 -fms-extensions -O2 -Wall -Wextra -Werror -s -static -shared -ffunction-sections -fdata-sections '-Wl,--gc-sections' "-I$funSdk" (Join-Path $PSScriptRoot 'fun/Fun.cpp') (Join-Path $PSScriptRoot 'fun/BagAppearance.cpp') $wardrobeObject -luser32 -lgdi32 -lwinmm -o (Join-Path $out 'Fun.asi')
if ($LASTEXITCODE) { throw 'Failed to build Fun.asi with the VISE 0.9 SDK.' }

if ($NativeOnly) { return }

$migrations = @(Get-ChildItem -LiteralPath (Join-Path $PSScriptRoot 'expansion') -Filter '*.sql' -File | Where-Object BaseName -Match '^\d{3}$' | Sort-Object Name | ForEach-Object {
    '/resource:' + $_.FullName + ',DoorBreachExpansion.' + $_.Name
})
& $csc /nologo /target:winexe /platform:x64 /optimize+ /reference:System.Core.dll `
    ('/reference:' + (Join-Path (Split-Path $csc) 'WPF/PresentationCore.dll')) `
    ('/reference:' + (Join-Path (Split-Path $csc) 'WPF/WindowsBase.dll')) `
    /reference:System.Windows.Forms.dll /reference:System.Drawing.dll `
    ('/out:' + (Join-Path $out 'DoorBreach.exe')) (Join-Path $PSScriptRoot 'DoorBreach.cs') `
    (Join-Path $PSScriptRoot 'fun/FunBridge.cs') (Join-Path $PSScriptRoot 'fun/CrewMusic.cs') `
    (Join-Path $PSScriptRoot 'expansion/ExpansionStatus.cs') `
    (Join-Path $PSScriptRoot 'expansion/ExchangeWorker.cs') `
    (Join-Path $PSScriptRoot 'expansion/VehicleState.cs') `
    (Join-Path $PSScriptRoot 'expansion/Sqlite.cs') (Join-Path $PSScriptRoot 'expansion/ExpansionStore.cs') @migrations
if ($LASTEXITCODE) { throw 'Failed to build the controller.' }

if ($TestJournal) {
    $testName = 'journal-test-' + [Guid]::NewGuid().ToString('N')
    $testExe = Join-Path $out ($testName + '.exe')
    $testDb = Join-Path $out ($testName + '.sqlite3')
    try {
        & $csc /nologo /target:exe /platform:x64 /optimize+ ('/out:' + $testExe) `
            (Join-Path $PSScriptRoot 'expansion/JournalSmoke.cs') (Join-Path $PSScriptRoot 'expansion/Sqlite.cs') `
            (Join-Path $PSScriptRoot 'expansion/ExpansionStore.cs') `
            (Join-Path $PSScriptRoot 'expansion/VehicleState.cs') @migrations
        if ($LASTEXITCODE) { throw 'Failed to build the journal test.' }
        & $testExe $testDb
        if ($LASTEXITCODE) { throw 'The journal test failed.' }
    } finally {
        foreach ($testPath in @($testExe, $testDb, ($testDb + '-wal'), ($testDb + '-shm'), ($testDb + '-journal'))) {
            for ($attempt=0; $attempt -lt 4 -and (Test-Path -LiteralPath $testPath -PathType Leaf); ++$attempt) {
                try { Remove-Item -LiteralPath $testPath }
                catch { if ($attempt -eq 3) { throw }; Start-Sleep -Milliseconds 250 }
            }
        }
    }
}
