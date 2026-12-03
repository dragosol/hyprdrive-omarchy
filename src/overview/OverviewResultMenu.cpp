// COverview: THE OVERVIEW'S MENUS, a search result's, and the keyboard's way
// to either (owner, 2026-11-26: "I also want a context menu inside overview,
// for both desktop strip and search results, with useful options"; the
// desktop strip's is OverviewStripMenu.cpp). A right-click on a desktop's
// cell in the strip, or on a search result -- or the Menu key / Shift+F10 on
// the selected one -- opens the dock's
// context menu there (Dock::openOverlayMenu: one plate, one motion, one way to
// click, Escape and click-away close it and leave the overview up). What it
// offers is OverviewMenuModel.hpp's, for the facts gathered here; what its
// rows do is carried out here, on the live desktops and the search session.
//
// The menu outlives nothing: the overview's close() closes it. Its handler
// holds no pointer to this overview -- it finds the overview of its monitor
// again when a row is picked, and does nothing if there is none.
#include "OverviewParts.hpp"
#include "Rows.hpp"
#include "Minimize.hpp"
#include "Locations.hpp"
#include "OverviewMenuModel.hpp"

#include <hyprland/src/desktop/state/WindowState.hpp>
#include <hyprutils/os/Process.hpp>

#include <filesystem>

using namespace OverviewDetail;
namespace OM = Hyprdrive::OverviewMenu;

namespace {
    COverview* overviewOn(MONITORID monitor) {
        for (const auto& OV : scrollOverviews())
            if (auto* S = dynamic_cast<COverview*>(OV.get()); S && !S->isClosing())
                if (const auto M = S->pMonitor.lock(); M && M->m_id == monitor)
                    return S;
        return nullptr;
    }

    void copyText(const std::string& text) {
        if (!text.empty())
            Hyprutils::OS::CProcess("/usr/bin/wl-copy", {text}).runAsync();
    }
}

// ------------------------------------------------------- search results

OM::SResultFacts COverview::resultFacts(const Search::SRowRef& ref, Search::SRowRef& now) const {
    OM::SResultFacts r;
    auto&            S       = m_search;
    const auto       RESULTS = overviewSearchRows(S);
    // The drawn row's result in these rows (SearchRowRefModel.hpp): gone, no menu.
    const auto& KEYS  = overviewSearchRowMemo().keys;
    const int   index = Search::resolveRowRef(ref, overviewSearchRowsGen(), KEYS.size(), [&](size_t i) -> const std::string& { return KEYS[i]; });
    if (index < 0 || index >= sc<int>(RESULTS.size()))
        return r;
    now = Search::SRowRef{.gen = overviewSearchRowsGen(), .index = index, .key = KEYS[sc<size_t>(index)]};
    const auto& ROW = RESULTS[sc<size_t>(index)];
    if (ROW.tool != 0 || ROW.toolStatus)
        return r;
    r.name  = ROW.name;
    r.id    = overviewRowPrefId(ROW);
    r.query = S.query.windowsOnly ? std::string{} : S.query.text;
    const auto GROUP = overviewRowPrefGroup(ROW);
    r.groupLabel     = overviewPrefGroupLabel(GROUP);
    r.pinned         = ROW.pinned || Hyprdrive::SearchPrefs::pinnedFor(Hyprdrive::SearchPrefs::store(), r.query, r.id);
    // Search tags: on a result its id finds again (SearchRows.hpp's
    // overviewAddTagRows) -- an app, a file or folder, a menu entry.
    r.taggable = Hyprdrive::Config::getSearchTags() && (r.id.starts_with("app:") || r.id.starts_with("file:") || r.id.starts_with("menu:"));
    if (r.taggable)
        r.tags = Hyprdrive::SearchPrefs::tagsFor(Hyprdrive::SearchPrefs::store(), r.id);
    if (ROW.app) {
        r.kind = OM::EResult::App;
        if (const auto W = overviewWindowForApp(*ROW.app)) {
            const auto MON = pMonitor.lock();
            r.running      = true;
            r.elsewhere    = MON && W->m_workspace != MON->m_activeWorkspace;
        }
        r.dockable = !ROW.app->id.empty();
        r.inDock   = r.dockable && Hyprdrive::Dock::isFavorite(ROW.app->id);
        return r;
    }
    if (!ROW.omarchy)
        return OM::SResultFacts{}; // a provider row: no menu
    const auto& O = *ROW.omarchy;
    using K       = SearchBackend::EItemKind;
    switch (O.kind) {
        case K::Menu: r.kind = OM::EResult::MenuEntry; break;
        case K::Back: return OM::SResultFacts{};
        case K::Action:
            r.kind = O.id.starts_with("tool:") ? OM::EResult::Tool : O.id.starts_with("web:") ? OM::EResult::Web : OM::EResult::Action;
            break;
        case K::Agent:
            r.kind       = OM::EResult::Agent;
            r.canDefault = SearchBackend::canBeDefaultAgent(O) && !SearchBackend::isDefaultAgent(O);
            break;
        case K::Calculator: r.kind = OM::EResult::Calculator; break;
        case K::File: {
            std::error_code ec;
            r.kind         = !O.filePath.empty() && std::filesystem::is_directory(O.filePath, ec) ? OM::EResult::Folder : OM::EResult::File;
            r.canQuickLook = O.canQuickLook;
            break;
        }
        default: return OM::SResultFacts{};
    }
    return r;
}

