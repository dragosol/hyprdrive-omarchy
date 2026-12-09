#pragma once
// A FLOAT KEY'S RANGE AS A LUA CONFIG READS IT (#21). Pure: no Hyprland, so the
// host test (tests/unit/lua_range_test.cpp) runs it as the plugin does.
//
// Hyprland keeps a float key's min and max as float (Config::FLOAT), and
// CLuaConfigFloat::parse compares the DOUBLE a Lua config gives against them:
// `data > *m_max`. A bound with no exact float is a float a hair off the decimal
// -- 0.9F is 0.89999998 -- so the settings panel's own maximum, written as
// `scale = 0.9`, was refused at that very bound ("value 0.90 is more than the
// maximum of 0.90"), and 0.1 (0.1F is 0.10000000149) at a minimum. Hyprland
// then drops the value and the key keeps its default.
//
// Each bound is widened by ONE float step outwards. Every double that rounds
// to the bound's own float is then inside, and nothing a step further is: the
// value stored (as a float) is the bound itself, so the getters' clamps to the
// same bounds see exactly what they saw before.
#include <cmath>
#include <limits>
#include <optional>

namespace Hyprdrive::LuaRange {

inline float widenMin(float lo) {
    return std::nextafter(lo, -std::numeric_limits<float>::infinity());
}

inline float widenMax(float hi) {
    return std::nextafter(hi, std::numeric_limits<float>::infinity());
}

// CLuaConfigFloat::parse's range check, as it is written there (Hyprland
// 0.56.2 and 0.57.2, src/config/lua/types/LuaConfigFloat.cpp): a double
// against float bounds.
inline bool accepts(double value, std::optional<float> min, std::optional<float> max) {
    if (min.has_value() && value < *min)
        return false;
    if (max.has_value() && value > *max)
        return false;
    return true;
}

} // namespace Hyprdrive::LuaRange
