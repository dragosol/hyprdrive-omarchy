// ATTENTION, per app (owner, 2026-11-26): Get Info's "Focus When It Needs
// Attention" and "Never Ask for Attention", applied where every attention
// request passes -- Hyprland's `window.urgent` signal (AttentionModel.hpp has
// the list of who raises it and who reads the mark).
//
//   Focus: the window is brought up the way a click on its dock preview brings
//          it up (goToPreviewWindow: its desktop, the overview handed over, the
//          pointer with it when that setting is on), once the request has run
//          its course -- an idle callback, never inside the signal.
//   Never: the urgent mark is cleared at once, so nothing that shows attention
//          sees it; and the window gets Hyprland's SUPPRESS_ACTIVATE_FOCUSONLY,
//          which CWindow::activate checks right after the signal, so the
//          request cannot focus it either (misc:focus_on_activate or a rule).
//          A deliberate activation (a taskbar's, `force`) still goes through.
//          The flag is ours only where we set it: taken back when the app is
//          un-ticked, and at unload.
#include "DockParts.hpp"
#include "IdentityLive.hpp"

#include <hyprland/src/managers/SessionLockManager.hpp>

namespace Hyprdrive::Dock {
using namespace DockDetail;

namespace {
    std::vector<PHLWINDOWREF> g_held;    // windows we set SUPPRESS_ACTIVATE_FOCUSONLY on
    std::vector<PHLWINDOWREF> g_toFocus; // waiting for the idle callback
    wl_event_source*          g_focusIdle = nullptr;

    std::string appIdOf(const PHLWINDOW& w) {
        return AppSearch::idForClass(Hyprdrive::AppIdentity::groupKey(w));
    }

    void focusIdleCb(void*) {
        g_focusIdle     = nullptr; // an idle source is gone once it has run
        const auto LIST = std::move(g_toFocus);
        g_toFocus.clear();
        if (g_pSessionLockManager && g_pSessionLockManager->isSessionLocked())
            return;
        for (const auto& REF : LIST) {
            const auto W = REF.lock();
            if (!W || !W->m_isMapped || Desktop::focusState()->window() == W)
                continue;
            const auto MON = W->m_monitor.lock();
            goToPreviewWindow(MON ? MON : Desktop::focusState()->monitor(), W);
        }
    }
}

void onWindowUrgent(const PHLWINDOW& window) {
    if (!window)
        return;
    const auto ID = appIdOf(window);
    (void)Attention::onUrgent(
        window, window->m_isUrgent, [&](const PHLWINDOW&) { return Attention::SAppFlags{.focus = focusesOnAttention(ID), .never = neverAsksAttention(ID)}; },
        [](const PHLWINDOW& w) { w->m_isUrgent = false; },
        [](const PHLWINDOW& w) {
            if (w->m_suppressedEvents & Desktop::View::SUPPRESS_ACTIVATE_FOCUSONLY)
                return; // a rule's already (or ours): leave it as it is
            w->m_suppressedEvents |= Desktop::View::SUPPRESS_ACTIVATE_FOCUSONLY;
            g_held.emplace_back(w);
        },
        [](const PHLWINDOW& w) {
            g_toFocus.emplace_back(w);
            if (!g_focusIdle && g_pCompositor && g_pCompositor->m_wlEventLoop)
                g_focusIdle = wl_event_loop_add_idle(g_pCompositor->m_wlEventLoop, focusIdleCb, nullptr);
        });
}

namespace DockDetail {
    // "Never" un-ticked: its windows may take focus on a request again.
    void attentionNeverCleared(const std::string&) {
        std::erase_if(g_held, [](const PHLWINDOWREF& ref) {
            const auto W = ref.lock();
            if (!W)
                return true;
            if (neverAsksAttention(appIdOf(W)))
                return false;
            W->m_suppressedEvents &= ~sc<uint64_t>(Desktop::View::SUPPRESS_ACTIVATE_FOCUSONLY);
            return true;
        });
    }
}

void shutdownAttention() {
    if (g_focusIdle) {
        wl_event_source_remove(g_focusIdle);
        g_focusIdle = nullptr;
    }
    g_toFocus.clear();
    for (const auto& REF : g_held)
        if (const auto W = REF.lock())
            W->m_suppressedEvents &= ~sc<uint64_t>(Desktop::View::SUPPRESS_ACTIVATE_FOCUSONLY);
    g_held.clear();
}
}
