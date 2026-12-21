$ErrorActionPreference = 'Stop'
try {
    $root = $env:FUN_VODKA_ROOT
    if (!$root) { throw 'Set FUN_VODKA_ROOT to the VODKA installation directory.' }
    if (!(Test-Path -LiteralPath (Join-Path $root 'Start VODKA.cmd') -PathType Leaf)) {
        throw 'Start VODKA.cmd was not found.'
    }
    exit 0
} catch {
    [Console]::Error.WriteLine($_.Exception.Message)
    exit 1
}