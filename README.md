# Fun 1.7.4 · Story Mode

Fun adds a page to the pause menu in Jason’s story mode. Open **Esc → Fun** to start a patrol, pack a change of clothes, manage properties, or configure the phone and scanner. The desktop launcher installs the plugins, starts their controller with the game and collects the session report when you exit.

**[Download Fun 1.7.4 for Windows x64](https://github.com/reesponder/Fun-Launcher-1.5.1/releases/download/v1.7.4/Fun-1.7.4-Windows-x64.zip)** · [Release notes](https://github.com/reesponder/Fun-Launcher-1.5.1/releases/tag/v1.7.4)

<img src="Launcher-preview.png" alt="The Play tab with launch profile, starting location and Start game" width="680">

## First launch

1. Extract the entire ZIP into a folder you want to keep. Open **Fun 1.7.4.exe**.
2. On first setup Fun searches local disks for **vodka.exe** and **game_scarlett_master.exe**. The window shows full paths as it finds them and identifies VODKA 0.7.5. With one matching installation, click **Use these paths**. With multiple copies, select the ones you play. You can confirm during the search, or use **Browse** for a network share or a file outside the search.
3. Fun installs its plugins in the selected VODKA 0.7.5 runtime. If you only have the game, choose **Install a separate VODKA 0.7.5 runtime**. Fun also offers a separate installation when the selected runtime is another build. Setup targets game build **1.0.2.1** on Windows x64. Keep internet access available during installation.
4. Choose **Continue from save** on the Play tab and start the game. Once Jason is in free roam, press **Esc**, select **Fun**, and open **Clothing bag** or **Cop Mode**. The launcher starts the controller in the background.

Fun remembers the selection for later launches. If you move the game or want to switch between copies, open **Setup-Runtime.cmd** to search again.

The public launcher starts independently of the amount of free RAM or commit headroom reported by Windows. The default profile requests DLSS 3× at 1920 × 1080. Frame generation support depends on the GPU, driver and runtime. Graphics setup installs D3D12, DLSS, Streamline, MFG-Unlocker, FSR, XeSS and SDL3.

## In the game

Open **Esc → Fun** in story mode. The game stays paused inside Fun. Use **Up/Down** to browse the left column, **Enter** to focus the options on the right, and **Enter** again to select. **Esc** goes back one level. Gameplay changes marked **Pending** apply after you resume play. Select a pending change again to cancel it. The seven entries below appear in the same order as the pause menu.

| Menu entry | Open it when you want to… |
| --- | --- |
| [Doors & scanner](#doors-and-scanner) | Open an interactive door or unlock the vehicle under the WAiNK scanner. |
| [Story modules](#story-modules) | Buy a villa, test-drive a used car or meet Nora in Key Lento. |
| [Wallet](#wallet) | Add $2,505 to the current character’s cash. |
| [Phone](#phone) | Enable the Hitman Crew contact, choose its equipment or dismiss a call. |
| [Equipment](#equipment) | Place one of eight pickups beside Jason or manage ammunition. |
| [Clothing bag](#clothing-bag) | Pack clothes, change on foot, store a hand item or leave the bag in a trunk. |
| [Cop Mode](#cop-mode) | Start a timed patrol, recruit a partner and pull over traffic. |

Jason’s handset also has a [Report app](#report-app). The desktop launcher controls [starting locations and personal vehicles](#starting-locations-and-personal-vehicles).

### Doors and scanner

**Force doors [F]** adds an interaction to nearby doors that the game registers as movable. Face the door and use the prompt to open it. Use the prompt again to close a door you opened. **Melee activation** also lets an in-game melee action trigger the door interaction. A decorative door painted into a building has no movable door for this feature to operate.

**WAiNK unlock [U]** adds **Unlock silently** to Jason’s vehicle scanner. Open the stock WAiNK tile, center the vehicle and hold your aim steady for about a second. Press **U** while the same vehicle is still centered. The game displays the result. A previously scanned vehicle can show the action again when you aim at it.

### Story modules

Enable **Properties**, **Vehicles** and **Contacts** individually. If **Link active save** shows **Unlinked**, select it and confirm to associate the current story save with Fun’s ownership and contacts database. Open **Key Lento** on Jason’s phone to browse the enabled listings, set a waypoint or check something you already own.

| Listing | Default asking price | What you get |
| --- | ---: | --- |
| Capri Bay Villa | $18,500 | Waterfront interior, terrace and a private garage with an open entrance. |
| Casanova Island Villa | $19,500 | A gated property on the Rialto Islands with a villa interior and private garage. |
| Dinka Blista ’85 | $1,500 | A used car offered by Owen Hayes. View and test-drive it at the lot. |

For a villa, follow the waypoint, view the interior and choose **Buy at asking price** or **Make an offer**. Confirm **Pay cash** on site. An owned villa adds a garage waypoint and a sale option. For the Blista, return the car to the lot and get out before confirming the purchase. Its phone entry tracks its last known location, body condition and parking status. You can park it in an owned villa’s garage. **Previous purchases** gives older saves access to the Key Lento Trailer and Willard Center Garage Space if already owned.

With **Contacts** enabled, meet **Nora Alvarez** in Key Lento and exchange numbers. Her contact lets you arrange or cancel a parking-lot meeting and mark it on the map. At a meeting you can offer her a ride if the front passenger seat is free. Owning the legacy trailer also gives you the option to invite her there.

### Wallet

Select **Add cash**, confirm **Add $2,505?**, then resume gameplay. The money goes to the active character’s cash balance. You can use this action without a bank account.

### Phone

Enable **Hitman Crew** here, then call that name from Jason’s **Contacts** in free roam. **Crew equipment** switches between the **Wortham W-10** and the **hunting knife**. Bring **$10,000 cash** to place the call. Collection happens at the end of the encounter.

1. The call records the nearby human NPCs within **65 metres of Jason’s position at call time**. NPCs who arrive later are outside that roster.
2. The crew approaches on foot in a group of up to eight, with a yellow map dot for each member who appears. An indoor call depends on a walkable entrance. Wait for **Give the signal**, then press **G** to start the encounter. Before collection, **Phone → End current call** lets you dismiss the crew.
3. After the encounter, approach the collecting crew member and press **G** at **Pay crew $10,000**. The payment window lasts **30 seconds**. Paying sends the crew away. Missing the window gives a two-second warning before the crew turns hostile.

The signal starts **“Juan Martha” by La Original Banda El Limón** from a fixed point in the game world. Turning the camera changes the stereo position. Walking away or behind an obstruction changes the mix. The track follows gameplay pauses and runs for up to three minutes. To adjust it, set `Audio\Volume.txt` to a percentage from `0` to `100` (default `35`). To use your own track, replace `Audio\Crew.mp3`.

If nobody is in range when you call, the contact ends the call without charging. If all remaining subjects leave the loaded world, the crew waits up to 45 seconds before cancelling without payment. For the result of a particular call, open `Fun-Crew-Hits.log` beside `vodka.exe`. The `unique_npcs_hit` field counts distinct NPCs the game credited as hit by the crew. [Crew log fields](mod/fun/README.md#reading-a-calls-hit-count)

#### Report app

Open **Report** on Jason’s handset, center an eligible civilian and hold **Q** for roughly **0.8 seconds**. Press **P** to send the report when prompted. **R** puts the phone away. You can follow one report at a time.

Dispatch can send one or two patrol cars, depending on available units and road access. Each report rolls a **50% chance of attempted flight**. On the arrest path, the officer attempts to cuff the subject, escort them to the car, open a rear door and wait for them to board before departure. A blocked door can send the pair to the other side. The patrol can stand down if transport stays obstructed.

### Equipment

Stand on foot with space in front of Jason, open **Esc → Fun → Equipment** and select a **Place** entry. Return to gameplay and use the game’s normal pickup interaction on the item beside you. Place one at a time. If the placement prompt asks for level ground, move to a clear patch and select the item again.

| Exact menu entry | Pickup placed on the ground |
| --- | --- |
| **Place sledgehammer** | The large, two-handed sledgehammer. |
| **Place Duke 556** | The Duke 556 rifle. |
| **Place hunting knife** | The hunting knife, also available as a crew loadout. |
| **Place machete** | The long-bladed machete. |
| **Place claw hammer** | The regular claw hammer, a separate pickup from the sledgehammer. |
| **Place Wortham W-10** | The Wortham W-10 SMG used by the crew. |
| **Place Fairview FF-SR** | The Fairview FF-SR sniper rifle in its standard game configuration. |
| **Place syringe** | A recoverable syringe. Press **E** to pick it up. **R** uses it up close. Hold the right mouse button and click the left to throw. |

**Equip syringe** draws or puts away a collected syringe. A hit on an eligible pedestrian requests a 90-second knockout. Getting up is deferred while the game reports the pedestrian as carried or stored.

The last two rows control ammunition for weapons you already own.

- **999 ammo capacity** enables a reserve for each supported ammunition type held by the current character. The 999 limit counts rounds on hand and in reserve together. Weapons that share an ammo type draw from the same pool. Press **F3** to see those two counts and cycle through types. At a supported gun shop, **Fill to 999** or **Buy 50** opens a cash confirmation at **$1 per round**.
- **Refill all ammo** enables the reserve and requests a free refill of all supported ammo pools found in the current inventory. Use it when you already have the weapon and want the refill without visiting a shop.

### Clothing bag

Jason equips the duffel when his story save loads and when he respawns. The bag has **12 garment slots**, **three melee slots** and **one firearm slot**.

| In-game situation | Controls and result |
| --- | --- |
| At Jason’s Keys home or a supported clothing shop | **Pack from wardrobe** lists owned pieces by name and colour. Buying a garment at the regular checkout offers **Pack** for about a minute while carrying the bag. Unpacking leaves the piece in your wardrobe. |
| On foot with the bag | **J** opens the clothing list while you move. **Up/Down** highlights an item, **Enter** wears or removes it, and **J** closes the list. You can change several pieces before closing it. |
| Holding an owned melee item in free roam | Open the list with **J** and press **T** to store a supported held weapon. With empty hands, highlight it and press **Enter** to retrieve it. The pocket is unavailable during missions. |
| Behind a parked car with its trunk open | Press **T** at the **Stow clothing bag** prompt. Return to the same car, open its trunk and press **T** at **Take clothing bag**. Both prompts appear during play. If the vehicle disappears, return to Jason’s home and confirm **Recover at home**. |

The pocket recognises the hammer, sledgehammer, claw hammer, crowbar, baseball bat, knife, hunting knife and machete by name. Save normally to keep the bag with that story save. **B** is a shortcut to the full bag page on foot.

### Cop Mode

In Jason’s free roam, select **Start** to begin a **ten-minute shift** at the station with a uniform and marked cruiser. The upper-left timer tracks gameplay time. **Add Another 10 Mins** extends the current shift. **End Cop Mode** restores civilian duty. Death or a character change also ends the shift.

- **Partner.** On foot, approach an officer and choose **Recruit partner**. The officer follows and uses a free passenger seat. Approach your partner again for **Dismiss partner**.
- **Traffic stop.** While driving the cruiser, press **J** to signal the closest eligible civilian driver within **42 metres** on roughly the same street level. Each driver makes one decision per stop, with an **80%** chance of compliance and a **20%** chance of refusal. A complying driver can stop in the lane when there is no usable shoulder.
- **At the window.** Leave the cruiser and use **Speak with driver**. The six dialogue entries are **Request Driver's License**, **Request Vehicle Registration**, **Ask Questions**, **Issue Warning**, **Issue Citation** and **End Traffic Stop**. A warning, a citation or ending the stop releases the vehicle.

### Starting locations and personal vehicles

On the launcher’s **Play** tab, keep **Continue from save** to start where the game places Jason. For a different arrival, choose **Vice City Central Coast**, **Vice Keys Waterfront**, **Grassrivers**, **Port Gellhorn** or **Mount Kalaga**. Setup also includes ten map-picked locations, from Vice Beach to the Northern Highlands, and preserves an existing custom list. A custom arrival takes effect once the save loads on foot and the destination has streamed.

Fun Garage requests a **Bravado Gauntlet Hellfire** in place of Jason’s **1970 Vapid Ganado** for eligible scripted spawns. It also parks a **Dinka Double-T** near the Keys home or a confirmed custom arrival. Crowded parking triggers another search. Scenes that preload or explicitly require the original truck can still show the Ganado. The garage remembers parking hints under the current Windows account, which can carry over between story saves. [Vehicle and parking details](mod/FunGarage.md)

## Launcher

| Desktop tab | What it controls |
| --- | --- |
| **Play** | Select the profile and starting location for this run and start the game. |
| **Profiles** | Inspect or select **DLSS 2×**, **DLSS 3×**, **DLSS 4×**, **FSR 2×**, **XeSS 2×**, **CPU normal**, **CPU above normal**, **Extra render workers** or **Default streaming**. These are requested settings. The active GPU and runtime determine which modes run. |
| **Sessions** | Reopen a run’s report and CSV from `Desktop\gtv-6.1\Raporty`. Where samples are available, the report includes P95 and P99 frame times. |
| **Route** | Record a driving and walking reference on a separate route save, then compare profiles within the three-hour benchmark series. Route runs use their own start. |
| **Settings** | Set the default profile, auto-start delay and whether to reopen the last tab and session. **Check and apply 1024 MiB** reads the NVIDIA shader-heap profile and verifies the setting after applying it. |

## Installed files

| File in the extracted ZIP | Role |
| --- | --- |
| `Fun 1.7.4.exe` | Launcher and first-run setup |
| `DoorBreach.exe` | Background story controller, save-linked database and optional audio |
| `payload/plugins/Fun.asi` | Native **Esc → Fun** page, wardrobe, phone, equipment and patrol |
| `payload/plugins/DoorBreach.asi` | Doors, scanner, properties, vehicles and other story functions |
| `payload/plugins/FunArrival.asi`, `payload/scripts/FunGarage.luau` | Arrival and garage |
| `payload/plugins/RouteTrial.asi`, `DriveReport.exe` | Benchmark and session reporting |

Setup verifies the two upstream archives and the bundled gameplay files. VISE loads the plugins from the runtime’s `app\plugins` directory. When troubleshooting, open `app\vise.log` and look for `Fun 1.7.4: story plugin ready`. A persistent **Waiting for DoorBreach** message is a reason to check that you launched from Fun and kept the controller beside its EXE.

## Upgrading from a preview

Close the game, extract this release to a new folder and open its launcher. Setup detects the saved runtime and upgrades recognized preview files, including the old timer plugin. It reports a conflict if an installed file differs from both the preview and release copies. Custom runtimes can be selected with `FUN_VODKA_ROOT`.

For a separate installation or local archives, run the following from the extracted ZIP. The target directory should be new.

```powershell
.\Setup-Runtime.ps1 -GameExe 'D:\Games\game_scarlett_master.exe' -InstallRoot 'D:\FunRuntime\VODKA-0.7.5' -ArchivePath '.\vodka-win64.zip' -ViseArchivePath '.\VISE-Runner-Bundle-0.9.1-windows-x64.zip'
```

Graphics setup still needs internet access on first use. The installer records the selected game in `game-path.txt` under the runtime root.

## Building

Run `Build.ps1` for the WPF launcher and report utility. Run `Build-Native.ps1 -Compiler 'C:\llvm-mingw\bin\clang++.exe'` for the gameplay modules and controller. The scripts use the x64 .NET Framework 4.x compiler on Windows. The native build targets x86-64 Windows with LLVM-MinGW and C++20. Use `-OutputPath` with the native build to keep the released binaries intact. To package the built files, run `.\Package.ps1 -DestinationDirectory .\dist`. The version comes from `mod/fun/Version.hpp`.

Gameplay sources are in `mod/fun` and `mod/expansion`. VISE headers and wardrobe support are in `mod/vendor`. The loader and graphics runtimes come from the upstream releases. [VODKA 0.7.5](https://github.com/skuza-oss/vodka/releases/tag/v0.7.5) · [VISE 0.9.1](https://github.com/letilav0/VISE/releases/tag/v0.9.1) · [VISE license](mod/vendor/VISE-LICENSE.txt) · [Gidole font license](fonts/OFL.txt)
