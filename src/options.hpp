#pragma once
#include "flight.hpp"

namespace rzg {
struct Options {
    Settings flight{};
    int strafeKey{164}, levelKey{36};
    bool enabled{true}, padSprint{true}, keySprint{true};
    int toggleKey{119};
};
Options readOptions();
bool focused();
bool held(int vk);
}
