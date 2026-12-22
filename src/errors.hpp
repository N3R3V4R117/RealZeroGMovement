#pragma once
#include <array>
#include <atomic>
#include <chrono>
#include <ctime>
#include <cstdint>
#include <string>
#include <utility>
#include <filesystem>
#include <fstream>
#include <iomanip>
#include <mutex>
#include <string_view>

// Sources and reasons are literals. Startup may also supply an owned DLL
// basename and a game-relative offset. Never queue paths or live objects.
namespace rzg::errors {
struct Hook {
    std::uintptr_t rva{};
    std::string module;
};
struct Entry {
    std::string_view source, reason;
    Hook hook;
};
struct Log {
    std::filesystem::path path;
    std::mutex lock;
    std::array<Entry,96> entries{};
    unsigned total{}, written{};
    std::atomic_bool pending{};
    void note(const char* source,const char* reason,Hook hook={}) {
        std::scoped_lock guard(lock);
        if (total>=entries.size()) return;
        for (unsigned i=0;i<total;++i)
            if (entries[i].source==source && entries[i].reason==reason) return;
        entries[total++]={source,reason,std::move(hook)};
        pending=true;
    }
    // Only called by startup and the SFSE task, never the input hook.
    void flush() noexcept try {
        if (!pending.load() || !pending.exchange(false) || path.empty()) return;
        unsigned end;
        {
            std::scoped_lock guard(lock);
            end=total;
        }
        if (end==written) return;
        std::filesystem::create_directories(path.parent_path());
        std::ofstream out(path,written ? std::ios::app : std::ios::trunc);
        if (!out) return;
        if (!written) out<<"Real Zero G Movement 1.1.28 | first occurrence of each error this session\n";
        const auto now=std::time(nullptr);
        std::tm tm{};
        localtime_s(&tm,&now);
        for (;written<end;++written) {
            const auto& e=entries[written];
            out<<std::put_time(&tm,"%Y-%m-%d %H:%M:%S")<<" ["<<e.source<<"] "<<e.reason;
            if (e.hook.rva) {
                // For a group of checks, the fallback offset locates the feature
                // even when no single changed instruction could be attributed.
                out<<(e.hook.module.empty() ? " | feature site=" : " | ")
                   <<"Starfield.exe+0x"<<std::hex<<std::uppercase<<e.hook.rva<<std::dec
                   <<" | target DLL="<<(e.hook.module.empty() ? "unknown" : e.hook.module.c_str());
            }
            out<<'\n';
        }
    } catch (...) { /* A read-only Documents folder must never stop flight. */ }
};
inline Log log;
inline const char* stopped{};
inline void startup(const char* reason,Hook hook={}) {
    log.note("Startup",reason,std::move(hook));
    log.flush();
}
inline void stop(const char* reason,Hook hook={}) {
    stopped=reason;
    startup(reason,std::move(hook));
}
inline constexpr char gravity[]="The player is not in zero G. Low gravity is not zero G.";
inline constexpr char scale[]="Zero G is flagged but the player's gravity scale is not zero.";
inline constexpr char changed[]="The player, cell or loaded game changed. Retry in the new location.";
inline constexpr char wait[]="Wait until normal gameplay resumes, then try again.";
inline constexpr char menu[]="Close menus or finish the conversation before switching.";
inline constexpr char orbit[]="Release free-look before switching.";
inline constexpr char frame[]="The game could not apply the movement frame. Retry in normal first or third person.";
}
