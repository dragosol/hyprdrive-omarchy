#pragma once

// THE OVERVIEW'S MENUS, their pure parts (owner, 2026-11-26: "a context menu
// inside overview, for both desktop strip and search results, with useful
// options"). What each menu offers for the facts of the thing it was opened
// on, and what each action asks the overview to do -- no compositor types, so
// tests/unit/overview_menu_model_test.cpp builds it alone. The facts are
// gathered and the asks carried out in OverviewStripMenu.cpp and
// OverviewResultMenu.cpp; the menu itself is the dock's (OverlayMenu.hpp).

#include "OverlayMenu.hpp"

#include <cstddef>
#include <cstdint>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace Hyprdrive::OverviewMenu {

    // Nerd Font codepoints, each one hyprdrive also draws itself
    // (Glyphs.cpp; glyphs_test scans this file).
    namespace Glyph {
        inline constexpr const char* LEFT    = ""; // chevron-left
        inline constexpr const char* RIGHT   = ""; // chevron-right
        inline constexpr const char* NEW     = ""; // plus
        inline constexpr const char* MOVE    = ""; // arrows
        inline constexpr const char* CLOSE   = ""; // times
        inline constexpr const char* REMOVE  = ""; // ban
        inline constexpr const char* CLEANUP = ""; // eraser: the strip's Clean Up button's
        inline constexpr const char* OPEN    = ""; // chevron-right
        inline constexpr const char* WINDOW  = ""; // window-maximize
        inline constexpr const char* LOOK    = ""; // image: Quick Look
        inline constexpr const char* FOLDER  = ""; // folder-open
        inline constexpr const char* LINK    = ""; // link: a path
        inline constexpr const char* COPY    = ""; // copy
        inline constexpr const char* PIN     = ""; // thumb-tack: Suggest First, and the mark on a pinned row
        inline constexpr const char* HIDE    = ""; // ban: Never Show
        inline constexpr const char* DOCK    = ""; // star: the dock's favourites
        inline constexpr const char* UNDOCK  = ""; // star-o
        inline constexpr const char* HERE    = ""; // arrow-circle-down: onto this desktop
        inline constexpr const char* CHECK   = ""; // check
        inline constexpr const char* AGENT   = ""; // terminal
        inline constexpr const char* BACK    = ""; // chevron-left
        inline constexpr const char* STASH   = "\uf187"; // archive: the scratchpad's box (the dock's MenuGlyph::STASH)
        inline constexpr const char* EXPAND  = "\uf065"; // expand: fullscreen
        inline constexpr const char* SHRINK  = "\uf066"; // compress: exit fullscreen
        inline constexpr const char* FLOAT   = "\uf2d2"; // window-restore: Float
        inline constexpr const char* TILE    = "\uf00a"; // th: Tile
        inline constexpr const char* MINI    = "\uf2d1"; // window-minimize
        inline constexpr const char* SHOW    = "\uf2d2"; // window-restore: Show (the dock's word for un-minimize)
        inline constexpr const char* INFO    = "\uf05a"; // info-circle: Get Info
        inline constexpr const char* TAG     = "\uf02b"; // tag: a search tag
    }

    // ------------------------------------------------------------------
    // THE DESKTOP STRIP'S MENU: a right-click on a desktop's cell.
    // ------------------------------------------------------------------

    // Another desktop of the row, as "Move Windows to" lists it.
    struct SOtherDesk {
        long long   id = 0;
        std::string label;   // "Desktop 4"
        size_t      windows = 0;
    };

    struct SDeskFacts {
        std::string label;            // "Desktop 3" (Rows::label)
        long long   id       = 0;     // its workspace id
        size_t      index    = 0;     // its cell, 0-based, in the row's cells
        size_t      count    = 0;     // the row's cells (visitors not counted)
        bool        ordinary = true;  // numbered, in this monitor's row (a named or visiting desktop has none of the moves)
        size_t      windows  = 0;     // mapped windows on it
        bool        shown    = false; // the monitor is showing it
        bool        movable  = false; // the strip's drag would pick it up (COverview::deskMovable)
        bool        nextEmpty = false; // the desktop after it is already an empty one
        bool        beforeLastPopulated = false; // some desktop after it has windows (an empty one here is a hole)
        size_t      removableEmpties = 0; // what Clean Up would remove (StripCleanup::removable)
        std::vector<SOtherDesk> others;   // every other desktop of the row, in order
        // Per-desktop layouts (hd-layout-cycle; Super+L): offered when the
        // script is there. `layout` is the desktop's own; Mosaic only while
        // Mosaic is on (the cycle leaves it out otherwise).
        bool        layouts = false;
        std::string layout;
        bool        mosaic  = false;
    };

    // Actions (OverlayMenu::SItem::action). "strip:movewin:<id>" carries the
    // destination desktop's id, "strip:layout:<name>" the layout.
    inline constexpr const char* A_LEFT        = "strip:left";
    inline constexpr const char* A_RIGHT       = "strip:right";
    inline constexpr const char* A_NEW_AFTER   = "strip:new-after";
    inline constexpr const char* A_MOVE_MENU   = "strip:move-windows";
    inline constexpr const char* A_MOVE_TO     = "strip:movewin:";
    inline constexpr const char* A_MOVE_EMPTY  = "strip:movewin-empty";
    inline constexpr const char* A_LAYOUT      = "strip:layout:";
    inline constexpr const char* A_CLOSE_ALL   = "strip:close-all";
    inline constexpr const char* A_CLOSE_SURE  = "strip:close-all!";
    inline constexpr const char* A_REMOVE      = "strip:remove";
    inline constexpr const char* A_CLEANUP     = "strip:cleanup";
    inline constexpr const char* A_BACK        = "menu:back";

    inline std::string windowsText(size_t n) {
        return n == 0 ? std::string{"empty"} : std::to_string(n) + (n == 1 ? " window" : " windows");
    }

    // Close All Windows' second ask, in its row's place.
    inline std::string closeConfirmLabel(size_t n) {
        return n == 1 ? std::string{"Click again to close 1 window"} : "Click again to close " + std::to_string(n) + " windows";
    }

    inline std::string layoutLabel(const std::string& l) {
        if (l == "dwindle")
            return "Dwindle";
        if (l == "scrolling")
            return "Scrolling";
        if (l == "mosaic")
            return "Mosaic";
        if (l == "master")
            return "Master";
        return l;
    }

    // The menu, top to bottom (it hangs below the pointer: the everyday moves
    // nearest it, the one that closes things last):
    //   Desktop 3                         2 windows
    //   [ < Move Left ] [ Move Right > ]
    //   ---
    //   + New Desktop After This
    //   Move Windows to                       ›
    //   Layout        [Dwindle][Scrolling][Mosaic]
    //   ---
    //   Remove This Desktop          (only an empty one)
    //   Clear Empty Desktops                  2
    //   ---
    //   Close All Windows            (only with windows; asks again)
    inline std::vector<OverlayMenu::SItem> stripItems(const SDeskFacts& d) {
        using namespace OverlayMenu;
        std::vector<SItem> out;
        out.push_back(header(d.label, windowsText(d.windows)));
        if (d.ordinary) {
            SItem moves{.kind = EKind::Segments};
            moves.segments.push_back(SItem{.label = "Move Left", .glyph = Glyph::LEFT, .action = A_LEFT, .disabled = !d.movable || d.index == 0});
            moves.segments.push_back(SItem{.label = "Move Right", .glyph = Glyph::RIGHT, .action = A_RIGHT, .disabled = !d.movable || d.index + 1 >= d.count});
            out.push_back(std::move(moves));
            out.push_back(separator());
            auto add = row("New Desktop After This", A_NEW_AFTER, Glyph::NEW);
            add.disabled = d.nextEmpty;
            out.push_back(std::move(add));
        } else
            out.push_back(separator());
        auto move = row("Move Windows to", A_MOVE_MENU, Glyph::MOVE, "›");
        move.disabled = d.windows == 0;
        out.push_back(std::move(move));
        if (d.ordinary && d.layouts) {
            SItem lay{.kind = EKind::Segments, .label = "Layout"};
            for (const char* L : {"dwindle", "scrolling", "mosaic"}) {
                if (std::string(L) == "mosaic" && !d.mosaic && d.layout != "mosaic")
                    continue;
                lay.segments.push_back(SItem{.label = layoutLabel(L), .action = std::string(A_LAYOUT) + L, .on = d.layout == L});
            }
            out.push_back(std::move(lay));
        }
        out.push_back(separator());
        if (d.ordinary && d.windows == 0) {
            // Only a hole can go: not the desktop on screen (that is where the
            // user is), and not the empty one after the last desktop with
            // windows (the overview always offers that one).
            auto rm     = row("Remove This Desktop", A_REMOVE, Glyph::REMOVE);
            rm.disabled = d.shown || !d.beforeLastPopulated;
            out.push_back(std::move(rm));
        }
        auto clean     = row("Clear Empty Desktops", A_CLEANUP, Glyph::CLEANUP, d.removableEmpties ? std::to_string(d.removableEmpties) : std::string{});
        clean.disabled = d.removableEmpties == 0;
        out.push_back(std::move(clean));
        if (d.windows > 0) {
            out.push_back(separator());
            auto closeAll   = row("Close All Windows", A_CLOSE_ALL, Glyph::CLOSE);
            closeAll.danger = true;
            closeAll.widest = closeConfirmLabel(d.windows); // its confirm, in place: the plate is that wide from the start
            out.push_back(std::move(closeAll));
        }
        return out;
    }

    // "Move Windows to ›": the menu shows the row's other desktops in place,
    // with a way back.
    inline std::vector<OverlayMenu::SItem> moveItems(const SDeskFacts& d) {
        using namespace OverlayMenu;
        std::vector<SItem> out;
        out.push_back(row("Back", A_BACK, Glyph::BACK));
        out.push_back(separator());
        for (const auto& O : d.others)
            out.push_back(row(O.label, std::string(A_MOVE_TO) + std::to_string(O.id), Glyph::MOVE, windowsText(O.windows)));
        out.push_back(row("A New Empty Desktop", A_MOVE_EMPTY, Glyph::NEW));
        return out;
    }

    // Close All Windows asks again, in place: the same row says what a second
    // click does (as Restore defaults does in the settings).
    inline std::vector<OverlayMenu::SItem> confirmCloseItems(const SDeskFacts& d) {
        auto out = stripItems(d);
        for (auto& I : out)
            if (I.action == A_CLOSE_ALL) {
                I.label  = closeConfirmLabel(d.windows);
                I.action = A_CLOSE_SURE;
            }
        return out;
    }

    // What the strip's actions ask of the overview. OverviewStripMenu.cpp
    // implements it on the live desktops; the host test stubs it.
    struct IStripOps {
        virtual ~IStripOps() = default;
        virtual bool moveDesktop(size_t from, size_t to)                 = 0; // the strip's drag, as the keyboard does it
        virtual bool newDesktopAfter(long long id)                       = 0;
        virtual bool moveWindows(long long from, long long to)           = 0; // every window of `from`
        virtual bool moveWindowsToEmpty(long long from)                  = 0;
        virtual bool setLayout(long long id, const std::string& layout)  = 0;
        virtual bool closeWindows(long long id)                          = 0;
        virtual bool removeDesktop(long long id)                         = 0;
        virtual bool clearEmpty()                                        = 0;
    };

    // One action, for the desktop the menu was opened on.
    inline OverlayMenu::SReply runStrip(const std::string& action, const SDeskFacts& d, IStripOps& ops) {
        using OverlayMenu::SReply;
        if (action == A_LEFT && d.movable && d.index > 0)
            ops.moveDesktop(d.index, d.index - 1);
        else if (action == A_RIGHT && d.movable && d.index + 1 < d.count)
            ops.moveDesktop(d.index, d.index + 1);
        else if (action == A_NEW_AFTER && d.ordinary && !d.nextEmpty)
            ops.newDesktopAfter(d.id);
        else if (action == A_MOVE_MENU && d.windows > 0)
            return OverlayMenu::stayWith(moveItems(d));
        else if (action == A_BACK)
            return OverlayMenu::stayWith(stripItems(d));
        else if (action.starts_with(A_MOVE_TO) && d.windows > 0) {
            const auto TAIL = action.substr(std::string_view(A_MOVE_TO).size());
            long long  to   = 0;
            try {
                size_t used = 0;
                to          = std::stoll(TAIL, &used);
                if (used != TAIL.size())
                    return {};
            } catch (...) { return {}; }
            for (const auto& O : d.others)
                if (O.id == to) {
                    ops.moveWindows(d.id, to);
                    break;
                }
        } else if (action == A_MOVE_EMPTY && d.windows > 0)
            ops.moveWindowsToEmpty(d.id);
        else if (action.starts_with(A_LAYOUT) && d.ordinary && d.layouts) {
            const auto L = action.substr(std::string_view(A_LAYOUT).size());
            if (L == "dwindle" || L == "scrolling" || (L == "mosaic" && d.mosaic))
                ops.setLayout(d.id, L);
        } else if (action == A_CLOSE_ALL && d.windows > 0)
            return OverlayMenu::stayWith(confirmCloseItems(d));
        else if (action == A_CLOSE_SURE && d.windows > 0)
            ops.closeWindows(d.id);
        else if (action == A_REMOVE && d.ordinary && d.windows == 0 && !d.shown && d.beforeLastPopulated)
            ops.removeDesktop(d.id);
        else if (action == A_CLEANUP && d.removableEmpties > 0)
            ops.clearEmpty();
        return SReply{};
    }


    // ------------------------------------------------------------------
    // A WINDOW TILE'S MENU (owner, 2026-12-01: "add context menus with useful
    // options to the window tiles below the workspace strip in overview"): a
    // right click on a tile that does not drag, or the Menu key / Shift+F10 on
    // the selected tile. The dock's window menu's words wherever the action is
    // one it has (Close Window, Minimize / Show, Fullscreen / Exit Fullscreen,
    // Move to Scratchpad, Get Info), and its code paths (Dock::runWindowRow).
    // ------------------------------------------------------------------

    struct STileFacts {
        bool        valid = false;
        std::string title;              // the window's title (its class when it has none)
        std::string where;              // "Desktop 2", "Scratchpad", "Minimized": the header's hint
        long long   desktop    = 0;     // the ordinary desktop it is on (0: none -- a scratchpad, minimized, a named one)
        bool        minimized  = false;
        bool        scratchpad = false; // on a scratchpad (not the minimize stash)
        bool        fullscreen = false; // FSMODE_FULLSCREEN
        bool        floating   = false;
        bool        neverScratchpad = false; // its app is on Get Info's "Never Move to Scratchpad" list
        bool        info       = false; // its app has a desktop id: Get Info has something to show
        bool        stacked    = false; // in a Mosaic stack (mosaic:stack_columns): Remove from Stack
        bool        here       = false; // not out on the desktop the monitor shows (another desktop, minimized, a
                                         // scratchpad) and that desktop is an ordinary one: Move to Current Desktop
        std::vector<SOtherDesk> others; // the row's desktops it is not on, in order
    };

    inline constexpr const char* T_GO         = "tile:go";
    inline constexpr const char* T_MOVE_HERE  = "tile:move-here";
    inline constexpr const char* T_MOVE_MENU  = "tile:move";
    inline constexpr const char* T_MOVE_TO    = "tile:moveto:";
    inline constexpr const char* T_MOVE_NEW   = "tile:move-new";
    inline constexpr const char* T_SCRATCHPAD = "tile:scratchpad";
    inline constexpr const char* T_FULLSCREEN = "tile:fullscreen";
    inline constexpr const char* T_FLOAT      = "tile:float";
    inline constexpr const char* T_MINIMIZE   = "tile:minimize";
    inline constexpr const char* T_SHOW       = "tile:show";
    inline constexpr const char* T_INFO       = "tile:info";
    inline constexpr const char* T_UNSTACK    = "tile:unstack";
    inline constexpr const char* T_CLOSE      = "tile:close";

    // The menu, top to bottom:
    //   <title>                       Desktop 2
    //   Go to Window                          ↵
    //   ---
    //   Move to Current Desktop        (owner, 2026-12-05: "move to current desktop
    //                                   when available on filtered windows": a
    //                                   filtered grid holds every desktop's matches;
    //                                   offered when it is not out on the one shown)
    //   Move to Desktop                       ›
    //   Move to Scratchpad   (not on one already; greyed for a Never app)
    //   ---
    //   Fullscreen / Exit Fullscreen   (a window out on a desktop)
    //   Float / Tile                   (not minimized)
    //   Minimize / Show
    //   Remove from Stack              (in a Mosaic stack; owner, 2026-12-03:
    //                                   "I also can't remove items from the stack easily")
    //   ---
    //   Get Info                       (an app with a desktop id)
    //   ---
    //   Close Window
    inline std::vector<OverlayMenu::SItem> tileItems(const STileFacts& t) {
        using namespace OverlayMenu;
        std::vector<SItem> out;
        if (!t.valid)
            return out;
        out.push_back(header(t.title, t.where));
        out.push_back(row("Go to Window", T_GO, Glyph::WINDOW, "↵"));
        out.push_back(separator());
        if (t.here)
            out.push_back(row("Move to Current Desktop", T_MOVE_HERE, Glyph::HERE));
        out.push_back(row("Move to Desktop", T_MOVE_MENU, Glyph::MOVE, "›"));
        if (!t.scratchpad) {
            auto sp     = row("Move to Scratchpad", T_SCRATCHPAD, Glyph::STASH);
            sp.disabled = t.neverScratchpad;
            out.push_back(std::move(sp));
        }
        out.push_back(separator());
        if (!t.minimized && !t.scratchpad)
            out.push_back(t.fullscreen ? row("Exit Fullscreen", T_FULLSCREEN, Glyph::SHRINK) : row("Fullscreen", T_FULLSCREEN, Glyph::EXPAND));
        if (!t.minimized)
            out.push_back(t.floating ? row("Tile", T_FLOAT, Glyph::TILE) : row("Float", T_FLOAT, Glyph::FLOAT));
        out.push_back(t.minimized ? row("Show", T_SHOW, Glyph::SHOW) : row("Minimize", T_MINIMIZE, Glyph::MINI));
        if (t.stacked)
            out.push_back(row("Remove from Stack", T_UNSTACK, Glyph::REMOVE));
        if (t.info) {
            out.push_back(separator());
            out.push_back(row("Get Info", T_INFO, Glyph::INFO));
        }
        out.push_back(separator());
        out.push_back(row("Close Window", T_CLOSE, Glyph::CLOSE));
        return out;
    }

    // "Move to Desktop ›": the row's other desktops in place, as the strip's
    // "Move Windows to" lists them, and a new one.
    inline std::vector<OverlayMenu::SItem> tileMoveItems(const STileFacts& t) {
        using namespace OverlayMenu;
        std::vector<SItem> out;
        out.push_back(row("Back", A_BACK, Glyph::BACK));
        out.push_back(separator());
        for (const auto& O : t.others)
            out.push_back(row(O.label, std::string(T_MOVE_TO) + std::to_string(O.id), Glyph::MOVE, windowsText(O.windows)));
        out.push_back(row("New Desktop", T_MOVE_NEW, Glyph::NEW));
        return out;
    }

    // What a tile's actions ask of the overview: OverviewTileMenu.cpp carries
    // them out on the live window (the dock's code paths where the dock has
    // the action); the host test stubs it.
    struct ITileOps {
        virtual ~ITileOps() = default;
        virtual bool goTo()                 = 0; // focus it; the overview closes
        virtual bool moveTo(long long desk) = 0;
        virtual bool moveHere()             = 0; // onto the desktop the monitor shows; the view stays
        virtual bool moveToNew()            = 0; // the dock's Move to Empty Workspace
        virtual bool scratchpad()           = 0;
        virtual bool fullscreen()           = 0; // toggles; the dock's: brought up first, so the overview closes
        virtual bool toggleFloat()          = 0;
        virtual bool minimize()             = 0;
        virtual bool show()                 = 0;
        virtual bool info()                 = 0; // opens Get Info in this menu's place
        virtual bool close()                = 0; // asks it to close
        virtual bool unstack()              = 0; // out of its Mosaic stack, beside the column
    };

    inline OverlayMenu::SReply runTile(const std::string& action, const STileFacts& t, ITileOps& ops) {
        using OverlayMenu::SReply;
        if (!t.valid)
            return {};
        if (action == T_GO)
            ops.goTo();
        else if (action == T_MOVE_HERE && t.here)
            ops.moveHere();
        else if (action == T_MOVE_MENU)
            return OverlayMenu::stayWith(tileMoveItems(t));
        else if (action == A_BACK)
            return OverlayMenu::stayWith(tileItems(t));
        else if (action.starts_with(T_MOVE_TO)) {
            const auto TAIL = action.substr(std::string_view(T_MOVE_TO).size());
            long long  to   = 0;
            try {
                size_t used = 0;
                to          = std::stoll(TAIL, &used);
                if (used != TAIL.size())
                    return {};
            } catch (...) { return {}; }
            for (const auto& O : t.others)
                if (O.id == to) {
                    ops.moveTo(to);
                    break;
                }
        } else if (action == T_MOVE_NEW)
            ops.moveToNew();
        else if (action == T_SCRATCHPAD && !t.scratchpad && !t.neverScratchpad)
            ops.scratchpad();
        else if (action == T_FULLSCREEN && !t.minimized && !t.scratchpad)
            ops.fullscreen();
        else if (action == T_FLOAT && !t.minimized)
            ops.toggleFloat();
        else if (action == T_MINIMIZE && !t.minimized)
            ops.minimize();
        else if (action == T_SHOW && t.minimized)
            ops.show();
        else if (action == T_INFO && t.info)
            ops.info();
        else if (action == T_CLOSE)
            ops.close();
        else if (action == T_UNSTACK && t.stacked)
            ops.unstack();
        return SReply{};
    }

    // ------------------------------------------------------------------
    // THE SEARCH RESULT'S MENU: a right-click on a result row, or the Menu
    // key / Shift+F10 on the selected one.
    // ------------------------------------------------------------------

    enum class EResult : uint8_t {
        None, // a status row, a dictionary sense, Back: no menu
        App,
        MenuEntry, // a submenu of the System / Omarchy menu
        Action,    // a command of that menu
        File,
        Folder,
        Agent,
        Calculator,
        Tool, // AI & Tools' Define / Translate
        Web,  // Search Google
    };

    struct SResultFacts {
        EResult     kind = EResult::None;
        std::string name;
        std::string id;          // SearchPrefs' id ("" = it can be neither pinned nor hidden)
        std::string query;       // what is typed, as typed ("" = browsing: nothing to pin it for)
        std::string groupLabel;  // "AI agent", "Calculator", ... for Never Show <Group>; "" = no group row
        bool        pinned       = false; // suggested first for this query already
        bool        running      = false; // an app with a window open
        bool        elsewhere    = false; // ...that window on another desktop than the one shown
        bool        dockable     = false; // an app with a desktop id: the dock can keep it
        bool        inDock       = false;
        bool        canQuickLook = false;
        bool        canDefault   = false; // an agent that is not the default and could be
        // SEARCH TAGS (search:tags on): the result can carry tags (an app, a
        // file or folder, a menu entry: its id finds it again), and its tags.
        bool                     taggable = false;
        std::vector<std::string> tags;
    };

    inline constexpr const char* R_OPEN       = "res:open";
    inline constexpr const char* R_NEW_WINDOW = "res:new-window";
    inline constexpr const char* R_QUICK_LOOK = "res:quick-look";
    inline constexpr const char* R_REVEAL     = "res:reveal";
    inline constexpr const char* R_COPY_PATH  = "res:copy-path";
    inline constexpr const char* R_COPY_NAME  = "res:copy-name";
    inline constexpr const char* R_PIN        = "res:pin";
    inline constexpr const char* R_UNPIN      = "res:unpin";
    inline constexpr const char* R_HIDE       = "res:hide";
    inline constexpr const char* R_HIDE_GROUP = "res:hide-group";
    inline constexpr const char* R_DOCK_ADD   = "res:dock-add";
    inline constexpr const char* R_DOCK_DEL   = "res:dock-remove";
    inline constexpr const char* R_CLOSE_WIN  = "res:close-window";
    inline constexpr const char* R_MOVE_HERE  = "res:move-here";
    inline constexpr const char* R_DEFAULT    = "res:default-agent";
    inline constexpr const char* R_TAG_ADD    = "res:tag-add";   // opens the field
    inline constexpr const char* R_TAG_TEXT   = "res:tag-text:"; // the field's Enter: + what was typed
    inline constexpr const char* R_UNTAG      = "res:untag:";    // + the tag
    inline constexpr const char* R_TAG_LIST   = "res:tags";      // Remove a Tag ›
    inline constexpr size_t      TAGS_INLINE  = 3; // up to this many Remove Tag rows in the menu itself; more go in Remove a Tag ›

    // A query as the menu quotes it: short enough for one row.
    inline std::string quoted(const std::string& q, size_t max = 24) {
        std::string s = q;
        if (s.size() > max) {
            size_t cut = max;
            while (cut > 0 && (static_cast<unsigned char>(s[cut]) & 0xC0) == 0x80)
                --cut; // never mid-codepoint
            s = s.substr(0, cut) + "…";
        }
        return "“" + s + "”";
    }

    inline std::vector<OverlayMenu::SItem> resultItems(const SResultFacts& r) {
        using namespace OverlayMenu;
        std::vector<SItem> out;
        if (r.kind == EResult::None)
            return out;

        // What it does: the row's own action first (Enter's), then the others
        // its key hints offer today.
        switch (r.kind) {
            case EResult::App:
                out.push_back(row(r.running ? "Switch to Window" : "Open", R_OPEN, r.running ? Glyph::WINDOW : Glyph::OPEN, "↵"));
                if (r.running)
                    out.push_back(row("New Window", R_NEW_WINDOW, Glyph::NEW, "Shift×2"));
                break;
            case EResult::MenuEntry: out.push_back(row("Open", R_OPEN, Glyph::OPEN, "↵")); break;
            case EResult::Action: out.push_back(row("Run", R_OPEN, Glyph::OPEN, "↵")); break;
            case EResult::File:
            case EResult::Folder:
                out.push_back(row("Open", R_OPEN, Glyph::OPEN, "↵"));
                if (r.canQuickLook)
                    out.push_back(row("Quick Look", R_QUICK_LOOK, Glyph::LOOK, "Space"));
                break;
            case EResult::Agent:
                out.push_back(row("Launch Agent", R_OPEN, Glyph::AGENT, "↵"));
                if (r.canDefault)
                    out.push_back(row("Make Default Agent", R_DEFAULT, Glyph::CHECK, "Ctrl×2"));
                break;
            case EResult::Calculator: out.push_back(row("Copy Result", R_OPEN, Glyph::COPY, "↵")); break;
            case EResult::Tool:
            case EResult::Web: out.push_back(row("Open", R_OPEN, Glyph::OPEN, "↵")); break;
            case EResult::None: break;
        }

        // What it is to the desktop: its window, its folder, its dock place.
        std::vector<SItem> place;
        if (r.kind == EResult::App && r.running) {
            if (r.elsewhere)
                place.push_back(row("Move Window to This Desktop", R_MOVE_HERE, Glyph::HERE));
            place.push_back(row("Close Window", R_CLOSE_WIN, Glyph::CLOSE));
        }
        if (r.kind == EResult::File || r.kind == EResult::Folder) {
            place.push_back(row("Show in File Manager", R_REVEAL, Glyph::FOLDER));
            place.push_back(row("Copy Path", R_COPY_PATH, Glyph::LINK));
        }
        if (r.kind == EResult::App && r.dockable)
            place.push_back(r.inDock ? row("Remove from Dock", R_DOCK_DEL, Glyph::UNDOCK) : row("Add to Dock", R_DOCK_ADD, Glyph::DOCK));
        if (!place.empty()) {
            out.push_back(separator());
            out.insert(out.end(), std::make_move_iterator(place.begin()), std::make_move_iterator(place.end()));
        }

        // How search treats it.
        std::vector<SItem> prefs;
        if (!r.id.empty()) {
            if (r.pinned)
                prefs.push_back(row("Stop Suggesting First", R_UNPIN, Glyph::PIN));
            else if (!r.query.empty())
                prefs.push_back(row("Suggest First for " + quoted(r.query), R_PIN, Glyph::PIN));
            // A group of one (Search Google) is hidden as the group.
            if (r.kind != EResult::Web)
                prefs.push_back(row("Never Show This", R_HIDE, Glyph::HIDE));
        }
        if (!r.groupLabel.empty())
            prefs.push_back(row("Never Show " + r.groupLabel, R_HIDE_GROUP, Glyph::HIDE));
        // Its search tags: Add Tag… and a way to take each off again.
        if (r.taggable && !r.id.empty()) {
            prefs.push_back(row("Add Tag…", R_TAG_ADD, Glyph::TAG));
            if (r.tags.size() <= TAGS_INLINE)
                for (const auto& T : r.tags)
                    prefs.push_back(row("Remove Tag " + quoted(T), std::string(R_UNTAG) + T, Glyph::CLOSE));
            else
                prefs.push_back(row("Remove a Tag", R_TAG_LIST, Glyph::CLOSE, std::to_string(r.tags.size()) + " ›"));
        }
        if (!prefs.empty()) {
            out.push_back(separator());
            out.insert(out.end(), std::make_move_iterator(prefs.begin()), std::make_move_iterator(prefs.end()));
        }

        if (r.kind != EResult::Calculator && !r.name.empty()) {
            out.push_back(separator());
            out.push_back(row("Copy Name", R_COPY_NAME, Glyph::COPY));
        }
        return out;
    }

    // "Remove a Tag ›": every tag of the result, in place, with a way back.
    inline std::vector<OverlayMenu::SItem> tagListItems(const SResultFacts& r) {
        using namespace OverlayMenu;
        std::vector<SItem> out;
        out.push_back(row("Back", A_BACK, Glyph::BACK));
        out.push_back(separator());
        for (const auto& T : r.tags)
            out.push_back(row("Remove Tag " + quoted(T), std::string(R_UNTAG) + T, Glyph::CLOSE));
        return out;
    }

    // What a result menu's tag action asks (the rest are COverview::runResultAction's).
    struct STagAsk {
        enum class EKind : uint8_t { None, Field, List, Back, Add, Remove } kind = EKind::None;
        std::string text; // Add: the entry typed; Remove: the tag
    };
    inline STagAsk tagAsk(const std::string& action, const SResultFacts& r) {
        using K = STagAsk::EKind;
        if (!r.taggable || r.id.empty())
            return {};
        if (action == R_TAG_ADD)
            return {K::Field, {}};
        if (action == R_TAG_LIST)
            return {K::List, {}};
        if (action == A_BACK)
            return {K::Back, {}};
        if (action.starts_with(R_TAG_TEXT))
            return {K::Add, action.substr(std::string_view(R_TAG_TEXT).size())};
        if (action.starts_with(R_UNTAG)) {
            const auto T = action.substr(std::string_view(R_UNTAG).size());
            // Only a tag it has (the menu listed it).
            for (const auto& H : r.tags)
                if (H == T)
                    return {K::Remove, T};
        }
        return {};
    }
}
