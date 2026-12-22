# Zero-G Mode Switch

Optional controller shortcut for Real Zero G Movement. The quest grants a weightless radio that can be assigned to Favorites. Selecting the radio in zero G toggles between free rotation and a locked angle. The script unequips the radio and leaves the player's weapon and grenade slots alone.

## Building the add-on

Use the Starfield Creation Kit tools and Python 3.9 or newer. See the [build instructions](../BUILD.md) for the Papyrus import path and command line.

- `RZG_SwitchQuest.psc` is the Papyrus quest source.
- `build_records.py` generates and checks the small master.
- `build_switch.ps1` compiles the quest and builds the archive.

Keep the generated `RealZeroGSwitch.esm` and `RealZeroGSwitch - Main.ba2` together. The base game provides the radio model. The main plugin supports the keyboard and console command without this add-on.
