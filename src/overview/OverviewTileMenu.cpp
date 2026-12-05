// COverview: A WINDOW TILE'S MENU (owner, 2026-12-01: "add context menus with
// useful options to the window tiles below the workspace strip in overview";
// overview:tile_menu, on by default). A right click on a tile that did not
// drag -- the right DRAG still resizes it -- or the Menu key / Shift+F10 on the
// selected tile opens the dock's context menu there (Dock::openOverlayMenu:
// the strip's and a result's plate, motion and close rules -- Escape and
// click-away close it and leave the overview up). What it offers is
// OverviewMenuModel.hpp's (tileItems), for the facts gathered here; its rows
// run here, through the dock window menu's own code paths where the dock has
// the action (Dock::runWindowAction), and the strip's for a move to a desktop.
//
// The menu holds no pointer to this overview or the window: its handler finds
// the overview of its monitor and the window (by a weak ref) again when a row
// is picked, and does nothing if either is gone. A window that closes under
// its menu closes the menu (onWindowClose below, from the overview's own
// window-close path).
#include "OverviewParts.hpp"
#include "Rows.hpp"
#include "Minimize.hpp"
#include "DesktopOrder.hpp"
#include "OverviewMenuModel.hpp"

#include <hyprland/src/desktop/state/WindowState.hpp>
#include <hyprland/src/managers/fullscreen/FullscreenController.hpp>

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

    size_t windowsOn(const PHLWORKSPACE& ws) {
        size_t n = 0;
        for (const auto& W : Desktop::windowState()->windows())
            if (W && W->m_isMapped && W->m_workspace == ws)
                ++n;
        return n;
    }
}

OM::STileFacts COverview::tileFacts(const PHLWINDOW& window) const {
    OM::STileFacts t;
    const auto     MON = pMonitor.lock();
    if (!MON || !window || !window->m_isMapped)
        return t;
    t.valid      = true;
    t.title      = window->metadata().title().empty() ? window->metadata().appID() : window->metadata().title();
    t.minimized  = Hyprdrive::Minimize::isMinimized(window);
    const auto SCRATCH = Hyprdrive::Scratchpad::workspaceFor(window);
    t.scratchpad = SCRATCH != nullptr;
    t.fullscreen = Fullscreen::controller() && Fullscreen::controller()->isFullscreen(window, Fullscreen::FSMODE_FULLSCREEN);
    t.floating   = window->isFloating();
    t.neverScratchpad = Hyprdrive::Dock::windowNeverScratchpad(window);
    t.info       = Hyprdrive::Dock::windowHasInfo(window);
    t.stacked    = !t.minimized && !t.scratchpad && Hyprdrive::Mosaic::inStack(window);
    // Move to Current Desktop: as a search result's Move Window to This
    // Desktop decides it -- the shown desktop is an ordinary one, and the
    // window is not out on it.
    const auto SHOWN = MON->m_activeWorkspace;
    t.here = SHOWN && !Hyprdrive::Compat::isSpecial(SHOWN) && (t.minimized || t.scratchpad || window->m_workspace != SHOWN);

    // Where it is: the header's hint, and the desktop "Move to Desktop" leaves out.
    const auto ROW  = Hyprdrive::Rows::of(MON);
    const auto HOME = t.minimized ? Hyprdrive::Minimize::originalWorkspace(window) : window->m_workspace ? Hyprdrive::Compat::id(window->m_workspace) : WORKSPACE_INVALID;
    if (t.minimized)
        t.where = "Minimized";
    else if (SCRATCH)
        t.where = Hyprdrive::Scratchpad::label(SCRATCH);
    else if (window->m_workspace)
        t.where = "Desktop " + Hyprdrive::Rows::label(window->m_workspace);
    for (const auto& I : images) {
        if (!I || !I->pWorkspace || !Hyprdrive::DesktopOrder::ordinary(I->pWorkspace) || !ROW.contains(Hyprdrive::Compat::id(I->pWorkspace)))
            continue;
        if (Hyprdrive::Compat::id(I->pWorkspace) == HOME) {
            t.desktop = HOME;
            if (!t.minimized)
                continue; // a minimized window can be put back on its own desktop too
        }
        t.others.push_back({.id = Hyprdrive::Compat::id(I->pWorkspace), .label = "Desktop " + Hyprdrive::Rows::label(I->pWorkspace), .windows = windowsOn(I->pWorkspace)});
    }
    return t;
}

// A tile's asks (OM::ITileOps), on its live window.
struct COverview::STileOps final : OM::ITileOps {
        COverview&  ov;
        PHLWINDOW   w;
        PHLMONITOR  mon;
        CBox        anchor;
        STileOps(COverview& o, PHLWINDOW win, PHLMONITOR m, CBox a) : ov(o), w(std::move(win)), mon(std::move(m)), anchor(a) {}

