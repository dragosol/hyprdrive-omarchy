#pragma once

// WHAT AN APP'S ATTENTION REQUEST DOES (owner, 2026-11-26), per app from its
// Get Info: "Focus When It Needs Attention" goes to the window at once instead
// of only marking it; "Never Ask for Attention" drops the request -- no dock
// jump or wiggle, no "Needs attention", no urgent mark on its desktop, and it
// never takes focus. The two are exclusive in Get Info (ticking one clears the
// other); a store holding both (edited by hand) is read as Never. Pure, so the
// host test (tests/unit/attention_model_test.cpp) builds it alone.
//
// Every attention request Hyprland or Hyprdrive raises sets the window's
// urgent flag and then emits `window.urgent` (CWindow::activate for
// xdg-activation and foreign-toplevel, XGeometry for X11 DEMANDS_ATTENTION,
// FullscreenDesktop for a window it moved off a fullscreen app unasked), and
// every place that shows attention reads that flag (the dock's icon jump and
// wiggle, its preview's "Needs attention", the search rows, Hyprland's own
// urgent workspace). So one listener on that signal applies both toggles
// everywhere: onUrgent below, with the compositor's parts passed in.

#include <cstdint>

namespace Hyprdrive::Dock::Attention {

    enum class EAction : uint8_t {
        Mark,   // as before: the window stays marked urgent
        Focus,  // go to it, as a click on its dock preview does
        Ignore, // clear the mark, and keep the request from focusing it
    };

    struct SAppFlags {
        bool focus = false; // Focus When It Needs Attention
        bool never = false; // Never Ask for Attention
    };

    inline EAction decide(const SAppFlags& app) {
        if (app.never)
            return EAction::Ignore; // Never wins
        if (app.focus)
            return EAction::Focus;
        return EAction::Mark;
    }

    // The two toggles' store after a click on one: on clears the other, so
    // Get Info never shows both ticked.
    inline SAppFlags toggled(SAppFlags app, bool clickedNever) {
        if (clickedNever) {
            app.never = !app.never;
            if (app.never)
                app.focus = false;
        } else {
            app.focus = !app.focus;
            if (app.focus)
                app.never = false;
        }
        return app;
    }

    // The `window.urgent` handler. `w` is the window that asked; the callables
    // are the compositor's: flagsFor(w) -> SAppFlags (its app, by the same id
    // rules as every other Get Info list), clearUrgent(w), holdFocus(w) (the
    // request must not focus it: Hyprland checks the window's suppressed
    // events right after the signal), focus(w) (queued: the dock's own way
    // to a window, run after the request is done). Returns what was done.
    template <class W, class FFlags, class FClear, class FHold, class FFocus>
    EAction onUrgent(const W& w, bool urgent, FFlags flagsFor, FClear clearUrgent, FHold holdFocus, FFocus focus) {
        if (!urgent)
            return EAction::Mark; // already answered (focused, or cleared by another listener)
        const auto ACT = decide(flagsFor(w));
        switch (ACT) {
            case EAction::Mark: break;
            case EAction::Ignore:
                clearUrgent(w);
                holdFocus(w);
                break;
            case EAction::Focus: focus(w); break;
        }
        return ACT;
    }
}
