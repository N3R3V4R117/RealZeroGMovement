# Real Zero G Movement

**1.1.28** by N3R3V4R for Starfield 1.16.244.0 on Steam (Windows x64)

A player-only SFSE plugin for full pitch, yaw and roll in zero gravity. Fly in the direction you look, lock your angle and strafe along a wall or ceiling. The plugin supports first person, third person and aiming down sights.

This repository contains development source. The GitHub source ZIP does not include a compiled plugin or installable mod.

## Source code

- [src](src/) contains the C++ plugin and x64 assembly helpers for flight, cameras, weapon effects and saved orientation.
- [Data/SFSE/Plugins](Data/SFSE/Plugins/) contains the default INI.
- [switch](switch/) contains the optional Zero-G Mode Switch quest and build tools for controller users.
- [tests](tests/) contains the offline test suites and local runtime checks.
- [Integration.md](Integration.md) describes the [read-only geometry interface](include/RealZeroGMovement/GeometryHooksV1.h) for other SFSE plugins.

## Building

Follow [BUILD.md](BUILD.md) for the exact CommonLibSF, commonlib-shared and spdlog revisions, compiler settings and verification steps. Use an x64 MSVC developer prompt with C++23 preview support and MASM.

- `build.cmd` builds `Data/SFSE/Plugins/RealZeroGMovement.dll` and runs the offline tests.
- `build.cmd test` runs the C++ tests without building the plugin.
- The [optional radio](switch/README.md) has a separate build using the Creation Kit tools.

To run the plugin, use the matching Starfield Script Extender (SFSE), Address Library for SFSE Plugins and Visual C++ x64 runtime. The core plugin works independently of Let Me Out Spacewalk.

## Controls

Enter zero G with normal movement. Press **F8** or enter `RZGToggle` to enable free rotation. Use **A/D** or the left stick to roll. Hold **Sprint** to strafe. Toggle again to lock your current angle and resume normal strafing.

## Compatibility

The plugin uses the firing point selected by Starfield to align standard sights, muzzle flashes and trails during rotation. Custom firing scripts and effects can require separate support. Starfield still handles recoil, spread, collision and damage.

If a startup check detects a conflict, the plugin can skip an optional feature and report it in `Documents\My Games\Starfield\SFSE\Logs\RealZeroGMovement-errors.log`. Include the relevant log lines, game version, perspective and weapon when reporting a problem.

Upstream dependency notices are in [licenses](licenses/).
