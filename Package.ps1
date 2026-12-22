param([Parameter(Mandatory=$true)][string]$DestinationDirectory)
$ErrorActionPreference = 'Stop'
Add-Type -AssemblyName System.IO.Compression.FileSystem
$root = $PSScriptRoot
$version = [regex]::Match([IO.File]::ReadAllText((Join-Path $root 'mod/fun/Version.hpp')), 'FunVersion\[\]\s*=\s*"(\d+\.\d+\.\d+)"').Groups[1].Value
if (!$version) { throw 'Missing release version.' }
$launcher = "Fun $version.exe"
if ((Get-Item -LiteralPath (Join-Path $root $launcher)).VersionInfo.ProductVersion -ne $version) { throw 'Build the portable launcher first.' }
$manifest = Get-Content -LiteralPath (Join-Path $root 'payload-manifest.json') -Raw | ConvertFrom-Json
$files = @($launcher,'DriveReport.exe','README.md','Launcher-preview.png','payload-manifest.json',
    'Connect-Vodka.ps1','Setup-Runtime.cmd','Setup-Runtime.ps1','Install-Native.ps1','Install-Graphics.ps1',
    'Start-Game.cmd','Start-Runtime.ps1','Audio/Volume.txt','Audio/Crew.mp3','fonts/OFL.txt','mod/fun/README.md',
    'mod/vendor/VISE-LICENSE.txt','mod/vendor/VISE09/vise-menu/LICENSE')
foreach ($key in $manifest.PSObject.Properties) {
    $name = if ($key.Name -eq 'DoorBreach.exe') { $key.Name } else { 'payload/' + $key.Name }
    if ((Get-FileHash -LiteralPath (Join-Path $root $name)).Hash -ne $key.Value) { throw "Payload mismatch: $name" }
    $files += $name
}
$dir = [IO.Directory]::CreateDirectory($DestinationDirectory).FullName
$destination = Join-Path $dir "Fun-$version-Windows-x64.zip"
$pending = Join-Path $dir ([Guid]::NewGuid().ToString('N') + '.zip')
try {
    $zip = [IO.Compression.ZipFile]::Open($pending,[IO.Compression.ZipArchiveMode]::Create)
    try {
        foreach ($name in $files) {
            [void][IO.Compression.ZipFileExtensions]::CreateEntryFromFile($zip,(Join-Path $root $name),$name,[IO.Compression.CompressionLevel]::Optimal)
        }
    } finally { $zip.Dispose() }
    if ([IO.File]::Exists($destination)) { [IO.File]::Replace($pending,$destination,[Management.Automation.Language.NullString]::Value) }
    else { [IO.File]::Move($pending,$destination) }
    Get-FileHash -LiteralPath $destination
} finally { if ([IO.File]::Exists($pending)) { [IO.File]::Delete($pending) } }
