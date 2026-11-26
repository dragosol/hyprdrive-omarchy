// Host test for the dock menu's type-to-filter and its Maximize / Fullscreen
// placement (DockMenuModel.hpp, owner 2026-11-26): what a query matches
// (window titles, the app's name, option labels, any case), which separators
// stay, the keys on the filtered list, the Escape order, the 1 vs >1 window
// rule, the per-row buttons acting on THEIR row's window (a stub dispatcher
// records what would be sent), the fold's reversibility, and the grouped
// button boxes.
#include "DockMenuModel.hpp"
#include "FieldSpring.hpp"

#include <cmath>
#include <cstdio>
#include <format>
#include <limits>
#include <string>
#include <vector>

using namespace Hyprdrive::Dock::MenuModel;

static int g_checks = 0, g_failed = 0;
#define CHECK(c)                                                                                                                                                                   \
    do {                                                                                                                                                                           \
        ++g_checks;                                                                                                                                                                \
        if (!(c)) {                                                                                                                                                                \
            ++g_failed;                                                                                                                                                            \
            std::printf("FAIL %s:%d %s\n", __FILE__, __LINE__, #c);                                                                                                               \
        }                                                                                                                                                                          \
    } while (0)

// Stand-ins for the menu's SRow / SInline / ERow: the same field names, so the
// model's templates are exercised exactly as DockMenu.cpp uses them.
enum class EKind { Separator, Window, Maximize, Fullscreen, MoveHere, Close, NewWindow, Quit };
struct SInline {
    EKind       kind = EKind::Separator;
    std::string glyph, label;
    bool        on = false;
};
struct SRow {
    EKind                kind = EKind::Separator;
    std::string          label;
    uintptr_t            window = 0; // the window's address
    std::vector<SInline> inlines;
};

// The stub dispatcher: what activateRow would ask the compositor for.
static std::vector<std::string> g_sent;
struct SWin {
    uintptr_t addr;
    bool      maximized = false, fullscreen = false, sizable = true;
};
static void dispatch(const SRow& row, int inl, const std::vector<SWin>& wins) {
    const auto P = pickFor(row, inl);
    for (const auto& W : wins) {
        if (W.addr != P.window)
            continue;
        if (P.kind != EKind::Maximize && P.kind != EKind::Fullscreen)
            return;
        const auto M = sizeRequest(P.kind == EKind::Maximize, W.maximized, W.fullscreen);
        g_sent.push_back(std::format("fullscreenstate {} address:0x{:x}", M == ESizeMode::None ? "none" : M == ESizeMode::Maximized ? "maximized" : "fullscreen", W.addr));
    }
}

int main() {
    // MATCHING: titles, the app name, labels; any case; blanks around ignored.
    {
        CHECK(rowMatches("", {"anything"}));
        CHECK(rowMatches("  ", {"x"}));
        CHECK(rowMatches("read", {"README.md - Zed", "Zed"}));
        CHECK(rowMatches("ZED", {"README.md - Zed", "Zed"}));
        CHECK(rowMatches("zed", {"main.cpp", "Zed"})); // the app's name matches every window
        CHECK(!rowMatches("vim", {"main.cpp", "Zed"}));
        CHECK(rowMatches("full", {"", "Maximize", "Fullscreen"})); // a split row's segment
        CHECK(rowMatches("Quit", {"Quit 3 Windows"}));
        CHECK(rowMatches(" new ", {"New Window"}));
        CHECK(rowMatches("ß", {"Straße"})); // UTF-8 passes through byte for byte
        CHECK(!rowMatches("x", {}));
        CHECK(foldCase("AbC-Ü") == "abc-Ü");
    }

    // FILTERING A MENU: an app menu with three windows.
    const std::vector<SFilterRow> MENU = {
        {false, {"New Window"}},                       // 0
        {false, {"Open in Empty Workspace"}},          // 1
        {false, {"Always Open in", "Empty Workspace", "Fullscreen"}}, // 2
        {true, {}},                                    // 3
        {false, {"README.md - Zed", "Zed"}},           // 4
        {false, {"main.cpp - Zed", "Zed"}},            // 5
        {false, {"notes.txt - Zed", "Zed"}},           // 6
        {false, {"Show Windows"}},                     // 7
        {false, {"Minimize All"}},                     // 8
        {true, {}},                                    // 9
        {false, {"Add to Favorites"}},                 // 10
        {false, {"Get Info"}},                         // 11
        {true, {}},                                    // 12
        {false, {"Quit 3 Windows"}},                   // 13
        {false, {"Force Quit"}},                       // 14
    };
    {
        const auto ALL = filterRows(MENU, "");
        CHECK(!ALL.active && !ALL.none);
        CHECK(std::ranges::all_of(ALL.show, [](bool b) { return b; }));

        const auto MAIN = filterRows(MENU, "MAIN");
        CHECK(MAIN.active && !MAIN.none);
        for (size_t i = 0; i < MENU.size(); ++i)
            CHECK(MAIN.show[i] == (i == 5)); // one window, no separator alone

        const auto QUIT = filterRows(MENU, "quit");
        CHECK(QUIT.show[13] && QUIT.show[14] && !QUIT.show[12]); // no separator at the top

        // "work": rows 1, 2 (chip label) -- and nothing past them
        const auto WORK = filterRows(MENU, "work");
        CHECK(WORK.show[1] && WORK.show[2] && !WORK.show[3] && !WORK.show[0]);

        // "in": rows on both sides of separators keep ONE separator between groups
        const auto IN = filterRows(MENU, "in");
        CHECK(IN.show[0] && IN.show[1] && IN.show[2]); // New Window, Open in, Always Open in
        CHECK(IN.show[3]);                              // between them and Show Windows / Minimize
        CHECK(IN.show[7] && IN.show[8]);
        CHECK(IN.show[9] && IN.show[11]);  // Get Info
        CHECK(IN.show[12] && IN.show[13]); // Quit 3 Windows
        CHECK(IN.show[5]); // "main.cpp - Zed"
        CHECK(!IN.show[4] && !IN.show[6] && !IN.show[10] && !IN.show[14]);
        // never two separators shown with nothing between
        for (size_t i = 0; i + 1 < MENU.size(); ++i)
            CHECK(!(MENU[i].separator && MENU[i + 1].separator && IN.show[i] && IN.show[i + 1]));

        const auto ZED = filterRows(MENU, "zed"); // the app name: every window
        CHECK(ZED.show[4] && ZED.show[5] && ZED.show[6] && !ZED.show[3] && !ZED.show[9]);

        const auto NONE = filterRows(MENU, "qqq");
        CHECK(NONE.active && NONE.none);
        CHECK(std::ranges::none_of(NONE.show, [](bool b) { return b; }));
    }

    // THE KEYS on the filtered list: Down from nothing lands on the first
    // match, wraps, Up from nothing the last, Right walks a window row's buttons.
    {
        const auto F = filterRows(MENU, "zed");
        std::vector<SNavRow> nav(MENU.size());
        for (size_t i = 0; i < MENU.size(); ++i) {
            nav[i].selectable = F.show[i] && !MENU[i].separator;
            if (i >= 4 && i <= 6)
                nav[i].buttons = {i != 4, true, true, true, true, true}; // row 4: on this desktop, no Move Here
        }
        SSel s = navMove(nav, {}, ENav::Down);
        CHECK((s == SSel{4, -1}));
        s = navMove(nav, s, ENav::Down);
        CHECK((s == SSel{5, -1}));
        s = navMove(nav, s, ENav::Down);
        s = navMove(nav, s, ENav::Down);
        CHECK((s == SSel{4, -1})); // wrapped
        CHECK((navMove(nav, {}, ENav::Up) == SSel{6, -1}));
        CHECK((navMove(nav, {4, -1}, ENav::Up) == SSel{6, -1}));
        // Right: into the buttons, skipping an empty slot; stops at the last.
        s = navMove(nav, {4, -1}, ENav::Right);
        CHECK((s == SSel{4, 1}));
        for (int k = 0; k < 10; ++k)
            s = navMove(nav, s, ENav::Right);
        CHECK((s == SSel{4, 5}));
        // Left all the way back returns to the row.
        for (int k = 0; k < 10; ++k)
            s = navMove(nav, s, ENav::Left);
        CHECK((s == SSel{4, -1}));
        // Up/Down from a button lands on the next row itself.
        CHECK((navMove(nav, {5, 3}, ENav::Down) == SSel{6, -1}));
        // A row hidden by the query is never stopped on.
        const auto ONE = filterRows(MENU, "notes");
        for (size_t i = 0; i < MENU.size(); ++i)
            nav[i].selectable = ONE.show[i] && !MENU[i].separator;
        CHECK((navMove(nav, {}, ENav::Down) == SSel{6, -1}));
        CHECK((navMove(nav, {6, -1}, ENav::Down) == SSel{6, -1}));
        CHECK((navMove(nav, {6, -1}, ENav::Up) == SSel{6, -1}));
        // keepOrFirst: the selection survives a query that keeps its row...
        CHECK((keepOrFirst(nav, {6, 2}) == SSel{6, 2}));
        // ...and moves to the first match when its row goes.
        CHECK((keepOrFirst(nav, {13, -1}) == SSel{6, -1}));
        // Nothing selectable: nothing selected, and the keys change nothing.
        for (auto& N : nav)
            N.selectable = false;
        CHECK((keepOrFirst(nav, {6, -1}) == SSel{}));
        CHECK((navMove(nav, {}, ENav::Down) == SSel{}));
        CHECK((navMove(nav, {}, ENav::Right) == SSel{}));
        // A segmented row: its segments are its stops, never the row itself.
        std::vector<SNavRow> seg{{true, false, {}}, {true, true, {true, true}}};
        CHECK((navMove(seg, {0, -1}, ENav::Down) == SSel{1, 0}));
        CHECK((navMove(seg, {1, 0}, ENav::Right) == SSel{1, 1}));
        CHECK((navMove(seg, {1, 0}, ENav::Left) == SSel{1, 0}));
        CHECK(navMove({}, {}, ENav::Down) == SSel{});
    }

    // ESCAPE: the first clears a query, the next closes; no query: closes.
    {
        std::string query = "ma";
        bool        open  = true;
        const auto  esc   = [&] {
            if (escapeAction(query) == EEscape::ClearFilter)
                query.clear();
            else
                open = false;
        };
        esc();
        CHECK(open && query.empty());
        esc();
        CHECK(!open);
        CHECK(escapeAction("") == EEscape::Close);
        CHECK(escapeAction(" ") == EEscape::ClearFilter);
    }

    // THE 1 vs >1 WINDOW RULE.
    {
        CHECK(sizeControls(0, false) == ESizeControls::None);
        CHECK(sizeControls(1, true) == ESizeControls::Standalone);
        CHECK(sizeControls(1, false) == ESizeControls::None); // minimized / in a scratchpad: as before
        CHECK(sizeControls(2, true) == ESizeControls::PerRow);
        CHECK(sizeControls(2, false) == ESizeControls::PerRow);
        CHECK(sizeControls(7, true) == ESizeControls::PerRow);
        CHECK(maximizeFace(false).label == std::string("Maximize") && !maximizeFace(false).on);
        CHECK(maximizeFace(true).label == std::string("Restore") && maximizeFace(true).on);
        CHECK(fullscreenFace(true).label == std::string("Exit Fullscreen"));
        CHECK(fullscreenFace(false).label == std::string("Fullscreen"));
    }

    // THE BUTTONS ACT ON THEIR ROW'S WINDOW.
    {
        const std::vector<SWin> WINS = {{0xa1, false, false, true}, {0xb2, true, false, true}, {0xc3, false, true, true}, {0xd4, false, false, false}};
        std::vector<SRow>       rows;
        for (const auto& W : WINS) {
            SRow r{.kind = EKind::Window, .label = std::format("win {:x}", W.addr), .window = W.addr};
            r.inlines.push_back({.kind = EKind::MoveHere});
            r.inlines.push_back({.kind = EKind::Close});
            appendSizeButtons(r.inlines, W.sizable, W.maximized, W.fullscreen, EKind::Maximize, EKind::Fullscreen, EKind::Separator, "MAX", "RESTORE", "FULL", "EXIT");
            rows.push_back(std::move(r));
        }
        // Glyphs and names follow each window's state.
        CHECK(rows[0].inlines[2].glyph == "MAX" && rows[0].inlines[2].label == "Maximize" && !rows[0].inlines[2].on);
        CHECK(rows[1].inlines[2].glyph == "RESTORE" && rows[1].inlines[2].label == "Restore" && rows[1].inlines[2].on);
        CHECK(rows[2].inlines[3].glyph == "EXIT" && rows[2].inlines[3].label == "Exit Fullscreen" && rows[2].inlines[3].on);
        CHECK(rows[1].inlines[3].glyph == "FULL" && !rows[1].inlines[3].on);
        // A minimized window: two empty slots, still there.
        CHECK(rows[3].inlines.size() == 4 && rows[3].inlines[2].kind == EKind::Separator && rows[3].inlines[3].kind == EKind::Separator);

        g_sent.clear();
        dispatch(rows[0], 2, WINS); // row 0's Maximize
        dispatch(rows[1], 2, WINS); // row 1's Restore
        dispatch(rows[2], 3, WINS); // row 2's Exit Fullscreen
        dispatch(rows[1], 3, WINS); // row 1's Fullscreen
        dispatch(rows[3], 2, WINS); // an empty slot: nothing
        dispatch(rows[0], -1, WINS); // the row itself: not a size change
        CHECK(g_sent.size() == 4);
        CHECK(g_sent.size() > 0 && g_sent[0] == "fullscreenstate maximized address:0xa1");
        CHECK(g_sent.size() > 1 && g_sent[1] == "fullscreenstate none address:0xb2");
        CHECK(g_sent.size() > 2 && g_sent[2] == "fullscreenstate none address:0xc3");
        CHECK(g_sent.size() > 3 && g_sent[3] == "fullscreenstate fullscreen address:0xb2");
        const auto P = pickFor(rows[2], 3);
        CHECK(P.kind == EKind::Fullscreen && P.window == 0xc3);
        const auto R = pickFor(rows[2], 99);
        CHECK(R.kind == EKind::Window && R.window == 0xc3);
    }

    // THE FOLD: eased, reversible from where it is, spam-proof.
    {
        SFold f = SFold::at(1.F);
        CHECK(f.level(0.0, 180.F) == 1.F && !f.running(0.0, 180.F));
        f.aim(0.F, 1000.0, 180.F);
        CHECK(f.running(1000.0, 180.F));
        const float MID = f.level(1090.0, 180.F);
        CHECK(MID > 0.45F && MID < 0.55F);
        // Turned round mid-way: continues from the level it has.
        f.aim(1.F, 1090.0, 180.F);
        CHECK(std::abs(f.level(1090.0, 180.F) - MID) < 1e-4F);
        CHECK(f.level(1090.0 + 180.0, 180.F) == 1.F);
        // Monotonic on each leg: no overshoot.
        float prev = f.level(1090.0, 180.F);
        for (int t = 1; t <= 180; ++t) {
            const float L = f.level(1090.0 + t, 180.F);
            CHECK(L >= prev - 1e-6F && L <= 1.F);
            prev = L;
        }
        // Spam: any number of fast flips ends at the last target, never outside 0..1.
        SFold s = SFold::at(1.F);
        double now = 0.0;
        for (int k = 0; k < 200; ++k) {
            s.aim(k % 2 ? 1.F : 0.F, now, 180.F);
            const float L = s.level(now + 7.0, 180.F);
            CHECK(L >= 0.F && L <= 1.F);
            now += 7.0 + (k % 5);
        }
        s.aim(0.F, now, 180.F);
        CHECK(s.level(now + 181.0, 180.F) == 0.F);
        // Motion off (0 ms): at the target at once.
        SFold o = SFold::at(1.F);
        o.aim(0.F, 5.0, 0.F);
        CHECK(o.level(5.0, 0.F) == 0.F && !o.running(5.0, 0.F));
        CHECK(o.level(std::numeric_limits<double>::quiet_NaN(), 180.F) == 0.F);
    }

    // THE GROUPED BUTTONS: moves + close, a gap, then Maximize | Fullscreen at the right end.
    {
        const auto B = rowButtonsGrouped(500.0, 30.0, 6, 4, 8.0);
        CHECK(B.size() == 6);
        CHECK(B[5].x + B[5].w == 500.0 && B[4].x + B[4].w == B[5].x); // the pair, touching, ending at the edge
        CHECK(B[3].x + B[3].w == B[4].x - 8.0);                         // the gap
        CHECK(B[0].x == 500.0 - 6 * 30.0 - 8.0);
        for (size_t i = 0; i + 1 < 4; ++i)
            CHECK(B[i].x + B[i].w == B[i + 1].x);
        // first >= n: rowButtons exactly (the one-window menu's rows)
        const auto A = rowButtonsGrouped(500.0, 30.0, 4, 4, 8.0);
        const auto C = rowButtons(500.0, 30.0, 4);
        CHECK(A.size() == C.size());
        for (size_t i = 0; i < A.size() && i < C.size(); ++i)
            CHECK(A[i].x == C[i].x && A[i].w == C[i].w);
        CHECK(rowButtonsGrouped(std::numeric_limits<double>::quiet_NaN(), 30.0, 6, 4, 8.0).size() == 6);
    }

    // THE PILL (owner, 2026-11-26: "should only appear when I start typing,
    // of course, with the same animations as all the other filters"): the
    // stack fan's step, stepFilterPill. 16 ms frames; pad 20, end room 16 (the
    // overview pill's), cap 300.
    {
        const auto frames = [](float& w, float& v, float& sc, float& sv, bool q, float content, int n, float* maxSeen = nullptr, float* minSeen = nullptr) {
            for (int k = 0; k < n; ++k) {
                stepFilterPill(w, v, sc, sv, q, content, 300.F, 20.F, 16.F, 16.F);
                if (maxSeen)
                    *maxSeen = std::max(*maxSeen, w);
                if (minSeen)
                    *minSeen = std::min(*minSeen, w);
            }
        };
        float w = 0, v = 0, sc = 0, sv = 0;
        // Nothing typed: nothing there, however long the menu is up.
        frames(w, v, sc, sv, false, 0.F, 300);
        CHECK(w == 0.F && v == 0.F && sc == 0.F);
        CHECK(!stepFilterPill(w, v, sc, sv, false, 0.F, 300.F, 20.F, 16.F, 16.F)); // and asks for no frames
        // The first key: it grows, and settles on the query's width.
        stepFilterPill(w, v, sc, sv, true, 10.F, 300.F, 20.F, 16.F, 16.F);
        CHECK(w > 0.F);
        frames(w, v, sc, sv, true, 10.F, 400);
        CHECK(std::abs(w - std::ceil(2 * 20.F + 10.F + 16.F)) < 1e-3F);
        // Cleared: back to nothing, exactly, and at rest.
        float lo = 1e9F;
        frames(w, v, sc, sv, false, 10.F, 600, nullptr, &lo);
        CHECK(w == 0.F && v == 0.F);
        // Reversible: cleared mid-entry, it turns from where it is -- no jump
        // between frames bigger than the entry's own largest step.
        w = v = sc = sv = 0;
        float prev = 0, biggest = 0;
        for (int k = 0; k < 6; ++k) {
            stepFilterPill(w, v, sc, sv, true, 10.F, 300.F, 20.F, 16.F, 16.F);
            biggest = std::max(biggest, std::abs(w - prev));
            prev    = w;
        }
        const float MIDW = w;
        stepFilterPill(w, v, sc, sv, false, 10.F, 300.F, 20.F, 16.F, 16.F);
        CHECK(std::abs(w - MIDW) <= biggest + 1e-3F);
        // Spam: any number of fast type/clear flips ends where the last one says.
        w = v = sc = sv = 0;
        for (int k = 0; k < 300; ++k)
            stepFilterPill(w, v, sc, sv, k % 2 == 0, 10.F, 300.F, 20.F, 16.F, 4.F + (k % 7));
        CHECK(std::isfinite(w) && std::isfinite(v));
        frames(w, v, sc, sv, false, 10.F, 800);
        CHECK(w == 0.F);
        // A long query: capped at the room, the rest slid left.
        frames(w, v, sc, sv, true, 900.F, 800);
        CHECK(std::abs(w - 300.F) < 1e-3F && std::abs(sc - (std::ceil(2 * 20.F + 900.F + 16.F) - 300.F)) < 1e-3F);
        // Motion off (a snapping clock): on the goal at once, both ways.
        float a = 0, av = 0, b = 0, bv = 0;
        stepFilterPill(a, av, b, bv, true, 10.F, 300.F, 20.F, 16.F, Hyprdrive::Motion::SNAP_MS);
        CHECK(a == std::ceil(2 * 20.F + 10.F + 16.F) && av == 0.F);
        stepFilterPill(a, av, b, bv, false, 10.F, 300.F, 20.F, 16.F, Hyprdrive::Motion::SNAP_MS);
        CHECK(a == 0.F);
    }

    std::printf("dock_menu_filter_test: %d checks, %d failed\n", g_checks, g_failed);
    return g_failed ? 1 : 0;
}
