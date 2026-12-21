param(
    [Parameter(Mandatory=$true)][string]$AppRoot,
    [string]$ViseArchivePath
)
$ErrorActionPreference = 'Stop'
Add-Type -AssemblyName System.IO.Compression.FileSystem
$root = (Resolve-Path -LiteralPath $AppRoot).ProviderPath
if (!(Test-Path -LiteralPath (Join-Path $root 'vodka.exe') -PathType Leaf)) {
    throw 'The target must be the VODKA app directory.'
}
if (Test-Path -LiteralPath (Join-Path $root 'plugins\Fun.asi')) {
    throw 'An existing Fun.asi was found. It was left unchanged.'
}
$plugin = Join-Path $PSScriptRoot 'native\FunStarter.asi'
$pluginHash = (Get-Content -LiteralPath (Join-Path $PSScriptRoot 'native\FunStarter.sha256') -Raw).Trim()
if ((Get-FileHash -LiteralPath $plugin -Algorithm SHA256).Hash -ne $pluginHash) {
    throw 'Fun Starter checksum mismatch. Extract the complete release again.'
}
$tempRoot = [IO.Path]::GetFullPath([IO.Path]::GetTempPath())
$stage = Join-Path $tempRoot ('fun-native-' + [guid]::NewGuid().ToString('N'))
New-Item -ItemType Directory -Path $stage | Out-Null
$created = [Collections.Generic.List[string]]::new()
try {
    $archive = $ViseArchivePath
    if (!$archive) {
        $archive = Join-Path $stage 'vise.zip'
        [Net.ServicePointManager]::SecurityProtocol = [Net.SecurityProtocolType]::Tls12
        Invoke-WebRequest -UseBasicParsing -Uri 'https://github.com/letilav0/VISE/releases/download/v0.9.0/VISE-Runner-Bundle-0.9.0-windows-x64.zip' -OutFile $archive
    }
    if ((Get-FileHash -LiteralPath $archive -Algorithm SHA256).Hash -ne '267DC614118ADE7307A99246EAEE01C975920D6EBA5134F08EB2EFDDFF7BCE6D') {
        throw 'VISE archive checksum mismatch.'
    }
    $files = @('xinput1_4.dll','vise_core.dll','vise.ini','profiles/1.0.2.1.json','profiles/natives.1.0.2.1.json','licenses/VISE.txt')
    $pending = [Collections.Generic.List[object]]::new()
    $zip = [IO.Compression.ZipFile]::OpenRead((Resolve-Path -LiteralPath $archive).ProviderPath)
    try {
        foreach ($name in $files) {
            $entry = $zip.GetEntry('VISE-Runner-Bundle-0.9.0-windows-x64/' + $name)
            if (!$entry) { throw "Missing VISE file: $name" }
            $source = Join-Path $stage $name
            New-Item -ItemType Directory -Path (Split-Path -Parent $source) -Force | Out-Null
            [IO.Compression.ZipFileExtensions]::ExtractToFile($entry, $source)
            $dest = if ($name -eq 'licenses/VISE.txt') { Join-Path $root 'licenses\Fun-VISE.txt' } else { Join-Path $root $name }
            $pending.Add(@{Source=$source; Destination=$dest})
        }
    } finally { $zip.Dispose() }
    $pending.Add(@{Source=$plugin; Destination=(Join-Path $root 'plugins\FunStarter.asi')})
    # Check every destination before making any changes. Existing different files are never replaced.
    foreach ($item in $pending) {
        if (Test-Path -LiteralPath $item.Destination) {
            if (!(Test-Path -LiteralPath $item.Destination -PathType Leaf) -or
                (Get-FileHash -LiteralPath $item.Destination -Algorithm SHA256).Hash -ne (Get-FileHash -LiteralPath $item.Source -Algorithm SHA256).Hash) {
                throw "A different file already exists: $($item.Destination). Nothing was overwritten."
            }
        }
    }
    foreach ($item in $pending) {
        if (Test-Path -LiteralPath $item.Destination) { continue }
        New-Item -ItemType Directory -Path (Split-Path -Parent $item.Destination) -Force | Out-Null
        [IO.File]::Copy($item.Source, $item.Destination, $false)
        $created.Add($item.Destination)
    }
    Write-Host "Fun Starter and VISE installed in $root"
} catch {
    foreach ($path in $created) { if (Test-Path -LiteralPath $path -PathType Leaf) { Remove-Item -LiteralPath $path } }
    throw
} finally {
    if (([IO.Path]::GetFullPath($stage)).StartsWith($tempRoot, [StringComparison]::OrdinalIgnoreCase) -and
        (Split-Path -Leaf $stage) -match '^fun-native-[0-9a-f]{32}$' -and (Test-Path -LiteralPath $stage)) {
        Remove-Item -LiteralPath $stage -Recurse -Force
    }
}
