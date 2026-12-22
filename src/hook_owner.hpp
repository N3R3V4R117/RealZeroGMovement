#pragma once

#include <Windows.h>
#include <cstdint>
#include <cstring>
#include <string>
#include <string_view>

extern "C" IMAGE_DOS_HEADER __ImageBase;

namespace rzg::hooks {
namespace owner_detail {
using Ptr = std::uintptr_t;
static_assert(sizeof(Ptr) == 8);

inline bool query(Ptr address, std::size_t size, MEMORY_BASIC_INFORMATION& info) noexcept {
    if (!address || !VirtualQuery(reinterpret_cast<const void*>(address), &info, sizeof(info)) ||
        info.State != MEM_COMMIT || (info.Protect & (PAGE_GUARD | PAGE_NOACCESS))) return false;
    const auto offset = address - reinterpret_cast<Ptr>(info.BaseAddress);
    return offset < info.RegionSize && size <= info.RegionSize - offset;
}

inline bool executable(Ptr address, MEMORY_BASIC_INFORMATION& info) noexcept {
    return query(address, 1, info) &&
        (info.Protect & (PAGE_EXECUTE | PAGE_EXECUTE_READ | PAGE_EXECUTE_READWRITE | PAGE_EXECUTE_WRITECOPY));
}

inline bool readLocal(Ptr address, void* out, std::size_t size) noexcept {
    MEMORY_BASIC_INFORMATION info{};
    SIZE_T copied{};
    return query(address, size, info) &&
        ReadProcessMemory(GetCurrentProcess(), reinterpret_cast<const void*>(address), out, size, &copied) &&
        copied == size;
}

// Decode exactly one known call site or an unconditional trampoline jump.
// No scanning for nearby opcodes or following calls inside a function.
template <typename Read>
inline Ptr branch(Ptr site, bool allowCall, Read read) noexcept {
    std::uint8_t bytes[6]{};
    if (!site || site > UINTPTR_MAX - sizeof(bytes) || !read(site, bytes, 5)) return 0;
    const bool indirect = bytes[0] == 0xFF;
    if (indirect) {
        if (bytes[1] != 0x25 && !(allowCall && bytes[1] == 0x15)) return 0;
        if (!read(site + 5, bytes + 5, 1)) return 0;
    } else if (bytes[0] != 0xE9 && !(allowCall && bytes[0] == 0xE8)) {
        return 0;
    }
    std::int32_t displacement{};
    std::memcpy(&displacement, bytes + (indirect ? 2 : 1), sizeof(displacement));
    const Ptr next = site + (indirect ? 6 : 5);
    const Ptr address = next + static_cast<Ptr>(displacement);
    if (!address || (displacement < 0 ? address > next : address < next)) return 0;
    Ptr target = address;
    if (indirect && !read(address, &target, sizeof(target))) return 0;
    return target == site ? 0 : target;
}

inline std::string dllName(std::wstring_view path) {
    constexpr std::wstring_view self = L"RealZeroGMovement.dll";
    const auto name = path.substr(path.find_last_of(L"\\/") + 1);
    if (name.size() <= 4 || name.size() >= 32768 ||
        _wcsnicmp(name.data() + name.size() - 4, L".dll", 4) != 0 ||
        (name.size() == self.size() && _wcsnicmp(name.data(), self.data(), name.size()) == 0)) return {};
    for (auto c : name) if (c < L' ' || c == L':' || c == 0x7F) return {};
    const int count = static_cast<int>(name.size());
    const int size = WideCharToMultiByte(CP_UTF8, WC_ERR_INVALID_CHARS, name.data(), count, nullptr, 0, nullptr, nullptr);
    if (!size) return {};
    std::string result(size, '\0');
    if (WideCharToMultiByte(CP_UTF8, WC_ERR_INVALID_CHARS, name.data(), count, result.data(), size, nullptr, nullptr) != size) return {};
    return result;
}

inline std::string moduleName(Ptr address, void* base) {
    if (base == GetModuleHandleW(nullptr) || base == &__ImageBase) return {};
    HMODULE module{};
    if (!GetModuleHandleExW(GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS,
        reinterpret_cast<LPCWSTR>(address), &module)) return {};
    struct Release { HMODULE handle; ~Release() { FreeLibrary(handle); } } release{module};
    if (module != base) return {};
    std::wstring path(32768, L'\0');
    const DWORD length = GetModuleFileNameW(module, path.data(), static_cast<DWORD>(path.size()));
    if (!length || length >= path.size()) return {};
    return dllName(std::wstring_view(path.data(), length));
}
}  // namespace owner_detail

// Only the input slot accepts a private forwarding stub. The caller
// independently requires the destination to be a retained SFSE image.
inline std::uintptr_t inputJump(std::uintptr_t address) noexcept {
    MEMORY_BASIC_INFORMATION info{};
    if (!owner_detail::executable(address,info) || info.Type!=MEM_PRIVATE) return 0;
    return owner_detail::branch(address,false,owner_detail::readLocal);
}

// The module owns the observed destination. This does not prove it caused a conflict.
inline std::string ownerOfTarget(std::uintptr_t target) noexcept try {
    using namespace owner_detail;
    MEMORY_BASIC_INFORMATION info{};
    if (!executable(target, info)) return {};
    if (info.Type == MEM_PRIVATE) {
        // SFSE commonly places a single RIP-relative jump in a nearby private page.
        target = branch(target, false, readLocal);
        if (!executable(target, info)) return {};
    }
    if (info.Type != MEM_IMAGE) return {};
    return moduleName(target, info.AllocationBase);
} catch (...) {
    return {};
}

inline std::string ownerOfCall(std::uintptr_t site) noexcept {
    using namespace owner_detail;
    MEMORY_BASIC_INFORMATION info{};
    if (!executable(site, info) || info.AllocationBase != GetModuleHandleW(nullptr)) return {};
    return ownerOfTarget(branch(site, true, readLocal));
}
}  // namespace rzg::hooks
