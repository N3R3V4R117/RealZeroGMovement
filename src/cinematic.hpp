#pragma once
#include <chrono>
#include <filesystem>
#include <fstream>
#include <optional>
#include <utility>
#include <string>
#include <string_view>

namespace rzg {
// Check the current session only. An inactive mod may leave settings on disk.
template<class ModuleLookup, class PluginLookup>
bool externalDialogueOwner(bool forced, ModuleLookup&& loadedModule, PluginLookup&& loadedPlugin) {
    return forced ||
           loadedModule(L"ToggleDialogueCamera.dll") ||
           loadedModule(L"ToggleDialogueCameraSF.dll") ||
           loadedModule(L"ToggleDialogueCam.dll") ||
           loadedModule(L"SF_ToggleDialogueCamera.dll") ||
           loadedPlugin("ToggleDialogueCamera") ||
           loadedPlugin("Toggle Dialogue Camera") ||
           loadedPlugin("ToggleDialogueCameraSF");
}

// Only General/bEnabled decides CCC ownership. All preset values,
// including the NPC Listen range, belong exclusively to CCC.
struct CinematicSettings {
    using Clock=std::chrono::steady_clock;
    bool enabled{true};

    void bind(const std::filesystem::path& module) {
        auto base=module;
        base.replace_extension(L".ini");
        auto user=module.parent_path() / (module.stem().wstring()+L"_user.ini");
        primary.path=std::move(base);
        overrideFile.path=std::move(user);
        poll(Clock::now());
    }
    bool bound() const { return !primary.path.empty() && !overrideFile.path.empty(); }
    bool poll(Clock::time_point now) noexcept {
        if (!bound() || now<next) return false;
        next=now+std::chrono::milliseconds(500);
        try {
            primary.refresh();
            overrideFile.refresh();
            const auto choice=overrideFile.value.value_or(primary.value.value_or(true));
            if (enabled==choice) return false;
            enabled=choice;
            return true;
        } catch (...) {
            // A transient read failure leaves the last choice in force.
            return false;
        }
    }
private:
    static std::string_view trim(std::string_view s) {
        auto first=s.find_first_not_of(" \t\r");
        if (first==s.npos) return {};
        return s.substr(first,s.find_last_not_of(" \t\r")-first+1);
    }
    static std::optional<bool> read(std::istream& in) {
        std::optional<bool> choice;
        bool general=false;
        std::string line;
        while (std::getline(in,line)) {
            std::string_view text=line;
            if (text.starts_with("\xEF\xBB\xBF")) text.remove_prefix(3);
            text=trim(text.substr(0,text.find_first_of(";#")));
            if (text.empty()) continue;
            if (text.front()=='[') {
                general=text=="[General]";
                continue;
            }
            if (!general) continue;
            const auto equals=text.find('=');
            if (equals==text.npos || trim(text.substr(0,equals))!="bEnabled") continue;
            const auto value=trim(text.substr(equals+1));
            if (value=="0" || value=="false") choice=false;
            if (value=="1" || value=="true") choice=true;
        }
        return choice;
    }
    struct File {
        std::filesystem::path path;
        std::optional<std::filesystem::file_time_type> stamp;
        std::optional<bool> value;
        void refresh() {
            std::error_code error;
            const auto time=std::filesystem::last_write_time(path,error);
            if (error==std::errc::no_such_file_or_directory) {
                stamp.reset();
                value.reset();
                return;
            }
            if (error || stamp==time) return;
            std::ifstream file(path);
            if (!file) return;
            const auto parsed=read(file);
            if (!file.eof() || file.bad()) return;
            value=parsed;
            stamp=time;
        }
    } primary,overrideFile;
    Clock::time_point next{};
};
}
