#pragma once
// Real Zero G Movement • optional Win64 / C++17 consumer. No import library.
// Copy this file into the consuming plugin. See Integration.md for usage.
#include <cstddef>
#include <cstdint>
#include <cstring>
#include <type_traits>
#include <Windows.h>

namespace RZG::GeometryV1 {
using Address = std::uintptr_t;
using Word = std::uint32_t;
static_assert(sizeof(Address)==8, "Requires Win64");
inline constexpr char exportName[]="RZG_QueryGeometryHooksV1";
inline constexpr Word signature=0x47475A52; // RZGG
inline constexpr Word version=1;
inline constexpr Word steam116244=0x01100F40; // SFSE packed runtime
// Game offsets only. These are independent of the provider DLL's layout.
inline constexpr Address worldSlot=0x4EEFB60+0x278, boundsSlot=0x4EF0380+0x270;
inline constexpr Address worldNative=0x2BD5000, boundsNative=0x2BD87C0;

// For both routes, on all objects outside the player presentation hierarchy.
enum Contract : Word {
    nativeOnce=1, sameArguments=2, sameResult=4, noCustomWrites=8,
    playerScopeOnly=16, modeIndependent=32
};
inline constexpr Word required=nativeOnce|sameArguments|sameResult|noCustomWrites|
                               playerScopeOnly|modeIndependent;
#pragma pack(push,8)
struct Route { Address slot, callback, original; };
struct Snapshot {
    Word magic, abi, bytes, runtime, contract, reserved;
    Address game, provider;
    Route world, bounds;
};
#pragma pack(pop)
static_assert(std::is_standard_layout_v<Snapshot> && std::is_trivially_copyable_v<Snapshot>);
static_assert(sizeof(Route)==24 && sizeof(Snapshot)==88 && offsetof(Snapshot,game)==24 &&
              offsetof(Snapshot,world)==40 && offsetof(Snapshot,bounds)==64);
using Query = Word (__cdecl *)(Word bytes, Snapshot* out) noexcept;

enum class Path { rejected, stock, hooked };
namespace detail {
inline bool imageCode(Address module, Address at) noexcept {
    MEMORY_BASIC_INFORMATION info{};
    if (!module || !at || VirtualQuery(reinterpret_cast<const void*>(at),&info,sizeof(info))!=sizeof(info))
        return false;
    return reinterpret_cast<Address>(info.AllocationBase)==module &&
           info.State==MEM_COMMIT && info.Type==MEM_IMAGE &&
           !(info.Protect & PAGE_GUARD) &&
           ((info.Protect & 0xff)==PAGE_EXECUTE_READ || (info.Protect & 0xff)==PAGE_EXECUTE);
}

inline Query resolve(Address provider) noexcept {
    if (!provider || reinterpret_cast<Address>(GetModuleHandleW(L"RealZeroGMovement.dll"))!=provider)
        return nullptr;
    const auto proc=GetProcAddress(reinterpret_cast<HMODULE>(provider),exportName);
    if (!imageCode(provider,reinterpret_cast<Address>(proc))) return nullptr;
    Query query{};
    static_assert(sizeof(query)==sizeof(proc));
    std::memcpy(&query,&proc,sizeof(query));
    return query;
}

// Separate the validation rules from Win32 discovery for offline regression tests.
template<class Read, class GetProvider, class Code, class Resolve>
Path check(Address game, Word runtime, Read read, GetProvider getProvider, Code code, Resolve lookup) {
    constexpr auto fail=Path::rejected;
    if (!game || runtime!=steam116244) return fail;
    Address w{},b{};
    if (!read(game+worldSlot,w) || !read(game+boundsSlot,b) || !w || !b ||
        !code(game,game+worldNative) || !code(game,game+boundsNative)) return fail;
    const auto stable=[&] {
        Address a{},z{};
        return read(game+worldSlot,a) && read(game+boundsSlot,z) && a==w && z==b;
    };
    if (w==game+worldNative && b==game+boundsNative) return stable()?Path::stock:fail;
    if (w==game+worldNative || b==game+boundsNative || w==b) return fail;
    const Address dll=getProvider();
    if (!dll || dll==game || !code(dll,w) || !code(dll,b)) return fail;
    const auto query=lookup(dll);
    Snapshot s{};
    if (!query || query(sizeof(s),&s)!=1 || s.magic!=signature || s.abi!=version ||
        s.bytes!=sizeof(s) || s.runtime!=runtime || s.contract!=required || s.reserved ||
        s.game!=game || s.provider!=dll ||
        s.world.slot!=game+worldSlot || s.world.callback!=w || s.world.original!=game+worldNative ||
        s.bounds.slot!=game+boundsSlot || s.bounds.callback!=b || s.bounds.original!=game+boundsNative)
        return fail;
    return stable()?Path::hooked:fail;
}
} // detail

// Read must safely read a single pointer at the supplied address.
// GetProvider returns the held base of RealZeroGMovement.dll, or zero.
// Keep that module reference through the guarded operation. Recheck before use.
template<class Read, class GetProvider>
Path Check(Address game, Word runtime, Read read, GetProvider getProvider) {
    if (game!=reinterpret_cast<Address>(GetModuleHandleW(nullptr))) return Path::rejected;
    return detail::check(game,runtime,read,getProvider,detail::imageCode,detail::resolve);
}
} // RZG::GeometryV1
