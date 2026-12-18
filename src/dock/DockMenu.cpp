// The context menu: its rows (ERow, buildRows, info rows) and drawing.
#include "IdentityLive.hpp"
#include "DockParts.hpp"
#include "MotionCurves.hpp"
#include "SearchField.hpp" // the pill's metrics (OVERVIEW_PILL_*)
#include "Ime.hpp"
#include "TextInputUtf8.hpp"

#include <deque>

namespace Hyprdrive::Dock {
using namespace DockDetail;
namespace DockDetail {

// Hot reads (Config.hpp): asked for every row of every menu frame.
float menuAnimMs() {
    if (!Config::g_pluginKeysRegistered)
        return 0.F;
    static auto& VAL = Config::valueRef<Hyprlang::INT>("plugin:hyprdrive:dock:menu_anim_ms");
    return std::max(0.F, sc<float>(sc<int>(*VAL)));
}
// TYPE TO FILTER (owner, 2026-11-26): on by default.
bool menuFilterOn() {
    if (!Config::g_pluginKeysRegistered)
        return false;
    static auto& VAL = Config::valueRef<Hyprlang::INT>("plugin:hyprdrive:dock:menu_filter");
    return *VAL != 0;
}
bool menuAnimOn() {
    if (!Config::g_pluginKeysRegistered)
        return false;
    static auto& VAL = Config::valueRef<Hyprlang::INT>("plugin:hyprdrive:dock:menu_animation");
    return *VAL != 0 && menuAnimMs() > 0.F && Config::motionEnabled();
}
// How open the live menu is, 0..1, eased (no overshoot: user, 2026-11-04).
// Its rows cascade in behind the plate (renderMenuOne).
float menuOpenMs() {
    return menuAnimMs();
}
float menuOpenP(const SMenu& M) {
    if (!menuAnimOn() || M.openedAt.time_since_epoch().count() == 0)
        return 1.F;
    return Motion::ease(Motion::ERole::DECEL, std::clamp(elapsedMs(M.openedAt) / std::max(1.F, menuOpenMs()), 0.F, 1.F));
}
bool menuOpening(const SMenu& M) {
    return menuAnimOn() && M.openedAt.time_since_epoch().count() != 0 && elapsedMs(M.openedAt) < menuOpenMs() + 20.F;
}
// How open the closing ghost still is, 0..1, eased; <= 0 once it is gone.
float menuGhostP(const SMenuGhost& G) {
    if (!menuAnimOn())
        return 0.F;
    const float DUR = menuAnimMs() * 0.75F * std::max(0.05F, G.from); // the exit ~25% shorter, and only what is left of it
    const float T   = std::clamp(elapsedMs(G.closedAt) / std::max(1.F, DUR), 0.F, 1.F);
    return G.from * (1.F - Motion::ease(Motion::ERole::ACCEL, T));
}

// THE MOTION TRACE (`debug menutrace`): a menu's frames, the last few hundred,
// as drawn -- render px, converted when reported. Costs a copy per drawn menu
// frame; nothing else reads it.
namespace {
    struct STraceFrame {
        bool            overlay = false, window = false, closing = false;
        Time::steady_tp at{}, since{};
        float           animMs = 0.F, p = 0.F, plateA = 0.F, rowA = 0.F;
        CBox            vis, plate, anchor;
        Vector2D        monPos;
        float           scale = 1.F;
    };
    std::deque<STraceFrame> g_menuTrace;
}

// Back off to a lead byte so a truncated title cannot end mid-codepoint and
// hand the text renderer a broken string.
std::string elide(const std::string& text) {
    if (text.size() <= MENU_LABEL_MAX)
        return text;

    size_t cut = MENU_LABEL_MAX;
    while (cut > 0 && (sc<unsigned char>(text[cut]) & 0xC0) == 0x80)
        --cut;

    return text.substr(0, cut) + "…";
}

// V11 V4. What the stack's own store says about it, for the menu labels --
// the row has to name the state it will move TO, so it has to read the state
// it is in.

// Spec §13.9 X28, in the order the spec lists them: .desktop Actions, window
// list, Show Details, Add/Remove from Favorites, Quit.
// A pinned app that is not running has a desktop id and no window class, so
// every lookup keyed on the class came back empty for it.
std::string itemDesktopId(const SItem& item) {
    return !item.desktopId.empty() ? item.desktopId : AppSearch::idForClass(item.wmClass);
}

// Where a window is, as its row's hint says it -- its desktop, the scratchpad,
// or minimized, "\u00b7 current" on the desktop this monitor is showing -- and
// whether Move to This Workspace has anything to do for it.
//
// The ones on the desktop this monitor is showing say so (user, 2026-10-08)
// -- in the hint, the dim words the row already has, so the marker costs no
// new ink: "3 \u00b7 current". A minimized window counts by the desktop it
// came off and comes back to. A scratchpad's is never the current one.
static std::pair<std::string, bool> windowWhere(const PHLWINDOW& WINDOW, const PHLMONITOR& monitor) {
    const auto  ACTIVE   = monitor ? monitor->m_activeWorkspace : PHLWORKSPACE{};
    const auto  ACTIVEID = ACTIVE && !Hyprdrive::Compat::isSpecial(ACTIVE) ? Hyprdrive::Compat::id(ACTIVE) : WORKSPACE_INVALID;
    std::string where;
    WORKSPACEID on = WORKSPACE_INVALID;
    if (Minimize::isMinimized(WINDOW)) {
        where = "minimized";
        on    = Minimize::originalWorkspace(WINDOW);
    } else if (const auto SCRATCH = Scratchpad::workspaceFor(WINDOW))
        where = Scratchpad::label(SCRATCH);
    else if (WINDOW->m_workspace) {
        where = WINDOW->m_workspace->displayName();
        on    = Hyprdrive::Compat::id(WINDOW->m_workspace);
    }
    if (ACTIVEID != WORKSPACE_INVALID && on == ACTIVEID)
        where += " \u00b7 current";
    // Onto the desktop this monitor is showing -- only for a window that is
    // somewhere else (another desktop or a scratchpad). A minimized one is
    // left to Show, which brings it back where it came from.
    return {where, ACTIVEID != WORKSPACE_INVALID && on != ACTIVEID && !Minimize::isMinimized(WINDOW)};
}

// The rows an item's WINDOWS get, shared by an app and a location (the Trash):
// each window with where it is and its own Move to Empty Workspace, then Show
// Windows and whole-item Minimize / Show.
void appendWindowRows(std::vector<SRow>& rows, const std::vector<PHLWINDOW>& WINDOWS, const SItem& item, const PHLMONITOR& monitor, bool sizeButtons) {
    const auto& FS = ::Fullscreen::controller();
    // Each window with WHERE it is: its desktop, the scratchpad, or minimized.
    // A list of identical app names with nothing to tell them apart was the
    // commonest reason to open the hover panel instead (windowWhere).
    size_t minimized = 0;
    for (const auto& WINDOW : WINDOWS) {
        const auto [where, HEREOK] = windowWhere(WINDOW, monitor);
        if (Minimize::isMinimized(WINDOW))
            ++minimized;
        SRow row{.kind = ERow::Window, .label = elide(WINDOW->metadata().title().empty() ? item.wmClass : WINDOW->metadata().title()), .window = WINDOW, .glyph = MenuGlyph::WINDOW, .hint = where};
        // Its moves ride ITS row, as buttons, so which window they move is
        // never a question (user, 2026-10-08) and a window costs one row, not
        // four (user, 2026-11-03). Always four slots, so the buttons line up
        // down the list; a move that does nothing is left out of its slot.
        const bool STASHOK = !Scratchpad::workspaceFor(WINDOW);
        row.inlines.push_back({.kind = HEREOK ? ERow::MoveHere : ERow::Separator, .glyph = MenuGlyph::HERE, .label = "Move to This Workspace"});
        row.inlines.push_back({.kind = ERow::MoveEmptyWorkspace, .glyph = MenuGlyph::NEW, .label = "Move to Empty Workspace"});
        row.inlines.push_back({.kind = STASHOK ? ERow::MoveScratchpad : ERow::Separator, .glyph = MenuGlyph::STASH, .label = "Move to Scratchpad"});
        // And closing it, last (user, 2026-11-11: "add a close glyph next to
        // the 'move to scratchpad' button"): the client is asked, not killed.
        row.inlines.push_back({.kind = ERow::CloseWindow, .glyph = MenuGlyph::CLOSE, .label = "Close Window"});
        // MAXIMIZE | FULLSCREEN BESIDE THE WINDOW (owner, 2026-11-26: "they
        // need to be beside the app when there's more than 1 window of that
        // app open"): two more buttons, a small gap after the others, for
        // THIS window, each showing the restore variant once it is in that
        // state. A window not out on a desktop gets two empty slots, as the
        // standalone row offered nothing for one.
        if (sizeButtons) {
            const bool SIZABLE = !Minimize::isMinimized(WINDOW) && !Scratchpad::workspaceFor(WINDOW);
            row.groupAt        = row.inlines.size();
            MenuModel::appendSizeButtons(row.inlines, SIZABLE, FS && FS->isFullscreen(WINDOW, ::Fullscreen::FSMODE_MAXIMIZED),
                                         FS && FS->isFullscreen(WINDOW, ::Fullscreen::FSMODE_FULLSCREEN), ERow::Maximize, ERow::Fullscreen, ERow::Separator,
                                         MenuGlyph::WINDOW, MenuGlyph::RESTORE, MenuGlyph::EXPAND, MenuGlyph::COMPRESS);
        }
        rows.emplace_back(std::move(row));
    }

    // Every window of the app at once, where they can be compared: the overview
    // filtered on the app's name.
    if (!WINDOWS.empty())
        rows.emplace_back(SRow{.kind = ERow::ShowWindows, .label = "Show Windows", .glyph = MenuGlyph::GRID});

    // Whole-app minimize / restore, offered in whichever direction does
    // something. The flight into (and out of) the icon is the dock's own.
    if (!WINDOWS.empty()) {
        if (minimized < WINDOWS.size())
            rows.emplace_back(SRow{.kind = ERow::MinimizeAll, .label = WINDOWS.size() > 1 ? "Minimize All" : "Minimize", .glyph = MenuGlyph::MINIMIZE});
        if (minimized > 0)
            rows.emplace_back(SRow{.kind = ERow::RestoreAll, .label = minimized > 1 ? "Show All" : "Show", .glyph = MenuGlyph::RESTORE});
    }
}

std::vector<SRow> buildRows(const SItem& item, const PHLMONITOR& monitor) {
    std::vector<SRow> rows;

    // X35. A location's menu is its `list_actions()` and nothing else -- no
    // window list, no favourite, no Quit: none of those has an answer for a
    // thing that is not an app. An empty trash lists no action at all, so its
    // menu is a bare plate, which is what the reference shows too.
    // V11 V4. A stack's settings ARE this menu -- the spec is explicit that
    // there is no external prefs panel, which is the reference's one real
    // design mistake (its stack icon has no context menu at all, and a folder
    // can only be unpinned from a GTK preferences window two clicks away).
    if (item.stack) {
        // Dock stacks A: the stack's menu, in eight groups.
        const Stacks::SStack* S = nullptr;
        for (const auto& X : Stacks::all())
            if (X.path == item.stackPath)
                S = &X;
        if (item.stackDir && S) {
            // 1. Recent items: the 5 newest files, with how long ago they arrived.
            auto L = StackReader::listing(S->path);
            std::erase_if(L.entries, [](const StackModel::SEntry& e) { return e.dir; });
            StackModel::sortEntries(L.entries, StackModel::ESort::Added);
            const int64_t NOW = std::chrono::duration_cast<std::chrono::seconds>(std::chrono::system_clock::now().time_since_epoch()).count();
            for (size_t i = 0; i < std::min<size_t>(5, L.entries.size()); ++i)
                rows.emplace_back(SRow{.kind  = ERow::StackRecent,
                                       .label = elide(L.entries[i].name),
                                       .exec  = L.entries[i].path,
                                       .glyph = MenuGlyph::FILE,
                                       .hint  = StackModel::relativeAge(NOW, L.entries[i].btime)});
            if (!L.entries.empty())
                rows.emplace_back(SRow{.kind = ERow::Separator});

            // 2-4. Sort by / Display as / View as, the current one checked.
            const auto CHECKED = [](bool on) { return on ? std::string{MenuGlyph::CHECK} : std::string{}; };
            static const char* SORTNAMES[] = {"Name", "Date Added", "Date Modified", "Kind"};
            for (const auto K : {StackModel::ESort::Name, StackModel::ESort::Added, StackModel::ESort::Modified, StackModel::ESort::Kind})
                rows.emplace_back(SRow{.kind  = ERow::StackSortKey,
                                       .label = std::string("Sort by ") + SORTNAMES[sc<int>(K)],
                                       .exec  = StackModel::sortName(K),
                                       .glyph = CHECKED(S->sort == K)});
            rows.emplace_back(SRow{.kind = ERow::Separator});
            rows.emplace_back(SRow{.kind = ERow::StackDisplayKey, .label = "Display as Stack", .exec = "stack", .glyph = CHECKED(S->display == StackModel::EDisplay::Stack)});
            rows.emplace_back(SRow{.kind = ERow::StackDisplayKey, .label = "Display as Folder", .exec = "folder", .glyph = CHECKED(S->display == StackModel::EDisplay::Folder)});
            rows.emplace_back(SRow{.kind = ERow::StackViewKey, .label = "View as Automatic", .exec = "auto", .glyph = CHECKED(S->view == StackModel::EView::Auto)});
            rows.emplace_back(SRow{.kind = ERow::StackViewKey, .label = "View as Fan", .exec = "fan", .glyph = CHECKED(S->view == StackModel::EView::Fan)});
            rows.emplace_back(SRow{.kind = ERow::StackViewKey, .label = "View as Grid", .exec = "grid", .glyph = CHECKED(S->view == StackModel::EView::Grid)});
            // VIEW IN FILES (user, 2026-11-05): a click opens the file manager
            // and Super+click the fan; the other views swap the two.
            rows.emplace_back(SRow{.kind = ERow::StackViewKey, .label = "View in Files", .exec = "files", .glyph = CHECKED(S->view == StackModel::EView::Files)});
            rows.emplace_back(SRow{.kind = ERow::Separator});
        }
        // 5-6.
        rows.emplace_back(SRow{.kind = ERow::StackOpen, .label = "Open in Files", .glyph = MenuGlyph::FOLDER});
        rows.emplace_back(SRow{.kind = ERow::StackShowParent, .label = "Show in Files", .glyph = MenuGlyph::FOLDER});
        rows.emplace_back(SRow{.kind = ERow::StackRename, .label = "Rename in Dock\u2026", .glyph = MenuGlyph::PENCIL});
        // 7. Both trash, never delete; in the warning colour.
        if (item.stackDir) {
            rows.emplace_back(SRow{.kind = ERow::Separator});
            rows.emplace_back(SRow{.kind = ERow::StackTrashNewest, .label = "Move Newest to Trash", .glyph = MenuGlyph::TRASH, .danger = true});
            rows.emplace_back(SRow{.kind = ERow::StackEmptyAsk, .label = "Empty Folder\u2026", .glyph = MenuGlyph::TRASH, .danger = true});
        }
        // 8. Get Info (its icon is changed there), and removing a stack never
        // touches the folder.
        rows.emplace_back(SRow{.kind = ERow::Separator});
        if (item.stackDir)
            rows.emplace_back(SRow{.kind = ERow::Details, .label = "Get Info", .glyph = MenuGlyph::DETAILS});
        rows.emplace_back(SRow{.kind = ERow::StackUnpin, .label = "Remove from Dock", .glyph = MenuGlyph::UNPIN});
        return rows;
    }

    if (!item.uri.empty()) {
        if (item.mount) {
            // An fstab point that is not up yet offers the opposite action --
            // and no Eject, because there is nothing mounted to eject.
            if (!item.mounted)
                rows.emplace_back(SRow{.kind = ERow::Mount, .label = "Mount", .glyph = MenuGlyph::DRIVE});
            else {
                rows.emplace_back(SRow{.kind = ERow::Unmount, .label = "Unmount", .glyph = MenuGlyph::DRIVE});
                if (item.canEject)
                    rows.emplace_back(SRow{.kind = ERow::Eject, .label = "Eject", .glyph = MenuGlyph::EJECT});
            }
        } else if (item.uri == "trash:///") {
            // The Trash's menu (user, 2026-10-13: "needs same options as other
            // app icons AND empty trash, greyed out when empty"): what an app's
            // menu offers that means something for a folder -- open it, Get
            // Info -- and Empty Trash, always there, dimmed while there is
            // nothing to empty rather than vanishing, so the menu keeps its shape.
            // Its windows are the file manager's windows showing it, and get
            // the rows an app's windows get. No Force Quit: every Files window
            // is one process, so it would kill the user's other folders too.
            const auto WINDOWS = locationWindows(item);
            rows.emplace_back(SRow{.kind = ERow::StackOpen, .label = WINDOWS.empty() ? "Open" : "New Window", .glyph = WINDOWS.empty() ? MenuGlyph::FOLDER : MenuGlyph::NEW});
            rows.emplace_back(SRow{.kind = ERow::OpenEmptyWorkspace, .label = "Open in Empty Workspace", .glyph = MenuGlyph::NEW});
            rows.emplace_back(SRow{.kind = ERow::OpenScratchpad, .label = "Open in Scratchpad", .glyph = MenuGlyph::STASH});
            if (!WINDOWS.empty())
                rows.emplace_back(SRow{.kind = ERow::Separator});
            appendWindowRows(rows, WINDOWS, item, monitor, false);
            rows.emplace_back(SRow{.kind = ERow::Separator});
            rows.emplace_back(SRow{.kind = ERow::EmptyTrash, .label = "Empty Trash", .glyph = MenuGlyph::TRASH, .hint = item.trashEmpty ? "empty" : "",
                                   .danger = !item.trashEmpty, .disabled = item.trashEmpty});
            rows.emplace_back(SRow{.kind = ERow::Separator});
            rows.emplace_back(SRow{.kind = ERow::Details, .label = "Get Info", .glyph = MenuGlyph::DETAILS});
            if (!WINDOWS.empty()) {
                rows.emplace_back(SRow{.kind = ERow::Separator});
                rows.emplace_back(SRow{.kind = ERow::Quit, .label = WINDOWS.size() > 1 ? "Close " + std::to_string(WINDOWS.size()) + " Windows" : "Close Window", .glyph = MenuGlyph::QUIT});
            }
        }

        return rows;
    }

    const auto& wmClass = item.wmClass;
    const auto  WINDOWS = itemWindows(item);
    const auto  ID      = itemDesktopId(item);

    // An app that declares its OWN new-window action (Zen, Ghostty, Nautilus,
    // Chromium, Evince, Showtime here: `[Desktop Action new-window]`, Name=New
    // Window) listed it a second time under the dock's New Window (user,
    // 2026-10-08: "why do I have two 'new window' context entries?"). The app's
    // one wins: it is the app's own word for a new window (`zen --new-window`,
    // where the dock's would re-run the main Exec), and it is there whether or
    // not the app is running. It takes the dock's row's place at the top.
    auto       actions   = AppSearch::actionsForId(ID);
    const auto NEWWINDOW = std::ranges::find_if(actions, [](const AppSearch::SAction& a) {
        const auto LOWER = [](std::string s) {
            std::ranges::transform(s, s.begin(), [](unsigned char c) { return sc<char>(std::tolower(c)); });
            return s;
        };
        return LOWER(a.id) == "new-window" || LOWER(a.name) == "new window";
    });
    if (NEWWINDOW != actions.end()) {
        rows.emplace_back(SRow{.kind = ERow::Action, .label = NEWWINDOW->name, .exec = NEWWINDOW->exec, .glyph = MenuGlyph::NEW});
        actions.erase(NEWWINDOW);
    }
    // New Window first when there is something to launch: the one thing a
    // running app's icon cannot do on a click, which focuses instead.
    else if (!ID.empty() && !WINDOWS.empty())
        rows.emplace_back(SRow{.kind = ERow::NewWindow, .label = "New Window", .glyph = MenuGlyph::NEW});
    // Running or not: a new window of it, alone on a desktop of its own.
    if (!ID.empty()) {
        rows.emplace_back(SRow{.kind = ERow::OpenEmptyWorkspace, .label = "Open in Empty Workspace", .glyph = MenuGlyph::NEW});
        // ALWAYS OPEN IN, as two chips on one row (user, 2026-11-11: "space
        // saving"): each its own toggle, lit while it is on; both may be.
        SRow ALWAYS{.kind = ERow::AlwaysOpenIn, .label = "Always Open in", .segmented = true};
        ALWAYS.inlines.push_back({.kind = ERow::AlwaysEmptyWorkspace, .label = "Empty Workspace", .on = opensInEmptyDesktop(ID)});
        ALWAYS.inlines.push_back({.kind = ERow::AlwaysFullscreen, .label = "Fullscreen", .on = opensInFullscreen(ID)});
        ALWAYS.inlines.push_back({.kind = ERow::AlwaysScratchpad, .label = "Scratchpad", .on = opensInScratchpad(ID)});
        rows.emplace_back(std::move(ALWAYS));
        rows.emplace_back(SRow{.kind = ERow::OpenScratchpad, .label = "Open in Scratchpad", .glyph = MenuGlyph::STASH});
    }

    for (const auto& ACTION : actions)
        rows.emplace_back(SRow{.kind = ERow::Action, .label = ACTION.name, .exec = ACTION.exec, .glyph = MenuGlyph::ACTION});

    if (!rows.empty() && !WINDOWS.empty())
        rows.emplace_back(SRow{.kind = ERow::Separator});

    // MAXIMIZE | FULLSCREEN (owner, 2026-11-26): one window, the split row
    // below as before; more than one, two buttons on each window's own row
    // instead, so which window they size is never a question.
    std::vector<PHLWINDOW> out;
    for (const auto& W : WINDOWS)
        if (W && !Minimize::isMinimized(W) && !Scratchpad::workspaceFor(W))
            out.push_back(W);
    const auto SIZECTL = MenuModel::sizeControls(WINDOWS.size(), out.size() == 1);

    appendWindowRows(rows, WINDOWS, item, monitor, SIZECTL == MenuModel::ESizeControls::PerRow);

    // MAXIMIZE | FULLSCREEN, one split row (user, 2026-11-11), for the window a
    // click on the icon would bring up: the app's most recently focused one
    // that is out on a desktop. Each half names what it will do -- a window
    // already maximized (fullscreen) lights that half and offers to undo it.
    if (SIZECTL == MenuModel::ESizeControls::Standalone) {
        if (const auto TARGET = out.empty() ? PHLWINDOW{} : recentWindow(out)) {
            const auto& FS  = ::Fullscreen::controller();
            const bool  MAX = FS && FS->isFullscreen(TARGET, ::Fullscreen::FSMODE_MAXIMIZED);
            const bool  FUL = FS && FS->isFullscreen(TARGET, ::Fullscreen::FSMODE_FULLSCREEN);
            SRow        SIZE{.kind = ERow::WindowSize, .window = TARGET, .segmented = true};
            SIZE.inlines.push_back({.kind = ERow::Maximize, .glyph = MAX ? MenuGlyph::RESTORE : MenuGlyph::WINDOW, .label = MAX ? "Restore" : "Maximize", .on = MAX});
            SIZE.inlines.push_back({.kind = ERow::Fullscreen, .glyph = FUL ? MenuGlyph::COMPRESS : MenuGlyph::EXPAND, .label = FUL ? "Exit Fullscreen" : "Fullscreen", .on = FUL});
            rows.emplace_back(std::move(SIZE));
        }
    }

    // A class no desktop entry claims has nothing to show the details of and
    // nothing to favourite by id, so both rows are left out rather than drawn
    // dead. GNOME does the same with an unmatched window.
    if (!ID.empty()) {
        if (!rows.empty())
            rows.emplace_back(SRow{.kind = ERow::Separator});

        const bool FAV = std::ranges::any_of(favorites(), [&](const std::string& F) { return Hyprdrive::AppIdentity::sameApp(F, ID); });
        rows.emplace_back(SRow{.kind = ERow::Favorite, .label = FAV ? "Remove from Favorites" : "Add to Favorites", .glyph = FAV ? MenuGlyph::FAV_DEL : MenuGlyph::FAV_ADD});
        rows.emplace_back(SRow{.kind = ERow::Details, .label = "Get Info", .glyph = MenuGlyph::DETAILS});
    }

    if (!WINDOWS.empty()) {
        if (!rows.empty())
            rows.emplace_back(SRow{.kind = ERow::Separator});
        rows.emplace_back(SRow{.kind = ERow::Quit, .label = WINDOWS.size() > 1 ? "Quit " + std::to_string(WINDOWS.size()) + " Windows" : "Quit", .glyph = MenuGlyph::QUIT});
        // The app asked nicely and did not go (a hung client, a modal it is
        // stuck behind): SIGKILL every process behind its windows. Last, and in
        // the warning colour, because it loses unsaved work.
        rows.emplace_back(SRow{.kind = ERow::ForceQuit, .label = "Force Quit", .glyph = MenuGlyph::KILL, .danger = true});
    }

    return rows;
}

// THE WINDOW'S OWN MENU (user, 2026-11-11: "a context menu for window previews
// too, similar to the app context menu but with functions limited to that
// window including closing it"). The app menu's rows for one window, in the
// order MenuModel::windowMenuRows gives -- every row the same ERow the app
// menu's row or button is, so each acts through activateRow exactly as there.
// Nothing app-wide: no New Window, Always Open in, favourites or Quit.
std::vector<SRow> buildWindowRows(const SItem& item, const PHLWINDOW& window, const PHLMONITOR& monitor) {
    std::vector<SRow> rows;
    if (!window)
        return rows;
    const auto [where, HEREOK] = windowWhere(window, monitor);
    const bool MINIMIZED       = Minimize::isMinimized(window);
    const bool SCRATCH         = Scratchpad::workspaceFor(window) != nullptr;
    const auto& FS             = ::Fullscreen::controller();
    for (const auto K : MenuModel::windowMenuRows({.elsewhere = HEREOK, .minimized = MINIMIZED, .scratchpad = SCRATCH})) {
        using W = MenuModel::EWinRow;
        switch (K) {
            case W::Header:
                rows.emplace_back(SRow{.kind = ERow::Window, .label = elide(window->metadata().title().empty() ? item.wmClass : window->metadata().title()), .window = window, .glyph = MenuGlyph::WINDOW,
                                       .hint = where});
                break;
            case W::Separator: rows.emplace_back(SRow{.kind = ERow::Separator}); break;
            case W::MoveHere: rows.emplace_back(SRow{.kind = ERow::MoveHere, .label = "Move to This Workspace", .window = window, .glyph = MenuGlyph::HERE}); break;
            case W::MoveEmptyWorkspace:
                rows.emplace_back(SRow{.kind = ERow::MoveEmptyWorkspace, .label = "Move to Empty Workspace", .window = window, .glyph = MenuGlyph::NEW});
                break;
            case W::MoveScratchpad: rows.emplace_back(SRow{.kind = ERow::MoveScratchpad, .label = "Move to Scratchpad", .window = window, .glyph = MenuGlyph::STASH}); break;
            case W::Size: {
                const bool MAX = FS && FS->isFullscreen(window, ::Fullscreen::FSMODE_MAXIMIZED);
                const bool FUL = FS && FS->isFullscreen(window, ::Fullscreen::FSMODE_FULLSCREEN);
                SRow       SIZE{.kind = ERow::WindowSize, .window = window, .segmented = true};
                SIZE.inlines.push_back({.kind = ERow::Maximize, .glyph = MAX ? MenuGlyph::RESTORE : MenuGlyph::WINDOW, .label = MAX ? "Restore" : "Maximize", .on = MAX});
                SIZE.inlines.push_back({.kind = ERow::Fullscreen, .glyph = FUL ? MenuGlyph::COMPRESS : MenuGlyph::EXPAND, .label = FUL ? "Exit Fullscreen" : "Fullscreen", .on = FUL});
                rows.emplace_back(std::move(SIZE));
                break;
            }
            case W::Minimize:
                rows.emplace_back(SRow{.kind = ERow::MinimizeAll, .label = "Minimize", .window = window, .glyph = MenuGlyph::MINIMIZE, .oneWindow = true});
                break;
            case W::Show: rows.emplace_back(SRow{.kind = ERow::RestoreAll, .label = "Show", .window = window, .glyph = MenuGlyph::RESTORE, .oneWindow = true}); break;
            case W::Close: rows.emplace_back(SRow{.kind = ERow::CloseWindow, .label = "Close Window", .window = window, .glyph = MenuGlyph::CLOSE}); break;
        }
    }
    return rows;
}

// TYPE TO FILTER: what each row answers to -- a window its title and the
// app's name, an option its label, a split or chip row its segments' labels
// too; never a window row's buttons -- and which rows the query keeps.
MenuModel::SFilterResult menuFilterResult(const SMenu& M) {
    std::vector<MenuModel::SFilterRow> rows;
    rows.reserve(M.rows.size());
    for (const auto& R : M.rows) {
        MenuModel::SFilterRow f{.separator = R.kind == ERow::Separator};
        if (!f.separator) {
            f.texts.push_back(R.label);
            if (R.kind == ERow::Window && !M.appName.empty())
                f.texts.push_back(M.appName);
            if (R.segmented)
                for (const auto& B : R.inlines)
                    f.texts.push_back(B.label);
        }
        rows.push_back(std::move(f));
    }
    return MenuModel::filterRows(rows, M.query);
}

// The rows were swapped for others (Get Info, Back, a confirm, Rename): the
// query and everything that hangs off it start again.
void menuRowsReplaced(SMenu& M) {
    M.query.clear();
    M.letters.reset();
    M.fold.clear();
    M.pillW = M.pillV = M.pillScroll = M.pillScrollV = 0.F;
    M.pillMoving = false;
    M.noMatch = MenuModel::SFold::at(0.F);
    M.sel     = {};
    M.keyNav  = false;
}

// GET INFO's rows: the .desktop entry's own answers straight away, the package
// manager's as soon as AppInfo has them. Each value row carries the WHOLE value
// in `exec` (the hint is elided to fit) so a click copies all of it.
// The Trash's Get Info: what is in it and where it lives. Counted from the top
// level of Trash/files -- one entry per thing trashed, however deep a trashed
// folder is -- so opening the view never walks a large trash.
static std::vector<SRow> trashInfoRows() {
    std::vector<SRow> rows;
    std::string       data;
    if (const char* X = std::getenv("XDG_DATA_HOME"); X && *X)
        data = X;
    else if (const char* HOME = std::getenv("HOME"); HOME && *HOME)
        data = std::string(HOME) + "/.local/share";
    const std::string DIR = data + "/Trash";
    const size_t      n   = Locations::trashCount(); // every disk's trash, not only this one
    std::string shown = DIR;
    if (const char* HOME = std::getenv("HOME"); HOME && *HOME && shown.starts_with(HOME))
        shown = "~" + shown.substr(std::strlen(HOME));
    rows.emplace_back(SRow{.kind = ERow::InfoLine, .label = "Name", .exec = "Trash", .glyph = MenuGlyph::TAG, .hint = "Trash"});
    const std::string COUNT = n == 0 ? "Empty" : std::to_string(n) + (n == 1 ? " item" : " items");
    rows.emplace_back(SRow{.kind = ERow::InfoLine, .label = "Contents", .exec = COUNT, .glyph = MenuGlyph::TRASH, .hint = COUNT});
    rows.emplace_back(SRow{.kind = ERow::InfoLine, .label = "Location", .exec = DIR, .glyph = MenuGlyph::FOLDER, .hint = shown});
    rows.emplace_back(SRow{.kind = ERow::Separator});
    rows.emplace_back(SRow{.kind = ERow::InfoReveal, .label = "Show in Files", .exec = DIR + "/files", .glyph = MenuGlyph::FOLDER});
    rows.emplace_back(SRow{.kind = ERow::InfoCopyAll, .label = "Copy Info", .glyph = MenuGlyph::COPY});
    rows.emplace_back(SRow{.kind = ERow::Separator});
    rows.emplace_back(SRow{.kind = ERow::InfoBack, .label = "Back", .glyph = MenuGlyph::BACK});
    return rows;
}

// A dock folder's Get Info: what it is, where, how full -- counted from its
// cached listing, never walked -- and its icon, changed in the settings'
// Icons -> Folders (user, 2026-11-05).
static std::vector<SRow> folderInfoRows(const SItem& item) {
    std::vector<SRow> rows;
    const auto&       PATH  = item.stackPath;
    const std::string NAME  = item.locationName.empty() ? std::filesystem::path(PATH).filename().string() : item.locationName;
    std::string       shown = PATH;
    if (const char* HOME = std::getenv("HOME"); HOME && *HOME && shown.starts_with(HOME))
        shown = "~" + shown.substr(std::strlen(HOME));
    if (shown.size() > 46)
        shown = "\u2026" + shown.substr(shown.size() - 45);
    const auto        L     = StackReader::listing(PATH);
    const size_t      N     = L.entries.size();
    const std::string COUNT = N == 0 ? "Empty" : std::to_string(N) + (N == 1 ? " item" : " items");
    rows.emplace_back(SRow{.kind = ERow::InfoLine, .label = "Name", .exec = NAME, .glyph = MenuGlyph::TAG, .hint = elide(NAME)});
    rows.emplace_back(SRow{.kind = ERow::InfoLine, .label = "Contents", .exec = COUNT, .glyph = MenuGlyph::FILE, .hint = COUNT});
    rows.emplace_back(SRow{.kind = ERow::InfoLine, .label = "Location", .exec = PATH, .glyph = MenuGlyph::FOLDER, .hint = shown});
    rows.emplace_back(SRow{.kind = ERow::Separator});
    const auto ID     = IconOverrides::folderId(PATH);
    const bool CUSTOM = IconOverrides::forId(ID) != nullptr;
    rows.emplace_back(SRow{.kind = ERow::InfoIcon, .label = "Folder Icon", .exec = ID, .glyph = MenuGlyph::IMAGE, .hint = std::string(CUSTOM ? "Custom  " : "Change  ") + "\uf054"});
    rows.emplace_back(SRow{.kind = ERow::InfoReveal, .label = "Show in Files", .exec = PATH, .glyph = MenuGlyph::FOLDER});
    rows.emplace_back(SRow{.kind = ERow::InfoCopyAll, .label = "Copy Info", .glyph = MenuGlyph::COPY});
    rows.emplace_back(SRow{.kind = ERow::Separator});
    rows.emplace_back(SRow{.kind = ERow::InfoBack, .label = "Back", .glyph = MenuGlyph::BACK});
    return rows;
}

std::vector<SRow> infoRows(const SItem& item) {
    if (item.uri == "trash:///")
        return trashInfoRows();
    if (item.stack && item.stackDir)
        return folderInfoRows(item);
    std::vector<SRow> rows;
    const auto*       ENTRY = AppSearch::entryForId(itemDesktopId(item));

    const auto line = [&](const char* glyph, const std::string& key, std::string value) {
        if (value.empty())
            return;
        // Paths read from home, the way a person would say them.
        if (const char* HOME = std::getenv("HOME"); HOME && *HOME && value.starts_with(HOME))
            value = "~" + value.substr(std::strlen(HOME));
        std::string shown = value;
        if (shown.size() > 46) {
            size_t cut = 45;
            while (cut > 0 && (sc<unsigned char>(shown[cut]) & 0xC0) == 0x80)
                --cut;
            shown = shown.substr(0, cut) + "…";
        }
        rows.emplace_back(SRow{.kind = ERow::InfoLine, .label = key, .exec = value, .glyph = glyph, .hint = shown});
    };

    if (ENTRY) {
        line(MenuGlyph::TAG, "Name", ENTRY->name);
        line(MenuGlyph::TEXT, "About", ENTRY->comment.empty() ? ENTRY->generic : ENTRY->comment);
    } else if (const auto* ID = Hyprdrive::AppIdentity::forKey(item.wmClass); ID && item.wmClass.starts_with("hd:"))
        line(MenuGlyph::TAG, "Name", ID->displayName);
    else
        line(MenuGlyph::TAG, "Class", item.wmClass);
    // A Wine, Proton, Steam or Lutris app (AppIdentity): what it is and where.
    if (const auto* ID = item.wmClass.starts_with("hd:") ? Hyprdrive::AppIdentity::forKey(item.wmClass) : nullptr) {
        line(MenuGlyph::SOURCE, "Kind", std::string{Hyprdrive::AppIdentity::familyName(ID->family)});
        if (!ID->exePath.empty())
            line(MenuGlyph::DISK, "Program", ID->exePath);
        if (!ID->prefix.empty())
            line(MenuGlyph::DISK, "Prefix", ID->prefix);
    }

    rows.emplace_back(SRow{.kind = ERow::Separator});

    const auto INFO = ENTRY ? AppInfo::lookup(ENTRY->path, ENTRY->exec) : AppInfo::SInfo{.ready = true, .fields = {}};
    if (!INFO.ready)
        rows.emplace_back(SRow{.kind = ERow::InfoLine, .label = "Looking up the package…", .glyph = MenuGlyph::PACKAGE});
    for (const auto& [KEY, VALUE] : INFO.fields) {
        const char* G = KEY == "Version" ? MenuGlyph::TAG :
            KEY == "Source"              ? MenuGlyph::SOURCE :
            KEY == "Package"             ? MenuGlyph::PACKAGE :
            KEY == "Size"                ? MenuGlyph::DISK :
            KEY == "Installed"           ? MenuGlyph::CLOCK :
                                           MenuGlyph::LINK;
        line(G, KEY, VALUE);
    }

    if (ENTRY) {
        // Exec= without its field codes (%U, %f, ...), which are placeholders,
        // not part of the command anyone would type.
        std::string cmd;
        for (size_t i = 0; i < ENTRY->exec.size(); ++i) {
            if (ENTRY->exec[i] == '%' && i + 1 < ENTRY->exec.size()) {
                ++i;
                continue;
            }
            cmd += ENTRY->exec[i];
        }
        while (!cmd.empty() && cmd.back() == ' ')
            cmd.pop_back();
        line(MenuGlyph::TERMINAL, "Command", cmd);
        line(MenuGlyph::FILE, "Desktop file", ENTRY->path);
    }

    // Clickable, unlike the lines around it: it opens the windows it counts.
    if (const auto N = itemWindows(item).size(); N > 0)
        rows.emplace_back(SRow{.kind = ERow::ShowWindows, .label = "Open windows", .glyph = MenuGlyph::WINDOW, .hint = std::to_string(N) + "  \uf054"});

    rows.emplace_back(SRow{.kind = ERow::Separator});
    // HIDE DOCK IN FULLSCREEN (owner, 2026-11-12: "an option under dock context
    // menu in get info for specific apps to not show dock in fulscreen, so it's
    // buriede in Get Info"). Checked, a fullscreen window of this app keeps the
    // dock away whatever the two dock settings say (DockFullscreen.cpp). A
    // check like the stack menu's: the mark when on, the label alone when off.
    // Keyed on the desktop id, as the menu's other per-app lists are.
    if (const auto ID = itemDesktopId(item); !ID.empty())
        rows.emplace_back(SRow{.kind = ERow::InfoHideDockFs, .label = "Hide Dock in Fullscreen", .exec = ID,
                               .glyph = hidesDockInFullscreen(ID) ? MenuGlyph::CHECK : ""});
    // ATTENTION, per app (owner, 2026-11-26): what this app's requests for
    // attention do. "Focus When It Needs Attention" goes to its window at once;
    // "Never Ask for Attention" drops them (no jump, no "Needs attention", no
    // urgent mark, no focus). Checks like the one above, exclusive: ticking
    // one clears the other.
    if (const auto ID = itemDesktopId(item); !ID.empty()) {
        rows.emplace_back(SRow{.kind = ERow::InfoAttnFocus, .label = "Focus When It Needs Attention", .exec = ID,
                               .glyph = focusesOnAttention(ID) && !neverAsksAttention(ID) ? MenuGlyph::CHECK : ""});
        rows.emplace_back(SRow{.kind = ERow::InfoAttnNever, .label = "Never Ask for Attention", .exec = ID, .glyph = neverAsksAttention(ID) ? MenuGlyph::CHECK : ""});
    }
    // NEVER MOVE TO SCRATCHPAD (owner, 2026-11-28: "a toggle in 'get info' to
    // never allow the window to go into scratchpad"): checked, a move of this
    // app's windows onto a scratchpad is refused and the window stays where it
    // is (DockScratchpad.cpp). A check like the ones above.
    if (const auto ID = itemDesktopId(item); !ID.empty())
        rows.emplace_back(SRow{.kind = ERow::InfoNeverScratchpad, .label = "Never Move to Scratchpad", .exec = ID,
                               .glyph = neverMovesToScratchpad(ID) ? MenuGlyph::CHECK : ""});
    // HIDE FROM DOCK (owner, 2026-12-18: "completely hides the app ... just
    // never shows it"): the app's icon and its windows' previews leave the
    // dock on every desktop. Its windows stay open. Shown again from the
    // settings panel (Dock > Hidden from Dock), as its icon is gone.
    if (const auto ID = itemDesktopId(item); !ID.empty())
        rows.emplace_back(SRow{.kind = ERow::InfoHideFromDock, .label = "Hide from Dock", .exec = ID, .glyph = hiddenFromDock(ID) ? MenuGlyph::CHECK : ""});
    // App Icon (user, 2026-10-13): change it right here rather than hunting
    // for the app in the settings panel. Only an app with a desktop id can
    // have an override -- that is what the store is keyed on.
    if (ENTRY && !itemDesktopId(item).empty()) {
        const bool CUSTOM = IconOverrides::forId(itemDesktopId(item)) != nullptr;
        rows.emplace_back(SRow{.kind = ERow::InfoIcon, .label = "App Icon", .exec = itemDesktopId(item), .glyph = MenuGlyph::IMAGE,
                               .hint = std::string(CUSTOM ? "Custom  " : "Change  ") + "\uf054"});
    }
    if (ENTRY)
        rows.emplace_back(SRow{.kind = ERow::InfoReveal, .label = "Show in Files", .exec = ENTRY->path, .glyph = MenuGlyph::FOLDER});
    rows.emplace_back(SRow{.kind = ERow::InfoCopyAll, .label = "Copy Info", .glyph = MenuGlyph::COPY});
    rows.emplace_back(SRow{.kind = ERow::Separator});
    rows.emplace_back(SRow{.kind = ERow::InfoBack, .label = "Back", .glyph = MenuGlyph::BACK});
    return rows;
}

// Lays the rows out AND draws them: a row's height is its text's height, and
// the only way to learn that is to build the texture. Doing both here is what
// keeps the hit-test boxes and the pixels the user sees the same numbers.
void renderMenuOne(PHLMONITOR monitor, const SLayout& layout, SMenu& M, float OPENP) {
    if (!monitor || M.monitor != monitor->m_id)
        return;

    // The package lookup landed: the info rows grow their answers.
    if (M.infoView && AppInfo::generation() != M.infoGen) {
        M.infoGen = AppInfo::generation();
        M.rows    = infoRows(M.item);
    }

    const bool LIVE = g_menu && &*g_menu == &M; // not the closing ghost
    // An input method's composition (Ime.hpp), in the live menu's text field.
    static const std::string NOPRE;
    const std::string& FILTERPRE = LIVE && !M.editing ? Hyprdrive::Ime::preedit(Hyprdrive::Ime::EField::DockFilter) : NOPRE;
    const std::string& RENAMEPRE = LIVE && M.editing ? Hyprdrive::Ime::preedit(Hyprdrive::Ime::EField::DockRename) : NOPRE;

    // A window of a row closed (onWindowClose): the rows again, without it.
    // The boxes carry over by index, so the hover is tested this frame against
    // where the rows were, and the row that moves up under the pointer lights
    // rather than the whole menu blinking unlit for a frame.
    if (M.stale && LIVE && !M.infoView && !M.editing && !M.overlay) {
        M.stale   = false;
        auto rows = buildRows(M.item, monitor);
        for (size_t i = 0; i < rows.size() && i < M.rows.size(); ++i) {
            rows[i].box = M.rows[i].box;
            if (rows[i].inlines.size() == M.rows[i].inlines.size())
                for (size_t b = 0; b < rows[i].inlines.size(); ++b)
                    rows[i].inlines[b].box = M.rows[i].inlines[b].box;
        }
        M.rows = std::move(rows);
        if (std::ranges::none_of(M.rows, [](const SRow& r) { return r.kind == ERow::Window; })) {
            // The app's last window went with the menu still up: as after Quit.
            closeMenu();
            return;
        }
    }

    const float SCALE  = std::max(monitor->m_scale, 0.01F);
    const int   FONTPX = std::max(1, sc<int>(std::round(MENU_FONT * SCALE)));

    // The warning colour for Force Quit: a desaturated red that still reads as
    // part of a dark Omarchy plate rather than as an alert box.
    // The THEME's text colour, not white: on a light Omarchy theme the plate is
    // light and white labels vanished (user, 2026-09-29). Dim = the same ink,
    // thinner; the danger red darkens on a light plate to stay readable.
    const bool       LIGHT = Hyprdrive::Config::isLightTheme();
    const auto       INK   = Hyprdrive::Config::themeForeground();
    const CHyprColor LABEL_COLOR{INK.r, INK.g, INK.b, 0.95F};
    const CHyprColor DANGER_COLOR = LIGHT ? CHyprColor{0.78F, 0.16F, 0.14F, 1.F} : CHyprColor{1.F, 0.50F, 0.47F, 0.97F};
    const CHyprColor DIM_COLOR{INK.r, INK.g, INK.b, LIGHT ? 0.60F : 0.45F};

    struct SRowTex {
        SP<Render::ITexture> label, glyph, hint;
        std::vector<SP<Render::ITexture>> inlineGlyphs;
        // A segmented row: each segment's label and glyph, and the line height
        // the row is laid out on (its label's, or its first segment's).
        std::vector<SP<Render::ITexture>> segLabels, segGlyphs;
        float                             lineH = 0.F;
    };
    std::vector<SRowTex> textures;
    textures.reserve(M.rows.size());

    // One glyph column for the whole plate, so every label starts at the same x
    // -- present only when some row has a glyph.
    const bool  GLYPHS    = std::ranges::any_of(M.rows, [](const SRow& r) { return !r.glyph.empty(); });
    const float GLYPHCOLW = GLYPHS ? std::round(sc<float>(FONTPX) * 1.9F) : 0.F;
    const float HINTGAP   = std::round(18.F * SCALE);

    // SEGMENTED ROWS (Maximize | Fullscreen, Always Open in's chips): a
    // segment's plate sits SEG_EDGE in from the plate's side, so its radius is
    // the plate's less that -- concentric where it meets the corner -- and its
    // content SEG_PAD in from its own sides.
    const float SEG_EDGE   = std::round(4.F * SCALE);
    const float SEG_GAP    = std::round(4.F * SCALE);
    const float SEG_PAD    = std::round(10.F * SCALE);
    const float SEG_GLYPHG = std::round(6.F * SCALE);
    const float SEG_INSETY = std::round(3.F * SCALE);
    // The gap before a window row's second group of buttons (Maximize |
    // Fullscreen), so the pair reads as its own.
    const float BTNGROUPGAP = std::round(6.F * SCALE);
    const int   SEG_RADIUS = std::max(0, sc<int>(std::round(MENU_RADIUS * SCALE - SEG_EDGE)));
    const auto  segContentW = [&](const auto& T, size_t b) {
        const float GW = b < T.segGlyphs.size() && T.segGlyphs[b] && T.segGlyphs[b]->ok() ? sc<float>(T.segGlyphs[b]->m_size.x) + SEG_GLYPHG : 0.F;
        const float LW = b < T.segLabels.size() && T.segLabels[b] && T.segLabels[b]->ok() ? sc<float>(T.segLabels[b]->m_size.x) : 0.F;
        return GW + LW;
    };

    float width  = MENU_MIN_W * SCALE;
    float height = 0.F;
    std::vector<float> fullH; // each row at full height; the filter folds them (below)
    fullH.reserve(M.rows.size());
    for (const auto& ROW : M.rows) {
        if (ROW.kind == ERow::Separator) {
            textures.emplace_back();
            fullH.push_back(MENU_SEP_H * SCALE);
            continue;
        }

        if (ROW.segmented) {
            SRowTex t;
            if (!ROW.label.empty())
                t.label = OverviewRender::text(ROW.label, DIM_COLOR, FONTPX, false, "", 0, 500);
            for (const auto& B : ROW.inlines) {
                const bool CHIP = !ROW.label.empty();
                // A greyed segment (an overlay menu's Move Left on the first
                // desktop) as a disabled row is drawn: dim, and dimmer still.
                const auto INKOF = B.disabled ? DIM_COLOR.modifyA(0.6F) : CHIP && !B.on ? DIM_COLOR : LABEL_COLOR;
                t.segLabels.push_back(OverviewRender::text(B.label, INKOF, FONTPX, false, "", 0, 500));
                t.segGlyphs.push_back(B.glyph.empty() ? SP<Render::ITexture>{} :
                                                        OverviewRender::text(B.glyph, B.disabled ? DIM_COLOR.modifyA(0.45F) : B.on ? LABEL_COLOR : DIM_COLOR.modifyA(0.8F), FONTPX, false,
                                                                             "JetBrainsMono Nerd Font", 0, 400));
            }
            const auto FIRST = t.label && t.label->ok() ? t.label : !t.segLabels.empty() ? t.segLabels.front() : SP<Render::ITexture>{};
            if (!FIRST || !FIRST->ok()) {
                textures.emplace_back();
                fullH.push_back(MENU_SEP_H * SCALE);
                continue;
            }
            t.lineH         = sc<float>(FIRST->m_size.y);
            float segs      = 0.F, widest = 0.F;
            const size_t NS = ROW.inlines.size();
            for (size_t b = 0; b < NS; ++b) {
                segs += segContentW(t, b) + 2.F * SEG_PAD;
                widest = std::max(widest, segContentW(t, b) + 2.F * SEG_PAD);
            }
            segs += SEG_GAP * sc<float>(NS > 0 ? NS - 1 : 0);
            if (t.label && t.label->ok()) // label, then the chips at the right end
                width = std::max(width, MENU_PAD_X * SCALE + GLYPHCOLW + sc<float>(t.label->m_size.x) + HINTGAP + segs + SEG_EDGE);
            else // equal halves across the row
                width = std::max(width, 2.F * SEG_EDGE + widest * sc<float>(NS) + SEG_GAP * sc<float>(NS > 0 ? NS - 1 : 0));
            fullH.push_back(t.lineH + 2.F * MENU_ROW_PAD_Y * SCALE);
            textures.emplace_back(std::move(t));
            continue;
        }

        SRowTex t;
        // The Rename field shows an input method's composition after its text.
        const std::string& LABEL = ROW.kind == ERow::StackRenameField && !RENAMEPRE.empty() ? M.editText + RENAMEPRE + "\u2502" : ROW.label;
        t.label = OverviewRender::text(LABEL, ROW.disabled ? DIM_COLOR.modifyA(0.6F) : ROW.danger ? DANGER_COLOR : LABEL_COLOR, FONTPX, false, "", 0, 500);
        if (!t.label || !t.label->ok()) {
            textures.emplace_back();
            fullH.push_back(MENU_SEP_H * SCALE);
            continue;
        }
        if (!ROW.glyph.empty())
            t.glyph = OverviewRender::text(ROW.glyph, ROW.disabled ? DIM_COLOR.modifyA(0.45F) : ROW.danger ? DANGER_COLOR : DIM_COLOR.modifyA(0.8F), FONTPX, false, "JetBrainsMono Nerd Font", 0, 400);
        if (!ROW.hint.empty())
            t.hint = OverviewRender::text(ROW.hint, DIM_COLOR, FONTPX, false, "", 0, 400);

        float HINTW = t.hint && t.hint->ok() ? HINTGAP + sc<float>(t.hint->m_size.x) : 0.F;
        float BTNSW = 0.F;
        if (!ROW.inlines.empty()) {
            const float BTN = sc<float>(t.label->m_size.y) + 2.F * MENU_ROW_PAD_Y * SCALE;
            BTNSW           = BTN * sc<float>(ROW.inlines.size()) + HINTGAP * 0.5F + (ROW.groupAt > 0 ? BTNGROUPGAP : 0.F);
            // Room for the longest button name, which takes the hint's place
            // while hovered: the plate must not change width under the pointer.
            for (const auto& B : ROW.inlines) {
                // A button ON (the window maximized, fullscreen) in the label's
                // ink, as a lit segment's glyph is; the others dim.
                t.inlineGlyphs.push_back(B.kind == ERow::Separator ? SP<Render::ITexture>{} :
                                                                     OverviewRender::text(B.glyph, B.on ? LABEL_COLOR : DIM_COLOR.modifyA(0.85F), FONTPX, false, "JetBrainsMono Nerd Font", 0, 400));
                if (const auto L = OverviewRender::text(B.label, DIM_COLOR, FONTPX, false, "", 0, 400); L && L->ok())
                    HINTW = std::max(HINTW, HINTGAP + sc<float>(L->m_size.x));
            }
        }
        const float SUBW  = ROW.sub ? GLYPHCOLW : 0.F;
        float       LABELW = sc<float>(t.label->m_size.x);
        if (M.overlay) {
            // AN OVERLAY MENU'S ROW NEVER RUNS PAST ITS PLATE (owner, 2026-11-26:
            // "Click again to close 1 window" ran over the right edge). The
            // plate is measured, when the menu is built, for the widest label
            // the row may show in place (its confirm), and for the hover lift
            // (below: MENU_LIFT_X to the right, MENU_LIFT_GROW larger), so the
            // right padding holds while it is hovered and the plate does not
            // widen under the click. The dock's own menus are left as they were.
            if (!ROW.widest.empty())
                if (const auto W = OverviewRender::text(ROW.widest, LABEL_COLOR, FONTPX, false, "", 0, 500); W && W->ok())
                    LABELW = std::max(LABELW, sc<float>(W->m_size.x));
            if (!ROW.inert)
                LABELW = std::ceil(LABELW * (1.F + MENU_LIFT_GROW) + MENU_LIFT_X * SCALE);
        }
        width             = std::max(width, 2.F * MENU_PAD_X * SCALE + SUBW + GLYPHCOLW + LABELW + HINTW + BTNSW);
        fullH.push_back(sc<float>(t.label->m_size.y) + 2.F * MENU_ROW_PAD_Y * SCALE);
        textures.emplace_back(std::move(t));
    }


    // TYPE TO FILTER (owner, 2026-11-26). Each row folds toward whether the
    // query keeps it, from the height it has, so typing and erasing never
    // jump a row; the search pill folds in at the top while there is a query,
    // and a quiet "No matches" line in when nothing is left. Motion off (or
    // the menu's own motion off): at once. The plate keeps its width.
    const double NOWMS  = elapsedMs(M.openedAt);
    const float  FOLDMS = menuAnimOn() ? menuAnimMs() : 0.F;
    const auto   FILTER = menuFilterResult(M);
    if (M.fold.size() != M.rows.size()) {
        const size_t OLD = M.fold.size();
        M.fold.resize(M.rows.size());
        for (size_t i = OLD; i < M.rows.size(); ++i)
            M.fold[i] = MenuModel::SFold::at(FILTER.show[i] ? 1.F : 0.F); // a row that just arrived does not unfold
    }
    for (size_t i = 0; i < M.rows.size(); ++i)
        M.fold[i].aim(FILTER.show[i] ? 1.F : 0.F, NOWMS, FOLDMS);
    M.noMatch.aim(FILTER.none ? 1.F : 0.F, NOWMS, FOLDMS);
    std::vector<float> foldAt(M.rows.size(), 1.F);
    for (size_t i = 0; i < M.rows.size(); ++i)
        foldAt[i] = std::clamp(M.fold[i].level(NOWMS, FOLDMS), 0.F, 1.F);
    const float NOMATCHF = std::clamp(M.noMatch.level(NOWMS, FOLDMS), 0.F, 1.F);
    // The pill is a row's height, SEG_EDGE in from the plate's sides and top
    // (so its corners are the plate's less that: concentric); "No matches" a row.
    const auto  REFTEX   = OverviewRender::text("No matches", DIM_COLOR, FONTPX, false, "", 0, 500);
    const float REFLH    = REFTEX && REFTEX->ok() ? sc<float>(REFTEX->m_size.y) : sc<float>(FONTPX) * 1.3F;
    const float PILLH    = std::round(REFLH + 2.F * MENU_ROW_PAD_Y * SCALE);
    const float FIELDH   = PILLH + SEG_EDGE;
    const float NOMATCHH = std::round(REFLH + 2.F * MENU_ROW_PAD_Y * SCALE);
    for (size_t i = 0; i < M.rows.size() && i < fullH.size(); ++i)
        height += fullH[i] * foldAt[i];
    // THE FILTER'S PILL APPEARS ONLY ONCE SOMETHING IS TYPED (owner,
    // 2026-11-26: "should only appear when I start typing, of course, with the
    // same animations as all the other filters in hyprdrive"): the stack fan's
    // filter field's own step (FieldSpring.hpp stepFilterPill, the overview
    // pill's PondFluid springs) on the animation clock, as StackFan.cpp's tick
    // runs it. Its width springs out of the middle of the plate's edge nearest
    // the icon (renderFilterField) to the query's width, both sides at once,
    // and back to nothing when the query is cleared; the row it takes grows
    // with that same spring, clamped, so the plate eases as it comes and goes
    // and never bounces. Nothing typed: no pill, no row -- the menu exactly as
    // it was before the filter.
    const auto  NOWTP   = Time::steadyNow();
    const auto  COLW    = GLYPHCOLW > 0.F ? GLYPHCOLW : std::round(sc<float>(FONTPX) * 1.9F);
    M.letters.sync(M.query + FILTERPRE, NOWTP);
    const auto        INKQ = FILTER.none ? Hyprdrive::Config::themeUrgent() : INK;
    const CHyprColor  QFG{INKQ.r, INKQ.g, INKQ.b, 0.95F};
    const float       QSPACING = std::max(1.F, SCALE);
    std::vector<float> qWidths;
    for (const auto& G : M.letters.liveGlyphs()) {
        const auto T = OverviewRender::text(G, QFG, FONTPX, false, "", 0, 500);
        qWidths.push_back(T && T->ok() ? sc<float>(T->m_size.x) : sc<float>(FONTPX) * 0.5F);
    }
    // The text starts at the rows' label column; the pill at SEG_EDGE.
    const float QTEXTOFF = MENU_PAD_X * SCALE + COLW - SEG_EDGE;
    {
        const bool  SNAP = !Hyprdrive::Motion::Clock::enabled();
        const float DT   = SNAP ? Hyprdrive::Motion::SNAP_MS :
                                  Hyprdrive::Motion::Clock::animDt(M.pillTicked ? std::min(Hyprdrive::Motion::msBetween(NOWTP, M.pillTick), 64.F) : 0.F);
        M.pillTick   = NOWTP;
        M.pillTicked = true;
        const float CONTENTL = (QTEXTOFF + M.letters.liveEndX(qWidths, QSPACING)) / SCALE - OVERVIEW_PILL_TAILL;
        M.pillMoving = stepFilterPill(M.pillW, M.pillV, M.pillScroll, M.pillScrollV, FILTER.active || !FILTERPRE.empty(), CONTENTL, (width - 2.F * SEG_EDGE) / SCALE, OVERVIEW_PILL_TAILL,
                                      OVERVIEW_PILL_ENDROOML, DT);
    }
    const float FIELDF = std::clamp(M.pillW / (2.F * OVERVIEW_PILL_TAILL + OVERVIEW_PILL_ENDROOML), 0.F, 1.F);
    height += FIELDH * FIELDF + NOMATCHH * NOMATCHF;
    if (FILTER.active && REFTEX && REFTEX->ok())
        width = std::max(width, 2.F * MENU_PAD_X * SCALE + GLYPHCOLW + sc<float>(REFTEX->m_size.x));

    if (height < 1.F)
        return;

    // NEVER OFF THE SCREEN (user, 2026-11-03). Taller than the room above the
    // dock, the window list scrolls inside the plate, a row at a time, between
    // two chevron strips; the rows above and below it stay put.
    const double EDGEPX  = std::round(MENU_EDGE_MARGIN * SCALE);
    // Where the plate's bottom edge sits: MENU_GAP over the pill, or -- a
    // preview's menu -- over the pane it came from, following the pane while
    // it reflows (a window of it closing). The ghost keeps where it was.
    if (M.windowScope && LIVE && panelOn(monitor) && !g_hover.panel->out && g_hover.drawn.height >= 1)
        M.bottom = sc<double>(g_hover.drawn.y) - MENU_GAP * SCALE;
    if (M.windowScope && M.bottom < 0.0)
        M.bottom = sc<double>(M.anchor.y) - MENU_GAP * SCALE;
    const float  BOTTOM  = M.windowScope ? sc<float>(M.bottom) : sc<float>(layout.pill.y) - MENU_GAP * SCALE;
    const float  ROOM    = BOTTOM - sc<float>(EDGEPX);
    const float  CHEV    = std::round(MENU_SEP_H * SCALE * 1.6F);
    int          segFirst = -1, segLast = -1;
    for (size_t i = 0; i < M.rows.size(); ++i) {
        if (M.rows[i].kind == ERow::Window && textures[i].label) {
            if (segFirst < 0)
                segFirst = sc<int>(i);
            segLast = sc<int>(i);
        }
    }
    // The window rows the query keeps, ranked: the scrolled list is made of
    // those alone (a filtered-out row is simply not in it).
    std::vector<int> winRank(M.rows.size(), -1);
    int              NSHOWN = 0;
    float            WINSUM = 0.F;
    if (segFirst >= 0)
        for (int i = segFirst; i <= segLast; ++i) {
            if (M.rows[i].kind != ERow::Window || !textures[i].label)
                continue;
            WINSUM += fullH[i] * foldAt[i];
            if (FILTER.show[i])
                winRank[i] = NSHOWN++;
        }
    int  visibleRows = 0;
    bool scrolling   = false;
    if (height > ROOM && segFirst >= 0 && NSHOWN > 0) {
        const float WINH  = sc<float>(textures[segFirst].label->m_size.y) + 2.F * MENU_ROW_PAD_Y * SCALE;
        const int   N     = NSHOWN;
        const float OTHER = height - WINSUM;
        visibleRows       = std::clamp(sc<int>(std::floor((ROOM - OTHER - 2.F * CHEV) / WINH)), 1, N);
        if (visibleRows < N) {
            scrolling           = true;
            M.scrollTop   = std::clamp(M.scrollTop, 0, N - visibleRows);
            height              = OTHER + 2.F * CHEV + WINH * sc<float>(visibleRows);
        }
    }
    if (!scrolling)
        M.scrollTop = 0;
    if (LIVE)
        M.scrollRows = scrolling ? visibleRows : 0;

    // Centred on what it hangs off: the dock menu's icon, an overlay menu's
    // anchor (the strip's cell, a result's row) -- one rule for both.
    const float CX = sc<float>(M.anchor.x) + sc<float>(M.anchor.width) / 2.F;
    CBox        plate{std::round(CX - width / 2.F), std::round(BOTTOM - height), std::round(width), std::round(height)};
    // Wholly on screen, border and all, with room to breathe: clamped flush to
    // 0 the plate's left border sat ON the screen edge and half of it was cut
    // away (user, 2026-09-29, an app far left on the dock).
    const double EDGE = std::round(MENU_EDGE_MARGIN * SCALE);
    // AN OVERLAY MENU HANGS OFF ITS ANCHOR AS THE DOCK MENU HANGS OFF ITS ICON
    // (owner, 2026-11-26: "make desktop strip context menu animate the same
    // way"): centred on it, MENU_GAP off its edge -- below it, the strip being
    // at the top of the screen, or above it when the monitor has no room below
    // (a result row near the bottom) -- and grown out of that edge's middle.
    // (It used to hang its top-left corner off the pointer and grow out of
    // that corner, down and to the right: a different motion from the dock's.)
    bool above = false;
    if (M.overlay) {
        const double MONH   = monitor->m_size.y * SCALE;
        const double GAP    = std::round(MENU_GAP * SCALE);
        const double BELOWY = M.anchor.y + M.anchor.height + GAP;
        const double ABOVEY = M.anchor.y - GAP - plate.height;
        above               = BELOWY + plate.height + EDGE > MONH && ABOVEY >= EDGE;
        plate.y             = above ? std::round(ABOVEY) : std::round(BELOWY);
        plate.y             = std::clamp(plate.y, EDGE, std::max(EDGE, MONH - plate.height - EDGE));
    }
    plate.x           = std::clamp(plate.x, EDGE, std::max(EDGE, monitor->m_size.x * SCALE - plate.width - EDGE));
    plate.y           = std::max(EDGE, plate.y);

    M.box = plate;

    // THE MENU GROWS AS ONE PIECE (user, 2026-11-17: "the entire button list
    // and everything inside the context menu to expand along with it"). OPENP
    // 0..1 is one scale, MENU_OPEN_FROM -> 1, about the point of the plate's
    // bottom edge over the icon: the plate, its rows, their text, highlights
    // and buttons are all laid out at full size and drawn through that one
    // transform, so the whole menu zooms out of the icon and back into it.
    // The plate fades in over the first stretch so it does not pop in at its
    // start size; the rows fade in a little behind it.
    constexpr float MENU_OPEN_FROM = 0.30F; // the scale it starts from
    constexpr float MENU_PLATE_IN  = 0.30F; // the plate is opaque by this much of OPENP
    constexpr float MENU_ROWS_IN   = 0.55F; // the rows by this much
    const float  OP   = std::clamp(OPENP, 0.F, 1.F);
    const double S    = MENU_OPEN_FROM + (1.0 - MENU_OPEN_FROM) * OP;
    const double OX   = std::clamp(sc<double>(CX), plate.x, plate.x + plate.width);
    // The dock's menus grow up out of their icon; an overlay menu out of its
    // anchor the same way -- down from it, or up when it hangs above.
    const double OY   = M.overlay && !above ? plate.y : plate.y + plate.height;
    const auto   XF   = [&](CBox b) { return b.empty() ? b : CBox{OX + (b.x - OX) * S, OY + (b.y - OY) * S, b.width * S, b.height * S}; };
    // The frame on whole pixels, edge by edge (user, 2026-11-17: its right
    // border missing while it grew). Hyprland clips a border to the damage
    // intersected with its box, and that region takes x and width as integers
    // separately -- both truncated -- so a fractional box ended up to a pixel
    // short of its own right edge, and the 1 px right border went with it.
    const CBox   XP   = XF(plate);
    const double VX0 = std::round(XP.x), VY0 = std::round(XP.y);
    const CBox   VIS  = CBox{VX0, VY0, std::round(XP.x + XP.width) - VX0, std::round(XP.y + XP.height) - VY0};
    const double VISH = std::max(1.0, VIS.height);
    const float  PLATEA = Hyprdrive::Motion::smoothstep(std::clamp(OP / MENU_PLATE_IN, 0.F, 1.F));
    const float  ROWA = Hyprdrive::Motion::smoothstep(std::clamp(OP / MENU_ROWS_IN, 0.F, 1.F));
    const auto   clipTo  = [&](CBox c) { return c.empty() ? VIS : c.intersection(VIS); };
    // A folding row (the filter): everything it draws is clipped to what is
    // left of it and faded with it. Empty: no fold, exactly as before.
    CBox  rowClip;
    float rowA = 1.F;
    // The clip `c` within the fold; false when nothing of it is left to draw
    // (an empty intersection must never read as "no clip").
    const auto foldClip = [&](CBox& c) {
        if (rowClip.empty())
            return true;
        if (c.empty()) {
            c = rowClip;
            return true;
        }
        c = c.intersection(rowClip);
        return !c.empty();
    };
    const auto   ADDTEX  = [&](CTexPassElement::SRenderData d) {
        if (!foldClip(d.clipBox))
            return;
        d.box     = XF(d.box);
        d.clipBox = clipTo(XF(d.clipBox));
        d.a *= ROWA * rowA;
        if (!d.clipBox.empty() && d.a > 0.001F)
            g_pHyprRenderer->context().m_pass.add(makeUnique<CTexPassElement>(d));
    };
    const auto ADDRECT = [&](CRectPassElement::SRectData d) {
        if (!foldClip(d.clipBox))
            return;
        d.box     = XF(d.box);
        d.clipBox = clipTo(XF(d.clipBox));
        d.round   = sc<int>(std::round(d.round * S));
        d.color   = d.color.modifyA(d.color.a * ROWA * rowA);
        if (!d.clipBox.empty() && d.color.a > 0.001F)
            g_pHyprRenderer->context().m_pass.add(makeUnique<CRectPassElement>(d));
    };

    {
        STraceFrame F{.overlay = M.overlay, .window = M.windowScope, .closing = !LIVE, .at = Time::steadyNow(), .since = LIVE ? M.openedAt : M.closedAt};
        F.animMs = elapsedMs(F.since);
        F.p      = OP;
        F.plateA = PLATEA;
        F.rowA   = ROWA;
        F.vis    = VIS;
        F.plate  = plate;
        F.anchor = M.overlay ? M.anchor : CBox{M.anchor.x, plate.y + plate.height, M.anchor.width, 0}; // the dock's: the icon's column, at the plate's foot
        F.monPos = monitor->m_position;
        F.scale  = SCALE;
        g_menuTrace.push_back(F);
        while (g_menuTrace.size() > 1200)
            g_menuTrace.pop_front();
    }

    // X13/X29/X86: menu frost -- shared chrome sample in overview, live on desktop.
    frostedPlate(monitor, VIS, sc<int>(std::round(std::min<double>(MENU_RADIUS * SCALE * S, VISH / 2.0))), PLATEA);

    const auto MOUSE = (g_pInputManager->getMouseCoordsInternal() - monitor->m_position) * monitor->m_scale;

    // What the pointer is on, by last frame's boxes (the ones it was drawn at).
    // Just after a row's close, no button is: the one that slid under the
    // resting pointer must not look armed (menuButtonsArmed).
    const bool ARMED = menuButtonsArmed(M, MOUSE, SCALE);
    {
        int hr = -1, hi = -1;
        for (size_t i = 0; i < M.rows.size(); ++i) {
            const auto& R = M.rows[i];
            if (R.kind == ERow::Separator || R.disabled || R.inert || R.box.empty() || !R.box.containsPoint(MOUSE))
                continue;
            hr = sc<int>(i);
            for (size_t b = 0; b < R.inlines.size(); ++b)
                if (ARMED && R.inlines[b].kind != ERow::Separator && !R.inlines[b].disabled && !R.inlines[b].box.empty() && R.inlines[b].box.containsPoint(MOUSE))
                    hi = sc<int>(b);
            break;
        }
        // An overlay menu walked by the keyboard lights the key's row (and
        // segment) for as long as the pointer stays where it was; the first
        // move hands the hover back to it.
        if (M.overlay && M.keyNav) {
            if (std::abs(MOUSE.x - M.keyMouse.x) < 1.0 && std::abs(MOUSE.y - M.keyMouse.y) < 1.0) {
                hr = M.key.row;
                hi = M.key.seg;
            } else
                M.keyNav = false;
        }
        // THE KEYS' SELECTION (the dock menu's filter) lights as the hover
        // does, until the pointer moves (3 px) off where it rested when a key
        // was pressed.
        else if (M.keyNav && LIVE) {
            if (std::hypot(MOUSE.x - M.keyNavAt.x, MOUSE.y - M.keyNavAt.y) > 3.0 * SCALE)
                M.keyNav = false;
            else if (M.sel.row >= 0 && M.sel.row < sc<int>(M.rows.size())) {
                hr = M.sel.row;
                hi = M.sel.inl >= 0 && M.sel.inl < sc<int>(M.rows[M.sel.row].inlines.size()) ? M.sel.inl : -1;
            } else
                hr = hi = -1;
        }
        if (hr != M.hoverRow || hi != M.hoverInl) {
            M.hoverRow     = hr;
            M.hoverInl     = hi;
            const auto NOW = Time::steadyNow();
            M.lit.moveTo(SMenu::litKey(hr, hi), NOW, menuHoverEased);
            M.lift.moveTo(SMenu::litKey(hr, -1), NOW, menuHoverEased);
        }
    }
    // THE ROW'S PREVIEW: the window of the row the pointer is on -- its
    // buttons count as the row -- and nothing for any other row, a scoped
    // (preview's own) menu, the closing ghost or a menu still unfolding.
    {
        PHLWINDOW want;
        if (LIVE && !M.windowScope && !menuOpening(M) && M.hoverRow >= 0 && M.hoverRow < sc<int>(M.rows.size())) {
            const auto& R = M.rows[M.hoverRow];
            if (const auto W = R.kind == ERow::Window ? R.window.lock() : PHLWINDOW{}; W && W->mapped())
                want = W;
        }
        M.peekWant = want;
    }

    // The row's highlight (the row itself hovered, not one of its buttons).
    const auto rowLit = [&](int i) {
        return M.lit.level(SMenu::litKey(i, -1), menuHoverEased);
    };
    // The row's lift: it stays lifted while the pointer is on its buttons.
    const auto rowLift = [&](int i) {
        return M.lift.level(SMenu::litKey(i, -1), menuHoverEased);
    };
    const auto buttonLit = [&](int i, int b) {
        return M.lit.level(SMenu::litKey(i, b), menuHoverEased);
    };

    // Text that may run past `right` fades out over its last few px there
    // instead of being cut: drawn whole up to the fade, then in thin slices
    // that thin out, each clipped to its own strip.
    const auto fadedText = [&](CTexPassElement::SRenderData d, float right) {
        if (!d.tex || !Stacks::drawableBox(d.box))
            return;
        if (d.box.x + d.box.width <= right + 0.5) {
            ADDTEX(d);
            return;
        }
        const float FADE   = std::round(12.F * SCALE);
        const float SOLIDR = right - FADE;
        if (SOLIDR > d.box.x) {
            auto solid    = d;
            solid.clipBox = CBox{d.box.x, d.box.y - 2, SOLIDR - d.box.x, d.box.height + 4};
            ADDTEX(solid);
        }
        constexpr int STEPS = 6;
        for (int k = 0; k < STEPS; ++k) {
            const float X0 = SOLIDR + FADE * sc<float>(k) / STEPS, X1 = SOLIDR + FADE * sc<float>(k + 1) / STEPS;
            if (X1 <= d.box.x)
                continue;
            auto slice    = d;
            slice.clipBox = CBox{std::max<double>(X0, d.box.x), d.box.y - 2, X1 - std::max<double>(X0, d.box.x), d.box.height + 4};
            slice.a       = d.a * (1.F - (sc<float>(k) + 0.5F) / STEPS);
            if (slice.clipBox.width > 0)
                ADDTEX(slice);
        }
    };

    const auto chevron = [&](float atY, bool up, bool more) {
        if (!more)
            return;
        const auto T = OverviewRender::text(up ? MenuGlyph::UP : MenuGlyph::DOWN, DIM_COLOR, std::max(1, sc<int>(std::round(FONTPX * 0.8F))), false, "JetBrainsMono Nerd Font", 0, 400);
        if (!T || !T->ok())
            return;
        CTexPassElement::SRenderData c;
        c.tex = T;
        c.box = CBox{std::round(plate.x + (plate.width - sc<float>(T->m_size.x)) / 2.F), std::round(atY + (CHEV - sc<float>(T->m_size.y)) / 2.F), sc<float>(T->m_size.x),
                     sc<float>(T->m_size.y)};
        c.a   = 1.F;
        ADDTEX(c);
    };

    // THE FILTER'S PILL (owner, 2026-11-26: "the overview's type-to-filter /
    // search pill look ... sized to the menu"): the overview pill's plate (the
    // dock tint and the accent ring at Hyprland's border weight), its
    // magnifier and its letters, popped in and flung out per glyph by the
    // same SearchLetters, in the urgent colour when nothing matches (as the
    // stack pane's field). A row high, its corners the plate's less SEG_EDGE.
    // A long query scrolls, its start fading out at the left as the
    // overview's does.
    // WHERE (owner, 2026-11-26: "make it come out of the bottom instead of the
    // top, centered, for the dock context menu"): at the plate's edge nearest
    // what the menu hangs off -- the bottom for every dock menu, which hangs
    // above its icon (the dock is always at the bottom of the screen); the top
    // for a menu hanging below its anchor -- SEG_EDGE in from that edge, and
    // centred, so its width springs out of the middle both ways at once. Up to
    // the cap, SEG_EDGE in from each side, as before.
    const bool FIELD_AT_BOTTOM = !(M.overlay && !above);
    if (LIVE)
        M.fieldBox = {};
    const auto renderFilterField = [&](float& y) {
        const float WPX = std::round(std::min(M.pillW * SCALE, sc<float>(plate.width) - 2.F * SEG_EDGE));
        if (FIELDF <= 0.001F || WPX < 2.F) {
            // Nothing typed yet: the input method's caret where the pill will grow.
            if (LIVE && !M.editing && !M.overlay)
                Hyprdrive::Ime::noteCaret(Hyprdrive::Ime::EField::DockFilter, monitor,
                                          CBox{plate.x + MENU_PAD_X * SCALE - SEG_EDGE + COLW, std::round(y), 1.0, std::round(PILLH)});
            return;
        }
        const float TOP = y;
        const CBox  PILL{plate.x + std::round((sc<float>(plate.width) - WPX) / 2.F), std::round(FIELD_AT_BOTTOM ? TOP : TOP + SEG_EDGE * FIELDF), WPX,
                        std::round(PILLH * FIELDF)};
        y = TOP + FIELDH * FIELDF;
        if (!Stacks::drawableBox(PILL))
            return;
        if (LIVE)
            M.fieldBox = PILL;
        // Faded in by its width over its own height, as the fan's pill is.
        const float FA  = std::clamp(WPX / std::max(1.F, PILLH), 0.F, 1.F);
        rowA            = FA;
        const int   RND = std::min(SEG_RADIUS, sc<int>(PILL.height / 2.0));
        {
            const auto                  TINT = Hyprdrive::Config::dockBackgroundColor();
            CRectPassElement::SRectData bg;
            bg.box           = PILL;
            bg.color         = CHyprColor{TINT.r, TINT.g, TINT.b, TINT.a};
            bg.round         = RND;
            bg.roundingPower = 2.F;
            ADDRECT(bg);
            CBorderPassElement::SBorderData ring;
            ring.box = XF(PILL);
            ring.grad1.reset(Hyprdrive::Config::highlightColor().modifyA(1.F));
            ring.a             = PLATEA * ROWA * FA;
            ring.borderSize    = std::max(1, Hyprdrive::Config::getValue<int>("general:border_size"));
            ring.round         = sc<int>(std::round(RND * S));
            ring.roundingPower = 2.F;
            if (Stacks::drawableBox(ring.box) && ring.a > 0.001F)
                g_pHyprRenderer->context().m_pass.add(makeUnique<CBorderPassElement>(ring));
        }
        // The magnifier and the text keep their places inside the pill (the
        // rows' glyph and label columns when the pill is at its cap).
        const float GLYPHX = std::round(sc<float>(PILL.x) + MENU_PAD_X * SCALE - SEG_EDGE);
        if (const auto G = OverviewRender::text(MenuGlyph::SEARCH, DIM_COLOR.modifyA(0.8F), FONTPX, false, "JetBrainsMono Nerd Font", 0, 400); G && G->ok()) {
            CTexPassElement::SRenderData g;
            g.tex     = G;
            const float GW = sc<float>(G->m_size.x), GH = sc<float>(G->m_size.y);
            g.box     = CBox{std::round(GLYPHX + (COLW - GW) / 2.F - COLW * 0.15F), std::round(PILL.y + (PILL.height - GH) / 2.0), GW, GH};
            g.clipBox = PILL;
            g.a       = 1.F;
            ADDTEX(g);
        }
        // The letters, popped in and flung out per glyph (SearchLetters), the
        // text past the cap slid left by the pill's slide spring.
        const float FIELDX   = GLYPHX + COLW;
        const float FIELDR   = sc<float>(PILL.x + PILL.width) - SEG_PAD;
        const float SCROLLPX = std::round(M.pillScroll * SCALE);
        const float FADEPX   = std::max(1.F, 24.F * SCALE);
        const float FADEON   = std::clamp(SCROLLPX / FADEPX, 0.F, 1.F);
        for (const auto& PL : M.letters.place(qWidths, QSPACING, SCALE, NOWTP, sc<int>(monitor->m_id))) {
            const auto T = OverviewRender::text(PL.glyph, QFG, FONTPX, false, "", 0, 500);
            if (!T || !T->ok() || PL.opacity <= 0.F)
                continue;
            const float GW = sc<float>(T->m_size.x), GH = sc<float>(T->m_size.y);
            const float CX = FIELDX - SCROLLPX + PL.x + GW * 0.5F;
            const float CY = sc<float>(PILL.y) + std::round((sc<float>(PILL.height) - GH) / 2.F) + GH * 0.5F + PL.y;
            float       ea = 1.F;
            if (FADEON > 0.F) {
                const float T01 = std::clamp((CX - FIELDX) / FADEPX, 0.F, 1.F);
                ea              = 1.F - FADEON * (1.F - T01 * T01 * (3.F - 2.F * T01));
            }
            CTexPassElement::SRenderData d;
            d.tex     = T;
            d.box     = CBox{CX - GW * PL.scale * 0.5F, CY - GH * PL.scale * 0.5F, GW * PL.scale, GH * PL.scale};
            d.a       = PL.opacity * ea;
            d.clipBox = CBox{FIELDX - 1.0, PILL.y, std::max(1.0, sc<double>(FIELDR - FIELDX) + 1.0), PILL.height};
            if (Stacks::drawableBox(d.box))
                ADDTEX(d);
        }
        // The input method's caret where the query ends; its composition, the
        // letters after that, underlined (Ime.hpp).
        if (LIVE && !M.editing) {
            const size_t COMMITTED = std::min(qWidths.size(), Hyprdrive::TextInput::codepointCount(M.query));
            const float  PREX      = M.letters.liveEndX(std::vector<float>(qWidths.begin(), qWidths.begin() + COMMITTED), QSPACING);
            Hyprdrive::Ime::noteCaret(Hyprdrive::Ime::EField::DockFilter, monitor, CBox{FIELDX - SCROLLPX + PREX, PILL.y, 1.0, PILL.height});
            if (!FILTERPRE.empty()) {
                const float GH = std::round(sc<float>(FONTPX) * 1.25F);
                Hyprdrive::Ime::drawUnderline(CBox{FIELDX - 1.0, PILL.y, std::max(1.0, sc<double>(FIELDR - FIELDX) + 1.0), PILL.height},
                                              FIELDX - SCROLLPX + PREX + (COMMITTED > 0 ? QSPACING : 0.F), FIELDX - SCROLLPX + M.letters.liveEndX(qWidths, QSPACING),
                                              sc<float>(PILL.y) + std::round((sc<float>(PILL.height) + GH) / 2.F) - std::round(2.F * SCALE), SCALE, QFG, FA);
            }
        }
        rowA = 1.F;
    };

    // A row done: the fold's clip off, and its hit boxes cut to what is left
    // of it -- none at all for a row the query no longer keeps, so a row on
    // its way out is never clicked or stopped on.
    const auto endFold = [&](SRow& row, size_t i, float top, float h, float f) {
        rowClip = {};
        rowA    = 1.F;
        const bool KEPT = i < FILTER.show.size() && FILTER.show[i];
        const CBox LEFT{plate.x, std::round(top), plate.width, std::round(h * f)};
        const auto CUT = [&](CBox& b) {
            if (!KEPT || b.empty())
                b = {};
            else if (f < 0.999F)
                b = b.intersection(LEFT);
        };
        CUT(row.box);
        for (auto& B : row.inlines)
            CUT(B.box);
    };
    // The rows at the plate's top and bottom edge, for the rounded highlight.
    int firstDrawn = -1, lastDrawn = -1;
    for (size_t i = 0; i < M.rows.size(); ++i)
        if (foldAt[i] > 0.001F) {
            if (firstDrawn < 0)
                firstDrawn = sc<int>(i);
            lastDrawn = sc<int>(i);
        }

    float y = sc<float>(plate.y);
    if (!FIELD_AT_BOTTOM)
        renderFilterField(y);
    for (size_t i = 0; i < M.rows.size(); ++i) {
        auto&       row = M.rows[i];
        const auto& TEX = textures[i];

        if (scrolling && sc<int>(i) == segFirst) {
            chevron(y, true, M.scrollTop > 0);
            y += CHEV;
        }
        if (scrolling && sc<int>(i) >= segFirst && sc<int>(i) <= segLast) {
            const int K = winRank[i];
            if (K < 0 || K < M.scrollTop || K >= M.scrollTop + visibleRows) {
                row.box = {};
                for (auto& B : row.inlines)
                    B.box = {};
                if (sc<int>(i) == segLast) {
                    chevron(y, false, M.scrollTop + visibleRows < NSHOWN);
                    y += CHEV;
                }
                continue;
            }
        }

        // THE ROW'S FOLD: gone, it takes no room and no hit box; folding, its
        // content stays laid out at full size, centred on what is left of it,
        // clipped to that and faded with it, so it leaves (and comes back)
        // as one eased collapse.
        const float FOLD = i < foldAt.size() ? foldAt[i] : 1.F;
        if (FOLD <= 0.001F) {
            row.box = {};
            for (auto& B : row.inlines)
                B.box = {};
            continue;
        }
        const float FOLDTOP = y;
        {
            const float H = i < fullH.size() ? fullH[i] : 0.F;
            if (FOLD < 0.999F) {
                rowClip = CBox{plate.x, std::round(FOLDTOP), plate.width, std::max(1.0, sc<double>(std::round(H * FOLD)))};
                rowA    = FOLD;
            }
            y = FOLDTOP - (1.F - FOLD) * H / 2.F;
        }

        if (row.segmented && TEX.lineH > 0.F) {
            const float ROWH = TEX.lineH + 2.F * MENU_ROW_PAD_Y * SCALE;
            row.box          = CBox{plate.x, std::round(y), plate.width, std::round(ROWH)};
            const size_t NS  = row.inlines.size();
            const bool   CHIPS = TEX.label && TEX.label->ok();

            // Where each segment goes, guarded (MenuModel: finite, >= 2 px).
            std::vector<MenuModel::SSpan> spans;
            if (CHIPS) {
                std::vector<double> widths;
                for (size_t b = 0; b < NS; ++b)
                    widths.push_back(segContentW(TEX, b) + 2.F * SEG_PAD);
                spans = MenuModel::chipsEndingAt(plate.x + plate.width - SEG_EDGE, widths, SEG_GAP);
            } else
                spans = MenuModel::splitSpan(plate.x + SEG_EDGE, plate.width - 2.F * SEG_EDGE, sc<int>(NS), SEG_GAP);

            // The chips' caption, where every other row's label starts.
            float captionRight = sc<float>(plate.x + plate.width);
            if (CHIPS) {
                const float TEXTX = std::round(plate.x + MENU_PAD_X * SCALE + GLYPHCOLW);
                const float LH    = sc<float>(TEX.label->m_size.y);
                captionRight      = !spans.empty() && spans.front().w > 0 ? sc<float>(spans.front().x) - SEG_GAP : captionRight;
                CTexPassElement::SRenderData cap;
                cap.tex     = TEX.label;
                cap.box     = CBox{TEXTX, std::round(y + (ROWH - LH) / 2.F), sc<float>(TEX.label->m_size.x), LH};
                cap.a       = 1.F;
                fadedText(cap, captionRight);
            }

            for (size_t b = 0; b < NS; ++b) {
                auto&      B    = row.inlines[b];
                const auto SPAN = b < spans.size() ? spans[b] : MenuModel::SSpan{};
                const auto HALF = CBox{SPAN.x, std::round(y), SPAN.w, std::round(ROWH)};
                if (SPAN.w <= 0 || !Stacks::drawableBox(HALF)) {
                    B.box = {};
                    continue;
                }
                B.box = HALF; // the whole row's height is the hit area

                // Its plate: always there, faint, so the halves read as
                // buttons; lit in the accent while ON, and the hover's chip
                // eases in over it from a little smaller, as a row's buttons do.
                const float BL    = buttonLit(sc<int>(i), sc<int>(b));
                const CBox  PLATE = CBox{HALF.x, HALF.y + SEG_INSETY, HALF.width, HALF.height - 2.0 * SEG_INSETY};
                if (Stacks::drawableBox(PLATE)) {
                    const int R = std::min(SEG_RADIUS, sc<int>(PLATE.height / 2.0));
                    CRectPassElement::SRectData rest;
                    rest.box           = PLATE;
                    rest.color         = B.on ? Hyprdrive::Config::highlightColor().modifyA(0.48F) : CHyprColor{INK.r, INK.g, INK.b, LIGHT ? 0.08F : 0.07F};
                    rest.round         = R;
                    rest.roundingPower = 2.F;
                    ADDRECT(rest);
                    if (BL > 0.01F) {
                        const double INSET = (1.F - BL) * 3.F * SCALE;
                        CRectPassElement::SRectData hov;
                        hov.box           = CBox{PLATE.x + INSET, PLATE.y + INSET, PLATE.width - 2 * INSET, PLATE.height - 2 * INSET};
                        hov.color         = Hyprdrive::Config::highlightColor().modifyA((B.on ? 0.12F : 0.26F) * BL);
                        hov.round         = std::max(0, R - sc<int>(std::round(INSET)));
                        hov.roundingPower = 2.F;
                        if (Stacks::drawableBox(hov.box))
                            ADDRECT(hov);
                    }
                }

                // Glyph and label, centred together; the hover grows them a
                // touch, as it lifts a row's. A label too long for its half
                // fades out at the half's inner edge rather than being cut.
                const float GROW = 1.F + 0.035F * BL;
                const auto  G    = b < TEX.segGlyphs.size() ? TEX.segGlyphs[b] : SP<Render::ITexture>{};
                const auto  L    = b < TEX.segLabels.size() ? TEX.segLabels[b] : SP<Render::ITexture>{};
                const float GW   = G && G->ok() ? sc<float>(G->m_size.x) * GROW : 0.F;
                const float LW   = L && L->ok() ? sc<float>(L->m_size.x) * GROW : 0.F;
                const float CW   = GW + (GW > 0.F && LW > 0.F ? SEG_GLYPHG : 0.F) + LW;
                // Centred on the segment, so the hover's growth spends a px
                // of padding each side; the fade starts only past the padding
                // less a hair -- i.e. only for a label that does not fit.
                const float INL  = sc<float>(HALF.x) + SEG_INSETY, INR = sc<float>(HALF.x + HALF.width) - SEG_INSETY;
                float       cx   = std::max(INL, std::round(sc<float>(HALF.x) + (sc<float>(HALF.width) - CW) / 2.F));
                if (GW > 0.F) {
                    CTexPassElement::SRenderData g;
                    g.tex = G;
                    const float GH = sc<float>(G->m_size.y) * GROW;
                    g.box          = CBox{cx, std::round(y + (ROWH - GH) / 2.F), GW, GH};
                    g.a            = 1.F;
                    fadedText(g, INR);
                    cx += GW + SEG_GLYPHG;
                }
                if (LW > 0.F) {
                    CTexPassElement::SRenderData t;
                    t.tex          = L;
                    const float LH = sc<float>(L->m_size.y) * GROW;
                    t.box          = CBox{cx, y + (ROWH - LH) / 2.F, LW, LH};
                    t.a            = 1.F;
                    fadedText(t, INR);
                }
            }
            endFold(row, i, FOLDTOP, ROWH, FOLD);
            y = FOLDTOP + ROWH * FOLD;
            continue;
        }

        if (!TEX.label) {
            row.box = CBox{plate.x, std::round(y), plate.width, std::round(MENU_SEP_H * SCALE)};

            CRectPassElement::SRectData sep;
            sep.box   = CBox{std::round(plate.x + MENU_PAD_X * SCALE), std::round(y + MENU_SEP_H * SCALE / 2.F),
                             std::round(plate.width - 2.F * MENU_PAD_X * SCALE), sc<double>(std::max(1.F, std::round(SCALE)))};
            sep.color = CHyprColor{INK.r, INK.g, INK.b, 0.15F};
            ADDRECT(sep);

            endFold(row, i, FOLDTOP, MENU_SEP_H * SCALE, FOLD);
            y = FOLDTOP + MENU_SEP_H * SCALE * FOLD;
            continue;
        }

        const float ROWH = sc<float>(TEX.label->m_size.y) + 2.F * MENU_ROW_PAD_Y * SCALE;
        row.box          = CBox{plate.x, std::round(y), plate.width, std::round(ROWH)};

        // The row's buttons, right to left from the plate's inner edge.
        const SRow::SInline* hoveredInline = nullptr;
        const float          BTN           = std::round(ROWH);
        const auto           SPANS = MenuModel::rowButtonsGrouped(plate.x + plate.width - MENU_PAD_X * SCALE * 0.5F, BTN, row.inlines.size(),
                                                                   row.groupAt > 0 ? row.groupAt : row.inlines.size(), BTNGROUPGAP);
        for (size_t b = 0; b < row.inlines.size(); ++b) {
            auto& B = row.inlines[b];
            B.box   = b < SPANS.size() && SPANS[b].w > 0 ? CBox{SPANS[b].x, std::round(y), SPANS[b].w, std::round(ROWH)} : CBox{};
            if (B.kind == ERow::Separator || B.box.empty())
                continue;
            if (ARMED && (M.overlay || !M.keyNav) && B.box.containsPoint(MOUSE))
                hoveredInline = &B;
        }
        // A button the keys are on names itself as a hovered one does (the
        // dock menu's keys; an overlay menu's keys light through `key`).
        if (!M.overlay && M.keyNav && LIVE && M.sel.row == sc<int>(i) && M.sel.inl >= 0 && M.sel.inl < sc<int>(row.inlines.size()) &&
            row.inlines[M.sel.inl].kind != ERow::Separator)
            hoveredInline = &row.inlines[M.sel.inl];

        if (const float LIT = row.disabled ? 0.F : rowLit(sc<int>(i)); LIT > 0.01F) {
            // X56: the context menu's row highlight follows the theme too --
            // except on the destructive row, which lights in its own colour so
            // the pointer landing on it is noticed.
            const auto ROWACCENT = row.danger ? DANGER_COLOR : Hyprdrive::Config::highlightColor();

            // The first and last rows sit in the plate's rounded corners, and a
            // square highlight poked out of them (user, 2026-09-29, Force Quit).
            // A rect rounds all four corners or none, so the fill is drawn
            // rounded, stretched past the row on its INNER side and clipped
            // back to it: rounded where it meets the plate's edge, square
            // where it meets the next row.
            const int  RADIUS = sc<int>(std::round(MENU_RADIUS * SCALE));
            const bool FIRST  = sc<int>(i) == firstDrawn && (FIELD_AT_BOTTOM || FIELDF <= 0.001F);
            const bool LAST   = sc<int>(i) == lastDrawn && NOMATCHF <= 0.001F && (!FIELD_AT_BOTTOM || FIELDF <= 0.001F);
            CBox       shape  = row.box;
            if (FIRST && !LAST)
                shape.height += RADIUS; // stretch down: only the top is rounded
            else if (LAST && !FIRST) {
                shape.y -= RADIUS; // stretch up: only the bottom is rounded
                shape.height += RADIUS;
            }

            CRectPassElement::SRectData fill;
            fill.box           = shape;
            fill.clipBox       = row.box;
            fill.color         = ROWACCENT.modifyA((row.danger ? 0.18F : 0.26F) * LIT);
            fill.round         = FIRST || LAST ? RADIUS : 0;
            fill.roundingPower = 2.F;
            ADDRECT(fill);
        }

        // A sub-row starts where its parent's label does. A hovered row's glyph
        // and label lift: a few px to the right, and a touch larger.
        const float LIFT  = rowLift(sc<int>(i));
        const float GROW  = 1.F + MENU_LIFT_GROW * LIFT;
        const float TEXTX = std::round(plate.x + MENU_PAD_X * SCALE + (row.sub ? GLYPHCOLW : 0.F) + MENU_LIFT_X * SCALE * LIFT);
        const float TEXTY = std::round(y + MENU_ROW_PAD_Y * SCALE);
        const float LH    = sc<float>(TEX.label->m_size.y);

        if (TEX.glyph && TEX.glyph->ok()) {
            CTexPassElement::SRenderData g;
            g.tex = TEX.glyph;
            // Centred in the column and on the label's line.
            const float GW = sc<float>(TEX.glyph->m_size.x) * GROW, GH = sc<float>(TEX.glyph->m_size.y) * GROW;
            g.box = CBox{std::round(TEXTX + (GLYPHCOLW - GW) / 2.F - GLYPHCOLW * 0.15F), std::round(TEXTY + (LH - GH) / 2.F), GW, GH};
            g.a   = 1.F;
            ADDTEX(g);
        }

        CTexPassElement::SRenderData text;
        text.tex = TEX.label;
        text.box = CBox{TEXTX + GLYPHCOLW, TEXTY - (LH * GROW - LH) / 2.F, sc<float>(TEX.label->m_size.x) * GROW, LH * GROW};
        text.a   = 1.F;
        ADDTEX(text);

        // The Rename field's input-method caret, after the name; a composition
        // there is underlined (Ime.hpp).
        if (LIVE && row.kind == ERow::StackRenameField) {
            const auto  measure = [&](const std::string& str) {
                const auto T = str.empty() ? SP<Render::ITexture>{} : OverviewRender::text(str, LABEL_COLOR, FONTPX, false, "", 0, 500);
                return T && T->ok() ? sc<float>(T->m_size.x) * GROW : 0.F;
            };
            const float X0 = TEXTX + GLYPHCOLW + measure(M.editText);
            Hyprdrive::Ime::noteCaret(Hyprdrive::Ime::EField::DockRename, monitor, CBox{X0, TEXTY, 1.0, LH});
            if (!RENAMEPRE.empty())
                Hyprdrive::Ime::drawUnderline({}, X0, TEXTX + GLYPHCOLW + measure(M.editText + RENAMEPRE), TEXTY + LH * GROW - std::round(2.F * SCALE), SCALE, LABEL_COLOR, 1.F);
        }

        for (size_t b = 0; b < row.inlines.size(); ++b) {
            const auto& B = row.inlines[b];
            const auto  G = b < TEX.inlineGlyphs.size() ? TEX.inlineGlyphs[b] : SP<Render::ITexture>{};
            if (B.kind == ERow::Separator || B.box.empty() || !G || !G->ok())
                continue;
            // A button that is ON (its window maximized, fullscreen) rests on
            // a faint accent chip, as a lit segment does.
            if (B.on) {
                CRectPassElement::SRectData rest;
                const double INSET = 3.F * SCALE;
                rest.box           = CBox{B.box.x + INSET, B.box.y + INSET, B.box.width - 2 * INSET, B.box.height - 2 * INSET};
                rest.color         = Hyprdrive::Config::highlightColor().modifyA(0.22F);
                rest.round         = sc<int>(std::round(6.F * SCALE));
                rest.roundingPower = 2.F;
                if (Stacks::drawableBox(rest.box))
                    ADDRECT(rest);
            }
            // A hovered button's chip pops in from smaller, and its glyph grows.
            const float BL = buttonLit(sc<int>(i), sc<int>(b));
            if (BL > 0.01F) {
                CRectPassElement::SRectData fill;
                const double INSET = 3.F * SCALE + (1.F - BL) * 5.F * SCALE;
                fill.box           = CBox{B.box.x + INSET, B.box.y + INSET, B.box.width - 2 * INSET, B.box.height - 2 * INSET};
                fill.color         = Hyprdrive::Config::highlightColor().modifyA(0.30F * BL);
                fill.round         = sc<int>(std::round(6.F * SCALE));
                fill.roundingPower = 2.F;
                ADDRECT(fill);
            }
            CTexPassElement::SRenderData g;
            g.tex = G;
            const float BG = 1.F + 0.15F * BL, GW = sc<float>(G->m_size.x) * BG, GH = sc<float>(G->m_size.y) * BG;
            g.box = CBox{std::round(B.box.x + (B.box.width - GW) / 2.F), std::round(B.box.y + (B.box.height - GH) / 2.F), GW, GH};
            g.a   = 1.F;
            ADDTEX(g);
        }
        // A hovered button names itself where the hint was.
        const auto HINTTEX = hoveredInline ? OverviewRender::text(hoveredInline->label, LABEL_COLOR, FONTPX, false, "", 0, 400) : TEX.hint;
        const float HINTRIGHT = row.inlines.empty() ? sc<float>(plate.x + plate.width - MENU_PAD_X * SCALE) :
                                                      sc<float>(row.inlines.front().box.x) - HINTGAP * 0.5F;
        if (HINTTEX && HINTTEX->ok()) {
            CTexPassElement::SRenderData h;
            h.tex = HINTTEX;
            h.box = CBox{std::round(HINTRIGHT - sc<float>(HINTTEX->m_size.x)), std::round(TEXTY + (LH - sc<float>(HINTTEX->m_size.y)) / 2.F),
                         sc<float>(HINTTEX->m_size.x), sc<float>(HINTTEX->m_size.y)};
            h.a   = 1.F;
            ADDTEX(h);
        }

        endFold(row, i, FOLDTOP, ROWH, FOLD);
        y = FOLDTOP + ROWH * FOLD;
        if (scrolling && sc<int>(i) == segLast) {
            chevron(y, false, M.scrollTop + visibleRows < NSHOWN);
            y += CHEV;
        }
    }

    // NO MATCHES: one quiet line where the rows were, folding in and out.
    if (NOMATCHF > 0.001F && REFTEX && REFTEX->ok()) {
        const float TOP = y;
        if (NOMATCHF < 0.999F) {
            rowClip = CBox{plate.x, std::round(TOP), plate.width, std::max(1.0, sc<double>(std::round(NOMATCHH * NOMATCHF)))};
            rowA    = NOMATCHF;
        }
        const float                  YC = TOP - (1.F - NOMATCHF) * NOMATCHH / 2.F;
        CTexPassElement::SRenderData t;
        t.tex = REFTEX;
        t.box = CBox{std::round(plate.x + MENU_PAD_X * SCALE + COLW), std::round(YC + (NOMATCHH - sc<float>(REFTEX->m_size.y)) / 2.F), sc<float>(REFTEX->m_size.x),
                     sc<float>(REFTEX->m_size.y)};
        t.a   = 1.F;
        ADDTEX(t);
        rowClip = {};
        rowA    = 1.F;
        y       = TOP + NOMATCHH * NOMATCHF;
    }
    // The filter's pill, below everything, at the edge over the icon.
    if (FIELD_AT_BOTTOM)
        renderFilterField(y);

    // The pill's outline on the menu too (user, 2026-09-29): theme accent at
    // Hyprland's border weight, floored at 1. Drawn after the rows so a
    // full-width highlight never paints over it.
    {
        const int                       BORDERSIZE = std::max(1, Hyprdrive::Config::getValue<int>("general:border_size"));
        CBorderPassElement::SBorderData border;
        border.box = VIS;
        border.grad1.reset(Hyprdrive::Config::highlightColor().modifyA(1.F));
        border.a             = PLATEA;
        border.borderSize    = BORDERSIZE;
        border.round         = sc<int>(std::round(std::min<double>(MENU_RADIUS * SCALE * S, VISH / 2.0)));
        border.roundingPower = 2.F;
        if (Stacks::drawableBox(border.box))
            g_pHyprRenderer->context().m_pass.add(makeUnique<CBorderPassElement>(border));
    }

    // The row preview, beside the plate as it is now: one plate travelling
    // from row to row as the hover pane does between apps (renderRowPeek).
    renderRowPeek(monitor, M, plate, LIVE, Time::steadyNow());
}

// The dock's own menus, over the dock. An overlay menu (the overview's) is
// renderOverlayMenu's, drawn after everything the overview draws.
void renderMenu(PHLMONITOR monitor, const SLayout& layout) {
    // An overlay menu's ghost left over once the overview has gone: let go.
    if (g_menuGhost && g_menuGhost->menu.overlay && menuGhostP(*g_menuGhost) <= 0.001F)
        g_menuGhost.reset();
    if (g_menuGhost && !g_menuGhost->menu.overlay) {
        const float P = menuGhostP(*g_menuGhost);
        if (P <= 0.001F)
            g_menuGhost.reset();
        else
            renderMenuOne(monitor, layout, g_menuGhost->menu, P);
    }
    if (g_menu && !g_menu->overlay)
        renderMenuOne(monitor, layout, *g_menu, menuOpenP(*g_menu));
}
}

void renderOverlayMenu(PHLMONITOR monitor) {
    if (!monitor)
        return;
    const SLayout NONE{};
    if (g_menuGhost && g_menuGhost->menu.overlay) {
        const float P = menuGhostP(*g_menuGhost);
        if (P <= 0.001F)
            g_menuGhost.reset();
        else
            renderMenuOne(monitor, NONE, g_menuGhost->menu, P);
    }
    if (g_menu && g_menu->overlay)
        renderMenuOne(monitor, NONE, *g_menu, menuOpenP(*g_menu));
}

bool overlayMenuAnimating(PHLMONITOR monitor) {
    if (!monitor)
        return false;
    if (g_menuGhost && g_menuGhost->menu.overlay && g_menuGhost->menu.monitor == monitor->m_id)
        return true;
    return g_menu && g_menu->overlay && g_menu->monitor == monitor->m_id && (menuHoverRunning(*g_menu) || menuOpening(*g_menu));
}

std::string menuTraceReport(bool clear) {
    if (clear) {
        g_menuTrace.clear();
        return "menutrace: cleared";
    }
    std::string out = std::format("menutrace: {} frames", g_menuTrace.size());
    if (g_menuTrace.empty())
        return out;
    const auto T0 = g_menuTrace.front().at;
    for (const auto& F : g_menuTrace) {
        const auto BOX = [&](const CBox& b) {
            const double S = std::max(F.scale, 0.01F);
            return std::format("{:.1f},{:.1f} {:.1f}x{:.1f}", b.x / S + F.monPos.x, b.y / S + F.monPos.y, b.width / S, b.height / S);
        };
        out += std::format("\n f {} {} real={:.1f} ms={:.1f} p={:.4f} pa={:.4f} ra={:.4f} vis={} plate={} anchor={}", F.overlay ? "overlay" : F.window ? "window" : "app",
                           F.closing ? "close" : "open", Config::realElapsedMs(T0) - Config::realElapsedMs(F.at), F.animMs, F.p, F.plateA, F.rowA, BOX(F.vis), BOX(F.plate),
                           BOX(F.anchor));
    }
    return out;
}
}
