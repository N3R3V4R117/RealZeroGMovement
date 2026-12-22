# Real Zero G Movement geometry API v1

Real Zero G Movement 1.1.28 retains an optional read-only interface for Steam Starfield 1.16.244.0 on Win64. It describes the two player presentation hooks used by the Spacewalk bridge guard. It performs no scene update and supplies no write, collision or movement controls. Real Zero G Movement runs independently of Spacewalk.

Version 1.1.22 can keep movement active while sharing the NiNode update or skipping base mesh bounds. Both cases return 0 from the query. No direct native pair can be certified in those configurations. A model-only, input, particle or animation conflict does not by itself invalidate the geometry pair. Consumers must continue to check both live slots.

## Integration for Let Me Out Spacewalk

The V66 runtime uses the V1 interface introduced in 1.1.19. Its kit also checks file hashes separately at installation. V64 requires a consumer update for V1. Copy `include/RealZeroGMovement/GeometryHooksV1.h` into the consumer's include tree. The header needs C++17 and the Windows SDK. Include it at global scope. There is no import library or mandatory DLL dependency.

1. Keep the supported Starfield executable and Address Library checks. Capture the actual SFSE runtime with `sfse->RuntimeVersion().pack()` during plugin load. Pass that value to the guard. Run the checks on the existing SFSE task after post-data-load, outside the loader lock.
2. In `bridge_guard.h`, add a distinct `Path::rzgV1` and update `Name` to identify it. In `native_bridge_visual.inl`, retain the existing `Module` lifetime. Its `Base()` uses `GetModuleHandleExW(0,L"RealZeroGMovement.dll",...)` to hold an already loaded provider until the guarded operation ends. Release that reference with `FreeLibrary` in its destructor. Never load an absent plugin.
3. Use the following adapter for the final two-slot decision in `Code(module)`. This replaces the 1.1.17-only provider check for the V1 path. Keep the preceding getter, locked getter, branch, mesh, recursive child and sibling, flag, leaf and tail checks intact.

```cpp
#include <RealZeroGMovement/GeometryHooksV1.h>

// In BridgeVisual, alongside Code(). Module and ReadChecked come from Spacewalk.
BridgeGuard::Verdict GeometryGate(Module& module, std::uint32_t packedRuntime) {
    namespace api = RZG::GeometryV1;
    const auto path = api::Check(gameBase, packedRuntime,
        [](std::uintptr_t at, std::uintptr_t& value) {
            return ReadChecked(at, value);
        },
        [&module]() -> std::uintptr_t {
            return module.serial ? module.Base() : 0;
        });
    if (path == api::Path::stock) return {"ok", BridgeGuard::Path::stock};
    if (path == api::Path::hooked) return {"ok", BridgeGuard::Path::rzgV1};
    return {"code-geometry", BridgeGuard::Path::rejected};
}
```

4. Keep the first gate before traversal and the second gate directly before **each** ring and tube refresh. Require the same approved path at both checks. Preserve the visit serial, ownership, current scene, rig, input pose, goal, frame, contact and readback checks. Do not cache a successful query across frames, loads or toggles. No API call should be made from inside a geometry hook.
5. If supporting 1.1.17 too, isolate the exact legacy validation under its own path and use it only for an identified legacy binary without the V1 export. Reject a present but failed V1 query. Unknown or partially installed hooks must never authorize an update.

The stock path reads both slots twice without acquiring a provider. For a hooked pair, the helper checks executable image ownership of both callbacks, the export and both native targets. It requires the named loaded module, a direct export, the supported game and ABI, the complete contract, exact slots, original targets and callback matches. It then rereads both slots to reject changes during validation. Keep the existing game code checks because this is a cooperative plugin contract. A report alone cannot prove the behavior of arbitrary modified machine code or prevent later slot changes.

## Binary contract

Resolve the exact C export `RZG_QueryGeometryHooksV1` by name in `RealZeroGMovement.dll` using the header's `Query` type. The Win64 signature is `uint32_t __cdecl (uint32_t bytes, Snapshot* out) noexcept`. Pass `sizeof(Snapshot)` and writable caller-owned storage. Return 1 means the full 88-byte record was copied. Return 0 leaves the output untouched. Ignore any prior output on failure. No plugin-owned buffer, live object reference or address of mutable forwarding storage is returned. The addresses are for comparison only.

| Field | V1 meaning |
| --- | --- |
| magic, abi, bytes | 0x47475A52, 1, 88 |
| runtime | 0x01100F40, the packed SFSE runtime for 1.16.244.0 |
| contract, reserved | 0x3F, 0. Both routes promise exactly one native call, unchanged object and update data, the native result and no custom writes for non-player geometry. Corrections are player-only and the contract holds in both modes. |
| game, provider | Loaded executable and provider image bases |
| world | Absolute slot address, current callback, actual original destination for NiNode + 0x278. Slot RVA 0x4EEFDD8, original RVA 0x2BD5000. |
| bounds | Absolute slot address, current callback, actual original destination for BSGeometry + 0x270. Slot RVA 0x4EF05F0, original RVA 0x2BD87C0. |

The query checks the live slots and the very same function pointers used for forwarding. It becomes ready only after installation completes with the verified native pair. It stays available in normal strafe, angle lock, free roll, menus, transitions and outside zero G. With the legacy startup setting `Enabled=0` no movement hooks are installed. The stock pair remains valid. On failed or partial installation the provider does not advertise a pair. A future incompatible contract requires a different export name. A DLL rebuild alone needs no consumer changes.

## Verification

Run `build.cmd` in the source package to exercise the C++17 consumer, validate a staged DLL before initialization, and run native forwarding fixtures. The callback tests compare native input bytes, arguments, call count, outputs and return identity for a synthetic V64 ring and telescoping tube hierarchy, NPCs, stations and other unrelated meshes. The compatibility tests exercise changed callback addresses, mixed pairs, unreadable slots, invalid destinations, malformed records and provider absence.

With a V1 consumer, check a stock run, a fresh zero-G entry, a banked locked view, free roll, a save reload and a return to gravity. Verify that ring and tube refreshes retain their allowed route and that an unknown hook still blocks refresh. Inspect the rendered extension separately from collision. This API does not change docking tube physics.
