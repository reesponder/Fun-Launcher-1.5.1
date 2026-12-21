param([string]$Compiler = 'x86_64-w64-mingw32-clang++')
$ErrorActionPreference = 'Stop'
$native = Join-Path $PSScriptRoot 'native'
& $Compiler -std=c++20 -O2 -shared -static-libgcc -static-libstdc++ "-I$native\include" `
    (Join-Path $native 'FunStarter.cpp') -o (Join-Path $native 'FunStarter.asi') -luser32
if ($LASTEXITCODE -ne 0) { throw 'Native build failed.' }
[IO.File]::WriteAllText((Join-Path $native 'FunStarter.sha256'),
    (Get-FileHash -LiteralPath (Join-Path $native 'FunStarter.asi') -Algorithm SHA256).Hash)
