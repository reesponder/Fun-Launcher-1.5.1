# Fun · Story Mode

### Menu and syringe

Open **Esc → Fun**. The main sections use a left-hand stack of wide tiles. Use the arrow keys to browse, **Enter** to select and **Esc** to go back. Reopening a section restores its highlighted row. The clothing bag, traffic-stop conversations and confirmations continue to use game dialogs.

Choose **Equipment → Place syringe**, resume play, approach the item and press **E**. Jason equips it immediately if his hands are free. **Equip syringe** in Equipment or the syringe row in the **J** bag browser lets you draw it again. Its quantity belongs to the current story save.

With the syringe equipped, press **R** near a pedestrian in front of Jason, or hold the **right mouse button** to aim and click the **left mouse button** to throw. A missed reach retains the item. A thrown syringe that lands on an accessible surface can be collected again. A successful hit requests a 90-second knockout for a regular pedestrian. The game supplies its carry and trunk interactions where available. If the pedestrian is still being carried or stored at the end of the timer, the mod defers getting up until release.

### Cop Mode

Open **Esc → Fun → Cop Mode → Start** in Jason's free roam. The game places Jason at a police station, dresses him and makes a marked patrol car available. The upper-left timer counts down ten minutes of gameplay. **Add Another 10 Mins** adds ten minutes per press. **End Cop Mode** returns Jason to civilian duty. Death or a change of player also ends the shift.

On foot, approach a police officer and use **Recruit partner**. The assigned partner follows on foot and boards a free passenger seat. Approach the partner to dismiss them. The patrol car can also be used alone.

**Press J while driving a police cruiser** to signal the closest vehicle with a civilian driver within 42 metres, on approximately the same street level. A complying driver tries to pull over and brakes in the lane if the shoulder is unavailable. The driver makes a single decision per stop (80% comply, 20% refuse). Once stopped, leave the cruiser, approach the driver's window and use **Speak with driver**. Ask for the license, registration or an explanation. Issuing a warning or citation releases the vehicle. **End traffic stop** also releases it. The on-screen interaction control works alongside **J**.

Under **Equipment**, **Machete**, **Claw Hammer**, **Wortham W-10** and **FF-SR Sniper** place individual game collectibles near Jason. Use the normal pickup prompt. The sniper uses its standard configuration.

### Jason's clothing bag

Jason equips the clothing bag when his story save loads and when he respawns. Its contents come from that save, including when the previous vehicle is gone. During play the bag stays where you put it until you retrieve it or respawn. Open **Esc → Fun → Clothing bag**, or press **B** on foot. At Jason's Keys home or a catalogued clothing shop, **Pack from wardrobe** lists owned pieces by name and colour. Buying clothes still uses the stock checkout. A new wardrobe acquisition also offers **Pack** for a minute while Jason carries the bag. The bag has twelve slots. Packing or unpacking does not remove ownership from the stock wardrobe.

In free roam, press **J** to open or close the bag while moving. **Up** and **Down** move the highlight through the packed clothes and weapons. **Enter** wears the selected garment, takes it off if already worn, or retrieves the selected weapon with a free hand. The worn indicator reflects Jason's current outfit.

Hold a melee weapon or a firearm and use **T · Store held weapon** when it appears. The bag has twelve garment slots, three melee slots and one separate firearm slot. It keeps the original weapon's inventory identity across transfers. With empty hands at an open stationary trunk, **T · Stow bag in trunk** puts the whole bag away. Press **J** there to take it back.

Use **Wear or remove a packed item** in the field. Jason wears a gym duffel across his back. It follows his torso on foot, hides while seated and returns when he gets out. Open a parked car's trunk and stand behind it to stow or retrieve the bag. The normal gameplay prompt and the bag page both lead to the action. If the stored car disappears, Jason's home offers recovery with confirmation. Save normally to keep this bag with this story save.

WAiNK displays **U** for **Unlock silently** after a stable vehicle scan. The crew payment hint uses **G**. The report hint uses **P**. These keyboard labels match the keys handled by Fun. WAiNK now requests **Unlock silently** from the game's prompt manager after a stable vehicle scan. The mapped game button and the original **U** shortcut both work. Report uses the same native prompt system.

