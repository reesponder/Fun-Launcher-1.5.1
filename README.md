# Fun 1.5.1 — launcher

This package contains the Windows launcher source, the original Coast artwork, its executable and the reporting utility. It excludes the separate in-game plugins and their source.

## Setup

Install the required game runtime separately. Set the `FUN_VODKA_ROOT` environment variable to its directory containing `Start VODKA.cmd`, or place the runtime in a `vodka` directory beside the launcher. Keep `DriveReport.exe` beside `Fun 1.5.1.exe`.

The public launcher omits automatic termination of other applications and RAMMap preparation. The original process-closing settings have no effect in this build. The separate runtime is not included.

## Build

On Windows with .NET Framework 4.x and its WPF compiler, run `powershell -File .\Build.ps1`. The output is `Fun 1.5.1.exe` and `DriveReport.exe` in this directory. The font license is in `fonts/OFL.txt`.
