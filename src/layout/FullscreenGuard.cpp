// See FullscreenGuard.hpp.
#include "FullscreenGuard.hpp"
#include "FunctionHooks.hpp"
#include "Config.hpp"
#include "IOverview.hpp"
#include "Minimize.hpp"
#include "Mosaic.hpp"
#include "IdentityLive.hpp"

#include <algorithm>
#include <chrono>
#include <cctype>
#include <string>

#include <hyprland/src/desktop/view/WLSurface.hpp>
#include <hyprland/src/plugins/PluginAPI.hpp>
#include <hyprland/src/protocols/core/Compositor.hpp>
#include <hyprland/src/desktop/view/Window.hpp>
#include <hyprland/src/event/EventBus.hpp>
#include <hyprland/src/output/Monitor.hpp>
#include <hyprland/src/managers/SeatManager.hpp>
#include <hyprland/src/managers/input/InputManager.hpp>
#include <hyprland/src/protocols/PointerConstraints.hpp>
#include <hyprland/src/managers/fullscreen/FullscreenController.hpp>
#include <hyprland/src/protocols/types/ContentType.hpp>

namespace Hyprdrive::FullscreenGuard {
    namespace {
        bool g_inside = false; // minimizing: its own focus handoff is not another pick

        bool startsWith(const std::string& s, const char* p) {
            return s.rfind(p, 0) == 0;
        }

        bool endsWithExe(std::string s) {
            std::ranges::transform(s, s.begin(), [](unsigned char c) { return std::tolower(c); });
            return s.size() > 4 && s.ends_with(".exe");
        }
    }

    bool isGame(const PHLWINDOW& w) {
        if (!w)
            return false;
        if (w->getContentType() == NContentType::CONTENT_TYPE_GAME)
            return true;
        // A Steam, Proton or Lutris game AppIdentity recognised (whatever its
        // class); the class rule below stays the floor.
        if (Hyprdrive::AppIdentity::of(w).isGame)
            return true;
        for (const auto& CLASS : {w->m_class, w->m_initialClass}) {
            if (startsWith(CLASS, "steam_app_") || CLASS == "gamescope")
                return true;
            if (w->m_isX11 && endsWithExe(CLASS))
                return true;
        }
        return false;
    }

    PHLWINDOW gameCover(const PHLWINDOW& target) {
        if (!target || !target->m_isMapped || target->m_isFloating || !target->m_workspace)
            return nullptr;
        // Mode 0: the fullscreen window keeps the focus, nothing leaves fullscreen.
        if (Config::getValue<int>("misc:on_focus_under_fullscreen") == 0)
            return nullptr;
        const auto COVER = Fullscreen::controller()->getFullscreenWindow(target->m_workspace);
        if (!COVER || COVER == target || Fullscreen::controller()->getFullscreenModes(COVER).internal != Fullscreen::FSMODE_FULLSCREEN ||
            Minimize::isMinimized(COVER) || !isGame(COVER))
            return nullptr;
        return COVER;
    }

    void resumePointerLock() {
        if (!g_pInputManager || !g_pSeatManager || g_pInputManager->m_constraints.empty())
            return;
        // The overview owns the pointer while one is up (or closing).
        if (!scrollOverviews().empty())
            return;
        const auto SURF = Desktop::focusState()->surface();
        if (!SURF || g_pSeatManager->m_state.pointerFocus != SURF)
            return;
        const auto HL = Desktop::View::CWLSurface::fromResource(SURF);
        const auto C  = HL ? HL->constraint() : nullptr;
        if (!C || C->isActive())
            return;
        C->activate();
    }

    void beforeFocus(const PHLWINDOW& target, Desktop::eFocusReason reason) {
        (void)reason;
        if (g_inside)
            return;
        const auto COVER = gameCover(target);
        if (!COVER)
            return;
        g_inside = true;
        Minimize::minimize(COVER, false);
        g_inside = false;
    }

    namespace {
        // A GAME DOES NOT PULL YOU BACK (owner, fedora, 2026-12-17: "it was
        // nearly impossible to super+scroll onto another desktop while WoW is
        // windowed"). A Wine game asks to be activated again the moment it
        // loses the focus; with misc:focus_on_activate Hyprland honours it,
        // focusing the game switches back to its desktop, and the switch the
        // user made is undone within ~20 ms. CWindow::activate emits
        // window.urgent just before its fullWindowFocus(DESKTOP_STATE_CHANGE):
        // that focus is refused for a game whose desktop is not on screen. It
        // keeps the urgent mark (the dock's attention), and a click, a keybind
        // or the dock still go to it. general:games_stay_put, on.
        CHyprSignalListener                   g_urgent;
        PHLWINDOWREF                          g_activating;
        std::chrono::steady_clock::time_point g_activatingAt;

        bool refuseGameActivation(const PHLWINDOW& w) {
            static auto& ON = Config::valueRef<Hyprlang::INT>("plugin:hyprdrive:general:games_stay_put");
            if (!*ON || !w || !w->m_workspace || !isGame(w))
                return false;
            const auto MON = w->m_workspace->m_monitor.lock();
            if (!MON)
                return false;
            const auto SHOWN = MON->m_activeSpecialWorkspace ? MON->m_activeSpecialWorkspace : MON->m_activeWorkspace;
            return SHOWN != w->m_workspace;
        }

        CFunctionHook* g_focusHook = nullptr;
        using origFullWindowFocus  = void (*)(void*, PHLWINDOW, Desktop::eFocusReason, SP<CWLSurfaceResource>, bool);
        void hkFullWindowFocus(void* thisptr, PHLWINDOW w, Desktop::eFocusReason reason, SP<CWLSurfaceResource> surface, bool forceFSCycle) {
            // The same veto as rawWindowFocus (DesktopSwitch.cpp).
            if (reason == Desktop::FOCUS_REASON_FFM && Mosaic::vetoHoverFocus(w))
                return;
            if (reason == Desktop::FOCUS_REASON_DESKTOP_STATE_CHANGE) {
                const auto ACT   = g_activating.lock();
                const bool FRESH = std::chrono::steady_clock::now() - g_activatingAt < std::chrono::milliseconds(50);
                g_activating.reset();
                if (ACT && ACT == w && FRESH && refuseGameActivation(w))
                    return;
            }
            beforeFocus(w, reason);
            rc<origFullWindowFocus>(g_focusHook->m_original)(thisptr, w, reason, surface, forceFSCycle);
        }
    }

    void installFocusHook() {
        g_focusHook = FunctionHooks::firstMatch(
            "FullscreenGuard", "_ZN7Desktop11CFocusState15fullWindowFocusEN9Hyprutils6Memory14CSharedPointerINS_4View7CWindowEEENS_12eFocusReasonENS3_I18CWLSurfaceResourceEEb",
            rc<void*>(hkFullWindowFocus));
        if (!g_focusHook)
            return; // no game guard: Hyprland's own exit-fullscreen stands
        if (g_focusHook && !g_focusHook->hook())
            g_focusHook = nullptr;
        if (g_focusHook)
            g_urgent = Event::bus()->m_events.window.urgent.listen([](PHLWINDOW w) {
                g_activating   = w;
                g_activatingAt = std::chrono::steady_clock::now();
            });
    }

    void removeActivationWatch() {
        g_urgent.reset();
        g_activating.reset();
    }
}
