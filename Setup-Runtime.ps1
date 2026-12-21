param(
    [string]$GameExe,
    [string]$InstallRoot = (Join-Path $env:LOCALAPPDATA 'Fun\VODKA-0.7.5'),
    [string]$ArchivePath
)
$ErrorActionPreference = 'Stop'
$sha256 = '7470B853D01D175240AA90221274B3F174489D6C28A905CFE10DA053B3536607'
$url = 'https://github.com/skuza-oss/vodka/releases/download/v0.7.5/vodka-win64.zip'
if (!$GameExe) {
    Add-Type -AssemblyName System.Windows.Forms
    $dialog = [Windows.Forms.OpenFileDialog]::new()
    try {
        $dialog.Title = 'Select your existing game executable'
        $dialog.Filter = 'Game executable (game_scarlett_master.exe)|game_scarlett_master.exe'
        if ($dialog.ShowDialog() -ne [Windows.Forms.DialogResult]::OK) { exit 1 }
        $GameExe = $dialog.FileName
    } finally { $dialog.Dispose() }
}
$GameExe = (Resolve-Path -LiteralPath $GameExe).ProviderPath
if ([IO.Path]::GetFileName($GameExe) -ine 'game_scarlett_master.exe') { throw 'Select game_scarlett_master.exe.' }
$InstallRoot = [IO.Path]::GetFullPath($InstallRoot)
if (Test-Path -LiteralPath $InstallRoot) {
    throw "Installation directory already exists: $InstallRoot. It was left unchanged. Choose another -InstallRoot or use the existing installation."
}
$parent = Split-Path -Parent $InstallRoot
New-Item -ItemType Directory -Path $parent -Force | Out-Null
$stage = Join-Path $parent ('.fun-setup-' + [guid]::NewGuid().ToString('N'))
New-Item -ItemType Directory -Path $stage | Out-Null
try {
    $zip = Join-Path $stage 'runtime.zip'
    if ($ArchivePath) { Copy-Item -LiteralPath $ArchivePath -Destination $zip }
    else { Invoke-WebRequest -UseBasicParsing -Uri $url -OutFile $zip }
    if ((Get-FileHash -LiteralPath $zip -Algorithm SHA256).Hash -ne $sha256) { throw 'VODKA archive checksum mismatch.' }
    $app = Join-Path $stage 'app'
    Expand-Archive -LiteralPath $zip -DestinationPath $app
    if (!(Test-Path -LiteralPath (Join-Path $app 'vodka.exe') -PathType Leaf)) { throw 'Runtime archive has an unexpected layout.' }
    Remove-Item -LiteralPath $zip
    Copy-Item -LiteralPath (Join-Path $PSScriptRoot 'Start-Runtime.ps1') -Destination $stage
    [IO.File]::WriteAllText((Join-Path $stage 'game-path.txt'), $GameExe)
    [IO.File]::WriteAllText((Join-Path $stage 'Start VODKA.cmd'), "@echo off`r`npowershell.exe -NoProfile -ExecutionPolicy Bypass -File `"%~dp0Start-Runtime.ps1`"`r`nexit /b %errorlevel%`r`n", [Text.Encoding]::ASCII)
    Move-Item -LiteralPath $stage -Destination $InstallRoot
    $config = Join-Path $env:LOCALAPPDATA 'Fun'
    New-Item -ItemType Directory -Path $config -Force | Out-Null
    [IO.File]::WriteAllText((Join-Path $config 'runtime-root.txt'), $InstallRoot)
    Write-Host "VODKA installed and configured: $InstallRoot"
    Write-Host 'Open Fun 1.5.1.exe as administrator to launch. Optional GPU runtimes may require setup in VODKA.'
} finally {
    if (Test-Path -LiteralPath $stage) { Remove-Item -LiteralPath $stage -Recurse -Force }
}
