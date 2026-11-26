// Host test for AttentionModel.hpp: an urgent event for an app with "Focus
// When It Needs Attention" dispatches a focus, one with "Never Ask for
// Attention" is cleared and held from focusing, an untoggled app is left
// marked exactly as before; Never wins over Focus; the Get Info toggles are
// exclusive. A stub compositor records every call by window address.
#include "AttentionModel.hpp"

#include <cstdint>
#include <cstdio>
#include <format>
#include <map>
#include <string>
#include <vector>

using namespace Hyprdrive::Dock::Attention;

static int g_checks = 0, g_failed = 0;
#define CHECK(c)                                                                                                                                                                   \
    do {                                                                                                                                                                           \
        ++g_checks;                                                                                                                                                                \
        if (!(c)) {                                                                                                                                                                \
            ++g_failed;                                                                                                                                                            \
            std::printf("FAIL %s:%d %s\n", __FILE__, __LINE__, #c);                                                                                                               \
        }                                                                                                                                                                          \
    } while (0)

struct SWin {
    uintptr_t   addr;
    std::string app;
    bool        urgent = true;
    bool        held   = false;
};

int main() {
    std::map<std::string, SAppFlags> store = {
        {"zen.desktop", {.focus = true}},
        {"steam_app_1.desktop", {.never = true}},
        {"both.desktop", {.focus = true, .never = true}}, // edited by hand
    };
    std::vector<std::string> sent;
    const auto flagsFor = [&](SWin* w) {
        const auto IT = store.find(w->app);
        return IT == store.end() ? SAppFlags{} : IT->second;
    };
    const auto clear = [&](SWin* w) {
        w->urgent = false;
        sent.push_back(std::format("clear 0x{:x}", w->addr));
    };
    const auto hold = [&](SWin* w) {
        w->held = true;
        sent.push_back(std::format("hold 0x{:x}", w->addr));
    };
    const auto focus = [&](SWin* w) { sent.push_back(std::format("focuswindow address:0x{:x}", w->addr)); };
    const auto urgent = [&](SWin& w) { return onUrgent(&w, w.urgent, flagsFor, clear, hold, focus); };

    // Focus: dispatched for that window, mark left for focus to clear.
    {
        SWin z{0x10, "zen.desktop"};
        sent.clear();
        CHECK(urgent(z) == EAction::Focus);
        CHECK(sent.size() == 1 && sent[0] == "focuswindow address:0x10");
        CHECK(z.urgent && !z.held);
    }
    // Never: cleared, held from focusing, nothing dispatched.
    {
        SWin g{0x20, "steam_app_1.desktop"};
        sent.clear();
        CHECK(urgent(g) == EAction::Ignore);
        CHECK(sent.size() == 2 && sent[0] == "clear 0x20" && sent[1] == "hold 0x20");
        CHECK(!g.urgent && g.held);
        // Asked again: still ignored, never a focus.
        g.urgent = true;
        sent.clear();
        CHECK(urgent(g) == EAction::Ignore);
        for (const auto& S : sent)
            CHECK(!S.starts_with("focuswindow"));
    }
    // Untoggled: unchanged, nothing called.
    {
        SWin k{0x30, "kitty.desktop"};
        sent.clear();
        CHECK(urgent(k) == EAction::Mark);
        CHECK(sent.empty() && k.urgent && !k.held);
        SWin unknown{0x31, ""};
        CHECK(urgent(unknown) == EAction::Mark && sent.empty());
    }
    // Both on (a hand-edited store): Never wins.
    {
        SWin b{0x40, "both.desktop"};
        sent.clear();
        CHECK(urgent(b) == EAction::Ignore);
        CHECK(sent.size() == 2 && !b.urgent);
    }
    // A window no longer urgent (focused meanwhile): nothing.
    {
        SWin z{0x50, "zen.desktop", false};
        sent.clear();
        CHECK(urgent(z) == EAction::Mark && sent.empty());
    }
    // decide alone.
    CHECK(decide({}) == EAction::Mark);
    CHECK(decide({.focus = true}) == EAction::Focus);
    CHECK(decide({.never = true}) == EAction::Ignore);
    CHECK(decide({.focus = true, .never = true}) == EAction::Ignore);

    // The Get Info toggles: exclusive.
    {
        SAppFlags f{};
        f = toggled(f, false);
        CHECK(f.focus && !f.never);
        f = toggled(f, true); // Never on clears Focus
        CHECK(!f.focus && f.never);
        f = toggled(f, false); // Focus on clears Never
        CHECK(f.focus && !f.never);
        f = toggled(f, false); // Focus off
        CHECK(!f.focus && !f.never);
        f = toggled(f, true);
        f = toggled(f, true); // Never off
        CHECK(!f.focus && !f.never);
        // From a both-on store: a click leaves at most one on.
        CHECK(!(toggled({true, true}, false).focus && toggled({true, true}, false).never));
        CHECK(!(toggled({true, true}, true).focus && toggled({true, true}, true).never));
    }

    std::printf("attention_model_test: %d checks, %d failed\n", g_checks, g_failed);
    return g_failed ? 1 : 0;
}
