#pragma once

// QUICK LOOK: the Space preview of a file, for the dock's stack fan/pane and
// the overview's file results (user, 2026-12-15).
//
// Two previewers, one behaviour:
//   Sushi  GNOME's previewer, over the interface Nautilus calls
//          (org.gnome.NautilusPreviewer2.ShowFile / Close, D-Bus activated).
//   Folio  Omarchy's file manager's previewer, `folio preview FILE`
//          (app_id folio-preview), which replaces Sushi from Omarchy 4.6.
//          It has no D-Bus side, so this end gives it Sushi's semantics:
//          the same file again closes it, another file swaps it in place.
// Which one: `plugin:hyprdrive:quick_look_app` -- auto (Sushi if installed,
// else Folio), sushi, or folio.
//
// Whichever opens, a preview Hyprdrive asked for:
//   - never takes the focus and never moves the pointer: Sushi presents itself
//     through xdg-activation, and with focus_on_activate Hyprland focused it
//     and warped the cursor to its middle (CWindow::activate -> warpCursor).
//     The keys stay with the fan / the overview, so the next item is one
//     hover + Space away (quick_look_keeps_pointer).
//   - grows out of the item it previews and shrinks back into it
//     (quick_look_from_item), when the caller says where that item is.

#include "globals.hpp"

#include <functional>
#include <optional>
#include <string>

namespace Hyprdrive::QuickLook {

    enum class EApp { None, Sushi, Folio };

    // The previewer `quick_look_app` resolves to on this machine; None when
    // neither is installed (Space then does nothing, as before).
    EApp app();
    bool available();

    // A window of either previewer (any, not only Hyprdrive's).
    bool isPreviewClass(const std::string& windowClass);

    // Show `path`. toggle: the same file again closes it (Space's toggle).
    // A different file swaps the preview in place. `from`: the item's box,
    // global logical px, for the grow-out; nullopt: the previewer's own entrance.
    void show(const std::string& path, bool toggle, std::optional<CBox> from = std::nullopt);
    // Close it, shrinking into `into` (or the box it grew from) when given.
    void close(std::optional<CBox> into = std::nullopt);

    // What Hyprdrive is previewing: "" when nothing (also once the user closed
    // the previewer themselves).
    const std::string& shownPath();
    bool               active();

    // Where a newly mapped preview goes: the fan places it beside itself.
    // Called on map and on every resize of the preview window.
    void setPlacer(std::function<void(const PHLWINDOW&)> placer);
    // Told when the preview went away by itself (the user closed it).
    void setOnClosed(std::function<void()> onClosed);

    void init();
    void shutdown();
}
