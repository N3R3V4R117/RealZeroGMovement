# Real Zero G Movement 1.1.28 development notes

Target Steam Starfield 1.16.244.0 x64. The core is independent of the optional Creation Kit item. Keep the executable and Address Library checks in sync if porting to a later build.

## Source dependencies

Fetch the revisions below from their upstream repositories. License and exception notices are in [licenses](licenses/).

| Project | Revision | Build location |
| --- | --- | --- |
| [CommonLibSF](https://github.com/libxse/commonlibsf) | `6eeb9e60590db21b6f983d487b6b2d51a0fb6726` | `%COMMONLIBSF_PATH%` |
| [commonlib-shared](https://github.com/libxse/commonlib-shared) | `5470284e964d5510aa001dca3e0bb5548b6356a4` | `%COMMONLIBSF_PATH%\lib\commonlib-shared` |
| [spdlog](https://github.com/gabime/spdlog) | `v1.16.0` | `%SPDLOG_PATH%` after building |

Check out both CommonLib revisions before building. Compile in release mode for x64. The spdlog xmake configuration enables wchar and std_format and disables header_only. Point `SPDLOG_PATH` at the built package prefix. The plugin disables SFSE log initialization. Its save companion files store the player's pose.

## Compile

Use an x64 MSVC developer command prompt with C++23 preview support and the x64 assembler (ml64.exe). The release build used Visual Studio 2026 Community. Build [CommonLibSF](https://github.com/libxse/commonlibsf) with its [commonlib-shared](https://github.com/libxse/commonlib-shared) submodule in release mode. Use the matching headers and the dynamic MSVC runtime. The tested CommonLibSF snapshot defines `RUNTIME_SF_1_16_244` and Address Library v5. Set these environment variables if your build directories differ from the defaults in build.cmd.

| Variable | Expected directory |
| --- | --- |
| COMMONLIBSF_PATH | CommonLibSF source root, including lib/commonlib-shared |
| COMMONLIBSF_LIB | Folder containing commonlibsf.lib and commonlib-shared.lib |
| SPDLOG_PATH | spdlog 1.16.0 prefix containing include and lib, built with std::format, wchar support and /MD |

```bat
build.cmd
```

This builds the DLL in Data\SFSE\Plugins, regenerates checksums.json and runs offline suites for flight, callbacks, console commands, INI handling and saved poses. Run `build.cmd test` to run the C++ tests independently. The build never deploys the mod.

## Verify

Run these checks from the source folder after building. The Python test needs pefile. Supply the Starfield game folder as an optional argument to the Python script if using a different Steam library.

```powershell
powershell.exe -NoProfile -ExecutionPolicy Bypass -File .\tests\control-tests.ps1
powershell.exe -NoProfile -ExecutionPolicy Bypass -File .\tests\upgrade-tests.ps1
python tests\verify_runtime.py
powershell.exe -NoProfile -ExecutionPolicy Bypass -File .\control.ps1 -Mode Validate
```

For a manual 1.1.2, 1.1.2.2, 1.1.3, 1.1.4, 1.1.5, 1.1.6, 1.1.7, 1.1.8, 1.1.9, 1.1.10, 1.1.11, 1.1.12, 1.1.13, 1.1.14, 1.1.15, 1.1.16, 1.1.17, 1.1.18, 1.1.19, 1.1.20, 1.1.21, 1.1.22, 1.1.23, 1.1.24, 1.1.25, 1.1.26 or 1.1.27 installation, run `powershell.exe -NoProfile -ExecutionPolicy Bypass -File .\upgrade.ps1 -Mode Validate` to check the existing DLL without writing to the game directory. With the game and loader closed, use `-Mode Install` to upgrade. The script backs up the installed DLL. It replaces an older known stock INI with the current two-setting INI and saves the old file as `RealZeroGMovement.previous.ini.bak`. It leaves the 1.1.18 through 1.1.27 defaults, custom settings and missing INIs alone. Keep this build folder, its manifest, the upgrade receipt and the DLL backup together. Run the same script with `-Mode Rollback` from that folder to restore the prior DLL and any stock INI changed by the upgrade. The backup is `RealZeroGMovement.previous.bak` and the receipt is `RealZeroGMovement.upgrade.json`. Use a separate directory for any subsequent builds.

The optional `control.ps1` helper supports fresh installs and removal using its own receipt. The public mod archive needs neither script. Mod manager users should always update and remove the plugin through their manager.

The installer and upgrade suites use temporary mock game folders under tests. The callback executable runs the plugin input, menu, world and skinning callbacks with synthetic engine objects. Only the in-game flight test can establish whether each visible mesh uses the expected root and renders correctly.

## Muzzle flash placement in 1.1.28

The two callers at 0x1B370E8 and 0x1B37429 use the same native solver (104906). The first caller updates the flash root and its light. The second builds the 64-byte particle transform. After the game solves each, compare the actor, handle at +0x88 and retained socket at +0x68 to the current player and perspective. Rotate the result with the same motion as the sight socket. A valid projectile basis selected by the +0x99 flag already includes the launch adjustment. Keep those axes. A mapped cross-cell result skips the projectile branch and needs its own mapped rotation.

Some particles attach to a dedicated BSValueNode at +0x60. Verify the class, shared parent and copied local pose. During the 0x1B36AB7 refresh call, give this node the corrected local pose until the native tree update finishes, then restore it if still owned and unchanged. A primed particle can also sample its world pose before that update. Always compute from the game-selected socket. Leave the socket, bones, trajectory, hit and global particle routines alone. The attached particle path can fall back independently if it conflicts with another plugin.

The callback fixture exercises independent spawn and refresh solves, pitched rolls in three views, changing sockets, moving eyes, attached particle placement and restoration, cross-cell conversion and native fallbacks. These checks cannot establish final on-screen alignment for every weapon or third-party effect.

## Projectile visuals in 1.1.27

Only the active player's tracer model and its particle draws change. Skip the projectile-owned origin branch (+0x1F8 bit 29) because the launch has already been rotated. The Spacewalk display point call at 0x1B07783 remains independent. The first-person call at 0x1B077CA uses the original lens on the original arguments. When it reports a field of view conversion, use the same lens on a private rotated sample. Apply only the difference between those results to the matching display. A conflicting lens hook drops the first-person feature independently.

The raw-socket contact direction has a distance at +0x20C. The physical travel length at +0x224 can differ. Preserve the original contact point for discrete hits. When the contact range is unavailable use the previous travel estimate. Continuous projectiles (base +0x178 bit 12) and misses supply an existing firing vector, so move the visual start without bending that vector. The active arm or body, frame generation, shooter, projectile, form and model identify each animation. Four recent entries per bucket keep overlapping trail updates separate.

The animation computes its own axis and range. Recover progress from the current sample on that segment and place it on the corrected display line before the game publishes its world transform at 0x1B085C8. The later scale reader at 0x1B085D8 remains native. Leave simulation points, interpolation data, scale, firing mechanics and the visible laser routine intact.

The tests cover the two assembly bridges, varying lens projection, 25 independent sockets, repeated shots, conflicting plugins, missing contacts, unequal model and animation axes, and simultaneous form IDs sharing low bits. Live in-game verification is still required.

## Native gun handling during rotation in 1.1.26

The player-only weapon sight call at 0x1A81AF5 passes raw socket XYZ to the native solver (ID 107244) before 0x1A81B02 writes the socket pose and 0x1A81B10 updates lasers. Pass the transformed position to the solver and return the resulting direction in the original rig's coordinates. The normal visual and firing transforms then map the answer back once. Preserve the game's target and its fallback when the target is behind the gun. Skip this adapter if either set of launch hooks fails validation.

The final barrel update at 0xAA5E2C can overwrite both launch values after the initial weapon setup. ID 81753 supplies the raw weapon forward vector to ID 81924, which applies its per-barrel pattern. The bridges at 0x129A71F and 0x129A766 pass the current request in RDI and retained child in RBX to the callbacks. They transform that completed direction and the matching XYZ before the original angle reader and Location constructor (ID 36277). The angle comes first here. Require the same request, child, full index, generation and point. Each pair uses one pose, keeps no live reference, and forwards each call once. No scatter or spawning function is replaced.

The two launch pairs validate separately. The log identifies a skipped pair and the dependent sight correction. The trail check retains the projectile flag branch and CALL opcode at 0x1B07783, allowing the existing Spacewalk V66 display-point destination. It verifies all three RZGM trail call sites separately. No Spacewalk code or files are required for gameplay.

The callback tests simulate normal, rear and off-center targets at multiple distances and compare the resulting laser against both actual bridge pairs. The tests include first person, iron sights, third person, vertical aim, rolls crossing 360 degrees, inverted views, third-person floor clearance and 25 distinct barrel samples per pose. A second sweep pans and pitches the view while rolling through each degree in both directions. The tests use engine doubles. Confirm actual MagPulse impact groups in game with a full spin in both directions.

### Initial muzzle and activation

Fresh zero G starts with weapon rotation off. Free rotation enables it. Switching back to strafe at a tilt preserves the rotated horizon. A restored lock uses the saved view with its normal look pitch removed to recover the local vertical. This requires no save or INI changes.

The native weapon request at ID 105062 reads the retained muzzle socket at +0xB0 and +0x90. The position call at 0x1B52B29 passes a private XYZ copy to the original Location constructor (ID 36206) with the same cell and result destination. The direct-fire call at 0x1B52F22 converts the original forward vector using ID 107238. The two wrappers add the request in R9. Both must validate and install before either may apply a rotation. On conflict the original inputs pass through and startup logs the unavailable feature.

The rotation uses the animated eye in first person and the body pivot and lift in third person. The launch point stays in the gameplay scene. Native crosshair and alternate-origin calls at 0x1B53009 and 0x1B52D73 already use the composed camera and remain unhooked. Neither the shot nor the sight samples a separate focus depth. Downstream scatter at 0xAA5BDF, grenade handling and the engine's own projectile processing remain separate.

The visual sight callback rotates each socket independently without traversing a sibling array or centering a group. The shot tests cover off-axis muzzle directions, separate barrel positions, both assembly bridges, inactive flight, locked angles, iron sights, vertical views, inversion, camera changes, EVA staging and native fallbacks. Sight tests include a full MagPulse roll and patterns from 1 to 72 emitters, including divergent rays. Confirm visible effects and actual impacts in the game with the desired load order.

## Sharing game callbacks in 1.1.22

When a supported virtual slot already points into another loaded SFSE plugin, keep its module resident. Validate both the callback and the plugin entry point as executable image code. Install only if the observed slot is unchanged. For player input only, a single unconditional jump in a private trampoline page can resolve to the retained image function. Check the jump again before claiming the slot. Loading order still matters. No later callback is forcibly replaced.

The shared NiNode callback passes the live arguments to its predecessor and preserves the result. Same-node reentry can reach the native routine once. Nested child nodes have independent calls. Separate native paths for BSFadeNode, dialogue and particles never invoke the NiNode predecessor. A shared NiNode handler or a missing primary bounds correction disables the V1 report. Its public header and contract are unchanged.

Dedicated bounds code is optional. Shared layout, skin, rigid submission and traversal checks still gate startup. Each mesh class keeps a foreign bounds handler untouched. If a plugin owns BSParticle world composition, the independent manager update can still run after class and code checks. Animated X, Y and Z channels each retain their own reader and native fallback.

The offline suites simulate direct predecessors, input stubs, nested calls, unknown handlers, changed slots during installation and partial fallback. In game, check roll and perspective changes near walls with your other mods enabled, then test pack jets, gear visibility, NPCs and docking. A successful callback check cannot establish how a third-party plugin behaves at runtime.

## Startup reports in 1.1.21

Optional checks and unsuccessful hook installations report the missing feature. A failed parent check describes the dependent features in one line. Independent checks still run. The supported external dialogue handoff and a compatible predecessor in the player input chain remain silent. No compatibility setting is required.

The log owns the UTF-8 DLL basename when a known callback, direct branch or supported single jump through a trampoline resolves to another executable image. A group of checks can report the first identifiable destination. This is a snapshot at startup. With an unknown target, the feature offset is a reference for that code path and may differ from the changed instruction. Only the first message for each source and reason is retained per game session.

The build runs the DLL resolution and startup fallback suites with the other offline tests. The fallback fixture compiles the optional installation block from src/plugin.cpp with simulated game addresses. It checks which writes were attempted, which messages were logged and which features stayed quiet. In-game testing is still needed for each load order.

## Compatibility changes in 1.1.20

Starfield Engine Fixes 20.4 and 20.7 for 1.16.244 contain a CameraActorCollision installer for the same call at 0x1E99123 that 1.1.19 checked and wrapped. Their archived settings enable this fix. When that call changed first, the old combined display check aborted all movement. This is static evidence from the two archives. It does not identify the exact builds or settings used by players reporting failures.

The four camera sweeps now have an independent preflight. Publish the resolver only if all four succeed. A partial set forwards native calls. The supplemental check uses the comparison at 0x1E99111, after smoothing and before the contact dispatch. The bridge saves live registers, passes R14, and repeats the original comparison for SETNE. The contact call, its destination and its arguments are left alone. A separate conflict at the comparison only drops the supplemental check. If the sweeps cannot be installed, skip the dependent zoom and height adjustments as well.

The input slot can retain a direct predecessor in a loaded SFSE DLL with executable image code. Forward the original arguments before remapping player input. Nested dispatch through the same slot cannot reapply a toggle. An unrecognized target blocks startup. In 1.1.20 the scene and palette callbacks required their native destinations. Dynamic and legacy bounds, particle effects, beam records and trails are checked independently. A trail group becomes active only after all three calls succeed. No private beam or skin sample is handed to an unknown predecessor.

When an external dialogue camera is selected by DLL name, SFSE plugin name, or `ExternalDialogueCamera=1`, leave the conversation lens call alone. If another mod owns the call, keep its framing. CCC settings polling applies only to the standard installed lens path. The V1 geometry export, save format and optional switch item are unchanged.

### Verification in game

1. With Starfield Engine Fixes enabled, enter an ordinary zero-G room, switch modes with F8 and `RZGToggle`, then roll near a wall and floor in third person. Check that the camera stays clear while another actor crosses the view.
2. Enable Toggle Dialogue Camera. Start a conversation at a bank, change perspectives twice, exit in the other perspective and verify that flight resumes at the original angle. Repeat with both mods enabled.
3. Aim a standard laser and a Magshear at a wall. Check the emitter positions at 0, 90 and 180 degrees in both perspectives and while aiming. Verify that impacts remain under native control and a nearby NPC's sight is unchanged.
4. Check the error file timestamp and any skipped features. Test a locked-angle save and a gravity exit. With Spacewalk installed, also check the V1 route and docking extension in EVA.

## Geometry compatibility in 1.1.19

See [Integration.md](Integration.md) for the reusable header and the Spacewalk integration steps. The read-only `RZG_QueryGeometryHooksV1` export identifies the installed `NiNode + 0x278` world and `BSGeometry + 0x270` bounds hooks, their native targets and their forwarding contract. A consumer should validate both live slots against this information and the supported Starfield runtime. Never assume a specific DLL build or internal callback offset.

Once installed, these hooks remain queryable in free rotation and normal strafing. Non-player objects retain native world and bounds processing. Spacewalk V64 needs a separate change to consume this API. Docking tube collision is outside this update.

## Console switching, error handling and roll drift in 1.1.18

The native parser looks through the live script and console tables. On 1.16.244 the console has 0x249 records and the script table has 0x3CA. Check both names in both tables. Use only the unclaimed console opcode 0x1B5 with the verified unused name, compiler and eight-argument ABI. Keep the original opcode, compiler and flags. A collision disables the console command alone.

The handler queues one toggle for the player, cell, native handle and reset generation. Consume it alongside the radio and key on the first stable gameplay tick after the console closes. The SFSE task prints the result and expires a blocked request. Do not carry pending switches through a load or through gravity. A missing or malformed key falls back to F8. An intentional zero disables only keyboard activation.

Only failures go to RealZeroGMovement-errors.log. Input and equip callbacks queue fixed messages. The SFSE task writes distinct errors and startup failures are flushed immediately. No flight sampler or regular CommonLibSF log is active.

Free rotation integrates a quadratic decay after roll input falls. The maximum extra angle after release equals the current angular speed times one third of the drift duration. Taps shorten the duration. Drive the pack outlets with commanded input only. Clear the decay when suspended, restoring a pose, changing mode or leaving zero G.

For live verification, try RZGToggle twice with the hotkey disabled and the radio absent. Repeat while banked, then try outside zero G. Check the console response after closing and reopening it. Verify that the jets stop at release and the view coasts slightly in both directions. Repeat with RollDriftMilliseconds=0. Confirm a menu or load cannot restart an old roll.

## Normal movement on entry in 1.1.17

A new flight starts in normal mode. The initial look elevation sets the bounded pitch so the room stays level during a turn and vertical thrust follows the room. The first key or item activation enables free roll. Locking again uses the current screen up as the new local vertical. If zero G resumes during the return to gravity, normal movement starts at the visible angle.

A verified save restore initializes the session before fresh entry runs. Keep the decoded mode and pitch, including free rotation in older records. Test both saved modes and a fresh start with no companion file. Repeat in first person, while aiming and in third person. The radio plugin and archive are byte-identical to 1.1.16.

## Optional switch in 1.1.16

The SFSE build above supplies both keyboard and item support. To build the separate item archive use the Starfield Creation Kit tools and Python 3.9 or newer. Pass the absolute path to the CK Papyrus import directory containing Actor.psc and Starfield_Papyrus_Flags.flg. Use -Game to specify a different Starfield installation and -Python to select the Python executable.

```powershell
powershell.exe -NoProfile -ExecutionPolicy Bypass -File .\switch\build_switch.ps1 -Imports "C:\path\to\CK\scripts"
python tests\verify_switch.py
```

The builder compiles the quest, creates the uncompressed general BA2 with Archive2, extracts it again, checks the bytes and inspects the disassembly. It builds three small-master records and checks their field layout. Package Data\RealZeroGSwitch.esm and Data\RealZeroGSwitch - Main.ba2 together. The base game provides the mesh. No third-party mod files or Creation Kit tools are shipped.

The start-enabled quest grants a single item when absent. The quest only registers for the player's OnItemEquipped event and checks the exact weapon property. The script only releases that item. The C++ event sink observes the player's native equip, checks local form 0x800 and the resolved weapon editor ID, then passes one request to the keyboard mode switch on the next usable input tick. A matching release rearms the item. A menu pause retains the request. A new flight, loaded save or return to gravity drops it.

Test in game with a modified gun and a grenade equipped. Use Favorites and Inventory twice each, first upright and then inverted in both perspectives. Check that the exact gun, ammo count, attachments, grenade and favorite remain unchanged. Verify no toggle in gravity, no duplicate after reload and normal F8 behavior without the add-on. Other utility mods that use the OTHER slot also warrant a compatibility check.

## Switching modes in 1.1.15

The plugin samples `ToggleModeVK` in the player input callback. The key defaults to F8 (119). Only a new press in active zero-G gameplay switches modes. Menu, focus and loading ticks consume key edges. The hotkey uses the existing keyboard polling path and leaves gamepad events alone. During a switch, the current view is retained for one draw and translation uses the selected mode immediately.

In locked mode, the entry orientation defines the local horizontal plane. Undo the relative pitch, yaw about the selected up direction and apply the new bounded pitch. Ascending follows that up direction. Lateral input always strafes. Free rotation resumes from the visible view. The automatic upright transition runs only when gravity returns.

In the 128-byte RZG6 record, offsets 64 and 68 hold the normal movement flag and relative pitch in radians. Offset 72 accepts the legacy 1.1.14 centered flag on read with zero local pitch and normal controls. It is always zero on write. Invalid flag combinations, nonfinite pitch and out-of-range angles are rejected. Only a validated live handoff restores a mode.

Test F8 sideways and inverted in both perspectives. Check strafe, ascent, forward movement, full roll on return and save/load. Repeat with a rebound key. Confirm Sprint, free-look, storage and normal gravity still work.

## Activation and storage in 1.1.13

A menu notification and the input lock can arrive in either order. The first event holds the last validated zero-G view. If input locks first while the camera still targets the player, keep that view for the next draw even if no menu opens. Leave the original input untouched, clear strafe and jet requests, and resume flight without integrating menu time. Reset on load, main menu, loss of zero G or a different player or cell.

Track each modal by name. A transfer and its inventory pane may close in either order. Clear the transfer flag when the pane closes so a later independent inventory preview stays native. A dialogue camera keeps the existing speaker framing and camera mod rules. A controller replacement outside dialogue needs the same player and cell and less than four metres of displacement from the held position.

Test in first person, third person and while aiming. Roll upside down near an NPC and a container. Open storage, transfer a stack, cancel a quantity prompt and close storage. Repeat from dialogue, then try a loose pickup and a terminal. Watch the first and last visible world frames for a flash upright. Confirm that normal gravity and loading a different area discard the previous view.

## Sprint and directional jets in 1.1.12

Read the mapped Sprint event after the game processes it. Track controller and keyboard or mouse states separately. Only the existing keyboard modifier enables the vertical W and S shortcut. With the standard bindings, holding Sprint and moving sideways selects the original strafe path. The player keeps the current bank and moves relative to the view.

Capture the pilot's local strafe command before projecting movement into room coordinates. For a third-person player with the required pack outlet, give the animation graph that command on all three axes while sideways input exceeds the stock threshold. Only the animation cache changes. A pure sideways command has zero forward and vertical components in the pack's frame. A diagonal keeps both other components. Keep the roll-only cue and the first-person animation path independent.

Test left and right while upright, at each quarter turn and upside down. Watch the opposite jet, release Sprint while still deflecting the stick, then try forward Sprint and diagonal thrust. Check nearby NPCs, normal gravity, pause, missing nozzles and first-person aiming.

The optional Spacewalk integration reads LMOS_QueryEvaResumeR1 from an already loaded LMOSWorldTransferProbe.dll and exports RZG_EvaViewAppliedR1. The query and acknowledgement coordinate loading. Standalone play has no Spacewalk dependency.

## Saved orientation in 1.1.11

Keep the existing RZG6 format with all three axes. During loading, retry a busy file after 50 ms. Check the selected save by content again when flight resumes so a filename reused after preview cannot supply a stale angle. If the file is still busy or a dynamic ship is still placing the player, allow up to 350 ms of idle recovery. A slot change, new session or active controls cancel that retry. A late restore can turn the player only. The normal position correction requires a verified native setter and may be disabled independently.

On the first restored frame, suppress turning, leveling and orbit while preserving translation. A controller replacement within 500 ms can carry the view through the handoff for the same nearby player, camera and cell. The offline persistence tests cover 72 save and load combinations, overwritten slots, exact axis values, file locks, ship reconstruction and cancellation. Check manual, quick and automatic loads in Starfield with an angled landmark in both perspectives. Include a cold launch to validate persistence across sessions.

## Gravity transition in 1.1.10

When the player leaves zero G during active gameplay, retire flight input and the saved flight sample on the first gravity tick. Keep a temporary visual correction for the same player, cell, camera and perspective. A live replacement controller may take over in that cell. New loads, stale frames, teleports over four metres between samples, unsupported views, menus and loss of focus cancel the correction.

The return path in src/gravity_return.hpp computes a shortest axis and angle once per view. The correction eases to zero relative to the moving native camera. Duration ranges from 140 to 340 ms based on the larger of the body and lens angles. An error below 0.1 degrees passes straight through. The ordinary zoom requests, movement and gravity are native throughout the return. The shoulder sweep continues to follow the rotating camera until the correction expires. No flight sample is saved during the turn.

The callback suite includes tests/gravity_return_checks.hpp. It checks inverted and sideways returns at 20, 30, 60, 120 and 240 FPS, late camera animation, roll-only body settings, held View, short gravity pulses, native inputs and cancellation. In Starfield, restore gravity in the same room in each perspective while banked and inverted. Look around while falling. Repeat beside a wall and while holding View. Check that switching gravity off again halfway through the turn keeps the current bank.

## First-person roll verification for 1.1.9

In an ordinary zero-G room, watch the equipment and laser against a door frame through a complete slow roll. Look up and down through roughly 28 degrees during the roll, then repeat with the aiming camera active. Check transitions into and out of aiming while inverted. The room should rotate while the first-person model maintains its usual framing, including the game's animation. Check both nearby and distant surfaces, then repeat during EVA if available.

The regression test in tests/first_roll_checks.hpp compares the final camera XYZ byte for byte with the original animated camera XYZ, then checks the scene laser against that original eye. It also moves the scene eye independently of the local arms. The previous test measured the laser relative to an already shifted camera, so it could miss the change in framing. Test both ordinary view and iron sights at every degree of a roll. The offline tests cover transforms. Confirm the final projection in game.

## Other checks in Starfield

1. In a vanilla zero-G room, check first-person height against a door frame as you roll from upright through sideways to inverted. Move forward and back and enter and leave the aiming camera. Repeat in a spacewalk if available.
2. From both views, tap View to switch perspective, then hold it and use the right stick. Check a full orbit, including directly overhead. Release and check the original bank, the direction of forward thrust and the first visible frame. Repeat beside a wall.
3. In third person, compare the visible trail start, the rest of the trail and the impact effect while level, sideways, inverted and crossing each vertical pole. Include repeated effects and nearby surfaces. Check custom effects separately.
4. In a disposable test save, check the standard grenade animation, preview and release direction in both views while rotated. The preview uses the native game path. Verify the same controls in normal gravity and check that NPCs remain unchanged.

## Camera checks in the game

1. In open zero gravity, choose the closer third-person view. Start level and pitch up through 15, 35, 60 and 80 degrees, then continue over the top. Repeat while rolled and inverted. Compare the apparent size of the torso in the frame. Repeat in the far view, change zoom while looking up, and aim and release. Also enter third person for the first time while looking straight up.
2. Repeat near a floor and a bulkhead. Make sure the camera still pulls in before crossing either surface.
3. From each perspective, roll sideways, talk to an NPC, advance the dialogue and exit. Repeat upside down. Watch the first shot, replies, speaker changes and the return to flight. Check both the standard camera and CinematicConversationCameraSF where available.
4. When the camera cuts to the player, confirm that the character keeps the bank and the face stays in frame. Repeat during an EVA and with the player drifting. With CinematicConversationCameraSF enabled, expect its preset to control the entire camera angle. With it disabled, expect the vanilla camera to retain the pilot's bank. Test a settings change between conversations and enter from first person as well as third person.
5. In first and third person, approach a companion from several metres away in zero gravity. Check that Talk only becomes available within ordinary reach. Drift out of reach after acquiring the prompt. Try again directly above or below the companion. Repeat with a non-companion.
6. Check scanner actions, companion commands, scripted scenes and ordinary interactions in normal gravity. They should behave as before.
7. Where available, watch an NPC conversation using the camera mod's Listen prompt from beyond ordinary activation range. End it and verify that returning to gameplay keeps your zero-G pose.

## Runtime boundaries

| Component | 1.16.244.0 integration |
| --- | --- |
| PlayerControls::Manager | Address Library ID 433847, slot 1. Let the game dispatch events and apply sensitivity first. Remap only current move XYZ and look XY at +0x58 through +0x68. The active path requires a nonzero byte at +0x1D4. Read TogglePOV at +0xB2 and its held duration at +0xAC. After the native delay (ID 925959), use look input for an independent third-person orbit. Leave tap timing and perspective selection with Starfield. |
| Actor | Require PlayerCharacter::GetSingleton and IsPlayerRef (reference 0x14), IsInZeroGravity and zero effective GetGravityScale, a live player, cell and character controller. The cached gravity field in the old CommonLibSF player layout is unsuitable. |
| Camera | Accept the regular first-person, iron sights and third-person states only when the camera target at +0xB0 matches the current player handle at +0x24. Seed orientation from the parentless camera's scene pose at +0x40 on entry. Apply the first-person rotation at the native animated eye. Preserve its XYZ even during a full inversion. Seed the shoulder position and collision path on the first third-person frame. Rotate the third-person camera offset about the same pivot as the visible player. Preserve scale and padding. |
| Interaction distance | In reach.hpp, apply the live ordinary fActivatePickLength setting (ID 915607) after native actor eligibility at 0x12E32F6 and 0x12E49C8. Recheck the resolved reference before both manual action calls at 0x1A367C0 and 0x1A367DC. Require a player-targeted zero-G on-foot camera. Skip scanner mode, active orders, dead actors and non-actors. Never change the shared distances or force an activation. Each caller requires a matching signature. |
| Conversation | Hold the player view on either DialogueMenu or camera state 17. Release it only when both end. Suspend flight controls, gameplay camera collision and roll cues. Reacquire only the player body and rotate the rendered rig around its animated C_Head to keep the speaker target stable. Use a validated head offset or a human bind height. Preserve the previous scene-to-render conversion for EVA. A temporary controller replacement during the held conversation requires matching player identity, cell and load generation. Wait for a valid controller before resuming movement. Retain the latest live subject across menu events, including model replacements and temporarily missing 3D. For the standard camera only, the child NiCamera call at 0x2BE47D5 composes a new world transform under the camera lock. Rotate its up and right around the shot forward before projection at 0x2BE4819. Use the last native heading at a vertical pole. |
| CinematicConversationCameraSF | Detect the loaded module at PostDataLoad. Read only `[General] bEnabled` from the adjacent main and user INIs, with user precedence. Default to the director when loaded. Check timestamps every half second between conversations on the game task. The render callback passes the native child transform through untouched when enabled. There is no post-director call, camera traversal or forced projection. All presets and scene choices, including shots left to Starfield, stay with the camera mod. |
| Camera depth | In solver ID 113497 the call at 0x1E984EB returns the original actor height. The x64 bridge passes the live state from R14. Only adjust identical, unswept requests at +0x190 and +0x19C, before the solver reads either. Keep the native height, zoom, shoulder offset and orientation. Do not patch the separate Spacewalk entry point. Check camera identity and skip temporary aim (+0x290), blend and override states, or disabled sweeps. |
| Upward pitch | Measure the requested forward depth at the torso in scene coordinates. Remove player scale and the additive far zoom from that measurement. Hold the last level depth through the upward pass, allowing larger native requests. After entering mid-loop, estimate missing depth at 1.7 metres per radian up to the stock 2.2 metre baseline. The estimate comes from the stock near-camera motion and may differ for custom rigs. Reapply manual zoom and scale. Limit the extension near level. A collision result never becomes the reference. |
| Far camera | ID 113514 + 0x4F6 compares native pitch before the far-distance multiplier. The x64 bridge in pitch.asm preserves the pitch and only skips the reduction for the active zero-G player and verified third-person state. Keep manual and temporary zoom, shoulder offsets, native smoothing and all subsequent sphere sweeps. The callback suite links the production assembly and exercises both branches with pitch_probe.asm. |
| Look | Camera speed ID 926204 and real-time delta ID 936961. Input is a post-sensitivity rate. Combine local right, up and roll input into a single axis-angle step, then orthonormalize. In third person the native orbit follows the resulting direction with bounded yaw and pitch requests. First person uses only deliberate input projected through the pilot bank, with no camera-error feedback. The native pitch limits never enter the integrated view. |
| EVA | Pair the previous raw third-person world basis with the corresponding restored local scene basis. Map the view and pivot into the staged space. Compare the live root to local and staged player positions to select the correct space for the rig. Discard the pair when switching views, on suspension, or after a stale frame. |
| Menus | Retain a validated gameplay frame across interactions, pause and Photo Mode. On input or a permanent game task, check the current cell, player, controller and body identity. During photo camera state 0x13, suppress the player camera route and use the original gameplay orientation for the third-person mesh. The first live sample resumes without elapsed pause time. A main menu, load or session change cancels the hold. |
| Model roots | Read the third-person node through loadedData under its read lock. The first-person pointer is at +0xDE8 on this build. The helper uses pointer values only as identifiers. |
| Scene update | NiNode ID 497979 and BSFadeNode ID 472039, slot 0x4F, native RVA 0x2BD5000. After native composition, sample the arm root and adjust the camera and eligible pack FX outlets. Keep the player animation bones and pack mount unchanged. |
| Camera collision | At the four calls to 0x1E8DC20 in 0x1E98380, transform the native start, end and optional intermediate point to the rolled scene pose. Undo the transform only for adjusted results. The game still owns its shoulder, zoom, hit reference and smoothing logic. Installation at PostDataLoad leaves the inner EVA physics adapters intact. |
| Final lens | At the state comparison 0x1E99111, sweep from the player interior to the planned lens at state +0x190 with the same radius. Restore camera +0x2B4 immediately. Store only a same-frame numeric stop. Reject stale results, inactive cameras, mismatched handles, outlying endpoints and abrupt zoom transitions. |
| Visibility | On geometry tables 498008, 498139 and 498258 wrap slot 0x4E. Native 0x2BD87C0 sees the displayed world when calculating each eligible sphere or rigid box. Keep its bounds and restore the world. Exclude other owners, persistent caches, collision shapes and first person. |
| Skin center | Recompute the midpoint of the corrected bone extents. Check the original center against the source bones and owner before replacing the three scratch floats. The GPU palette subtracts the offset and the caller adds it back to the instance origin. |
| Third-person model | BSGeometry call at RVA 0x2BDCC30 to 0x2BDF230. Verify dispatch and callee bytes before registration. Match packet geometry +0x1B0 to the skin, input table at skin +0x20 and live owner at skin +0x38 to the active player root. Independently owned third-person skins require a recognized socket under that root. First-person owners must belong to the player arm tree. |
| Thrust | Read actor yaw or the guarded third-person heading at state +0x230 when the movement predicate selects it. Project the visible world direction into that horizontal frame and pass world Z directly. With a tilted native camera and an exactly level forward request, a small nonzero Z prevents automatic pitch. |
| Arms | Pair the native arm and camera transforms. Preserve the measured orientation relative to the arms. The standard first-person rig has a zero origin and already includes pitch. Always rotate it around the configured bind eye in its own coordinates, including near the cell origin. For a translated arm rig, carry the measured position across frames when it is within 0.8 scaled metres of the bind eye. Drop pairs across coordinate spaces, aiming transitions, rig changes and session boundaries. Apply corrections to skin palettes and rigid visuals only. |
| Rigid gear | The 0x2BDD055 tail jump submits to 0x2BDC390. Check live parentage, exclude skinned or collision-owned shapes and bracket native synchronous rendering with a temporary world correction. Restore the exact original bytes on return. |
| Laser effect | World-space samples rotate around the original animated scene eye. Local samples use the arm pivot. The native projection at 0x1E93980 uses the world lens. A source outside that camera's range can only receive local corrections if it is near the current arm rig. Guard the 0x102BD43 call to 0xFBDD00. Require the player flag in the 0x40-byte native record, the active player rig and a LaserNode, ProjectileNode or sight under a weapon mount. Test individual Magshear grid nodes, nested sockets and marker-only records. Give the visual routine a private transform, then propagate only its effect, intensity and contact outputs. |
| Pack jets | Player animation samplers use slot 2 of Address Library IDs 452371 (X), 452365 (Y) and 452367 (Z). Verify 452463 slot 13, registration, axis names, reads and owner at +0x18. Call the original sampler first. Change only the cached float at +0x0C for the live third-person player with the corresponding outlet. A roll uses X alone. A strafe above the stock threshold uses local XYZ. |
| Zero-G outlets | The five FXNoGravBoost outlets are named Right, Left, Top, Bottom and Middle. The stock rigs have dedicated NiNode leaves under BoostPackFX. The particle constructor at 0x264EC70 snapshots the source world. Apply the player display motion to the freshly composed outlet world before attachment. Exclude mirror and collision nodes. |
| Exhaust | BSParticle ID 478216, slot 0x4F. Accept only current third-person player ancestry. Reconstruct from native pack world and outlet, intermediate and particle local offsets to avoid a second application of the bank. A live parent takes precedence over the retained source at +0x1B0. Ordinary boosters keep the earlier path. |
| Active particles | Check the pool and manager update, then wrap the call at 0x2628B54 to 0x264F3E0. Forward native velocity sampling before refreshing the current pose. Accept only exact BSParticle objects with retained player outlets. A conflicting live parent cancels the update. Do not retain pointers. The five downstream simulation paths stay native. If the call is unavailable, keep the scene paths active. |
| Bone transforms | Use up to 512 thread-local copies per submission. Apply one rigid rotation around the scaled torso pivot (the head during dialogue) to each non-null bone. Forward the original packet and let the native function build the matrices. Invalid poses, reentry, stale frames and oversized lists use the native table. |
| Floor clearance | Project C_Head relative to the torso pivot through the same rotation as the skin. Keep 0.34 m of scaled head clearance with a 0.50 m lift limit. Share the translation across camera, player and effects in the correct space. The fallback uses the human bind pose. |
| Trail | Verify the display class and calls at 0x1B07C55, 0x1B081D6 and 0x1B085C8. Check the independent first-person lens at 0x1B077CA. Verify ownership, nearby starts, staged coordinates, separate contacts and publication order as described above. |
| Throw view | Check the player-only type-10 branch in ID 105062. At 0x1B52A6E the bridge passes RDI as the current request, calls ID 102961 once and uses the pilot heading and elevation for a live player view. Preserve native heading at vertical poles. Pass through during free-look, menus, transitions and foreign or stale sessions. Leave the native origin and subsequent motion unchanged. |
| Save events | The verified 1.16.244.0 paths use status 0 at begin and 1 on success for saves and loads. Failure paths include 4. Capture the view before pausing, sample XYZ at save begin, select the exact name at manager +0x70 on save success and after the name commit on load. Retry an unpublished file for up to 30 seconds. |
| Load completion | The success event runs before the name is copied. Both normal name paths converge before the call at 0x1841DC6 to 0x1836060. Forward cleanup exactly once. On return, mark only the current successful load with its matching manager +0xBE0. This worker never reads the player or files. If the signatures differ, retain the first-playable restore. |
| Early display | The permanent SFSE task and blocked input path can publish only the selected save's verified player pose, while LoadingMenu alone or no menu is present. Reacquire player, camera, roots and head sample. Seed the initial collision path from the scene, then use the measured native camera transform for EVA. Recheck generation and slot on handoff. A new load clears all preview data. |
| Pose storage | Read the selected BCPS file under a shared read lock. Hash the complete file with Windows CNG. Publish the new companion atomically with no replacement. Validate magic, version, checksum, coordinates and orthonormal basis. Tests use synthetic files in isolated folders. |
| Placement | Reapply orientation before the first flight step. Queue at most one SFSE task to use the player position setter at slot 0x137. Recheck the live cell, controller, generation, eligibility and drift. Reject incompatible locations, stale tasks and unknown layouts. |
| Ownership | No retained references, input injection, velocity writes, changes to the native save format, or patches to EVA entry points. Standalone flight and ordinary saves work without a spacewalk DLL. |

The runtime verifier reads the stock FXBoosterPack graph from the installed animation archive to check all five outlets and the side jet neutral band. The zero-G locomotion graph shares the X animation input, so check body lean, both side outlets, quick reversals and roll plus forward thrust in the game. An unsupported X handler leaves the animation with the existing readers. An unsupported Y or Z handler at preflight allows the X correction alone.

The offline suites cover near-camera pitch samples, projected camera depth under roll, manual zoom changes, a floor between the shortened and restored camera positions, byte-for-byte cinematic shots, settings changes, user overrides, dialogue overlays, distance boundaries, movement after focus, speaker cuts, player model and controller replacement, staged EVA conversations, long pauses, nested overlays, hidden Photo Mode UI, direct camera transitions, late body loading, staged EVA photo subjects, delayed save selection, stale loader callbacks, a 1.86 s control lock, first visible shoulder framing, both arm pitch modes with arms submitted before the camera, crosshair-relative thrust, loops, shoulder framing under bank, pitch, zoom and EVA staging, laser inputs and outputs, all five outlets, pooled effects through skipped scene frames and a full roll, initialized and unattached particles, matching NPC names, inverted head clearance, rotated two-stage camera sweeps, floor and wall contact, smoothed endpoints, skinned and rigid bounds, trail endpoints, stale frames, load transitions, save identity, delayed writes, single placement, installation and rollback. Only in-game observation can confirm the final rendered result.

The shipped DLL is specific to this build. Check callback signatures, the actor and camera layout, input fields and the actual scene writers before updating supported versions. Regenerate the package checksums only from a known build.
