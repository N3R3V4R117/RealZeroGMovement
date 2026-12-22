#include "options.hpp"
#define NOMINMAX
#define WIN32_LEAN_AND_MEAN
#include <Windows.h>
#include <filesystem>
#include <cwchar>
#include <cwctype>

extern "C" IMAGE_DOS_HEADER __ImageBase;

namespace rzg {
Options readOptions() {
    wchar_t path[32768]{};
    auto size = GetModuleFileNameW(reinterpret_cast<HMODULE>(&__ImageBase), path, 32768);
    if (!size || size >= 32768) return {};
    auto ini = std::filesystem::path(path).replace_extension(L".ini");
    const auto number = [&](const wchar_t* name, int fallback, int low, int high) {
        const int value = static_cast<int>(GetPrivateProfileIntW(L"Flight", name, fallback, ini.c_str()));
        return value < low || value > high ? fallback : value;
    };
    Options o;
    o.enabled = number(L"Enabled", 1, 0, 1);
    o.externalDialogueCamera = number(L"ExternalDialogueCamera", 0, 0, 1) == 1;
    o.flight.speed = number(L"RollDegreesPerSecond", 90, 5, 360) * degrees;
    o.flight.rollDriftSeconds = number(L"RollDriftMilliseconds", 180, 0, 500) * .001f;
    o.flight.deadzone = number(L"RollDeadzonePercent", 12, 0, 90) * .01f;
    o.flight.invertRoll = number(L"InvertRoll", 0, 0, 1);
    o.flight.swapStrafe = number(L"StrafeByDefault", 0, 0, 1);
    o.flight.verticalThrusters = number(L"VerticalThrusters", 1, 0, 1);
    o.flight.pitchBody = number(L"PitchBody", 1, 0, 1);
    o.flight.eyeHeight = number(L"EyeHeightMillimeters", 1670, 0, 2500) * .001f;
    o.flight.bodyPivot = number(L"BodyPivotMillimeters", 920, 0, 2500) * .001f;
    o.strafeKey = number(L"ModifierVK", 164, 0, 254);
    o.levelKey = number(L"LevelVK", 36, 0, 254);
    o.padSprint = number(L"GamepadSprintModifier", 1, 0, 1);
    o.keySprint = number(L"KeyboardSprintModifier", 1, 0, 1);
    // GetPrivateProfileIntW silently maps the text "F8" to disabled.
    // Preserve intentional zero and older hexadecimal bindings.
    wchar_t key[256]{};
    GetPrivateProfileStringW(L"Flight",L"ToggleModeVK",L"119",key,256,ini.c_str());
    const auto* first=key+std::wcsspn(key,L" \t");
    wchar_t* end{};
    const auto vk=std::wcstol(first,&end,first[0]==L'0' && (first[1]==L'x' || first[1]==L'X') ? 16 : 10);
    const bool missing=end==first;
    while (std::iswspace(*end)) ++end;
    o.invalidKey=missing || vk<0 || vk>254 || (*end && *end!=L';' && *end!=L'#');
    if (!o.invalidKey) o.toggleKey=static_cast<int>(vk);
    return o;
}

bool focused() {
    DWORD process = 0;
    GetWindowThreadProcessId(GetForegroundWindow(), &process);
    return process == GetCurrentProcessId();
}

bool held(int vk) { return vk && (GetAsyncKeyState(vk) & 0x8000) != 0; }
}