namespace {
    // The result a menu was opened on, where it is NOW: the rows can re-rank
    // under an open menu (a provider answering). By the result's key, never by
    // the index alone (SearchRowRefModel.hpp); -1 once it has left the rows.
    int findResult(Search::CSession& S, const Search::SRowRef& row) {
        (void)overviewSearchRows(S); // the memo as it is now
        return overviewResolveRow(row);
    }
}

Hyprdrive::OverlayMenu::SReply COverview::runResultAction(const std::string& action, const Search::SRowRef& row, const OM::SResultFacts& facts) {
    auto&      S   = m_search;
    const auto ROWS = overviewSearchRows(S);
    // The result this menu is for, where it is now (SearchRowRefModel.hpp).
    // Gone from the rows (a refresh dropped it while the menu was up): every
    // action that needs its row -- Open, Quick Look, the dock, Move Here,
    // Default -- is a no-op, as before; the ones kept by its id (tags, pin,
    // Never Show) still act on that id. Nothing acts on the row in its place.
    const int   IDX = overviewResolveRow(row);
    const auto* ROW = IDX >= 0 && IDX < sc<int>(ROWS.size()) ? &ROWS[sc<size_t>(IDX)] : nullptr;
    const auto  refresh = [&] {
        damage();
        requestInputFrame();
    };
    // Enter's way out: a window to switch to goes with the close.
    const auto runAndClose = [&](bool newInstance) {
        if (!ROW)
            return;
        S.nav.selection = IDX;
        if (activateSearchResult(S, overviewRowRefAt(IDX), newInstance)) {
            if (const auto W = S.nav.pendingFocus.lock()) {
                closeOnWindow = W;
                S.nav.pendingFocus.reset();
            }
            close();
        } else
            refresh();
    };
    const auto selectId = [&](const std::string& id) {
        const auto NOW = overviewSearchRows(S);
        for (size_t i = 0; i < NOW.size(); ++i)
            if (overviewRowPrefId(NOW[i]) == id) {
                S.nav.selection = sc<int>(i);
                S.nav.zone      = EOverviewNavZone::Result;
                return;
            }
    };
    const std::string PATH = ROW && ROW->omarchy ? ROW->omarchy->filePath : std::string{};

    // SEARCH TAGS: Add Tag… asks in the menu's place (the dock's Rename
    // field), its Enter adds; Remove Tag takes one off. The result stays the
    // selection, wherever the tag moved it.
    switch (const auto ASK = OM::tagAsk(action, facts); ASK.kind) {
        using K = OM::STagAsk::EKind;
        case K::Field: return Hyprdrive::OverlayMenu::askText(OM::R_TAG_TEXT, "type tags \u00b7 \u21b5 add", OM::Glyph::TAG);
        case K::List: return Hyprdrive::OverlayMenu::stayWith(OM::tagListItems(facts));
        case K::Back: return Hyprdrive::OverlayMenu::stayWith(OM::resultItems(facts));
        case K::Add:
            Hyprdrive::SearchPrefs::addTags(facts.id, ASK.text);
            selectId(facts.id);
            refresh();
            return {};
        case K::Remove:
            Hyprdrive::SearchPrefs::removeTag(facts.id, ASK.text);
            selectId(facts.id);
            refresh();
            return {};
        case K::None: break;
    }

    if (action == OM::R_OPEN)
        runAndClose(false);
    else if (action == OM::R_NEW_WINDOW)
        runAndClose(true);
    else if (action == OM::R_QUICK_LOOK && !PATH.empty()) {
        SearchBackend::toggleSushi(PATH);
        refresh();
    } else if (action == OM::R_REVEAL && !PATH.empty()) {
        Hyprdrive::Locations::reveal(PATH);
        close();
    } else if (action == OM::R_COPY_PATH)
        copyText(PATH);
    else if (action == OM::R_COPY_NAME)
        copyText(facts.name);
    else if (action == OM::R_PIN && !facts.id.empty() && !facts.query.empty()) {
        Hyprdrive::SearchPrefs::pin(facts.query, facts.id, facts.name);
        selectId(facts.id); // it leads now, and Enter runs it
        refresh();
    } else if (action == OM::R_UNPIN && !facts.id.empty()) {
        Hyprdrive::SearchPrefs::unpin(facts.query, facts.id);
        selectId(facts.id);
        refresh();
    } else if (action == OM::R_HIDE && !facts.id.empty()) {
        Hyprdrive::SearchPrefs::hide(facts.id, facts.name);
        S.nav.selection = -1;
        S.nav.selectFirstPending = !S.query.text.empty();
        refresh();
    } else if (action == OM::R_HIDE_GROUP && ROW) {
        const auto GROUP = overviewRowPrefGroup(*ROW);
        if (!GROUP.empty() && !overviewPrefGroupLabel(GROUP).empty())
            Hyprdrive::SearchPrefs::hide(Hyprdrive::SearchPrefs::groupId(GROUP), overviewPrefGroupLabel(GROUP));
        S.nav.selection          = -1;
        S.nav.selectFirstPending = !S.query.text.empty();
        refresh();
    } else if ((action == OM::R_DOCK_ADD || action == OM::R_DOCK_DEL) && ROW && ROW->app)
        Hyprdrive::Dock::setFavorite(ROW->app->id, action == OM::R_DOCK_ADD);
    else if (action == OM::R_CLOSE_WIN && ROW && ROW->app) {
        if (const auto W = overviewWindowForApp(*ROW->app))
            W->sendClose();
    } else if (action == OM::R_MOVE_HERE && ROW && ROW->app) {
        const auto MON = pMonitor.lock();
        if (const auto W = overviewWindowForApp(*ROW->app); W && MON && MON->m_activeWorkspace && !Hyprdrive::Compat::isSpecial(MON->m_activeWorkspace.get())) {
            if (Hyprdrive::Minimize::isMinimized(W))
                Hyprdrive::Minimize::restore(W);
            (void)::Config::Actions::moveToWorkspace(MON->m_activeWorkspace, true, W);
            onWorkspaceChange();
        }
    } else if (action == OM::R_DEFAULT && ROW && ROW->omarchy) {
        SearchBackend::setDefaultAgent(*ROW->omarchy);
        refresh();
    }
    return {};
}

