param([switch]$Benchmark)
$ErrorActionPreference = 'Stop'
$root = $PSScriptRoot
$app = Join-Path $root 'app'
$attached = Join-Path $root 'app-root.txt'
if ([IO.File]::Exists($attached)) {
    $app = [IO.File]::ReadAllText($attached).Trim()
    $original = Join-Path $root 'original-starter.txt'
    if (!$Benchmark -and [IO.File]::Exists($original)) {
        $start = [IO.File]::ReadAllText($original).Trim()
        if (![IO.File]::Exists($start)) { throw "The selected VODKA starter moved: $start" }
        Push-Location -LiteralPath ([IO.Path]::GetDirectoryName($start))
        try { & $start; exit $LASTEXITCODE } finally { Pop-Location }
    }
}
$game = [IO.File]::ReadAllText((Join-Path $root 'game-path.txt')).Trim()
if (!(Test-Path -LiteralPath $game -PathType Leaf)) { throw 'The configured game executable was not found. Run Setup-Runtime again.' }
$logs = Join-Path $app 'logs'
$data = Join-Path $app 'data'
if ([IO.File]::Exists($attached) -and $env:LARP_DATA_DIR) { $data = $env:LARP_DATA_DIR }
if ($Benchmark) {
    if (!$env:GTAVI_TRIAL_DIR -or !$env:GTAVI_TRIAL_DATA -or !(Test-Path -LiteralPath (Join-Path $env:GTAVI_TRIAL_DATA '7952987A\settings.ini') -PathType Leaf)) { throw 'Benchmark save is unavailable.' }
    $logs = $env:GTAVI_TRIAL_DIR
    $data = $env:GTAVI_TRIAL_DATA
} else {
    $env:GTAVI_TRIAL_DIR = $null
    $env:GTAVI_TRIAL_DATA = $null
}
$env:LARP_DATA_DIR = $data
$env:LARP_DISPLAY_MODE = $null
$env:LARP_LIGHTING_SPLIT = '0'
$env:LARP_P11_SPLIT = '0'
New-Item -ItemType Directory -Path $logs -Force | Out-Null
foreach ($pair in @{
    LARP_CACHE_DIR = (Join-Path $app 'cache')
    LARP_RESOLUTION = '1920x1080'
    LARP_FRAME_RATE = '60'
    LARP_UPSCALER = 'dlss'
    LARP_UPSCALER_SCALE = '1.0'
    LARP_DLSS_PATH = (Join-Path $app 'dlss')
    LARP_FSR_PATH = (Join-Path $app 'fsr')
}.GetEnumerator()) {
    if (![Environment]::GetEnvironmentVariable($pair.Key)) {
        [Environment]::SetEnvironmentVariable($pair.Key, $pair.Value)
    }
}
Push-Location -LiteralPath $app
try {
    $argsForGame = 'run "' + $game + '" --execute --console series-s -- -skipToIIS'
    $process = Start-Process -FilePath (Join-Path $app 'vodka.exe') -ArgumentList $argsForGame -WorkingDirectory $app -NoNewWindow -Wait -PassThru -RedirectStandardOutput (Join-Path $logs 'play.log') -RedirectStandardError (Join-Path $logs 'play.err.log')
    exit $process.ExitCode
} finally { Pop-Location }
