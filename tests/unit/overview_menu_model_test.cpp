// Host test for OverviewMenuModel.hpp and OverlayMenu.hpp: what the strip's
// desktop menu and a search result's menu offer for each set of facts, what
// every strip action asks of the overview (a stub IStripOps records it), the
// Close All confirm and the Move Windows submenu in place, and the keyboard's
// walk over a menu (Up/Down/Left/Right/Home/End, disabled rows skipped).
#include "OverviewMenuModel.hpp"

#include <cstdio>
#include <string>
#include <vector>

using namespace Hyprdrive;
using namespace Hyprdrive::OverviewMenu;
using OverlayMenu::EKind;
using OverlayMenu::SItem;

static int g_checks = 0, g_failed = 0;
#define CHECK(c)                                                                                                                                                                   \
    do {                                                                                                                                                                           \
        ++g_checks;                                                                                                                                                                \
        if (!(c)) {                                                                                                                                                                \
            ++g_failed;                                                                                                                                                            \
            std::printf("FAIL %s:%d %s\n", __FILE__, __LINE__, #c);                                                                                                               \
        }                                                                                                                                                                          \
    } while (0)

// The menu as one line: rows by label (segments in []), "-" a separator,
// "~" a disabled row, "!" a danger row, "*" a lit segment.
static std::string shape(const std::vector<SItem>& items) {
    std::string out;
    for (const auto& I : items) {
        if (!out.empty())
            out += " | ";
        switch (I.kind) {
            case EKind::Separator: out += "-"; break;
            case EKind::Header: out += "#" + I.label; break;
            case EKind::Row: out += (I.disabled ? "~" : "") + std::string(I.danger ? "!" : "") + I.label; break;
            case EKind::Segments: {
                out += I.label + "[";
                for (size_t s = 0; s < I.segments.size(); ++s)
                    out += (s ? "," : "") + std::string(I.segments[s].disabled ? "~" : "") + (I.segments[s].on ? "*" : "") + I.segments[s].label;
                out += "]";
                break;
            }
        }
    }
    return out;
}
static const SItem* byAction(const std::vector<SItem>& items, const std::string& a) {
    for (const auto& I : items) {
        if (I.action == a)
            return &I;
        for (const auto& S : I.segments)
            if (S.action == a)
                return &S;
    }
    return nullptr;
}

struct SStub final : IStripOps {
    std::vector<std::string> calls;
    bool moveDesktop(size_t from, size_t to) override {
        calls.push_back("move " + std::to_string(from) + "->" + std::to_string(to));
        return true;
    }
    bool newDesktopAfter(long long id) override {
        calls.push_back("new-after " + std::to_string(id));
        return true;
    }
    bool moveWindows(long long from, long long to) override {
        calls.push_back("windows " + std::to_string(from) + "->" + std::to_string(to));
        return true;
    }
    bool moveWindowsToEmpty(long long from) override {
        calls.push_back("windows " + std::to_string(from) + "->empty");
        return true;
    }
    bool setLayout(long long id, const std::string& l) override {
        calls.push_back("layout " + std::to_string(id) + " " + l);
        return true;
    }
    bool closeWindows(long long id) override {
        calls.push_back("close " + std::to_string(id));
        return true;
    }
    bool removeDesktop(long long id) override {
        calls.push_back("remove " + std::to_string(id));
        return true;
    }
    bool clearEmpty() override {
        calls.push_back("cleanup");
        return true;
    }
};


struct STileStub final : ITileOps {
    std::vector<std::string> calls;
    bool rec(std::string c) {
        calls.push_back(std::move(c));
        return true;
    }
    bool goTo() override { return rec("go"); }
    bool moveTo(long long d) override { return rec("to " + std::to_string(d)); }
    bool moveHere() override { return rec("here"); }
    bool moveToNew() override { return rec("to new"); }
    bool scratchpad() override { return rec("scratchpad"); }
    bool fullscreen() override { return rec("fullscreen"); }
    bool toggleFloat() override { return rec("float"); }
    bool minimize() override { return rec("minimize"); }
    bool show() override { return rec("show"); }
    bool info() override { return rec("info"); }
    bool close() override { return rec("close"); }
    bool unstack() override { return rec("unstack"); }
};

static STileFacts tile() {
    STileFacts t;
    t.valid   = true;
    t.title   = "notes.txt - Editor";
    t.where   = "Desktop 2";
    t.desktop = 2;
    t.info    = true;
    t.others  = {{1, "Desktop 1", 2}, {3, "Desktop 3", 0}};
    return t;
}

static SDeskFacts middle() {
    SDeskFacts d;
    d.label               = "Desktop 2";
    d.id                  = 2;
    d.index               = 1;
    d.count               = 4;
    d.windows             = 3;
    d.movable             = true;
    d.beforeLastPopulated = true;
    d.removableEmpties    = 1;
    d.others              = {{1, "Desktop 1", 2}, {3, "Desktop 3", 0}, {4, "Desktop 4", 1}};
    d.layouts             = true;
    d.layout              = "scrolling";
    d.mosaic              = true;
    return d;
}

int main() {
    // ---------------------------------------------------------- the strip
    {
        const auto D = middle();
        CHECK(shape(stripItems(D)) ==
              "#Desktop 2 | [Move Left,Move Right] | - | New Desktop After This | Move Windows to | Layout[Dwindle,*Scrolling,Mosaic] | - | Clear Empty Desktops | - | !Close All Windows");
        CHECK(stripItems(D).front().hint == "3 windows");
        CHECK(byAction(stripItems(D), A_CLEANUP)->hint == "1");
    }
    // The ends: Move Left on the first desktop, Move Right on the last, both greyed.
    {
        auto D  = middle();
        D.index = 0;
        CHECK(shape(stripItems(D)).starts_with("#Desktop 2 | [~Move Left,Move Right]"));
        D.index = 3;
        CHECK(shape(stripItems(D)).starts_with("#Desktop 2 | [Move Left,~Move Right]"));
    }
    // An empty desktop (a hole): no moves (the drag would not pick it up), no
    // windows to move or close, Remove This Desktop; Clean Up greyed with none.
    {
        auto D             = middle();
        D.windows          = 0;
        D.movable          = false;
        D.removableEmpties = 0;
        D.mosaic           = false;
        D.layout           = "dwindle";
        CHECK(shape(stripItems(D)) ==
              "#Desktop 2 | [~Move Left,~Move Right] | - | New Desktop After This | ~Move Windows to | Layout[*Dwindle,Scrolling] | - | Remove This Desktop | ~Clear Empty Desktops");
        CHECK(stripItems(D).front().hint == "empty");
        // The one on screen, or the spare after the last with windows: greyed.
        D.shown = true;
        CHECK(byAction(stripItems(D), A_REMOVE)->disabled);
        D.shown               = false;
        D.beforeLastPopulated = false;
        CHECK(byAction(stripItems(D), A_REMOVE)->disabled);
    }
    // A desktop on Mosaic while Mosaic was switched off still shows its own layout.
    {
        auto D   = middle();
        D.mosaic = false;
        D.layout = "mosaic";
        CHECK(shape(stripItems(D)).find("Layout[Dwindle,Scrolling,*Mosaic]") != std::string::npos);
    }
    // No layout script, or a desktop that is not one of the row's numbered
    // ones (a named or visiting desktop): no Layout row, no moves.
    {
        auto D    = middle();
        D.layouts = false;
        CHECK(shape(stripItems(D)).find("Layout") == std::string::npos);
        D.layouts  = true;
        D.ordinary = false;
        CHECK(shape(stripItems(D)) == "#Desktop 2 | - | Move Windows to | - | Clear Empty Desktops | - | !Close All Windows");
    }
    // New Desktop After This is greyed when an empty one is already next.
    {
        auto D      = middle();
        D.nextEmpty = true;
        CHECK(byAction(stripItems(D), A_NEW_AFTER)->disabled);
    }

    // What each action asks for.
    {
        const auto D   = middle();
        const auto run = [&](const std::string& a, SDeskFacts d = middle()) {
            SStub ops;
            auto  r = runStrip(a, d, ops);
            return std::make_pair(ops.calls, r);
        };
        CHECK(run(A_LEFT).first == std::vector<std::string>{"move 1->0"});
        CHECK(run(A_RIGHT).first == std::vector<std::string>{"move 1->2"});
        CHECK(run(A_NEW_AFTER).first == std::vector<std::string>{"new-after 2"});
        CHECK(run(std::string(A_LAYOUT) + "dwindle").first == std::vector<std::string>{"layout 2 dwindle"});
        CHECK(run(std::string(A_LAYOUT) + "mosaic").first == std::vector<std::string>{"layout 2 mosaic"});
        CHECK(run(A_CLEANUP).first == std::vector<std::string>{"cleanup"});
        CHECK(run(A_MOVE_EMPTY).first == std::vector<std::string>{"windows 2->empty"});
        CHECK(run(std::string(A_MOVE_TO) + "4").first == std::vector<std::string>{"windows 2->4"});
        // Every action closes the menu, except the two that show something in place.
        CHECK(!run(A_LEFT).second.stay && !run(A_CLEANUP).second.stay);

        // The ends and the greyed rows do nothing even when asked.
        auto first  = middle();
        first.index = 0;
        CHECK(run(A_LEFT, first).first.empty());
        auto last  = middle();
        last.index = 3;
        CHECK(run(A_RIGHT, last).first.empty());
        auto still    = middle();
        still.movable = false;
        CHECK(run(A_LEFT, still).first.empty() && run(A_RIGHT, still).first.empty());
        auto noMosaic   = middle();
        noMosaic.mosaic = false;
        CHECK(run(std::string(A_LAYOUT) + "mosaic", noMosaic).first.empty());
        CHECK(run(std::string(A_LAYOUT) + "master").first.empty());
        CHECK(run(std::string(A_LAYOUT) + "dwindle;id").first.empty());
        auto noScript    = middle();
        noScript.layouts = false;
        CHECK(run(std::string(A_LAYOUT) + "dwindle", noScript).first.empty());
        CHECK(run(std::string(A_MOVE_TO) + "9").first.empty());   // not a desktop of the row
        CHECK(run(std::string(A_MOVE_TO) + "4x").first.empty());  // not a number
        CHECK(run(std::string(A_MOVE_TO) + "").first.empty());
        CHECK(run(A_REMOVE).first.empty()); // it has windows
        auto none             = middle();
        none.removableEmpties = 0;
        CHECK(run(A_CLEANUP, none).first.empty());
        CHECK(run("strip:nonsense").first.empty());

        // Remove This Desktop: an empty hole only.
        auto hole    = middle();
        hole.windows = 0;
        CHECK(run(A_REMOVE, hole).first == std::vector<std::string>{"remove 2"});
        hole.shown = true;
        CHECK(run(A_REMOVE, hole).first.empty());

        // Close All Windows asks again, in place; only the second click closes.
        auto [calls, reply] = run(A_CLOSE_ALL);
        CHECK(calls.empty() && reply.stay && reply.swap);
        CHECK(byAction(reply.rows, A_CLOSE_SURE) && byAction(reply.rows, A_CLOSE_SURE)->label == "Click again to close 3 windows");
        CHECK(byAction(reply.rows, A_CLOSE_SURE)->danger);
        // The plate is measured for the confirm from the start (it must not widen under the click).
        CHECK(byAction(stripItems(D), A_CLOSE_ALL)->widest == "Click again to close 3 windows");
        CHECK(!byAction(reply.rows, A_CLOSE_ALL));
        CHECK(reply.rows.size() == stripItems(D).size()); // the same rows, the same places
        auto one    = middle();
        one.windows = 1;
        CHECK(byAction(run(A_CLOSE_ALL, one).second.rows, A_CLOSE_SURE)->label == "Click again to close 1 window");
        CHECK(run(A_CLOSE_SURE).first == std::vector<std::string>{"close 2"});

        // Move Windows to ›: the other desktops in place, with Back.
        auto [mcalls, mreply] = run(A_MOVE_MENU);
        CHECK(mcalls.empty() && mreply.stay && mreply.swap);
        CHECK(shape(mreply.rows) == "Back | - | Desktop 1 | Desktop 3 | Desktop 4 | A New Empty Desktop");
        CHECK(mreply.rows[3].hint == "empty" && mreply.rows[2].hint == "2 windows" && mreply.rows[4].hint == "1 window");
        CHECK(shape(run(A_BACK).second.rows) == shape(stripItems(D)));
        auto bare    = middle();
        bare.windows = 0;
        CHECK(!run(A_MOVE_MENU, bare).second.stay);
    }

    // ------------------------------------------------------- the results
    {
        SResultFacts app{.kind = EResult::App, .name = "Firefox", .id = "app:firefox.desktop", .query = "fire", .dockable = true};
        CHECK(shape(resultItems(app)) == "Open | - | Add to Dock | - | Suggest First for “fire” | Never Show This | - | Copy Name");
        app.running   = true;
        app.elsewhere = true;
        app.inDock    = true;
        app.pinned    = true;
        CHECK(shape(resultItems(app)) ==
              "Switch to Window | New Window | - | Move Window to This Desktop | Close Window | Remove from Dock | - | Stop Suggesting First | Never Show This | - | Copy Name");
        CHECK(resultItems(app)[1].hint == "Shift×2");
        app.elsewhere = false;
        CHECK(shape(resultItems(app)).find("Move Window to This Desktop") == std::string::npos);
        // Browsing (nothing typed): nothing to pin it for.
        SResultFacts browse{.kind = EResult::App, .name = "Firefox", .id = "app:firefox.desktop"};
        CHECK(shape(resultItems(browse)) == "Open | - | Never Show This | - | Copy Name");
    }
    {
        SResultFacts file{.kind = EResult::File, .name = "notes.md", .id = "file:/home/u/notes.md", .query = "notes", .canQuickLook = true};
        CHECK(shape(resultItems(file)) ==
              "Open | Quick Look | - | Show in File Manager | Copy Path | - | Suggest First for “notes” | Never Show This | - | Copy Name");
        CHECK(byAction(resultItems(file), R_QUICK_LOOK)->hint == "Space");
        SResultFacts folder{.kind = EResult::Folder, .name = "Documents", .id = "file:/home/u/Documents", .query = "doc"};
        CHECK(shape(resultItems(folder)) == "Open | - | Show in File Manager | Copy Path | - | Suggest First for “doc” | Never Show This | - | Copy Name");
    }
    {
        SResultFacts agent{.kind = EResult::Agent, .name = "Ask OpenCode", .id = "agent:opencode", .query = "fix the build", .groupLabel = "AI Agent Results", .canDefault = true};
        CHECK(shape(resultItems(agent)) ==
              "Launch Agent | Make Default Agent | - | Suggest First for “fix the build” | Never Show This | Never Show AI Agent Results | - | Copy Name");
        SResultFacts calc{.kind = EResult::Calculator, .name = "4", .query = "2+2", .groupLabel = "Calculator Results"};
        CHECK(shape(resultItems(calc)) == "Copy Result | - | Never Show Calculator Results");
        SResultFacts web{.kind = EResult::Web, .name = "Search Google", .id = "web:google", .query = "weather", .groupLabel = "Web Search"};
        CHECK(shape(resultItems(web)) == "Open | - | Suggest First for “weather” | Never Show Web Search | - | Copy Name");
        SResultFacts tool{.kind = EResult::Tool, .name = "Define", .id = "tool:define", .query = "word", .groupLabel = "Define and Translate"};
        CHECK(shape(resultItems(tool)) == "Open | - | Suggest First for “word” | Never Show This | Never Show Define and Translate | - | Copy Name");
        SResultFacts menu{.kind = EResult::MenuEntry, .name = "Wi-Fi", .id = "menu:wifi", .query = "wifi"};
        CHECK(shape(resultItems(menu)) == "Open | - | Suggest First for “wifi” | Never Show This | - | Copy Name");
        SResultFacts action{.kind = EResult::Action, .name = "Lock", .id = "menu:lock", .query = "lock"};
        CHECK(resultItems(action).front().label == "Run");
        CHECK(resultItems(SResultFacts{}).empty()); // a status row, Back, a sense: no menu
        // A long query is shortened, never mid-codepoint.
        SResultFacts longq{.kind = EResult::App, .name = "X", .id = "app:x", .query = "ääääääääääääää"};
        const auto   PIN = byAction(resultItems(longq), R_PIN)->label;
        CHECK(PIN.ends_with("…”"));
        CHECK(PIN.find("\xc3…") == std::string::npos);
    }

    // ---------------------------------------------- the keyboard's walk
    {
        const auto ITEMS = stripItems(middle());
        using OverlayMenu::EStep;
        using OverlayMenu::STarget;
        const auto T = OverlayMenu::targets(ITEMS);
        // The header and separators are never targets; segments are, one each.
        CHECK(T.front() == (STarget{1, 0}) && T[1] == (STarget{1, 1}));
        CHECK(T.back() == (STarget{static_cast<int>(ITEMS.size()) - 1, -1}));
        STarget at = OverlayMenu::step(ITEMS, {}, EStep::Down);
        CHECK(at == (STarget{1, 0}));
        at = OverlayMenu::step(ITEMS, at, EStep::Right);
        CHECK(at == (STarget{1, 1}));
        CHECK(OverlayMenu::step(ITEMS, at, EStep::Right) == at); // the end of the row stops
        at = OverlayMenu::step(ITEMS, at, EStep::Down);
        CHECK(at == (STarget{3, -1})); // New Desktop After This
        CHECK(OverlayMenu::step(ITEMS, at, EStep::Left) == at); // a plain row has no segments
        at = OverlayMenu::step(ITEMS, OverlayMenu::step(ITEMS, at, EStep::Down), EStep::Down);
        CHECK(at == (STarget{5, 1})); // Layout lands on its lit segment, Scrolling
        at = OverlayMenu::step(ITEMS, at, EStep::Up);
        CHECK(at == (STarget{4, -1}));
        CHECK(OverlayMenu::step(ITEMS, {}, EStep::Up) == (STarget{static_cast<int>(ITEMS.size()) - 1, -1}));
        CHECK(OverlayMenu::step(ITEMS, at, EStep::Home) == (STarget{1, 0}));
        CHECK(OverlayMenu::step(ITEMS, at, EStep::End) == T.back());
        CHECK(OverlayMenu::step(ITEMS, T.back(), EStep::Down) == T.back()); // no wrap
        // Disabled rows and segments are skipped.
        auto D  = middle();
        D.index = 0; // Move Left greyed
        D.nextEmpty = true;
        const auto I2 = stripItems(D);
        at            = OverlayMenu::step(I2, {}, EStep::Down);
        CHECK(at == (STarget{1, 1}));
        at = OverlayMenu::step(I2, at, EStep::Down);
        CHECK(at == (STarget{4, -1})); // past the greyed New Desktop After This, to Move Windows to
        CHECK(OverlayMenu::step(std::vector<SItem>{OverlayMenu::header("x")}, {}, EStep::Down) == STarget{});
    }


    // ------------------------------------------------- a window tile's menu
    {
        auto T = tile();
        CHECK(shape(tileItems(T)) ==
              "#notes.txt - Editor | Go to Window | - | Move to Desktop | Move to Scratchpad | - | Fullscreen | Float | Minimize | - | Get Info | - | Close Window");
        CHECK(tileItems(T)[0].hint == "Desktop 2");
        CHECK(byAction(tileItems(T), T_GO)->hint == "↵");
        CHECK(byAction(tileItems(T), T_MOVE_MENU)->hint == "›");
        // What it is now decides the words: the dock's.
        T.fullscreen = true;
        T.floating   = true;
        CHECK(byAction(tileItems(T), T_FULLSCREEN)->label == "Exit Fullscreen");
        CHECK(byAction(tileItems(T), T_FLOAT)->label == "Tile");
        // Minimized: Show, no size or float rows; a scratchpad's: no Move to
        // Scratchpad and no Fullscreen; an app with no desktop id: no Get Info.
        auto M      = tile();
        M.minimized = true;
        M.where     = "Minimized";
        CHECK(shape(tileItems(M)) == "#notes.txt - Editor | Go to Window | - | Move to Desktop | Move to Scratchpad | - | Show | - | Get Info | - | Close Window");
        auto P       = tile();
        P.scratchpad = true;
        P.info       = false;
        CHECK(shape(tileItems(P)) == "#notes.txt - Editor | Go to Window | - | Move to Desktop | - | Float | Minimize | - | Close Window");
        // Never Move to Scratchpad: greyed, and the action refused even if asked.
        auto N            = tile();
        N.neverScratchpad = true;
        CHECK(byAction(tileItems(N), T_SCRATCHPAD)->disabled);
        STileStub ns;
        runTile(T_SCRATCHPAD, N, ns);
        CHECK(ns.calls.empty());
        CHECK(tileItems(STileFacts{}).empty());

        // Every action asks for its own thing, and only when it applies.
        STileStub st;
        const auto B = tile();
        for (const char* A : {T_GO, T_SCRATCHPAD, T_FULLSCREEN, T_FLOAT, T_MINIMIZE, T_INFO, T_CLOSE, T_MOVE_NEW})
            CHECK(!runTile(A, B, st).stay);
        CHECK(st.calls == (std::vector<std::string>{"go", "scratchpad", "fullscreen", "float", "minimize", "info", "close", "to new"}));
        st.calls.clear();
        runTile(T_SHOW, B, st); // not minimized: nothing to show
        runTile(T_MINIMIZE, M, st); // minimized already
        runTile(T_FULLSCREEN, M, st);
        runTile(T_INFO, P, st);
        runTile(T_SCRATCHPAD, P, st);
        CHECK(st.calls.empty());
        runTile(T_SHOW, M, st);
        CHECK(st.calls == std::vector<std::string>{"show"});
        // In a Mosaic stack: Remove from Stack after Minimize; not in one, never asked.
        auto K    = tile();
        K.stacked = true;
        CHECK(shape(tileItems(K)) ==
              "#notes.txt - Editor | Go to Window | - | Move to Desktop | Move to Scratchpad | - | Fullscreen | Float | Minimize | Remove from Stack | - | Get Info | - | Close Window");
        st.calls.clear();
        runTile(T_UNSTACK, B, st);
        CHECK(st.calls.empty());
        runTile(T_UNSTACK, K, st);
        CHECK(st.calls == std::vector<std::string>{"unstack"});

        // Move to Desktop: in place, the other desktops and a new one, Back.
        st.calls.clear();
        const auto R = runTile(T_MOVE_MENU, B, st);
        CHECK(R.stay && R.swap);
        CHECK(shape(R.rows) == "Back | - | Desktop 1 | Desktop 3 | New Desktop");
        CHECK(R.rows[2].hint == "2 windows" && R.rows[3].hint == "empty");
        CHECK(shape(runTile(A_BACK, B, st).rows) == shape(tileItems(B)));
        runTile(std::string(T_MOVE_TO) + "3", B, st);
        runTile(std::string(T_MOVE_TO) + "2", B, st);   // its own desktop: not offered
        runTile(std::string(T_MOVE_TO) + "3x", B, st);  // junk
        runTile(std::string(T_MOVE_TO) + "", B, st);
        runTile(std::string(T_MOVE_TO) + "99999999999999999999999", B, st);
        CHECK(st.calls == std::vector<std::string>{"to 3"});
        CHECK(runTile(T_GO, STileFacts{}, st).rows.empty() && st.calls.size() == 1); // a gone window: nothing
        // The keyboard lands on Go to Window first (the header is not a stop).
        CHECK(OverlayMenu::step(tileItems(B), {}, OverlayMenu::EStep::Down) == (OverlayMenu::STarget{1, -1}));

        // Move to Current Desktop: only for a window not out on the desktop
        // shown (a filtered grid's match from another desktop), above Move to
        // Desktop; asked for only then.
        st.calls.clear();
        CHECK(!byAction(tileItems(B), T_MOVE_HERE));
        runTile(T_MOVE_HERE, B, st);
        CHECK(st.calls.empty());
        auto H = tile();
        H.here = true;
        CHECK(shape(tileItems(H)) ==
              "#notes.txt - Editor | Go to Window | - | Move to Current Desktop | Move to Desktop | Move to Scratchpad | - | Fullscreen | Float | Minimize | - | Get Info | - | Close Window");
        CHECK(!runTile(T_MOVE_HERE, H, st).stay);
        CHECK(st.calls == std::vector<std::string>{"here"});
    }


    // ------------------------------------------------ a result's search tags
    {
        SResultFacts r;
        r.kind     = EResult::App;
        r.name     = "Firefox";
        r.id       = "app:firefox";
        r.query    = "fi";
        r.dockable = true;
        CHECK(byAction(resultItems(r), R_TAG_ADD) == nullptr); // not taggable (search:tags off, or a kind without a stable id)
        r.taggable = true;
        CHECK(byAction(resultItems(r), R_TAG_ADD) && byAction(resultItems(r), R_TAG_ADD)->label == "Add Tag…");
        r.tags = {"work", "web"};
        auto I = resultItems(r);
        CHECK(byAction(I, std::string(R_UNTAG) + "work") && byAction(I, std::string(R_UNTAG) + "work")->label == "Remove Tag “work”");
        CHECK(byAction(I, std::string(R_UNTAG) + "web"));
        CHECK(byAction(I, R_TAG_LIST) == nullptr);
        // In the "how search treats it" group, before Copy Name.
        CHECK(shape(I) == "Open | - | Add to Dock | - | Suggest First for “fi” | Never Show This | Add Tag… | Remove Tag “work” | Remove Tag “web” | - | Copy Name");
        r.tags = {"a", "b", "c", "d", "e"};
        I      = resultItems(r);
        CHECK(byAction(I, R_TAG_LIST) && byAction(I, R_TAG_LIST)->hint == "5 ›" && byAction(I, std::string(R_UNTAG) + "a") == nullptr);
        CHECK(shape(tagListItems(r)) == "Back | - | Remove Tag “a” | Remove Tag “b” | Remove Tag “c” | Remove Tag “d” | Remove Tag “e”");
        // A long tag is quoted short; the action keeps it whole.
        r.tags = {"abcdefghijklmnopqrstuvwxyz0123456"};
        I      = resultItems(r);
        CHECK(byAction(I, std::string(R_UNTAG) + r.tags[0]) && byAction(I, std::string(R_UNTAG) + r.tags[0])->label == "Remove Tag “abcdefghijklmnopqrstuvwx…”");

        // What each tag action asks.
        r.tags = {"work", "a b"};
        using K = STagAsk::EKind;
        CHECK(tagAsk(R_TAG_ADD, r).kind == K::Field);
        CHECK(tagAsk(R_TAG_LIST, r).kind == K::List);
        CHECK(tagAsk(A_BACK, r).kind == K::Back);
        CHECK(tagAsk(std::string(R_TAG_TEXT) + "x, y", r).kind == K::Add && tagAsk(std::string(R_TAG_TEXT) + "x, y", r).text == "x, y");
        CHECK(tagAsk(std::string(R_UNTAG) + "work", r).kind == K::Remove && tagAsk(std::string(R_UNTAG) + "work", r).text == "work");
        CHECK(tagAsk(std::string(R_UNTAG) + "nope", r).kind == K::None); // only a tag it has
        CHECK(tagAsk(R_OPEN, r).kind == K::None);
        r.taggable = false;
        CHECK(tagAsk(R_TAG_ADD, r).kind == K::None);
        // The field the reply asks for.
        const auto F = OverlayMenu::askText(R_TAG_TEXT, "hint", Glyph::TAG);
        CHECK(F.stay && !F.swap && F.field == R_TAG_TEXT && F.fieldHint == "hint");
    }

    std::printf("overview_menu_model_test: %d checks, %d failed\n", g_checks, g_failed);
    return g_failed ? 1 : 0;
}
