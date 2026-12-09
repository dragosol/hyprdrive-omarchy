// Host test for LuaRange.hpp (#21): every float key Config.cpp registers
// accepts its own end values as a Lua config gives them -- a double, `0.9`,
// not 0.9F -- through Hyprland's own range check (LuaRange::accepts, which is
// CLuaConfigFloat::parse's comparison), and still refuses a value clearly
// outside. The bounds are read from Config.cpp itself, so a key added later is
// covered without touching this file.
//
// The control: the same bounds UNWIDENED (what Config.cpp registered before)
// must refuse some of those end values -- 0.9 above all, the issue's case --
// or this test could not tell the fix from the bug.
#include "LuaRange.hpp"

#include <algorithm>
#include <cstdio>
#include <cstdlib>
#include <fstream>
#include <optional>
#include <regex>
#include <sstream>
#include <string>
#include <vector>

using namespace Hyprdrive::LuaRange;

static int g_checks = 0, g_failed = 0;
#define CHECK(c, ...)                                                                                                                                                              \
    do {                                                                                                                                                                           \
        ++g_checks;                                                                                                                                                                \
        if (!(c)) {                                                                                                                                                                \
            ++g_failed;                                                                                                                                                            \
            std::printf("FAIL %s:%d %s -- ", __FILE__, __LINE__, #c);                                                                                                             \
            std::printf(__VA_ARGS__);                                                                                                                                              \
            std::printf("\n");                                                                                                                                                     \
        }                                                                                                                                                                          \
    } while (0)

struct SBound {
    std::string           text; // as written in Config.cpp, F stripped
    std::optional<double> lua;  // the double a Lua config writing that number gives
    std::optional<float>  reg;  // the float Config.cpp hands luaRange
};

static SBound bound(std::string s) {
    s.erase(std::remove_if(s.begin(), s.end(), [](char c) { return c == ' '; }), s.end());
    if (s == "std::nullopt")
        return {s, std::nullopt, std::nullopt};
    std::string num = s;
    if (!num.empty() && (num.back() == 'F' || num.back() == 'f'))
        num.pop_back();
    if (!num.empty() && num.back() == '.')
        num += '0';
    // What the panel writes: Python's repr of the value, i.e. the shortest
    // decimal -- the same digits as the source literal.
    return {num, std::strtod(num.c_str(), nullptr), std::strtof(num.c_str(), nullptr)};
}

int main() {
    // ---- the helper on its own ----------------------------------------------
    CHECK(accepts(0.9, std::nullopt, widenMax(0.9F)), "0.9 within max 0.9");
    CHECK(!accepts(0.9, std::nullopt, 0.9F), "the bug: 0.9 > 0.9F");
    CHECK(accepts(0.1, widenMin(0.1F), std::nullopt), "0.1 within min 0.1");
    CHECK(!accepts(0.1, 0.1F, std::nullopt), "the bug's twin at a minimum: 0.1 < 0.1F");
    CHECK(widenMax(0.9F) > 0.9F && widenMin(0.9F) < 0.9F, "one step out");
    CHECK(std::nextafter(0.9F, 0.F) < 0.9F && widenMax(std::nextafter(0.9F, 0.F)) == 0.9F, "exactly one step");
    CHECK(!accepts(0.91, std::nullopt, widenMax(0.9F)), "0.91 is still over");
    CHECK(!accepts(0.0900001, widenMin(0.1F), std::nullopt), "0.0900001 is still under");
    // Stored as a float, the end value IS the old bound: the getters' clamps
    // to that bound do not change it.
    CHECK(static_cast<float>(0.9) == 0.9F, "0.9 stores as 0.9F");
    CHECK(widenMax(0.F) > 0.F && widenMin(0.F) < 0.F, "zero widens too (exact, harmless)");
    CHECK(!accepts(-1e-6, widenMin(0.F), std::nullopt), "a real negative is still under 0");

    // ---- every registered float bound ---------------------------------------
    const char*   path = "src/core/Config.cpp";
    std::ifstream in(path);
    if (!in) {
        std::printf("FAIL cannot read %s (run from the tree root)\n", path);
        return 1;
    }
    std::stringstream ss;
    ss << in.rdbuf();
    const std::string src = ss.str();

    const auto        body = src.find("static void registerConfigValuesFor()");
    CHECK(body != std::string::npos, "registerConfigValuesFor in Config.cpp");
    const std::string regs = src.substr(body);

    // No float key bypasses luaRange.
    CHECK(regs.find("SFloatValueOptions{") == std::string::npos, "a float key registered with a bare SFloatValueOptions (use luaRange)");

    // Every CFloatValue registration has a luaRange (the default-only ones too
    // would be fine, but there are none, and a missing range is worth a look).
    const std::regex FLOATKEY(R"(makeShared<CFloatValue>)");
    const auto       nFloat = std::distance(std::sregex_iterator(regs.begin(), regs.end(), FLOATKEY), std::sregex_iterator());

    const std::regex RANGE(R"(luaRange\(\s*([-0-9.Ff]+|std::nullopt)\s*,\s*([-0-9.Ff]+|std::nullopt)\s*\))");
    int              nRange = 0, controlRefused = 0, ends = 0;
    for (auto it = std::sregex_iterator(regs.begin(), regs.end(), RANGE); it != std::sregex_iterator(); ++it) {
        ++nRange;
        const SBound LO = bound((*it)[1]), HI = bound((*it)[2]);
        const auto   MIN = LO.reg ? std::optional<float>(widenMin(*LO.reg)) : std::nullopt;
        const auto   MAX = HI.reg ? std::optional<float>(widenMax(*HI.reg)) : std::nullopt;

        for (const SBound* B : {&LO, &HI}) {
            if (!B->lua)
                continue;
            ++ends;
            CHECK(accepts(*B->lua, MIN, MAX), "luaRange(%s, %s) refuses its own end %s", LO.text.c_str(), HI.text.c_str(), B->text.c_str());
            // Stored, the end is the registered bound bit for bit.
            CHECK(static_cast<float>(*B->lua) == *B->reg, "%s stores as its float", B->text.c_str());
            if (!accepts(*B->lua, LO.reg, HI.reg))
                ++controlRefused;
        }
        // Clearly outside: 1% of the span (at least 0.01) beyond each end.
        const double SPAN = (LO.lua && HI.lua) ? *HI.lua - *LO.lua : 1.0;
        const double STEP = std::max(0.01, SPAN * 0.01);
        if (HI.lua)
            CHECK(!accepts(*HI.lua + STEP, MIN, MAX), "luaRange(%s, %s) accepts %g", LO.text.c_str(), HI.text.c_str(), *HI.lua + STEP);
        if (LO.lua)
            CHECK(!accepts(*LO.lua - STEP, MIN, MAX), "luaRange(%s, %s) accepts %g", LO.text.c_str(), HI.text.c_str(), *LO.lua - STEP);
        // And the middle, of course.
        if (LO.lua && HI.lua)
            CHECK(accepts((*LO.lua + *HI.lua) / 2, MIN, MAX), "luaRange(%s, %s) refuses its middle", LO.text.c_str(), HI.text.c_str());
    }
    CHECK(nRange >= 19, "only %d luaRange registrations found", nRange);
    CHECK(nRange == nFloat, "%d float keys, %d luaRange calls", int(nFloat), nRange);
    CHECK(controlRefused > 0, "the unwidened control refused nothing: this test cannot see the bug");

    std::printf("%d checks, %d failed; %d float ranges, %d end values, %d refused by the unwidened control\n", g_checks, g_failed, nRange, ends, controlRefused);
    return g_failed ? 1 : 0;
}
