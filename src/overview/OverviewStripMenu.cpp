// COverview: THE OVERVIEW'S MENUS, the desktop strip's (owner, 2026-11-26:
// "I also want a context menu inside overview, for both desktop strip and
// search results, with useful options"; a result's is OverviewResultMenu.cpp).
// A right-click on a desktop's cell in the strip, or on a search
// result -- or the Menu key / Shift+F10 on the selected one -- opens the dock's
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
#include "DesktopOrder.hpp"
#include "OverviewMenuModel.hpp"

#include <hyprland/src/desktop/state/WindowState.hpp>
#include <hyprland/src/layout/supplementary/WorkspaceAlgoMatcher.hpp>
#include <hyprutils/os/Process.hpp>

#include <dlfcn.h>
#include <filesystem>

using namespace OverviewDetail;
namespace OM = Hyprdrive::OverviewMenu;

namespace {
    // The layout cycle's script, beside hyprdrive.so (make install puts it
    // there, as it does agent-run), or "" -- no per-desktop layout row then.
    const std::string& layoutScript() {
        static const std::string PATH = [] {
            static const char ANCHOR = 0;
            Dl_info           info{};
            if (!dladdr(&ANCHOR, &info) || !info.dli_fname)
                return std::string{};
            std::error_code ec;
            const auto      P = std::filesystem::path(info.dli_fname).parent_path() / "hd-layout-cycle";
            return std::filesystem::exists(P, ec) && ::access(P.c_str(), X_OK) == 0 ? P.string() : std::string{};
        }();
        return PATH;
    }

    std::string tiledLayoutOf(const PHLWORKSPACE& ws) {
        if (!ws || !ws->m_space || !ws->m_space->algorithm() || !ws->m_space->algorithm()->tiledAlgo())
            return {};
        return Layout::Supplementary::algoMatcher()->getNameForTiledAlgo(ws->m_space->algorithm()->tiledAlgo().get());
    }

    std::vector<PHLWINDOW> windowsOn(const PHLWORKSPACE& ws) {
        std::vector<PHLWINDOW> out;
        for (const auto& W : Desktop::windowState()->windows())
            if (W && W->m_isMapped && W->m_workspace == ws)
                out.push_back(W);
        return out;
    }

    COverview* overviewOn(MONITORID monitor) {
        for (const auto& OV : scrollOverviews())
            if (auto* S = dynamic_cast<COverview*>(OV.get()); S && !S->isClosing())
                if (const auto M = S->pMonitor.lock(); M && M->m_id == monitor)
                    return S;
        return nullptr;
    }
}

// ------------------------------------------------------------- the strip

OM::SDeskFacts COverview::deskFacts(size_t idx) const {
    OM::SDeskFacts d;
    const auto     MON = pMonitor.lock();
    if (!MON || idx >= images.size() || !images[idx] || !images[idx]->pWorkspace)
        return d;
    const auto WS  = images[idx]->pWorkspace;
    const auto ROW = Hyprdrive::Rows::of(MON);
    const auto inRow = [&](size_t i) {
        return i < images.size() && images[i] && images[i]->pWorkspace && Hyprdrive::DesktopOrder::ordinary(images[i]->pWorkspace) && ROW.contains(Hyprdrive::Compat::id(images[i]->pWorkspace));
    };

    d.label    = "Desktop " + Hyprdrive::Rows::label(WS);
    d.id       = Hyprdrive::Compat::id(WS);
    d.index    = idx;
    d.ordinary = inRow(idx);
    for (size_t i = 0; i < images.size(); ++i)
        if (inRow(i))
            ++d.count;
    d.windows = windowsOn(WS).size();
    d.shown   = MON->m_activeWorkspace == WS;
    d.movable = deskMovable(idx);
    if (inRow(idx + 1))
        d.nextEmpty = windowsOn(images[idx + 1]->pWorkspace).empty();
    else
        d.nextEmpty = d.windows == 0; // the last cell: an empty one IS the spare
    for (size_t i = idx + 1; i < images.size(); ++i)
        if (inRow(i) && !windowsOn(images[i]->pWorkspace).empty())
            d.beforeLastPopulated = true;
    d.removableEmpties = stripRemovableEmpties();
    for (size_t i = 0; i < images.size(); ++i)
        if (i != idx && inRow(i))
            d.others.push_back({.id = Hyprdrive::Compat::id(images[i]->pWorkspace), .label = "Desktop " + Hyprdrive::Rows::label(images[i]->pWorkspace),
                                .windows = windowsOn(images[i]->pWorkspace).size()});
    d.layouts = d.ordinary && !layoutScript().empty();
    d.layout  = tiledLayoutOf(WS);
    d.mosaic  = Hyprdrive::Config::getValue<bool>("plugin:hyprdrive:mosaic:enabled");
    return d;
}

// The strip's asks (OM::IStripOps), on this overview's desktops.
struct COverview::SStripOps final : OM::IStripOps {
        COverview& ov;
        explicit SStripOps(COverview& o) : ov(o) {}

        PHLWORKSPACE byId(long long id) const {
            for (const auto& I : ov.images)
                if (I && I->pWorkspace && Hyprdrive::Compat::id(I->pWorkspace) == id)
                    return I->pWorkspace;
            return nullptr;
        }
        size_t indexOf(long long id) const {
            for (size_t i = 0; i < ov.images.size(); ++i)
                if (ov.images[i] && ov.images[i]->pWorkspace && Hyprdrive::Compat::id(ov.images[i]->pWorkspace) == id)
                    return i;
            return SIZE_MAX;
        }

