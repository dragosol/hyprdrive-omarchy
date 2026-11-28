// NEVER MOVE TO SCRATCHPAD, per app (owner, 2026-11-28: "add a toggle in 'get
// info' to never allow the window to go into scratchpad"). Get Info's check
// (DockMenu.cpp) keeps the app's desktop id in `scratchpad-never-apps`
// (DockStore.cpp); here a move of one of its windows onto a scratchpad -- any
// special workspace but the minimize stash (Scratchpad::isScratchpad) -- is
// refused and the window stays where it is.
//
// Two places, because every move passes one of them:
//   CGlobalWindowController::moveWindowToWorkspace, where every move of a
//          window to a workspace ends up (the dispatchers, the overview's drop
//          on the Scratchpad cell, a drag onto it, Scratchpad::moveWindowTo);
//   Config::Actions::moveToWorkspace, the dispatchers' action
//          (Super+Alt+S, `hl.dsp.window.move`), asked in HoverActions' hook on
//          it (one hook per address): a following move shows the scratchpad
//          and focuses the window there after the move, so it is refused
//          before any of that -- the view and the focus stay as they were.
// A window put on a scratchpad when it opens (a window rule) is not a move.
#include "DockParts.hpp"
#include "FunctionHooks.hpp"
#include "IdentityLive.hpp"
#include "Scratchpad.hpp"

#include <hyprland/src/debug/log/Logger.hpp>
#include <hyprland/src/desktop/state/GlobalWindowController.hpp>

namespace Hyprdrive::Dock {

namespace {
    CFunctionHook* g_moveHook = nullptr;
    using origMoveWindowToWorkspace = void (*)(const void*, PHLWINDOW, PHLWORKSPACE);

    void hkMoveWindowToWorkspace(const void* self, PHLWINDOW window, PHLWORKSPACE workspace) {
        if (refusesScratchpad(window, workspace))
            return;
        rc<origMoveWindowToWorkspace>(g_moveHook->m_original)(self, window, workspace);
    }
}

bool refusesScratchpad(const PHLWINDOW& window, const PHLWORKSPACE& workspace) {
    if (!window || !Scratchpad::isScratchpad(workspace) || window->m_workspace == workspace)
        return false;
    if (!neverMovesToScratchpad(AppSearch::idForClass(Hyprdrive::AppIdentity::groupKey(window))))
        return false;
    Log::logger->log(Log::INFO, Log::logFnName(), "[hyprdrive] {} is never moved to a scratchpad (Get Info): the move to {} is refused", window->metadata().appID(), workspace->displayName());
    return true;
}

void initScratchpadGuard() {
    if (g_moveHook)
        return;
    g_moveHook = FunctionHooks::firstMatch("DockScratchpad", "moveWindowToWorkspace", rc<void*>(hkMoveWindowToWorkspace), "CGlobalWindowController::moveWindowToWorkspace(");
    if (g_moveHook && !g_moveHook->hook())
        g_moveHook = nullptr;
    if (!g_moveHook)
        Log::logger->log(Log::WARN, Log::logFnName(), "[hyprdrive] CGlobalWindowController::moveWindowToWorkspace not hooked: Never Move to Scratchpad covers the dispatchers only");
}

}