bool COverview::openResultMenu(const Search::SRowRef& ref, const CBox& anchor, bool byKey) {
    const auto MON = pMonitor.lock();
    if (!MON || closing)
        return false;
    Search::SRowRef ROW;
    const auto      FACTS = resultFacts(ref, ROW);
    const int       index = ROW.index;
    auto       ITEMS = OM::resultItems(FACTS);
    if (ITEMS.empty())
        return false;
    // The row it is for stays lit under the menu, as a right-clicked file does.
    auto& S         = m_search;
    S.nav.selection = index;
    S.nav.zone      = EOverviewNavZone::Result;
    // A first-app selection still waiting for its rows must not take the
    // selection from under the menu when they land: the row clicked IS the
    // selection now.
    S.nav.selectFirstPending = false;
    const auto MONID = MON->m_id;
    const bool OPENED = Hyprdrive::Dock::openOverlayMenu(
        MON, anchor, std::move(ITEMS),
        [MONID, ROW, FACTS](const std::string& action) -> Hyprdrive::OverlayMenu::SReply {
            if (auto* OV = overviewOn(MONID))
                return OV->runResultAction(action, ROW, FACTS);
            return {};
        },
        byKey);
    resultMenuHold = OPENED ? SResultMenuHold{.serial = Hyprdrive::Dock::overlayMenuSerial(), .row = ROW} : SResultMenuHold{};
    return OPENED;
}