The named clothing catalog and the live appearance call come from [VISE](https://github.com/letilav0/VISE). The vendored source and its MIT license are in `vendor/VISE09/vise-menu`. Clothing store coordinates are from the VISE world POI catalog, credited there to shyncf-source/gta6-runtime-hashes.


Open **Esc → Fun** for Doors & scanner, Story modules, Wallet, Phone and Equipment. Use Up and Down to move, Enter to select, and Back to return. The desktop launcher starts the DoorBreach controller with the game. Starting DoorBreach.exe manually still opens the desktop interface.

## Hitman Crew

Each call shuffles 12 civilian character models for the eight crew slots. The game supplies each model’s own face and outfit. A model that fails to stream or registers as a police officer is skipped. Confirmed models appear in `vise.log` under `Fun crew cast`. The selection uses the game’s named heads and clothing kits. [Asset names](https://github.com/rpfexplorer/ViceViewerVI/blob/main/src/names.txt.gz) · [Clothing catalog](https://github.com/ACDevkit/Kerosene/blob/main/tools/re/wardrobe_audit/npc_kit_items.json)

Call **Hitman Crew** from Jason's Contacts in story free roam with at least $10,000 cash. The call takes one snapshot of human NPCs within 65 metres of Jason. The mod uses the game's area query when available and supplements it with the nearby-ped list. The session log records which query ran. The radius applies at call time. Later arrivals do not join the list.

Eight crew members approach on foot. Each spawn is requested separately on exterior ground outside the camera view, usually about 100 metres from the call. A yellow map dot attaches to each confirmed actor. For an indoor call, the approach can follow the last observed exterior position and a short sequence of positions Jason actually walked through the entrance. A working pedestrian route in the game is required. Once the surviving crew members reach Jason, press **G** at the prompt to give the signal. To dismiss the crew before collection, choose **Esc → Fun → Phone → End current call** and confirm.

The encounter keeps the original NPC handles as they move. The native combat and aiming tasks control the actors. The W-10 can use a supplemental game projectile after a stalled weapon task, gated by line of sight, the equipped magazine, the aiming pose and target alignment. Recoil belongs to the game's weapon animation. A hit is counted only when the game attributes damage. If all remaining subjects disappear from the loaded world, the call waits for them and then ends without payment if they remain unavailable.

The soundtrack starts on the signal, from a fixed point beside the arriving crew. The desktop controller plays the local MP3. The game camera supplies the listener direction and position. Distance, stereo balance and a world-geometry obstruction check shape the mix. The track lasts up to three minutes and follows gameplay pauses. The maximum level is half the previous one at the same setting in `Audio/Volume.txt`.

After completion, pay one crew member **$10,000** with **G** within 30 seconds. On payment the crew leaves on foot. A missed payment gives a two-second warning. The plugin load message includes the same version shown on the Fun home page.

### Reading a call's hit count

Open `Fun-Crew-Hits.log` beside `vodka.exe` and look for the last `Fun hits summary`. The file keeps previous runs. Each record includes a UTC timestamp, process ID and call number. The same events appear in the session's `vise.log`.

- `unique_npcs_hit` counts distinct ordinary human NPCs for which the engine attributed damage to a member of this crew during the encounter. One NPC counts once, including when several crew members hit them. The player and the crew are excluded.
- `crew_target_pairs` counts distinct combinations of crew member and victim. A confirmation with `new_target=0` means a second or subsequent crew member was credited for a victim already counted.
- `roster` is the number of NPCs in the snapshot. `observed_dead` records how many the game confirmed dead, regardless of cause. `status=unresolved` means that the remaining NPCs were unavailable for 45 seconds.
- `status=completed` closes the count after the encounter and a short wait for pending impacts. `status=interrupted` reports the confirmed total if the call ends early. Each confirmation is flushed to disk, so the latest total remains available even if the game exits abruptly.
