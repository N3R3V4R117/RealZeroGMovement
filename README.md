![Real Zero G Movement. Two explorers floating in opposite directions inside a space station.](docs/banner.png)

# Real Zero G Movement

**Version 1.1.17** by N3R3V4R · Starfield for Steam · Windows x64

Pitch, yaw and roll through 360 degrees in zero gravity. Fly where you look, roll upside down, then lock that angle and strafe along the ceiling. Look controls stay relative to your screen in first and third person. Only the player uses these controls. Companions and other NPCs keep their usual movement.

## Downloads

| File | What to install |
| --- | --- |
| [RealZeroGMovement-1.1.17.zip](https://github.com/N3R3V4R117/RealZeroGMovement/releases/download/v1.1.17/RealZeroGMovement-1.1.17.zip) | The main SFSE plugin and its single-key INI. Start here. |
| [RealZeroGSwitch-1.1.17.zip](https://github.com/N3R3V4R117/RealZeroGMovement/releases/download/v1.1.17/RealZeroGSwitch-1.1.17.zip) | Optional radio for switching modes from Favorites. Requires the main plugin. |
| [RealZeroGMovement-1.1.17-Source.zip](https://github.com/N3R3V4R117/RealZeroGMovement/releases/download/v1.1.17/RealZeroGMovement-1.1.17-Source.zip) | Source for both projects, tests and pinned dependency archives for developers. |

[Release notes and checksums](https://github.com/N3R3V4R117/RealZeroGMovement/releases/tag/v1.1.17) · [Build instructions](BUILD.md) · [Cover poster](docs/poster.png)

## Requirements

- Starfield **1.16.244.0** on Steam for 64-bit Windows
- [Starfield Script Extender](https://www.nexusmods.com/starfield/mods/106) for that game version
- [Address Library for SFSE Plugins](https://www.nexusmods.com/starfield/mods/3256) with `versionlib-1-16-244-0.bin`
- [Microsoft Visual C++ v14 x64 runtime](https://aka.ms/vc14/vc_redist.x64.exe)

Real Zero G Movement works in standard zero-G areas. Let Me Out Spacewalk and CinematicConversationCameraSF are optional.

## Install

1. Close Starfield. Install the main ZIP with your mod manager. For a manual install, merge its `Data` folder with the one beside `Starfield.exe`. Keep any custom hotkey setting when updating.
2. Check that `RealZeroGMovement.dll` and `RealZeroGMovement.ini` are in `Data/SFSE/Plugins`. The main plugin needs no ESM.
3. For a controller shortcut, install the optional radio ZIP and enable `RealZeroGSwitch.esm`. Keep `RealZeroGSwitch - Main.ba2` beside it under `Data`. The 1.1.16 radio works unchanged with this release.
4. Launch through `sfse_loader.exe` or your mod manager's SFSE entry. Enter zero G and press **F8** or use the radio to start rolling.

## Controller shortcut

The optional [Zero-G Mode Switch](switch/README.md) appears under **Inventory → Weapons** when its quest first starts. Add it to Favorites. Selecting it toggles flight mode, then it unequips itself. If you selected it in Inventory, close the menu to resume play.

The switch weighs nothing and uses a separate equipment slot. Its script only unequips the radio. If you drop it, the quest does not replace it on the next load. Outside zero G the radio has no effect on movement.

[See the switch in your inventory](docs/switch.jpg)

## One key for both modes

Each fresh entry into zero G starts with normal strafing. **Press F8** to enable free rotation. Left and right now roll.

**Press F8 again** to lock your current angle. Left and right strafe again, and your screen's up direction becomes your local vertical. You can still look around, aim, thrust, ascend and descend. For example, lock while upside down and you can move along the ceiling.

You can switch back and forth at any angle. Switching keeps your view in place. Holding the key switches once. Use the key during normal gameplay with menus and free-look closed.

### Change the key

Close Starfield and edit `Data\SFSE\Plugins\RealZeroGMovement.ini`. The file has one setting.

```ini
[Flight]
ToggleModeVK=119
```

Replace `119` (F8) with a decimal Windows virtual-key code, such as `118` for F7. Choose an unused key. Restart through SFSE. Set the number to 0 to disable the key if you use the separate Favorites item.

## Free rotation controls

| Action | Keyboard and mouse | Controller |
| --- | --- | --- |
| Look around | Mouse | Right stick |
| Roll | A or D | Move the left stick left or right |
| Thrust forward or backward | W or S | Move the left stick up or down |
| Strafe | Hold Sprint or Left Alt and press A or D | Hold Sprint and move the left stick sideways |
| Thrust up or down | Hold Left Alt and press W or S, or use the usual zero-G controls | Usual zero-G controls |
| Orbit in third person | Hold Toggle POV and move the mouse | Hold View (Select) and move the right stick |
| Level your roll in free rotation | Home | Roll manually or use Home on a keyboard |

With the angle locked, use the regular zero-G controls. You can strafe without Sprint, and Home leaves your angle locked.

In free rotation, the game uses your mapped movement and Sprint controls. With the default controller layout, hold the left stick button to strafe. Release Sprint while holding sideways input to resume rolling. Holding Sprint still allows forward thrust. A full roll takes four seconds at the default speed.

## Flight and cameras

- **Interactions** keep your angle through storage, looting, data slates and terminal menus.
- **Pack jets** fire on the opposite side during a roll or strafe in third person. Smaller inputs still move you. The stock strafe effect starts above 40% sideways input. Packs need the matching outlets.
- **Aiming** follows the rotated view in first and third person. Starfield calculates impacts and grenade physics. Standard grenade throws use your flight direction. Custom weapons, effects and throw scripts may behave differently.
- **Free-look** lets you orbit without changing your flight direction. Release the button to return to that direction. Tap to switch perspectives.
- **Third-person distance** stays consistent as you look up in open space. You can still zoom. Aiming and nearby surfaces can bring the camera closer.
- **Pause and Photo Mode** preserve your character's rotation. The photo camera can move independently.
- **Gravity returning** turns you upright over a fraction of a second. Normal controls and falling resume immediately.

## Conversations

In zero G, ordinary interactions with living characters use Starfield's standard activation distance, including for companions. Scanner actions, companion commands, scripted conversations and normal gravity keep their usual rules.

The standard conversation camera keeps your tilt while Starfield frames the speaker. With CinematicConversationCameraSF enabled, that mod controls the shot, including roll, zoom, transitions and who appears on screen. Real Zero G Movement leaves its settings untouched.

## Saving and loading

Save normally while floating. Loading a matching save restores your saved mode and angle, even if you saved in free rotation. The plugin stores your movement mode, local pitch, flight direction, roll and position in a small companion file under `Documents\My Games\Starfield\Saves\RealZeroGMovement`. The game save stays unchanged. Free-look does not change your saved heading. Matching zero-G companion files from 1.1.13 and earlier restore free rotation. Press your key or use the radio once to lock the saved angle and strafe. Valid 1.1.14 saves that used the old upright mode now start locked at the saved view.

**Back up that folder with your saves.** A matching companion file restores the view when the player and camera are available. The plugin only corrects position when the loaded location is close enough to the saved one. Starfield controls perspective, zoom, animation and velocity. If the file is missing or invalid, Starfield handles the load.

## Removal

If you use the radio, disable its ESM and BA2 together. For a clean rollback, return to a save from before enabling the add-on.

Close Starfield. Remove the mod through your mod manager or, for a manual installation, remove the plugin DLL and INI from the SFSE plugins folder. Keep your save companions if you plan to reinstall.

## Building and reporting problems

See [BUILD.md](BUILD.md) for the C++ plugin, optional Papyrus quest and offline checks. To request compatibility with another mod, [open an issue](https://github.com/N3R3V4R117/RealZeroGMovement/issues) with its link, your game version, camera view and steps to reproduce the issue.

## Credits

The plugin uses CommonLibSF, commonlib-shared and spdlog. See [third-party notices](licenses/) and [source revisions](BUILD.md#source-dependencies).