bool COverview::resultMenuHeld() const {
    return resultMenuHold.serial != 0 && resultMenuHold.serial == Hyprdrive::Dock::overlayMenuSerial();
}

void COverview::holdResultMenuRow() {
    if (resultMenuHold.serial == 0)
        return;
    if (!resultMenuHeld()) {
        resultMenuHold = {};
        return;
    }
    auto&     S   = m_search;
    const int IDX = findResult(S, resultMenuHold.row);
    if (IDX >= 0 && (S.nav.selection != IDX || S.nav.zone != EOverviewNavZone::Result)) {
        S.nav.selection = IDX;
        S.nav.zone      = EOverviewNavZone::Result;
        damage();
    }
}

// A right press on a result row: its menu.
bool COverview::resultMenuPress(const Vector2D& point) {
    auto& S = m_search;
    if (!overviewSearchPaneUp(S))
        return false;
    const auto* HIT = searchRowAt(S.layoutOn(searchMonitorId()), point);
    if (!HIT || HIT->index < 0)
        return false;
    // A press on a row with nothing to offer (a status row) is still the
    // pane's: it must not reach a tile under it.
    // It hangs off the row, under the pointer: centred on the pointer's x,
    // grown out of the row's edge (the row stays lit, uncovered).
    openResultMenu(Search::SRowRef{.gen = HIT->gen, .index = HIT->index, .key = HIT->key}, CBox{point.x, HIT->box.y, 1, HIT->box.height}, false);
    return true;
}

// The Menu key / Shift+F10: the menu of what the keyboard has selected -- a
// result, or a desktop of the strip -- under it.
bool COverview::openMenuFromKey() {
    const auto MON = pMonitor.lock();
    if (!MON || closing)
        return false;
    auto& S = m_search;
    if (S.nav.zone == EOverviewNavZone::Result && S.nav.selection >= 0) {
        for (const auto& H : S.layoutOn(searchMonitorId()).hits)
            if (H.index == S.nav.selection && !H.box.empty())
                return openResultMenu(Search::SRowRef{.gen = H.gen, .index = H.index, .key = H.key}, H.box, true); // centred under the row
        return false;
    }
    if (S.nav.zone == EOverviewNavZone::Desktop && viewportCurrentWorkspace < images.size()) {
        return openStripMenu(viewportCurrentWorkspace, true);
    }
    // The selected tile (the arrows', or the one under the pointer): its
    // menu, centred under the tile (OverviewTileMenu.cpp).
    if (S.nav.zone == EOverviewNavZone::Tile && Hyprdrive::Config::getOverviewTileMenu())
        if (const auto W = actionTile()) {
            const CBox BOX = tileBox(W);
            if (!BOX.empty())
                return openTileMenu(W, BOX, true);
        }
    return false;
}

bool overviewOpenMenuFromKey() {
    const auto MON = Desktop::focusState()->monitor();
    for (const auto& OV : scrollOverviews())
        if (auto* S = dynamic_cast<COverview*>(OV.get()); S && !S->isClosing() && S->pMonitor.lock() == MON)
            return S->openMenuFromKey();
    return false;
}
