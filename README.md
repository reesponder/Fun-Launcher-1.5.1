# Fun 1.5.1 · Story Mode

Fun adds a page to the pause menu in Jason’s story mode. Open **Esc → Fun** to start a patrol, pack a change of clothes, manage properties, or configure the phone and scanner. The desktop launcher installs the plugins, starts their controller with the game and collects the session report when you exit.

**[Download Fun 1.5.1 for Windows x64](https://github.com/reesponder/Fun-Launcher-1.5.1/releases/download/v1.5.1-story.1/Fun-1.5.1-Story-Mode.zip)** · [Release notes](https://github.com/reesponder/Fun-Launcher-1.5.1/releases/tag/v1.5.1-story.1)

<img src="Launcher-preview.png" alt="The Play tab with launch profile, starting location and Start game" width="680">

## First launch

1. Extract the entire ZIP into a folder you want to keep. Open **Fun 1.5.1.exe**.
2. Accept setup and select your installed **game_scarlett_master.exe**. You can paste its full path into the file picker. The mod targets game build **1.0.2.1** on 64-bit Windows.
3. Setup downloads VODKA 0.7.5, VISE 0.9.1 and the graphics components into `%LOCALAPPDATA%\Fun\VODKA-0.7.5\app`. Keep internet access available during the first setup. The game and saves are supplied by the player.
4. Choose **Continue from save** on the Play tab and start the game. Once Jason is in free roam, press **Esc**, select **Fun**, and open **Clothing bag** or **Cop Mode**. The launcher starts the controller in the background.

The launcher's memory check requires 21 GiB of available physical RAM and enough commit headroom. The default profile requests DLSS 3× at 1920 × 1080. Frame generation support depends on the GPU, driver and runtime. Graphics setup installs D3D12, DLSS, Streamline, MFG-Unlocker, FSR, XeSS and SDL3.

## In the game

| Where | What you can do |
| --- | --- |
| **Clothing bag** | Pack up to 12 wardrobe pieces. Press **J** to browse while walking and a number to wear a piece. Press **0** for the next page. Use **H** for the side pocket and **T** at an open, stationary trunk to stow the bag. |
| **Cop Mode** | Start a ten-minute shift, recruit a partner and use **J** in a patrol car for a traffic stop. Approach the driver's window to ask for documents, issue a warning or write a citation. |
| **Doors & scanner** | Toggle door interactions and use **U** on a scanned vehicle in WAiNK. Use the **Report** phone app to report an NPC. |
| **Story modules** | Link a story save, manage property and vehicles, and arrange meetings with contacts. |
| **Wallet and Equipment** | Use the wallet action or place an equipment pickup beside Jason. Manage ammunition through the Equipment page. |
| **Phone** | Call **Hitman Crew** from Jason’s contacts in free roam. The game displays the signal and payment prompts. |
| **Starting location and garage** | Keep the save position or choose one of five destinations before launch. Fun Garage manages the Gauntlet Hellfire and Double-T. |

For the in-game controls and conditions, see the [story mode guide](mod/fun/README.md) and [garage guide](mod/FunGarage.md). The release includes “Juan Martha” by La Original Banda El Limón at `Audio\Crew.mp3`. The music starts on the crew signal. Turn the camera to hear the stereo balance change, or walk away from the source to hear the track fade with distance. Set the volume percentage in `Audio\Volume.txt`, or replace the MP3 to use your own track.

## Launcher

**Play** selects the launch profile and starting location. **Profiles** shows the settings behind each preset. **Sessions** opens reports and CSVs from `Desktop\gtv-6.1\Raporty`. **Route** starts the driving and walking benchmark with its own test data. **Settings** controls the countdown, remembered tab and NVIDIA shader-heap check.

## Installed files

| File in the extracted ZIP | Role |
| --- | --- |
| `Fun 1.5.1.exe` | Launcher and first-run setup |
| `DoorBreach.exe` | Background story controller, save-linked database and optional audio |
| `payload/plugins/Fun.asi` | Native **Esc → Fun** page, wardrobe, phone, equipment and patrol |
| `payload/plugins/DoorBreach.asi` | Doors, scanner, properties, vehicles and other story functions |
| `payload/plugins/FunArrival.asi`, `payload/scripts/FunGarage.luau` | Arrival and garage |
| `payload/plugins/RouteTrial.asi`, `DriveReport.exe` | Benchmark and session reporting |

Setup verifies the two upstream archives and the bundled gameplay files. VISE loads the plugins from the runtime’s `app\plugins` directory. When troubleshooting, open `app\vise.log` and look for `Fun 1.5.1: story plugin ready`. A persistent **Waiting for DoorBreach** message is a reason to check that you launched from Fun and kept the controller beside its EXE.

## Upgrading from a preview

Close the game, extract this release to a new folder and open its launcher. Setup detects the saved runtime and upgrades recognized preview files, including the old timer plugin. It reports a conflict if an installed file differs from both the preview and release copies. Custom runtimes can be selected with `FUN_VODKA_ROOT`.

For a separate installation or local archives, run the following from the extracted ZIP. The target directory should be new.

```powershell
.\Setup-Runtime.ps1 -GameExe 'D:\Games\game_scarlett_master.exe' -InstallRoot 'D:\FunRuntime\VODKA-0.7.5' -ArchivePath '.\vodka-win64.zip' -ViseArchivePath '.\VISE-Runner-Bundle-0.9.1-windows-x64.zip'
```

Graphics setup still needs internet access on first use. The installer records the selected game in `game-path.txt` under the runtime root.

## Building

Run `Build.ps1` for the WPF launcher and report utility. Run `Build-Native.ps1 -Compiler 'C:\llvm-mingw\bin\clang++.exe'` for the gameplay modules and controller. The scripts use the x64 .NET Framework 4.x compiler on Windows. The native build targets x86-64 Windows with LLVM-MinGW and C++20. Use `-OutputPath` with the native build to keep the released binaries intact.

Gameplay sources are in `mod/fun` and `mod/expansion`. VISE headers and wardrobe support are in `mod/vendor`. The loader and graphics runtimes come from the upstream releases. [VODKA 0.7.5](https://github.com/skuza-oss/vodka/releases/tag/v0.7.5) · [VISE 0.9.1](https://github.com/letilav0/VISE/releases/tag/v0.9.1) · [VISE license](mod/vendor/VISE-LICENSE.txt) · [Gidole font license](fonts/OFL.txt)