        bool moveDesktop(size_t from, size_t to) override {
            return ov.moveDesktop(from, to);
        }
        // Room after it: the desktops after it move along a place (the same
        // shift a fullscreen app makes), and the place they leave is an empty
        // desktop -- the strip shows it at once (ensureNoWorkspaceGaps).
        bool newDesktopAfter(long long id) override {
            const auto MON = ov.pMonitor.lock();
            const auto I   = indexOf(id);
            if (!MON || I == SIZE_MAX || I + 1 >= ov.images.size() || !ov.images[I + 1] || !ov.images[I + 1]->pWorkspace)
                return false;
            const auto ROW  = Hyprdrive::Rows::of(MON);
            const auto NEXT = ov.images[I + 1]->pWorkspace;
            if (!Hyprdrive::DesktopOrder::ordinary(NEXT) || !ROW.contains(Hyprdrive::Compat::id(NEXT)))
                return false;
            if (!Hyprdrive::DesktopOrder::shift(ROW, Hyprdrive::Compat::id(NEXT), +1))
                return false;
            ov.stripSettle = true;
            ov.onWorkspaceChange();
            return true;
        }
        bool moveWindows(long long from, long long to) override {
            const auto SRC = byId(from), DST = byId(to);
            if (!SRC || !DST || SRC == DST)
                return false;
            for (const auto& W : windowsOn(SRC))
                (void)::Config::Actions::moveToWorkspace(DST, true, W);
            ov.onWorkspaceChange();
            return true;
        }
        // The first empty desktop of the row that is not this one -- the
        // spare after the last one with windows, at the latest.
        bool moveWindowsToEmpty(long long from) override {
            const auto MON = ov.pMonitor.lock();
            if (!MON)
                return false;
            const auto ROW = Hyprdrive::Rows::of(MON);
            for (const auto& I : ov.images)
                if (I && I->pWorkspace && Hyprdrive::Compat::id(I->pWorkspace) != from && Hyprdrive::DesktopOrder::ordinary(I->pWorkspace) && ROW.contains(Hyprdrive::Compat::id(I->pWorkspace)) &&
                    windowsOn(I->pWorkspace).empty())
                    return moveWindows(from, Hyprdrive::Compat::id(I->pWorkspace));
            return false;
        }
        // hd-layout-cycle --set: the same rule, live and persisted where the
        // layout cycle keeps it (Omarchy's directory, or our 45- fragment).
        // An argv, never a shell line: nothing typed reaches it anyway, and
        // the layout is one of three words the model checked.
        bool setLayout(long long id, const std::string& layout) override {
            if (layoutScript().empty())
                return false;
            Hyprutils::OS::CProcess(layoutScript(), {"--set", std::to_string(id), layout}).runAsync();
            return true;
        }
        bool closeWindows(long long id) override {
            const auto WS = byId(id);
            if (!WS)
                return false;
            for (const auto& W : windowsOn(WS))
                W->sendClose();
            return true;
        }
        // An empty desktop between others: the ones after it come back a
        // place over it (DesktopOrder::payBack), on the reorder transition.
        bool removeDesktop(long long id) override {
            const auto MON = ov.pMonitor.lock();
            const auto WS  = byId(id);
            if (!MON || !WS || !windowsOn(WS).empty())
                return false;
            if (!Hyprdrive::DesktopOrder::payBack(Hyprdrive::Rows::of(MON), id, WS))
                return false;
            ov.stripSettle = true;
            ov.onWorkspaceChange();
            return true;
        }
        bool clearEmpty() override {
            return ov.stripCleanupClick();
        }
};

bool COverview::openStripMenu(size_t idx, bool byKey) {
    const auto MON = pMonitor.lock();
    if (!MON || closing || idx >= images.size())
        return false;
    // THE MENU HANGS OFF ITS DESKTOP'S CELL as the dock's hangs off its icon
    // (owner, 2026-11-26: "make desktop strip context menu animate the same
    // way"): centred under the cell, grown out of its bottom edge -- wherever
    // on the cell the click was, and the same from the keyboard.
    const CBox CELL = stripCellBox(idx, MON, scale->value());
    if (CELL.empty())
        return false;
    const auto FACTS = deskFacts(idx);
    const auto WS    = images[idx]->pWorkspace;
    const auto MONID = MON->m_id;
    // The desktop is found again by its workspace when a row is picked: the
    // strip may have been rebuilt (a window closing) while the menu was up.
    const PHLWORKSPACEREF WSREF = WS;
    return Hyprdrive::Dock::openOverlayMenu(
        MON, CELL, OM::stripItems(FACTS),
        [MONID, WSREF](const std::string& action) -> Hyprdrive::OverlayMenu::SReply {
            auto*      OV = overviewOn(MONID);
            const auto W  = WSREF.lock();
            if (!OV || !W)
                return {};
            size_t idx = SIZE_MAX;
            for (size_t i = 0; i < OV->images.size(); ++i)
                if (OV->images[i] && OV->images[i]->pWorkspace == W)
                    idx = i;
            if (idx == SIZE_MAX)
                return {};
            SStripOps  ops{*OV};
            const auto REPLY = OM::runStrip(action, OV->deskFacts(idx), ops);
            OV->damage();
            OV->requestInputFrame();
            return REPLY;
        },
        byKey);
}

// A right press on a desktop the strip's drag does not pick up (an empty one,
// a named one): its menu at once. One it does pick up opens its menu on the
// release of a press that did not move (deskDragButton).
bool COverview::stripMenuPress(const Vector2D& point) {
    size_t idx = images.size();
    if (!workspaceAtStripPoint(point, &idx) || idx >= images.size() || deskMovable(idx))
        return false;
    return openStripMenu(idx, false);
}
