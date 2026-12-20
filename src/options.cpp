#include "options.hpp"
#define NOMINMAX
#define WIN32_LEAN_AND_MEAN
#include <Windows.h>
#include <filesystem>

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
    o.flight.speed = number(L"RollDegreesPerSecond", 90, 5, 360) * degrees;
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
    o.toggleKey = number(L"ToggleModeVK", 119, 0, 254);
    return o;
}

bool focused() {
    DWORD process = 0;
    GetWindowThreadProcessId(GetForegroundWindow(), &process);
    return process == GetCurrentProcessId();
}

bool held(int vk) { return vk && (GetAsyncKeyState(vk) & 0x8000) != 0; }
}
