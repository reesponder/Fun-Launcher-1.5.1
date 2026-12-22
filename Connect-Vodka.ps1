param(
    [Parameter(Mandatory=$true)][string]$VodkaExe,
    [string]$GameExe,
    [string]$ConfigDirectory = (Join-Path $env:LOCALAPPDATA 'Fun'),
    [string]$ViseArchivePath
)
$ErrorActionPreference = 'Stop'
$runner = Get-Item -LiteralPath $VodkaExe
if ($runner.Name -ine 'vodka.exe' -or (Get-FileHash -LiteralPath $runner.FullName).Hash -ne
    '515E2AF1BBC04FD883DA3E09D1CADDBEEA08D98D00512F2847443D778A55262D') {
    throw 'This release supports the Windows x64 VODKA 0.7.5 runtime. Select the game executable in Fun for a separate installation.'
}
$app = $runner.Directory.FullName
$parent = [IO.Directory]::GetParent($app)
$locations = @($app)
if ($parent -and $runner.Directory.Name -ieq 'app') { $locations += $parent.FullName }
$starter = $null
foreach ($dir in $locations) {
    $script = Join-Path $dir 'Start VODKA.cmd'
    if (!$starter -and [IO.File]::Exists($script)) { $starter = $script }
    $file = Join-Path $dir 'game-path.txt'
    if (!$GameExe -and [IO.File]::Exists($file)) {
        $candidate = [IO.File]::ReadAllText($file).Trim()
        if ([IO.File]::Exists($candidate)) { $GameExe = $candidate }
    }
}
if (!$GameExe) {
    Add-Type -AssemblyName System.Windows.Forms
    $dialog = [Windows.Forms.OpenFileDialog]::new()
    try {
        $dialog.Title = 'Select your installed GTA game executable'
        $dialog.Filter = 'Game executable|game_scarlett_master.exe'
        if ($dialog.ShowDialog() -ne [Windows.Forms.DialogResult]::OK) { exit 2 }
        $GameExe = $dialog.FileName
    } finally { $dialog.Dispose() }
}
$game = Get-Item -LiteralPath $GameExe
if ($game.PSIsContainer -or $game.Name -ine 'game_scarlett_master.exe') { throw 'Select game_scarlett_master.exe.' }
if ($starter) {
    # A previous starter can point at a different copy from the one selected in setup.
    # Read its declared path as data. Use the generated game-specific wrapper on mismatch.
    $target = $null
    $startFile = Get-Item -LiteralPath $starter
    if ($startFile.Length -le 65536) {
        $literal = [regex]::Match([IO.File]::ReadAllText($starter),'(?im)^\s*(?!rem\s|::)[^\r\n]*?\brun\s+"([A-Za-z]:\\[^"\r\n]*\\game_scarlett_master\.exe)"')
        if ($literal.Success) { $target = $literal.Groups[1].Value }
    }
    $pointer = Join-Path $startFile.DirectoryName 'game-path.txt'
    if (!$target -and [IO.File]::Exists($pointer)) { $target = [IO.File]::ReadAllText($pointer).Trim().Trim('"') }
    if ($target -and [IO.Path]::IsPathRooted($target) -and [IO.Path]::GetFullPath($target) -ine $game.FullName) { $starter = $null }
}
$config = [IO.Directory]::CreateDirectory($ConfigDirectory).FullName
$id = [Guid]::NewGuid().ToString('N')
$connection = Join-Path $config ('runtime-' + $id)
$pending = Join-Path $config ('.runtime-root-' + $id)
$saved = $false
try {
    [void][IO.Directory]::CreateDirectory($connection)
    [IO.File]::WriteAllText((Join-Path $connection 'app-root.txt'), $app)
    [IO.File]::WriteAllText((Join-Path $connection 'game-path.txt'), $game.FullName)
    if ($starter) { [IO.File]::WriteAllText((Join-Path $connection 'original-starter.txt'), $starter) }
    [IO.File]::Copy((Join-Path $PSScriptRoot 'Start-Game.cmd'), (Join-Path $connection 'Start VODKA.cmd'))
    [IO.File]::Copy((Join-Path $PSScriptRoot 'Start-Runtime.ps1'), (Join-Path $connection 'Start-Runtime.ps1'))
    [IO.File]::WriteAllText($pending, $connection)
    & (Join-Path $PSScriptRoot 'Install-Native.ps1') -AppRoot $app -ViseArchivePath $ViseArchivePath -KeepStarter
    $pointer = Join-Path $config 'runtime-root.txt'
    if ([IO.File]::Exists($pointer)) { [IO.File]::Replace($pending,$pointer,[Management.Automation.Language.NullString]::Value) }
    else { [IO.File]::Move($pending,$pointer) }
    $saved = $true
    Write-Host "Fun is connected to $app"
} finally {
    if ([IO.File]::Exists($pending)) { [IO.File]::Delete($pending) }
    if (!$saved -and [IO.Directory]::Exists($connection)) {
        foreach ($name in 'app-root.txt','game-path.txt','original-starter.txt','Start VODKA.cmd','Start-Runtime.ps1') {
            [IO.File]::Delete((Join-Path $connection $name))
        }
        [IO.Directory]::Delete($connection,$false)
    }
}
