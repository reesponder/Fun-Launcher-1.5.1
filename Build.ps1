$ErrorActionPreference = 'Stop'
$root = $PSScriptRoot
$framework = Join-Path $env:SystemRoot 'Microsoft.NET\Framework64\v4.0.30319'
$temp = Join-Path ([IO.Path]::GetTempPath()) ('Fun-build-' + [guid]::NewGuid())
$meta = "$temp.cs"
$resources = "$temp.resources"
$header = [IO.File]::ReadAllText((Join-Path $root 'mod/fun/Version.hpp'))
$match = [regex]::Match($header, 'FunVersion\[\]\s*=\s*"(\d+\.\d+\.\d+)"')
if (!$match.Success) { throw 'Missing Fun release version.' }
$version = $match.Groups[1].Value
try {
    $writer = [Resources.ResourceWriter]::new($resources)
    try { $writer.AddResource('fonts/gidole-regular.ttf', [IO.File]::OpenRead((Join-Path $root 'fonts\Gidole-Regular.ttf')), $true) }
    finally { $writer.Dispose() }
    [IO.File]::WriteAllText($meta, @"
using System.Reflection;
[assembly:AssemblyTitle("Fun $version")]
[assembly:AssemblyProduct("Fun")]
[assembly:AssemblyVersion("$version.0")]
[assembly:AssemblyFileVersion("$version.0")]
[assembly:AssemblyInformationalVersion("$version")]
internal static class FunBuild { internal const string Version="$version"; }
"@)
    $argsLauncher = @('/nologo','/target:winexe','/platform:x64','/optimize+','/codepage:65001',
        '/reference:Microsoft.CSharp.dll','/reference:System.Xaml.dll',
        "/reference:$framework\WPF\WindowsBase.dll","/reference:$framework\WPF\PresentationCore.dll","/reference:$framework\WPF\PresentationFramework.dll",
        "/win32manifest:$root\Launcher.manifest","/win32icon:$root\Fun.ico",
        "/resource:$root\Fun.ico,Fun.Icon","/resource:$root\Coast.jpg,Fun.Coast",
        "/resource:$root\LaunchWindow.xaml,Fun.Window","/resource:$root\fonts\OFL.txt,Fun.FontLicense",
        "/resource:$root\launcher.ps1,Launcher.ps1","/resource:$resources,Fun $version.g.resources",
        "/out:$root\Fun $version.exe",$meta,"$root\Launcher.cs","$root\LaunchWindow.cs",
        "$root\LaunchPreferences.cs","$root\TrialMenu.cs","$root\ShaderHeap.cs","$root\RuntimeLocation.cs",
        "$root\InstallationSearch.cs","$root\InstallationPicker.cs")
    & "$framework\csc.exe" @argsLauncher
    if ($LASTEXITCODE) { throw 'Launcher build failed.' }
    & "$framework\csc.exe" /nologo /target:exe /platform:x64 /optimize+ "/out:$root\DriveReport.exe" "$root\DriveReport.cs" "$root\Route.cs" "$root\Trial.cs" "$root\TrialMenu.cs" "$root\RuntimeLocation.cs"
    if ($LASTEXITCODE) { throw 'Reporter build failed.' }
    $setupCmd = "@echo off" + [Environment]::NewLine + ('start "" "%~dp0Fun ' + $version + '.exe" --setup') + [Environment]::NewLine
    [IO.File]::WriteAllText((Join-Path $root 'Setup-Runtime.cmd'),$setupCmd,[Text.Encoding]::ASCII)
} finally {
    foreach ($path in $meta,$resources) { if (Test-Path -LiteralPath $path) { Remove-Item -LiteralPath $path } }
}