        bool run(Hyprdrive::Dock::EWindowAction a) {
            return Hyprdrive::Dock::runWindowAction(mon, w, a);
        }
        bool goTo() override {
            return run(Hyprdrive::Dock::EWindowAction::Go);
        }
        // As the strip's Move Windows to and a result's Move Window to This
        // Desktop: off the minimize stash first, then the compositor's move,
        // silently (the view stays), and the grid relaid out.
        bool moveTo(long long desk) override {
            PHLWORKSPACE dst;
            for (const auto& I : ov.images)
                if (I && I->pWorkspace && Hyprdrive::Compat::id(I->pWorkspace) == desk)
                    dst = I->pWorkspace;
            if (!dst)
                return false;
            if (Hyprdrive::Minimize::isMinimized(w))
                Hyprdrive::Minimize::restore(w);
            if (w->m_workspace != dst)
                (void)::Config::Actions::moveToWorkspace(dst, true, w);
            ov.onWorkspaceChange();
            return true;
        }
        // As a search result's Move Window to This Desktop: off the minimize
        // stash first, then onto the desktop the monitor shows, silently.
        bool moveHere() override {
            const auto SHOWN = mon->m_activeWorkspace;
            if (!SHOWN || Hyprdrive::Compat::isSpecial(SHOWN))
                return false;
            if (Hyprdrive::Minimize::isMinimized(w))
                Hyprdrive::Minimize::restore(w);
            if (w->m_workspace != SHOWN)
                (void)::Config::Actions::moveToWorkspace(SHOWN, true, w);
            ov.onWorkspaceChange();
            return true;
        }
        bool moveToNew() override {
            const bool OK = run(Hyprdrive::Dock::EWindowAction::MoveEmptyWorkspace);
            ov.onWorkspaceChange();
            return OK;
        }
        bool scratchpad() override {
            const bool OK = run(Hyprdrive::Dock::EWindowAction::MoveScratchpad);
            ov.onWorkspaceChange();
            return OK;
        }
        bool fullscreen() override {
            return run(Hyprdrive::Dock::EWindowAction::Fullscreen);
        }
        // The tile's own double-click (WindowPill.cpp): the compositor's toggle.
        bool toggleFloat() override {
            (void)::Config::Actions::floatWindow(::Config::Actions::TOGGLE_ACTION_TOGGLE, w);
            ov.onWorkspaceChange();
            return true;
        }
        bool minimize() override {
            return run(Hyprdrive::Dock::EWindowAction::Minimize);
        }
        // Out of its Mosaic stack, beside its former column (Mosaic::unstack);
        // the grid relaid out, as after a float toggle.
        bool unstack() override {
            const bool OK = Hyprdrive::Mosaic::unstack(w);
            ov.onWorkspaceChange();
            return OK;
        }
        bool show() override {
            return run(Hyprdrive::Dock::EWindowAction::Show);
        }
        bool info() override {
            return Hyprdrive::Dock::openWindowInfo(mon, anchor, w);
        }
        bool close() override {
            return run(Hyprdrive::Dock::EWindowAction::Close);
        }
};

bool COverview::openTileMenu(const PHLWINDOW& window, const CBox& anchor, bool byKey) {
    const auto MON = pMonitor.lock();
    if (!MON || closing || !window || !Hyprdrive::Config::getOverviewTileMenu())
        return false;
    const auto FACTS = tileFacts(window);
    auto       ITEMS = OM::tileItems(FACTS);
    if (ITEMS.empty())
        return false;
    const auto         MONID = MON->m_id;
    const PHLWINDOWREF WREF  = window;
    const CBox         ANCHOR = anchor;
    const bool         OPENED = Hyprdrive::Dock::openOverlayMenu(
        MON, anchor, std::move(ITEMS),
        [MONID, WREF, ANCHOR](const std::string& action) -> Hyprdrive::OverlayMenu::SReply {
            auto*      OV = overviewOn(MONID);
            const auto W  = WREF.lock();
            const auto M  = OV ? OV->pMonitor.lock() : PHLMONITOR{};
            if (!OV || !W || !W->m_isMapped || !M)
                return {};
            STileOps   ops{*OV, W, M, ANCHOR};
            const auto REPLY = OM::runTile(action, OV->tileFacts(W), ops);
            OV->damage();
            OV->requestInputFrame();
            return REPLY;
        },
        byKey);
    tileMenuHold = OPENED ? STileMenuHold{.serial = Hyprdrive::Dock::overlayMenuSerial(), .window = window} : STileMenuHold{};
    if (OPENED)
        TileChrome::setHovered(window);
    return OPENED;
}

void COverview::holdTileMenu() {
    if (tileMenuHold.serial == 0)
        return;
    if (tileMenuHold.serial != Hyprdrive::Dock::overlayMenuSerial()) {
        tileMenuHold = {};
        return;
    }
    if (const auto W = tileMenuHold.window.lock(); !W || !W->m_isMapped) {
        tileMenuHold = {};
        Hyprdrive::Dock::closeMenu();
        damage();
    }
}

PHLWINDOW COverview::tileMenuWindow() const {
    if (tileMenuHold.serial == 0 || tileMenuHold.serial != Hyprdrive::Dock::overlayMenuSerial())
        return {};
    return tileMenuHold.window.lock();
}
