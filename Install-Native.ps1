param([Parameter(Mandatory=$true)][string]$AppRoot, [string]$ViseArchivePath, [switch]$KeepStarter)
$ErrorActionPreference = 'Stop'
Add-Type -AssemblyName System.IO.Compression.FileSystem
$root = (Resolve-Path -LiteralPath $AppRoot).ProviderPath
$runner = Join-Path $root 'vodka.exe'
if (![IO.File]::Exists($runner)) { throw 'Select the app folder containing vodka.exe.' }
$guard = [Threading.Mutex]::new($false, 'Local\FunStorySetup')
$owns = $false
$stage = Join-Path $root ('.fun-install-' + [Guid]::NewGuid().ToString('N'))
$journal = [Collections.Generic.Stack[object]]::new()
$keepStage = $false
try {
    try { $owns = $guard.WaitOne(0) } catch [Threading.AbandonedMutexException] { $owns = $true }
    if (!$owns) { throw 'Another Fun setup is running.' }
    if (Get-Process -Name vodka -ErrorAction SilentlyContinue | Where-Object { !$_.Path -or $_.Path -eq $runner }) { throw 'Close VODKA before installing Fun.' }
    [IO.Directory]::CreateDirectory($stage) | Out-Null
    $archive = $ViseArchivePath
    if (!$archive) {
        $archive = Join-Path $stage 'vise.zip'
        [Net.ServicePointManager]::SecurityProtocol = [Net.ServicePointManager]::SecurityProtocol -bor [Net.SecurityProtocolType]::Tls12
        $ProgressPreference = 'SilentlyContinue'
        Invoke-WebRequest -UseBasicParsing -Uri 'https://github.com/letilav0/VISE/releases/download/v0.9.1/VISE-Runner-Bundle-0.9.1-windows-x64.zip' -OutFile $archive
    }
    if ((Get-FileHash -LiteralPath $archive).Hash -ne '22237D6ACDE43EB4E04FC2FCAD8D23CE2191569620D764FEAD37F52FFE84A0B9') { throw 'VISE archive checksum mismatch.' }
    $plan = [ordered]@{}
    $zip = [IO.Compression.ZipFile]::OpenRead((Resolve-Path -LiteralPath $archive).ProviderPath)
    try {
        foreach ($name in 'xinput1_4.dll','vise_core.dll','profiles/1.0.2.1.json','profiles/natives.1.0.2.1.json','plugins/vise-luau.asi','licenses/VISE.txt','licenses/Luau.txt') {
            $entry = $zip.GetEntry('VISE-Runner-Bundle-0.9.1-windows-x64/' + $name)
            if (!$entry) { throw "VISE bundle is missing $name." }
            $source = Join-Path $stage $name
            [IO.Directory]::CreateDirectory([IO.Path]::GetDirectoryName($source)) | Out-Null
            [IO.Compression.ZipFileExtensions]::ExtractToFile($entry,$source)
            $plan[$(if ($name -eq 'licenses/VISE.txt') { 'licenses/Fun-VISE.txt' } else { $name })] = $source
        }
    } finally { $zip.Dispose() }
    $manifest = Get-Content -LiteralPath (Join-Path $PSScriptRoot 'payload-manifest.json') -Raw | ConvertFrom-Json
    foreach ($name in 'plugins/Fun.asi','plugins/DoorBreach.asi','plugins/FunArrival.asi','plugins/RouteTrial.asi','scripts/FunGarage.luau','vise.ini') {
        $source = Join-Path (Join-Path $PSScriptRoot 'payload') $name
        if ((Get-FileHash -LiteralPath $source).Hash -ne $manifest.$name) { throw "Damaged Fun file: $name" }
        $plan[$name] = $source
    }
    # Seed map-picked starts on first install. This file is user-editable after setup.
    $locations = 'plugins/FunStartingLocations.tsv'
    if (![IO.File]::Exists((Join-Path $root $locations))) {
        $source = Join-Path (Join-Path $PSScriptRoot 'payload') $locations
        if ((Get-FileHash -LiteralPath $source).Hash -ne $manifest.$locations) { throw "Damaged Fun file: $locations" }
        $plan[$locations] = $source
    }
    if ((Get-FileHash -LiteralPath (Join-Path $PSScriptRoot 'DoorBreach.exe')).Hash -ne $manifest.'DoorBreach.exe') { throw 'Damaged DoorBreach controller.' }
    # Managed runtimes from the preview used a wrapper that discarded the benchmark argument.
    $parent = Split-Path -Parent $root
    if (!$KeepStarter -and [IO.File]::Exists((Join-Path $parent 'game-path.txt'))) {
        $plan['../Start VODKA.cmd'] = Join-Path $PSScriptRoot 'Start-Game.cmd'
        $plan['../Start-Runtime.ps1'] = Join-Path $PSScriptRoot 'Start-Runtime.ps1'
    }
    $previous = @{
        'scripts/FunGarage.luau'='B4AFC89CE9F700F327CFA31E06618D4718D2F15E23E6AFB3B0674D5E412F7B19'
        'plugins/Fun.asi'=@('9AE70E997DC81891BD25745514F4BC1D1F5D31BF1A93295A8D7C1F87F49B4432','8C83185098BFC187D4E26AA3934B935F6EE87E7D8311C8BA249753779DB581AD','6D1CA108171FE8F7DE8A593170286C62EE82B77EA402913D55DE23010E45DF37','E003E57ED1F6F5A334167F96B641CFA5E01C58B1DDBBBE06EB3C11DEF8873C0D','939B76DCAB7D72650AD9555BB97BE26C2588CCE805C771E35204D58E11F1F68F','86CDD9EF2CE65FD3DAC56479857647576503053A86D95E609574FEB5163A755B','B3AC41CE805DE39298FA286954B55DCC51CBF21D4AF02EB7335527F417CA1612','177833B95B4E828DD236E5394F3FFFD7FFC6388917AC889A35AC2A21CCC09B00')
        'plugins/FunArrival.asi'=@('50D7AFF712C863DDB7C253EA9B1CC0C2B519AC600092BA7F168A1C1968FD01DA','68200DE8B9C4EE98843D7205D1C55E782863EF91F7FA747DDE094D2BF2DDCBCA','8F44D2D33C24491BB1CBC6A2721CBF6B0C0C77B8904B529C4FF830169C825842')
        'xinput1_4.dll'='5D413B7A489C162140555534951ED3C1959BF840BB6C35DE3AE3737ADD4AB6FC'
        'vise_core.dll'='04D12E4D1D73B2AC91419835F56573BC11949B76BFFAB71738745C8AB8AACC3C'
        'vise.ini'='D34FC16617716667AD6A98CE9858E7E39A249B39BCDD1394EAB8EA4542873960'
        'profiles/1.0.2.1.json'='4716AFF968E8541F5920D983673C901961A6A1DB96353110E928FF70D6BDFA22'
        'profiles/natives.1.0.2.1.json'='2AE5631F14F1C71BA3309EC6371226841128AF288C10C6068C3819B2E24E15FD'
        '../Start VODKA.cmd'='F7A259E0B92E420F8671A2264EE05992B8C3F8017E8F9654C4EE87E0DC690543'
        '../Start-Runtime.ps1'=@('205FA4CDACE4913EBBAA809FDDD8D1538D391E97F1071291DD8368D586CD7E80','4EC98289BF3F85617B1B8DBF6A29574429F18A91D7C68416016426CFD21D957F')
    }
    $todo = @()
    foreach ($name in $plan.Keys) {
        $dest = [IO.Path]::GetFullPath((Join-Path $root $name))
        if ([IO.File]::Exists($dest)) {
            $current = (Get-FileHash -LiteralPath $dest).Hash
            if ($current -eq (Get-FileHash -LiteralPath $plan[$name]).Hash) { continue }
            if ($current -notin @($previous[$name])) { throw "A custom file occupies $dest. Choose a separate runtime for this installation." }
        }
        $todo += @{ Source=$plan[$name]; Destination=$dest }
    }
    $starter = Join-Path $root 'plugins\FunStarter.asi'
    if ([IO.File]::Exists($starter)) {
        if ((Get-FileHash -LiteralPath $starter).Hash -ne 'B6010430C8EA51537C61E5958C2EDD3EB443777B071C043760E981ED724CB5E3') { throw 'Unrecognized FunStarter.asi. Choose a separate runtime.' }
        $old = Join-Path $stage 'preview-plugin'
        [IO.File]::Move($starter,$old)
        $journal.Push(@{Destination=$starter; Old=$old})
    }
    foreach ($item in $todo) {
        $dest = $item.Destination
        [IO.Directory]::CreateDirectory([IO.Path]::GetDirectoryName($dest)) | Out-Null
        $incoming = Join-Path $stage ([Guid]::NewGuid().ToString('N'))
        [IO.File]::Copy($item.Source,$incoming)
        $old = $null
        if ([IO.File]::Exists($dest)) {
            $old = $incoming + '.previous'
            [IO.File]::Replace($incoming,$dest,$old)
        } else { [IO.File]::Move($incoming,$dest) }
        $journal.Push(@{Destination=$dest; Old=$old})
    }
    Write-Host "Fun Story Mode installed in $root"
} catch {
    while ($journal.Count) {
        $entry = $journal.Pop()
        try {
            if ($entry.Old) {
                if ([IO.File]::Exists($entry.Destination)) { [IO.File]::Replace($entry.Old,$entry.Destination,[Management.Automation.Language.NullString]::Value) }
                else { [IO.File]::Move($entry.Old,$entry.Destination) }
            } else { [IO.File]::Delete($entry.Destination) }
        } catch { $keepStage = $true; Write-Warning "Restore failed at $($entry.Destination). Previous files retained in $stage." }
    }
    throw
} finally {
    try {
        if (!$keepStage -and (Split-Path -Parent ([IO.Path]::GetFullPath($stage))) -eq $root -and (Split-Path -Leaf $stage) -match '^\.fun-install-[a-f0-9]{32}$' -and [IO.Directory]::Exists($stage)) { Remove-Item -LiteralPath $stage -Recurse -Force }
    } finally {
        if ($owns) { $guard.ReleaseMutex() }
        $guard.Dispose()
    }
}
