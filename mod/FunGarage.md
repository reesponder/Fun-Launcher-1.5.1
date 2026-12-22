# Fun Garage for Fun Arrival 1.7.3

Start Fun normally with Continue from save or one of the five destinations. No extra executable, key or console command is required. Route Trial does not activate the garage.

## Vehicles

| Vehicle | Catalog ID | Role |
| --- | --- | --- |
| Bravado Gauntlet Hellfire | gauntlet4 | Replacement for Jasonâ€™s 1970 Vapid Ganado |
| Dinka Double-T | double | Second vehicle at home or the confirmed destination |

The module waits for Jason, streamed ground and control. It searches up to 21 metres from a parking anchor. It rejects steep slopes, standing water, road lanes and nearby vehicles or people. If parking is crowded it retries. Riding away does not summon a second copy while the first vehicle is still loaded.

The two home anchors cover Jasonâ€™s Keys house and the parked truck location recorded on this PC. A successful custom arrival moves the garage for that run. A failed arrival keeps the ordinary home logic. After Jason drives and parks a vehicle, the module stores a position hint in `%LOCALAPPDATA%\FunGarage-gauntlet4-v1.txt` or `%LOCALAPPDATA%\FunGarage-double-v1.txt`. These files are shared by local saves under the same Windows account. They contain coordinates only. Loading a different story save may therefore offer the same cars near the last parking spot. The module does not edit story saves.

## What changes in the game

The VISE Luau vehicle filter requests an alternative model during matching script-thread spawns. It checks the incoming and original models, Jasonâ€™s state and proximity to his home, his last car, the initial spawn or the active scene. The callback has no owner identifier. Proximity is a heuristic. Requests from other mods and unrelated traffic outside those conditions pass through unchanged.

When a car has already streamed, the garage can provide a separate Hellfire. In free roam, the garage can hide an unoccupied Ganado in the recorded personal parking spot or a marked Ganado on a known driveway. It restores the original collision and freeze state when the story needs the truck. If the title supplies a personal marker, the garage asks the map to attach it to the replacement. The module restores that pickup when the context changes. It never deletes a story vehicle. Preloaded vehicles, missions that insist on the original truck, scenes that bypass scripted spawns and pre-rendered footage may still show the pickup. Native ownership, tracking, locks and ignition flags do not guarantee registration in the story garage or persistent insurance.

The launcher also reads up to ten named waypoints from the runtime’s `app/plugins/FunStartingLocations.tsv`. Each row has a consecutive slot number, X, Y, Z and display name separated by tabs. The arrival checks ground near the recorded height before revealing the location. Car and motorcycle icons use the native map and radar. Each vehicle has one parking marker. Taking a seat hides it, and getting out restores it at the vehicle’s current position. The garage confirms removal through a world-coordinate lookup and retains the marker ID across plugin reloads in the same game session.

## Diagnostics

Read `app\vise.log` after launching. Search for `Fun Garage:`.

- `scoped vehicle filter online` confirms registration of the Luau callback.
- `requested Ganado -> Gauntlet Hellfire` is a request. Only `model replacement confirmed` means the matching entity was found.
- `parking spawn confirmed` identifies an independently created parking vehicle.
- `no safe space yet` means the search will retry.
- `one or more ownership calls unavailable` means the VISE host rejected at least one call.

## Development

The normal Fun launcher build compiles FunArrival.cpp, including FunGarage.hpp. Run Install-FunGarage.ps1 with the game closed to publish the ASI and FunGarage.luau and verify the Luau runtime from the local VISE 0.9.1 bundle. Test-FunGarage.ps1 accepts -Luau with the path to the official Luau CLI. Add -Installed to test the installed runtime and callback. These checks cover plugin registration and the model selection interface. They do not execute gameplay, pathfinding or cinematics.
