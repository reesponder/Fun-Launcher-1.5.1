$ErrorActionPreference = 'Stop'
$root = $PSScriptRoot
$app = Join-Path $root 'app'
$game = [IO.File]::ReadAllText((Join-Path $root 'game-path.txt')).Trim()
if (!(Test-Path -LiteralPath $game -PathType Leaf)) { throw 'The configured game executable was not found. Run Setup-Runtime again.' }
$logs = Join-Path $app 'logs'
New-Item -ItemType Directory -Path $logs -Force | Out-Null
foreach ($pair in @{
    LARP_DATA_DIR = (Join-Path $app 'data')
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
    & (Join-Path $app 'vodka.exe') run $game --execute --console series-s -- -skipToIIS 1> (Join-Path $logs 'play.log') 2> (Join-Path $logs 'play.err.log')
    exit $LASTEXITCODE
} finally { Pop-Location }
