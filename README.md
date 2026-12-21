# Fun Launcher 1.5.1

Windows launcher with launch profiles, session reports and a first-run setup for VODKA and VISE. This setup preview includes **Fun Starter**, a small native pause-menu module with a session timer.

<img src="Launcher-preview.png" alt="Fun Launcher Play tab" width="900">

## Install

1. Download `Fun-1.5.1-launcher.zip` from the [latest setup preview](https://github.com/reesponder/Fun-Launcher-1.5.1/releases).
2. Extract the entire ZIP into a folder of your choice.
3. Open `Fun 1.5.1.exe` as administrator and accept the first-run setup prompt.
4. Select your existing `game_scarlett_master.exe` in the file picker. You can paste its full path into the file name field.
5. Setup downloads and verifies VODKA 0.7.5, VISE 0.9.0 and the graphics components. Downloads can take some time. When setup finishes, use **Play** to launch.

The game must already be installed. No game files or game downloads are included. Setup does not modify the selected game directory. It installs the runtime under `%LOCALAPPDATA%\Fun\VODKA-0.7.5` and records the location in `%LOCALAPPDATA%\Fun\runtime-root.txt`.

The native starter is installed as `app\plugins\FunStarter.asi`. Its **Esc → Fun** row opens a native page with a timer, reset and help. Native UI support depends on the game build and VISE. This preview has not been verified inside the game.

## Scope of this preview

The full private Fun gameplay plugin is **not included**. This starter is a separate, limited native module. The location selector and route benchmark require their respective optional plugins and are unavailable without them. The package does not install those plugins or the full gameplay mod.

## Existing installations

If the recorded VODKA runtime already exists, first-run setup can add the starter and its VISE dependency. Different existing files are never overwritten. A conflicting installation causes setup to stop and report the path. Close VODKA and the game before installing. Use a separate runtime directory if the existing installation conflicts.

For a manual setup, run `Setup-Runtime.cmd`. For an existing compatible VODKA app directory, run the following from the extracted package folder.

```powershell
powershell -NoProfile -ExecutionPolicy Bypass -File .\Install-Native.ps1 -AppRoot 'D:\FunRuntime\VODKA\app'
```

To select that runtime in the current PowerShell session, set `FUN_VODKA_ROOT` to its parent directory before opening Fun. That directory must contain `Start VODKA.cmd` and `game-path.txt`.

## Launcher features

| Tab | Features |
| --- | --- |
| Play | Choose a profile, view available memory and start with an optional countdown. |
| Profiles | Inspect preset settings and select the startup default. |
| Sessions | Browse saved reports, open CSV data and compare runs. |
| Route | Review the guided benchmark interface. Running a route requires the separate `RouteTrial.asi` plugin. |
| Settings | Configure startup preferences and check the NVIDIA shader-heap profile setting on supported runtimes. |

Launch requires 21 GiB of available physical memory and commit headroom. Graphics setup uses the verified VODKA downloader for D3D12, DLSS, Streamline, MFG-Unlocker, FSR, XeSS and SDL3. MFG-Unlocker is a third-party component. Graphics features depend on the GPU and driver. The public launcher leaves other applications running.

Reports are saved under `Desktop\gtv-6.1\Raporty`. The location selector requires `FunArrival.asi` and defaults to **Continue from save** when that plugin is unavailable.

## Offline setup

Use the exact upstream archives with the pinned SHA-256 checksums in the scripts.

```powershell
powershell -NoProfile -ExecutionPolicy Bypass -File .\Setup-Runtime.ps1 `
  -GameExe 'D:\Games\game_scarlett_master.exe' `
  -ArchivePath '.\vodka-win64.zip' `
  -ViseArchivePath '.\VISE-Runner-Bundle-0.9.0-windows-x64.zip' `
  -InstallRoot 'D:\FunRuntime\VODKA-0.7.5'
```

The target directory must be new. Setup stops if it already exists. The archives cover VODKA and VISE only. Graphics setup still needs internet access. Use `-SkipGraphics` to postpone it, then run `Install-Graphics.ps1 -AppRoot` against the runtime's `app` directory when online.

## Build from source

Run `Build.ps1` with .NET Framework 4.x and its WPF compiler installed. To rebuild the native module, install an x64 Windows LLVM MinGW toolchain and run `Build-Native.ps1`. The script updates the module checksum.

The native source and VISE headers are under `native`. The VISE license is in `native/VISE-LICENSE.txt`. The Gidole font license is in `fonts/OFL.txt`.

## Upstream dependencies

- [VODKA 0.7.5](https://github.com/skuza-oss/vodka/releases/tag/v0.7.5)
- [VISE 0.9.0](https://github.com/letilav0/VISE/releases/tag/v0.9.0)

The setup uses pinned archive checksums. Runtime files and game assets retain their respective licenses.
