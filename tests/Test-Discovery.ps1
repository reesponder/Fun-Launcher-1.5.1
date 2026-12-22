# Run in Windows PowerShell -STA after Build.ps1.
param([Parameter(Mandatory=$true)][string]$LauncherPath)
$ErrorActionPreference='Stop'
Add-Type -AssemblyName PresentationFramework,PresentationCore,WindowsBase
$asm=[Reflection.Assembly]::LoadFrom((Resolve-Path -LiteralPath $LauncherPath).Path)
$static=[Reflection.BindingFlags]'Static,NonPublic'
$instance=[Reflection.BindingFlags]'Instance,NonPublic'
$scan=$asm.GetType('InstallationSearch').GetMethod('Find',$static)
$temp=Join-Path ([IO.Path]::GetTempPath()) ('Fun-discovery-'+[guid]::NewGuid().ToString('N'))
$game=Join-Path $temp 'outside/game_scarlett_master.exe'
$second=Join-Path $temp 'disk/arbitrary/a/b/c/d/e/GAME_SCARLETT_MASTER.EXE'
$runner=Join-Path $temp 'disk/Portable setup/app/vodka.exe'
$pointer=Join-Path (Split-Path (Split-Path $runner)) 'game-path.txt'
$decoy=Join-Path $temp 'disk/game_scarlett_master.exe.bak'
$files=@($game,$second,$runner,$pointer,$decoy)
function Check($ok,$msg){if(!$ok){throw $msg}}
try {
    foreach($file in $files){
        [void][IO.Directory]::CreateDirectory([IO.Path]::GetDirectoryName($file))
        [IO.File]::WriteAllText($file,'test')
    }
    [IO.File]::WriteAllText($pointer,$game)
    $filesFound=[Collections.Generic.List[string]]::new()
    $found=[Action[string]]{param($path) $filesFound.Add($path)}
    $progress=[Action[string]]{param($path)}
    $token=[Threading.CancellationTokenSource]::new()
    $argsScan=[object[]]@([string[]]@((Split-Path $runner),(Split-Path $runner)),[string[]]@((Join-Path $temp 'disk')),$token.Token,$found,$progress)
    [void]$scan.Invoke($null,$argsScan)
    Check ($filesFound.Count -eq 3) 'False positive, duplicate, or missed nested executable'
    foreach($p in $game,$second,$runner){Check ($filesFound.Contains([IO.Path]::GetFullPath($p))) "Missing $p"}
    $token.Cancel();$filesFound.Clear();[void]$scan.Invoke($null,$argsScan)
    Check ($filesFound.Count -eq 0) 'Cancelled search reported files'
    $picker=$asm.GetType('InstallationPicker')
    $view=$picker.GetConstructors($instance)[0].Invoke([object[]]@($temp.PSObject.BaseObject))
    $candidate=$picker.GetNestedType('Candidate',[Reflection.BindingFlags]::NonPublic).GetConstructors($instance)[0]
    $games=$picker.GetField('games',$instance).GetValue($view)
    $runners=$picker.GetField('runners',$instance).GetValue($view)
    $button=$picker.GetField('confirm',$instance).GetValue($view)
    function Add-Choice($box,[string]$path,[bool]$isRunner,[bool]$manual) {
        $entry=$candidate.Invoke([object[]]@($path,$isRunner))
        [void]$picker.GetMethod('Add',$instance).Invoke($view,[object[]]@($box,$entry,$manual))
    }
    Add-Choice $games $game $false $false
    Add-Choice $runners $runner $true $false
    Check ($button.IsEnabled -and $games.SelectedIndex -eq 0) 'Unique result did not preselect'
    Add-Choice $games $second $false $false
    Check (!$button.IsEnabled -and $games.SelectedIndex -eq -1) 'Ambiguous game selected silently'
    $games.SelectedIndex=1
    Add-Choice $games $decoy $false $false
    Check ($button.IsEnabled -and $games.SelectedIndex -eq 1) 'A later result displaced the user selection'
    'PASS exact names, case, nested folders, stored path, deduplication, cancellation and picker selection.'
} finally {
    if($view){$picker.GetField('window',$instance).GetValue($view).Close()}
    if($token){$token.Dispose()}
    foreach($file in $files){[IO.File]::Delete($file)}
    if([IO.Directory]::Exists($temp)){
        Get-ChildItem -LiteralPath $temp -Directory -Recurse | Sort-Object {$_.FullName.Length} -Descending | ForEach-Object {[IO.Directory]::Delete($_.FullName,$false)}
        [IO.Directory]::Delete($temp,$false)
    }
}
