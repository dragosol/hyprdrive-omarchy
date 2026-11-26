#pragma once

#include "globals.hpp"

#include <hyprland/src/desktop/DesktopTypes.hpp>
#include <hyprland/src/render/Texture.hpp>

#include <string>

// LIGHT BAR TEXT IN THE OVERVIEW (owner, 2026-11-26: "the topbar... if the
// text/icons on it is dark and its background is disabled, change it to light
// when in overview if the blurred background is black, which it usually is.
// in Omarchy only.")
//
// Omarchy's bar with its background off draws only its text and icons, and
// picks dark ones over a light wallpaper (omarchy-bar-text-color). The
// overview then puts its blurred, 80%-darkened backdrop behind that bar, and
// dark text on it cannot be read. While the overview is up the bar layer is
// drawn into a buffer of its own and composited through a recolour shader:
// the bar's own pixels turn light -- nothing is drawn over it -- by the
// overview's open progress, so it fades with the open and the close, follows
// a swipe, and reverses wherever the overview turns round.
//
// It acts only when all three hold, each decided from real pixels:
//   (a) the bar has no background: few of its pixels are painted
//       (measure(): sampled rows of the bar's own buffer as the overview opens)
//   (b) what it paints is dark (the same sample, the solid pixels' colour)
//   (c) the backdrop under the bar is dark: the shader samples the cached
//       backdrop along the bar's row and weighs dark-text vs light-text
//       contrast against it; with no backdrop cache the overview draws black.
// The light colour is the theme's lighter of background/foreground -- what
// Omarchy's bar itself picks over a dark wallpaper.
namespace Hyprdrive::BarTint {
    // Omarchy's bar (Quickshell, `omarchy-bar`) or the Waybar it replaced.
    bool isBar(const PHLLS& ls);

    struct SMeasure {
        bool       valid    = false; // the bar's buffer could be read
        bool       eligible = false; // (a) and (b)
        float      coverage = 0.F;   // share of sampled pixels that are painted
        float      fgLuma   = 0.F;   // gamma luma of the solid pixels' colour
        CHyprColor fg;               // that colour, unpremultiplied
        CHyprColor light;            // what it turns into
    };
    // Reads rows of the bar's current buffer (shm in place, a GPU buffer through
    // a scratch framebuffer). Needs the GL context (call from the render pass).
    SMeasure measure(const PHLLS& ls);

    struct SDraw {
        SP<Render::ITexture> bar;      // the bar alone, a monitor-sized buffer
        SP<Render::ITexture> backdrop; // the overview's cached backdrop, or null (black)
        CBox                 clip;     // the bar's box, monitor-local render px
        SMeasure             m;
        float                k = 0.F;  // open progress
    };
    // Queues the recoloured bar onto the current pass.
    void queue(const SDraw& d);

    // Per monitor, the last decision and progress, for `hyprdrive:debug bartint`.
    void note(MONITORID monitor, const SMeasure& m, float k, bool drawn);
    std::string debugReport();

    // After the PLUGIN_EXIT pass purge: the GL program goes with it.
    void shutdown();
}
