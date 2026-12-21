# Fun 1.5.1

**A Windows desktop launcher for the VODKA runtime, with launch profiles, session reports and guided route benchmarks.**

<img src="Launcher-preview.png" alt="Fun 1.5.1 launcher on the Play tab" width="900">

[Download the setup preview ZIP](https://github.com/reesponder/Fun-Launcher-1.5.1/releases/download/v1.5.1-setup.1/Fun-1.5.1-launcher.zip) · [Browse releases](https://github.com/reesponder/Fun-Launcher-1.5.1/releases)

## What is included

Fun brings the launch configuration and performance reports into one WPF window. The public package includes the launcher, report utility, runtime setup scripts, C# sources, build script, artwork and font license.

**Setup preview scope:** this package installs the VODKA runtime from its upstream release. It does not include GTA game files or the full in-game Fun plugin. The native **Esc → Fun** menu requires the separate `Fun.asi` plugin and a compatible loader, and will not appear with this package alone.

| Area | Features |
| --- | --- |
| **Play** | Select a profile and starting location, view available memory and start with an optional countdown. |
| **Profiles** | Inspect the settings behind each preset, select one for the next launch or save it as the startup default. |
| **Sessions** | Browse reports by date, search and sort the list, compare with the previous run, open CSV data and copy the full report. |
| **Route** | Run a guided driving and walking benchmark, track a test series and review the resulting measurements. |
| **Settings** | Configure the startup profile, countdown delay, remembered view and memory display. Check the NVIDIA shader-heap setting on the supported runtime. |

## Requirements

- 64-bit Windows with .NET Framework 4.x and WPF.
- Your existing compatible game installation and its `game_scarlett_master.exe` file.
- Internet access for the first runtime download, or a verified VODKA 0.7.5 archive.
- The runtime's matching graphics components for the selected profile. Availability depends on the runtime, GPU and driver.
- At least 21 GiB of available physical memory and commit headroom for the launch check.
- Optional matching runtime plugins for location selection and route benchmarks. These are not distributed here.

## Installation

1. Extract the entire ZIP into a folder of your choice.
2. Double-click `Setup-Runtime.cmd` and select your existing `game_scarlett_master.exe` when prompted.
3. Setup downloads VODKA 0.7.5 from its upstream release, verifies its SHA-256 checksum and installs it under your local application data. It records the runtime location for Fun.
4. Open `Fun 1.5.1.exe` using **Run as administrator**. On **Play**, choose a profile and location, then select **Start game**. Automatic start begins its countdown while the window is active.

Setup leaves the selected game files unchanged. If the target runtime directory already exists, setup stops without overwriting it. GPU-specific optional components may still need to be installed using the upstream VODKA launcher.

For an offline archive or a custom runtime location, use

```powershell
powershell -File .\Setup-Runtime.ps1 -GameExe 'D:\Games\game_scarlett_master.exe' -ArchivePath '.\vodka-win64.zip' -InstallRoot 'D:\FunRuntime\VODKA-0.7.5'
```

The archive must match the pinned upstream checksum. See [VODKA 0.7.5](https://github.com/skuza-oss/vodka/releases/tag/v0.7.5) for its source and license.

For an existing compatible runtime, the current PowerShell session can override the saved path with

```powershell
$env:FUN_VODKA_ROOT = 'D:\Games\vodka-v0.7.5'
& '.\Fun 1.5.1.exe'
```

Replace the example path with your installation. A value set this way applies to that PowerShell session and its child processes.

## Launch profiles

| Profile | Purpose |
| --- | --- |
| **DLSS 3×** | Default profile with the DLSS 3× frame-generation request. |
| **DLSS 2×** | DLSS frame generation at 2×. |
| **DLSS 4×** | DLSS frame generation at 4× where supported. |
| **FSR 2×** | FSR frame generation at 2×. |
| **XeSS 2×** | XeSS frame generation at 2×. |
| **CPU normal** | Alternate CPU scheduling profile. |
| **CPU above normal** | Requests above-normal CPU priority for the relevant runtime work. |
| **Extra render workers** | Tests a larger render-worker allocation. |
| **Default streaming** | Uses the default streaming-priority variant. |

Profiles pass configuration values to the runtime at launch. Actual frame generation depends on the installed components and hardware. Use the in-game metrics and session reports to confirm the result.

## Locations and startup

**Continue from save** leaves the starting location unchanged. The other choices are Vice City Central Coast, Vice Keys Waterfront, Grassrivers, Port Gellhorn and Mount Kalaga. A selected location applies to the current launch after the save loads on foot. It requires `FunArrival.asi` in the runtime's plugin directory. Route tests use their own start instead.

Automatic start supports 3, 6, 10, 15 and 30 second delays. Changing focus or interacting with the window pauses the countdown. Settings are stored under the current user's local application data in the `Fun` directory.

## Performance reports

After a game session, the report utility reads the runtime logs and writes a timestamped text report and CSV to `Desktop\gtv-6.1\Raporty\`. The **Sessions** tab lists those reports and can open the CSV or copy the text.

Reports include available frame-rate and frame-time measurements, including median FPS and P95 where the log contains sufficient samples. Comparing two sessions helps identify changes. Route and scene differences can affect the result.

## Route benchmark

The **Route** tab guides a repeatable series. The first complete baseline establishes the route. Drive for 3–5 minutes, then walk for 3 minutes 30 seconds, following the on-screen timing prompts. End the game after the completion prompt. The benchmark requires the matching `RouteTrial.asi` runtime plugin.

The series supports multiple profile choices and stores its state under `Desktop\gtv-6.1\Raporty\Testy\`. The route workflow uses a temporary test state. Keep the same route and comparable settings for meaningful comparisons.

## NVIDIA shader heap

The **Check and apply 1024 MiB** control reads the NVIDIA per-application profile through NVAPI. When the expected setting is absent, it can request the runtime's profile update and read the setting again. The update checks the runtime executable hash first. The displayed value describes the profile setting and does not measure live VRAM usage. NVIDIA drivers and the matching runtime are required.

## Public build behavior

This public build leaves other applications running and omits RAMMap preparation. The process-closing options are disabled. Close memory-intensive applications yourself if the 21 GiB check fails. The package excludes the separate in-game plugins, including gameplay automation modules.

## Build from source

Install .NET Framework 4.x with the Windows WPF compiler, then run from the extracted source directory

```powershell
powershell -File .\Build.ps1
```

The script produces `Fun 1.5.1.exe` and `DriveReport.exe` beside the source. It embeds the window XAML, Coast artwork, icon, preparation script and Gidole font resource.

| File | Role |
| --- | --- |
| `Launcher.cs` | Runtime configuration, launch checks and process startup |
| `LaunchWindow.xaml`, `LaunchWindow.cs` | WPF interface and interaction logic |
| `LaunchPreferences.cs` | Local preferences and location choices |
| `ShaderHeap.cs` | NVIDIA profile reading and verification |
| `DriveReport.cs`, `Route.cs`, `Trial.cs` | Session and benchmark reporting |
| `TrialMenu.cs` | Route series selection and prompts |
| `Coast.jpg`, `Fun.ico` | Launcher artwork and icon |

The Gidole font license is included in [fonts/OFL.txt](fonts/OFL.txt). Runtime files, drivers and game assets retain their respective licenses.
