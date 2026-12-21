param(
    [string]$GameExe,
    [string]$InstallRoot = (Join-Path $env:LOCALAPPDATA 'Fun\VODKA-0.7.5'),
    [string]$ArchivePath,
    [string]$ViseArchivePath,
    [switch]$NoSave,
    [switch]$SkipGraphics
)
$ErrorActionPreference = 'Stop'
$ProgressPreference = 'SilentlyContinue'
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
    $zip = if ($ArchivePath) { (Resolve-Path -LiteralPath $ArchivePath).ProviderPath } else { Join-Path $stage 'runtime.zip' }
    if (!$ArchivePath) {
        [Net.ServicePointManager]::SecurityProtocol = [Net.SecurityProtocolType]::Tls12
        Invoke-WebRequest -UseBasicParsing -Uri $url -OutFile $zip
    }
    if ((Get-FileHash -LiteralPath $zip -Algorithm SHA256).Hash -ne $sha256) { throw 'VODKA archive checksum mismatch.' }
    $app = Join-Path $stage 'app'
    Expand-Archive -LiteralPath $zip -DestinationPath $app
    if (!(Test-Path -LiteralPath (Join-Path $app 'vodka.exe') -PathType Leaf)) { throw 'Runtime archive has an unexpected layout.' }
    & (Join-Path $PSScriptRoot 'Install-Native.ps1') -AppRoot $app -ViseArchivePath $ViseArchivePath
    if (!$SkipGraphics) { & (Join-Path $PSScriptRoot 'Install-Graphics.ps1') -AppRoot $app -Fresh }
    if (!$ArchivePath) { Remove-Item -LiteralPath $zip }
    Copy-Item -LiteralPath (Join-Path $PSScriptRoot 'Start-Runtime.ps1') -Destination $stage
    [IO.File]::WriteAllText((Join-Path $stage 'game-path.txt'), $GameExe)
    [IO.File]::WriteAllText((Join-Path $stage 'Start VODKA.cmd'), "@echo off`r`npowershell.exe -NoProfile -ExecutionPolicy Bypass -File `"%~dp0Start-Runtime.ps1`"`r`nexit /b %errorlevel%`r`n", [Text.Encoding]::ASCII)
    Move-Item -LiteralPath $stage -Destination $InstallRoot
    if (!$NoSave) {
        $config = Join-Path $env:LOCALAPPDATA 'Fun'
        New-Item -ItemType Directory -Path $config -Force | Out-Null
        [IO.File]::WriteAllText((Join-Path $config 'runtime-root.txt'), $InstallRoot)
    }
    Write-Host "VODKA installed and configured: $InstallRoot"
    Write-Host 'Open Fun 1.5.1.exe as administrator to launch.'
    if ($SkipGraphics) { Write-Host 'Graphics setup was skipped and is required before launch.' }
} finally {
    if ((Split-Path -Parent ([IO.Path]::GetFullPath($stage))) -eq [IO.Path]::GetFullPath($parent) -and
        (Split-Path -Leaf $stage) -match '^\.fun-setup-[0-9a-f]{32}$' -and (Test-Path -LiteralPath $stage)) {
        Remove-Item -LiteralPath $stage -Recurse -Force
    }
}
