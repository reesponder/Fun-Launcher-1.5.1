param([Parameter(Mandatory=$true)][string]$AppRoot, [switch]$Fresh)
$ErrorActionPreference = 'Stop'
$root = (Resolve-Path -LiteralPath $AppRoot).ProviderPath
$script = Join-Path $root 'scripts\get-runtimes.ps1'
if (!(Test-Path -LiteralPath (Join-Path $root 'vodka.exe') -PathType Leaf) -or
    !(Test-Path -LiteralPath $script -PathType Leaf)) { throw 'VODKA runtime or downloader is missing.' }
if ((Get-FileHash -LiteralPath $script -Algorithm SHA256).Hash -ne 'BA11AD8E0DF025809F53A8430F3A46BA0D16D83BB72892432857B888B22389D2') {
    throw 'The VODKA runtime downloader differs from the verified 0.7.5 release.'
}
$components = 'D3D12,DLSS,Streamline,MFG,FSR,XeSS,SDL3'
$marker = Join-Path $root 'fun-graphics-0.7.5.ready'
if ($Fresh) {
    & $script -Destination $root -Components $components
} else {
    $stage = Join-Path $root ('.fun-graphics-' + [guid]::NewGuid().ToString('N'))
    New-Item -ItemType Directory -Path $stage | Out-Null
    try {
        & $script -Destination $stage -Components $components
        $files = @(Get-ChildItem -LiteralPath $stage -Recurse -File)
        foreach ($file in $files) {
            $dest = Join-Path $root $file.FullName.Substring($stage.Length + 1)
            if (Test-Path -LiteralPath $dest) {
                if (!(Test-Path -LiteralPath $dest -PathType Leaf) -or
                    (Get-FileHash -LiteralPath $dest -Algorithm SHA256).Hash -ne (Get-FileHash -LiteralPath $file.FullName -Algorithm SHA256).Hash) {
                    throw "A different graphics file already exists: $dest. It was left unchanged."
                }
            }
        }
        foreach ($file in $files) {
            $dest = Join-Path $root $file.FullName.Substring($stage.Length + 1)
            if (!(Test-Path -LiteralPath $dest)) {
                New-Item -ItemType Directory -Path (Split-Path -Parent $dest) -Force | Out-Null
                [IO.File]::Move($file.FullName, $dest)
            }
        }
    } finally {
        if ((Split-Path -Parent ([IO.Path]::GetFullPath($stage))) -eq $root -and
            (Split-Path -Leaf $stage) -match '^\.fun-graphics-[0-9a-f]{32}$' -and (Test-Path -LiteralPath $stage)) {
            Remove-Item -LiteralPath $stage -Recurse -Force
        }
    }
}
[IO.File]::WriteAllText($marker, $components)
