#pragma once

// Internal helpers shared by the Overview translation units. Not installed,
// not an API -- this is the ~1900 lines of file-static helpers that used to sit on
// top of scrollOverview.cpp and pinned every method to that one file.
//
// ponytail: header-only, and it re-exports itself with a trailing using-directive so
// the moved code needed no edits. The namespace is not decoration -- these compile to
// exported symbols now, and `axisValue` would otherwise collide with
// Hyprland's own. It is deliberately NOT nested under Hyprdrive:: -- that made
// unqualified Config:: resolve to Hyprdrive::Config. Split into real .cpp files
// when compile time starts to hurt.

#include "FramePacing.hpp"
#include "Ime.hpp"
#include "IdentityLive.hpp"
#include "MotionClock.hpp"
#include "MotionMath.hpp"
#include "UiScale.hpp"
#include "Overview.hpp"

#include <cctype>
#include <cstdio>

#include "AppSearch.hpp"
#include "SearchBackend.hpp"
#include "PowerRun.hpp"
#include "ToolSearch.hpp"
#include "SearchSession.hpp"
#include "SearchPrefs.hpp"
#include "TileChrome.hpp"
#include "WindowPill.hpp"

namespace TileChrome = Hyprdrive::TileChrome;
namespace WindowPill = Hyprdrive::WindowPill;

#include <drm_fourcc.h>
#include <hyprgraphics/image/Image.hpp>
#include <hyprland/src/render/gl/GLTexture.hpp>
#include <unordered_set>
#include <algorithm>
#include <any>
#include <array>
#include <chrono>
#include <dlfcn.h>
#include <functional>
#include <limits>
#include <optional>
#include <unordered_map>
#include <linux/input-event-codes.h>
#include <state/WorkspaceState.hpp>
#define private public
#define protected public
#include <hyprland/src/render/gl/GLTexture.hpp>
#include <drm_fourcc.h>
#include <hyprland/src/render/Renderer.hpp>
#include <hyprland/src/Compositor.hpp>
#include <hyprland/src/config/ConfigValue.hpp>
#include <hyprland/src/config/ConfigManager.hpp>
#include <hyprland/src/config/lua/ConfigManager.hpp>
#include <hyprland/src/config/shared/actions/ConfigActions.hpp>
#include <hyprland/src/config/shared/animation/AnimationTree.hpp>
#include <hyprland/src/config/shared/complex/ComplexDataTypes.hpp>
#include <hyprland/src/event/EventBus.hpp>
#include <hyprland/src/animation/AnimationManager.hpp>
#include <hyprland/src/ipc/s2/S2.hpp>
#include <hyprland/src/managers/input/InputManager.hpp>
#include <hyprland/src/keybinds/Manager.hpp>
#include <hyprland/src/managers/SeatManager.hpp>
#include <hyprland/src/layout/LayoutManager.hpp>
#include <hyprland/src/layout/algorithm/Algorithm.hpp>
#include <hyprland/src/layout/space/Space.hpp>
#include <hyprland/src/layout/target/Target.hpp>
#include <hyprland/src/layout/algorithm/tiled/scrolling/ScrollingAlgorithm.hpp>
#include <hyprland/src/desktop/state/GlobalWindowController.hpp>
#include <hyprland/src/pointer/cursor/CursorShapeOverrideController.hpp>
#include <hyprland/src/desktop/state/FocusState.hpp>
#include <hyprland/src/desktop/view/Group.hpp>
#include <hyprland/src/desktop/view/window/Window.hpp>
#include "HyprCompat.hpp"
#include <hyprland/src/desktop/view/WLSurface.hpp>
#include <hyprland/src/desktop/view/LayerSurface.hpp>
#include <hyprland/src/desktop/view/Popup.hpp>
#include <hyprland/src/desktop/state/WindowState.hpp>
#include <hyprland/src/desktop/state/ViewState.hpp>
#include <hyprland/src/managers/fullscreen/FullscreenController.hpp>
#include <hyprland/src/protocols/LayerShell.hpp>
#include <hyprland/src/devices/IKeyboard.hpp>
#include <hyprland/src/helpers/math/Math.hpp>
#include <hyprland/src/helpers/time/Time.hpp>
#include <hyprland/src/plugins/PluginSystem.hpp>
#include <hyprland/src/render/pass/BorderPassElement.hpp>
#include <hyprland/src/render/pass/Pass.hpp>
#include <hyprland/src/render/pass/ClearPassElement.hpp>
#include <hyprland/src/render/pass/PreBlurElement.hpp>
#include <hyprland/src/render/pass/RectPassElement.hpp>
#include <hyprland/src/render/pass/RendererHintsPassElement.hpp>
#include <hyprland/src/render/pass/SurfacePassElement.hpp>
#include <hyprland/src/render/pass/TexPassElement.hpp>
#include <hyprland/src/render/types.hpp>
#include <hyprland/src/render/decorations/CHyprGroupBarDecoration.hpp>
#include <hyprland/src/render/decorations/DecorationPositioner.hpp>
#include <hyprutils/utils/ScopeGuard.hpp>
#include <hyprutils/string/Numeric.hpp>
#undef protected
#undef private
#include "Config.hpp"
#include "Dock.hpp"
#include "DropIndicator.hpp"
#include "OverviewPassElement.hpp"
#include "Minimize.hpp"
#include "OverviewRender.hpp"
#include "Window.hpp"
#include "SearchProviders.hpp"

// Anything that eases by hand -- tile hover, tile press, the grid reflow -- goes
// through here, so the whole plugin is driven by the same two curve objects the
// open and close animations use. Global scope on purpose: TileChrome.cpp links
// to this exact symbol (_Z9houseEasebf) via its own extern declaration, so it
// must NOT move into OvInternal. Defined in Overview.cpp.
float houseEase(bool decel, float t);

// Card chrome helpers (shadow + rounding) live in their own header so the dock
// can reach them without this everything-header. Included before the
// namespace opens because it opens OvInternal itself.
#include "OverviewChrome.hpp"

// The pure transforms (getOverviewBox family, clamps, lerps) and the grid.
// Both open OvInternal themselves, hence the same placement as the chrome
// header. OverviewGeometry.hpp deliberately includes NO Hyprland header --
// that is what lets tests/unit/geometry_test.cpp compile it on its own.
#include "OverviewGeometry.hpp"
#include "GridLayout.hpp"

namespace OvInternal {

// The two enums OverviewGeometry mirrors so it can stay free of Hyprland. A
// value that stops matching turns every transform into nonsense in silence, so
// it is a compile error instead.
namespace OvGeom = Hyprdrive::Geometry;
static_assert(sc<int>(Hyprdrive::Config::ELayout::VERTICAL) == sc<int>(OvGeom::EAxis::VERTICAL));
static_assert(sc<int>(Hyprdrive::Config::ELayout::HORIZONTAL) == sc<int>(OvGeom::EAxis::HORIZONTAL));
static_assert(sc<int>(Layout::CORNER_TOPLEFT) == sc<int>(OvGeom::CORNER_TOPLEFT));
static_assert(sc<int>(Layout::CORNER_TOPRIGHT) == sc<int>(OvGeom::CORNER_TOPRIGHT));
static_assert(sc<int>(Layout::CORNER_BOTTOMLEFT) == sc<int>(OvGeom::CORNER_BOTTOMLEFT));
static_assert(sc<int>(Layout::CORNER_BOTTOMRIGHT) == sc<int>(OvGeom::CORNER_BOTTOMRIGHT));

inline float overviewTopChromeBottomL(PHLMONITOR monitor);
inline uint64_t overviewFrameOn(const PHLMONITOR& monitor);

// Sit the scaled card in the band between the Omarchy top bar and the dock
// so the padding above the card equals the padding below it. The shift fades
// with open progress: at scale 1 the desktop still fills the monitor.
inline Vector2D overviewCardOriginOffsetLive(PHLMONITOR monitor, float overviewScale) {
    if (!monitor)
        return {};

    const float MS    = std::max(monitor->m_scale, 0.01F);
    const float H     = sc<float>(monitor->m_size.y) * MS;
    const float MONCY = H * 0.5F;

    const float TOP = std::max(0.F, (overviewTopChromeBottomL(monitor) - sc<float>(monitor->m_position.y)) * MS);

    float bottom = H;
    if (Hyprdrive::Dock::onMonitor(monitor)) {
        const float ICON = sc<float>(std::clamp(Hyprdrive::Config::getValue<int>("plugin:hyprdrive:dock:icon_size"), 8, 512));
        // Dock.cpp: ICON_PAD 14 on top and bottom, EDGE_MARGIN 4 under the pill.
        const float DOCKH = ICON + 14.F + 14.F + 4.F;
        bottom            = std::max(TOP + 1.F, H - DOCKH * MS);
    }

    if (bottom <= TOP + 1.F)
        return {};

    const float OPEN  = Hyprdrive::Config::getScale();
    const float RANGE = std::max(0.01F, 1.F - OPEN);
    const float T     = std::clamp((1.F - overviewScale) / RANGE, 0.F, 1.F);
    return {0.F, ((TOP + bottom) * 0.5F - MONCY) * T};
}

// MEMOISED PER DRAWN FRAME, because viewportOf below runs it for EVERY box the
// overview transforms -- and it walks both top layer lists and makes three
// config lookups to do it. Measured shape: ~150 layer walks and ~450 lookups
// per output per frame, for an answer that is the same on all of them.
//
// The key is the output, its geometry, the open scale, and THE OUTPUT'S OWN
// FRAME COUNTER, so within one frame every call agrees by construction. Between
// frames the answer is held: a hit test then measures against the chrome as it
// was last DRAWN, which is the chrome the user is pointing at. A layer opening,
// closing or resizing damages the monitor, so the held value never outlives the
// frame that would have shown the change.
//
// Several scales are live in one frame (the card's, and the much smaller one a
// strip mini is drawn at), hence a small table rather than one slot.
inline Vector2D overviewCardOriginOffset(PHLMONITOR monitor, float overviewScale) {
    if (!monitor)
        return {};

    struct SOriginMemo {
        MONITORID id    = MONITOR_INVALID;
        uint64_t  frame = 0;
        float     scale = 0.F;
        Vector2D  pos;
        Vector2D  size;
        float     monScale = 0.F;
        Vector2D  value;
        bool      filled   = false;
    };

    static std::array<SOriginMemo, 8> MEMOS;
    static size_t                     next = 0;

    const uint64_t FRAME = overviewFrameOn(monitor);

    for (const auto& MEMO : MEMOS) {
        if (!MEMO.filled || MEMO.id != monitor->m_id || MEMO.frame != FRAME || MEMO.scale != overviewScale)
            continue;
        if (MEMO.pos != monitor->m_position || MEMO.size != monitor->m_size || MEMO.monScale != monitor->m_scale)
            continue;

        return MEMO.value;
    }

    const Vector2D VALUE = overviewCardOriginOffsetLive(monitor, overviewScale);

    auto& slot    = MEMOS[next];
    next          = (next + 1) % MEMOS.size();
    slot.id       = monitor->m_id;
    slot.frame    = FRAME;
    slot.scale    = overviewScale;
    slot.pos      = monitor->m_position;
    slot.size     = monitor->m_size;
    slot.monScale = monitor->m_scale;
    slot.value    = VALUE;
    slot.filled   = true;

    return VALUE;
}

// Everything the pure transforms need from an output, read once at the boundary.
inline OvGeom::SViewport viewportOf(PHLMONITOR monitor, float overviewScale = 1.F) {
    OvGeom::SViewport vp{monitor->m_position, monitor->m_size, monitor->m_scale};
    if (monitor && overviewScale < 0.999F)
        vp.originOffset = overviewCardOriginOffset(monitor, overviewScale);
    return vp;
}

inline OvGeom::EAxis axisOf(Hyprdrive::Config::ELayout layout) {
    return sc<OvGeom::EAxis>(layout);
}

inline PHLWINDOW getOverviewFullscreenVisibilityWindow(Search::CSession& S, const PHLWORKSPACE& workspace, const PHLWINDOW& fallback = {});
inline constexpr const char* OVERVIEW_SUBMAP = "hyprdrive";
// ONE RELEASE. The submap is defined by the USER's config, not by the plugin,
// so a config written before the rename binds its clicks under the old name and
// would simply stop working the day the plugin stopped answering to it.
inline constexpr const char* OVERVIEW_SUBMAP_LEGACY = "scrolloverview";

inline bool isOverviewSubmapName(const std::string& name) {
    return name == OVERVIEW_SUBMAP || name == OVERVIEW_SUBMAP_LEGACY;
}

// The name this config actually binds, preferring the new one when both exist.
inline const char* boundOverviewSubmap() {
    if (Keybinds::mgr() && std::ranges::any_of(Keybinds::mgr()->registry().binds(), [](const auto& keybind) { return keybind && keybind->metadata().submap == OVERVIEW_SUBMAP; }))
        return OVERVIEW_SUBMAP;
    return OVERVIEW_SUBMAP_LEGACY;
}
inline COverview*      g_pointerGrabOverview = nullptr;

inline void removeOverview(COverview* overview) {
    const auto PMONITOR = overview ? overview->pMonitor.lock() : PHLMONITOR{};
    unregisterScrollOverview(overview);
    if (scrollOverviews().empty()) {
        Hyprdrive::FramePacing::endSession();
        disableScrollOverviewHooks();
        // Click-to-close and swipe-down never went through the dispatcher, so
        // the query lived until the next Super-tap. A fully gone overview
        // always starts the next one empty.
        resetSearchSession();
    }

    if (PMONITOR) {
        PMONITOR->recheckSolitary();
        g_pHyprRenderer->damageMonitor(PMONITOR);
    }
}

// overview:focus_follows_pick (PR #2, @johwconst, 2026-10-19). With several
// monitors, only the overview the user picked from moves focus when they all
// close; the others close without focusing their own selected window, which
// used to pull focus and the pointer onto the wrong monitor. Off by default.
inline bool pickKeepsFocus() {
    return Hyprdrive::Config::getValue<bool>("plugin:hyprdrive:focus_follows_pick");
}

inline xkb_keysym_t getOverviewKeysym(const IKeyboard::SKeyEvent& event) {
    const auto PKEYBOARD = g_pSeatManager->m_keyboard.lock();

    if (!PKEYBOARD)
        return XKB_KEY_NoSymbol;

    xkb_state* const STATE = PKEYBOARD->m_resolveBindsBySym && PKEYBOARD->m_xkbSymState ? PKEYBOARD->m_xkbSymState : PKEYBOARD->m_xkbState;

    if (!STATE)
        return XKB_KEY_NoSymbol;

    return xkb_state_key_get_one_sym(STATE, event.keycode + 8);
}

inline bool hasOverviewSubmap() {
    return Keybinds::mgr() && std::ranges::any_of(Keybinds::mgr()->registry().binds(), [](const auto& keybind) { return keybind && isOverviewSubmapName(keybind->metadata().submap); });
}

// Whether the submap binds any KEY, as opposed to only mouse buttons.
// Tested on the key STRING, not SKeybind::mouse: a plain `bind` whose key is
// "mouse:272" leaves that flag false (it marks bindm-style drag binds), so the
// flag alone counted this rice's two click binds as keyboard binds and kept the
// keyboard hook uninstalled -- measured 2026-08-01, arrows and Return dead.
inline bool hasOverviewSubmapKeyBinds() {
    return Keybinds::mgr() && std::ranges::any_of(Keybinds::mgr()->registry().binds(), [](const auto& keybind) {
        return keybind && isOverviewSubmapName(keybind->metadata().submap) && !keybind->hasFlag(Keybinds::BIND_FLAG_MOUSE) &&
            !(keybind->keyNames().size() == 1 && keybind->keyNames()[0].starts_with("mouse"));
    });
}

inline bool isOverviewSubmapActive() {
    return Keybinds::mgr() && isOverviewSubmapName(std::string{Keybinds::mgr()->currentSubmap()});
}

// The overview is not a Wayland client. Clear seat keyboard focus so keys
// cannot reach the window (or a layer-shell bar) underneath; the raw-key
// hook builds the search query from the same stream.
// Overview.cpp. A pointer lock (a game, Moonlight) belongs to the window
// that took it, and the overview is not that window: released while the
// overview is up, handed back only if the overview closes onto its owner.
void releasePointerLocks();
void cancelPointerHandoff(); // unload
void traceHandback(const char* who, const PHLWINDOW& asked, const PHLWINDOW& target, const PHLWINDOW& before);
extern PHLWINDOWREF g_focusAtOpen; // the focused window when the session opened
void handPointerTo(const PHLWINDOW& window, const SP<CWLSurfaceResource>& surface);

inline void stealOverviewKeyboard() {
    // The lock screen holds the keyboard; nothing of ours takes it away.
    if (hyprdriveSessionLocked())
        return;
    // The input method's surface keeps it while it has the field (Ime.hpp).
    if (g_pSeatManager && !Hyprdrive::Ime::holdsKeyboard())
        g_pSeatManager->setKeyboardFocus(nullptr);
    releasePointerLocks();
}

// Give the keyboard back to the window overview stole it from. Seat focus is
// a different thing from "which window is active": stealOverviewKeyboard
// nulls the seat without changing Desktop::focusState, so close() used to
// skip fullWindowFocus when the same terminal was still "the" window -- and
// Hyprland never sent wl_keyboard.enter. Typing stayed dead until a workspace
// switch forced a real refocus. Passing the surface, then forcing the seat,
// is the click-path that actually delivers enter.
inline void restoreOverviewKeyboard(const PHLWINDOW& window, const char* who = "?") {
    for (const auto& overview : scrollOverviews()) {
        if (overview && !overview->isClosing())
            return;
    }

    // THE LOCK SCREEN KEEPS THE KEYBOARD (marketplace review, #13890). Locking
    // closes every overview, and each one's teardown reaches this when its
    // close animation ends -- after the locker took the seat. Hyprland's
    // fullWindowFocus refuses while locked, but the direct setKeyboardFocus
    // below does not: the window focused before the lock got the keyboard
    // back, and with it the password being typed. Nothing is handed back
    // while locked; Hyprland refocuses the window itself on unlock.
    if (hyprdriveSessionLocked())
        return;

    PHLWINDOW target = window;
    if (!Desktop::View::validMapped(target))
        target = Desktop::focusState()->window();
    if (!Desktop::View::validMapped(target))
        return;

    SP<CWLSurfaceResource> surf;
    if (target->wlSurface())
        surf = target->wlSurface()->resource();

    const auto BEFORE = Desktop::focusState()->window();
    Desktop::focusState()->fullWindowFocus(target, Desktop::FOCUS_REASON_SWITCH_TO_WINDOW_HARD, surf);
    if (g_pSeatManager && surf)
        g_pSeatManager->setKeyboardFocus(surf);
    traceHandback(who, window, target, BEFORE);
    handPointerTo(target, surf);
}

inline bool isTopLayerFocused(PHLMONITOR monitor) {
    const auto FOCUSEDSURFACE = g_pSeatManager->m_state.keyboardFocus.lock();

    // The input method's surface is the overview's own field (Ime.hpp).
    if (!FOCUSEDSURFACE || Hyprdrive::Ime::isHelperSurface(FOCUSEDSURFACE))
        return false;

    const auto HLSURFACE = Desktop::View::CWLSurface::fromResource(FOCUSEDSURFACE);
    if (!HLSURFACE)
        return false;

    const auto VIEW = HLSURFACE->view();
    if (!VIEW)
        return false;

    auto layerOwner = Desktop::View::CLayerSurface::fromView(VIEW);

    if (!layerOwner) {
        const auto POPUP = Desktop::View::CPopup::fromView(VIEW);
        if (POPUP) {
            const auto T1OWNER = POPUP->getT1Owner();
            if (T1OWNER)
                layerOwner = Desktop::View::CLayerSurface::fromView(T1OWNER->view());
        }
    }

    return layerOwner && layerOwner->m_monitor == monitor && layerOwner->m_layer >= ZWLR_LAYER_SHELL_V1_LAYER_TOP;
}

inline constexpr const char* OVERVIEW_INSERT_FADE_BEZIER = "hyprdriveWorkspaceInsertFade";
inline constexpr const char* OVERVIEW_REMOVE_FADE_BEZIER = "hyprdriveWorkspaceRemoveFade";

// The overview's own entrance and exit curves. Both end flat rather than
// overshooting -- an overview that bounces reads as a toy, and a bounce on the
// exit fights the reversal, because a reversed close would have to unwind an
// overshoot it had already started.
//
// These are the rice's two shared curves -- `appleDecel` / `appleAccel` in
// hyprland/general.lua and in the quickshell Appearance.qml. The plugin cannot
// reference a config curve by name, so the control points are duplicated here:
// change all three together or the rice stops speaking one motion language.
inline constexpr const char* OVERVIEW_OPEN_BEZIER  = HOUSE_DECEL_BEZIER;
inline constexpr const char* OVERVIEW_CLOSE_BEZIER = HOUSE_ACCEL_BEZIER;

// houseEase lives at GLOBAL scope, declared above the namespace and defined in
// Overview.cpp. It is the one helper other translation units link to by
// symbol: TileChrome.cpp extern-declares `float houseEase(bool, float)` and the
// original split swept the definition into OvInternal:: with everything else,
// which renamed the exported symbol and left _Z9houseEasebf undefined. A shared
// object links fine with undefined symbols and dlopen resolves lazily, so the
// compositor died at the first mid-close tile ease, not at load: ld.so's error
// path exits 127, and a garbage PLT jump gives "segfault at X ip X".
// scripts/symcheck.sh now diffs against the host's exports instead of grepping
// for a namespace, precisely so the next global-scope symbol cannot hide.

// The overview's arrow is a SPECIAL_ACTION override, which beats any shape a
// client asks for -- so over a layer the overview lets the pointer through to,
// that layer's own cursor never showed: slurp's crosshair stayed an arrow when
// Print was pressed in the overview (user, 2026-10-07). Yield it there, take it
// back when the pointer returns to the overview.
inline bool g_overviewCursorYielded = false;
inline void yieldOverviewCursor(bool yield) {
    if (yield == g_overviewCursorYielded || !Pointer::Cursor::overrideController)
        return;
    g_overviewCursorYielded = yield;
    if (yield)
        Pointer::Cursor::overrideController->unsetOverride(Pointer::Cursor::CURSOR_OVERRIDE_SPECIAL_ACTION);
    else
        Pointer::Cursor::overrideController->setOverride("left_ptr", Pointer::Cursor::CURSOR_OVERRIDE_SPECIAL_ACTION);
}

inline bool isPointerOnTopLayer(PHLMONITOR monitor) {
    if (!monitor)
        return false;

    const auto MOUSECOORDS = g_pInputManager->getMouseCoordsInternal();
    Vector2D   surfaceCoords;
    PHLLS      layerSurface;

    // A layer's POPUPS first, as Hyprland's own focus walk does: Quickshell
    // notification toasts (Omapager, Omarchy's notifications) are popups of a
    // layer whose own input region does not cover them, so the plain surface
    // test missed them and the overview ate every hover, click and swipe.
    // 0.57's layerPopupSurfaceAt walks all four layers; keep the overlay+top-only walk.
    for (const auto LAYER : {ZWLR_LAYER_SHELL_V1_LAYER_OVERLAY, ZWLR_LAYER_SHELL_V1_LAYER_TOP}) {
        for (const auto& ls : monitor->m_layerSurfaceLayers[LAYER] | std::views::reverse) {
            if (!ls || !ls->mapped() || !ls->acceptsInput())
                continue;
            if (const auto SURFACEAT = ls->popupHead()->at(MOUSECOORDS, true); SURFACEAT && SURFACEAT->wlSurface()->resource())
                return true;
        }
    }

    if (Desktop::viewState()->hitTest().layerSurfaceAt(MOUSECOORDS, &monitor->m_layerSurfaceLayers[ZWLR_LAYER_SHELL_V1_LAYER_OVERLAY], &surfaceCoords, &layerSurface))
        return true;

    return !!Desktop::viewState()->hitTest().layerSurfaceAt(MOUSECOORDS, &monitor->m_layerSurfaceLayers[ZWLR_LAYER_SHELL_V1_LAYER_TOP], &surfaceCoords, &layerSurface);
}

inline PHLWINDOW getOverviewWindowToShow(const PHLWINDOW& window) {
    if (!window)
        return nullptr;

    if (window->grouping().group())
        return window->grouping().group()->current();

    return window;
}

} // namespace OvInternal
#include "SearchRows.hpp"
namespace OvInternal {

} // namespace OvInternal
#include "SearchActions.hpp"
namespace OvInternal {

// Counts RENDERED frames, which is the only clock this code actually advances
// on: an idle overview renders nothing, so a wall-clock "last touched" measures
// how long the user sat still rather than whether the tile was drawn.
//
// g_overviewFrame counts every overview's frames and is only good as a "same
// frame?" key (the search memo below). Anything that asks "was this drawn LAST
// frame" must count the frames of the monitor that draws it: with two monitors
// the shared counter advanced once per output, so a tile on the monitor that
// repainted less often read as skipped, was reseeded off its own desktop and
// flew back in -- over and over, every reflow, whenever the OTHER monitor was
// busier (user, 2026-09-14: the search grid flickering on the external monitor
// while a terminal title spun on the laptop).
inline uint64_t                                  g_overviewFrame = 0;
inline std::unordered_map<MONITORID, uint64_t> g_overviewFramesByMonitor;

inline uint64_t overviewFrameOn(const PHLMONITOR& monitor) {
    if (!monitor)
        return g_overviewFrame;
    const auto IT = g_overviewFramesByMonitor.find(monitor->m_id);
    return IT == g_overviewFramesByMonitor.end() ? 0 : IT->second;
}

// THE FOUR CONFIG READS THAT ARE ON THE BOX PATH, read once per drawn frame.
//
// Hyprdrive::Config::getValue builds a std::string from its key, hashes it
// and probes an unordered_map, every single call -- and these keys are 30-40
// characters, so the temporary allocates. getOverviewWindowBox reaches all of
// them (mission control on/off, the grid gap, the reflow duration, and the
// strip band the tiles lay out under), and a frame asks for a tile's box 4-6
// times per tile per output while a pointer motion asks for every tile's.
// Measured shape: several hundred of these per frame per output, and ~200k a
// second while the cursor is moving.
//
// Keyed on the overview frame counter, which only moves inside render(). A
// `hyprctl reload` therefore lands on the NEXT frame -- which is the frame the
// reload damages anyway, so nothing is drawn with a stale value.
inline bool overviewMissionControlOn() {
    static uint64_t frame  = 0;
    static bool     value  = false;
    static bool     filled = false;

    if (!filled || frame != g_overviewFrame) {
        frame  = g_overviewFrame;
        value  = Hyprdrive::Config::getMissionControl();
        filled = true;
    }

    return value;
}

// THE OVERVIEW'S PROPORTIONS (UiScale.hpp, owner 2026-11-19). The setting is
// read once per drawn frame like the getters around it; the factors are pure
// arithmetic on the monitor's logical height. At 3840x2160 scale 1, and with
// ui_scale = 1 anywhere, both are exactly 1 and every product below is the old
// number bit for bit.
inline float overviewUiScaleSetting() {
    static uint64_t frame  = 0;
    static float    value  = Hyprdrive::UiScale::AUTO;
    static bool     filled = false;

    if (!filled || frame != g_overviewFrame) {
        frame  = g_overviewFrame;
        value  = Hyprdrive::Config::getUiScale();
        filled = true;
    }

    return value;
}

inline Hyprdrive::UiScale::SFactors overviewUi(const PHLMONITOR& monitor) {
    return Hyprdrive::UiScale::factors(monitor ? sc<float>(monitor->m_size.y) : 0.F, overviewUiScaleSetting());
}
// The SPACE factor: bands, pads, gaps.
inline float overviewUiL(const PHLMONITOR& monitor) {
    return overviewUi(monitor).layout;
}
// The TYPE factor: the pill, rows, text, the strip label.
inline float overviewUiT(const PHLMONITOR& monitor) {
    return overviewUi(monitor).type;
}

// THE SEARCH RESULTS' OWN TEXT SIZE (search:results_text_size; TextScale::
// resultsScale, #19). Read once per drawn frame like the ui_scale above; 1 by
// default, and every product with it is then the old number bit for bit.
inline float overviewResultsTextK() {
    static uint64_t frame  = 0;
    static float    value  = 1.F;
    static bool     filled = false;

    if (!filled || frame != g_overviewFrame) {
        frame  = g_overviewFrame;
        value  = Hyprdrive::Config::getSearchResultsTextScale();
        filled = true;
    }

    return value;
}
// The factor the results card is laid out AND drawn at: the monitor's type
// factor times the results' own size. The pill keeps overviewUiT alone.
inline float overviewResultsT(const PHLMONITOR& monitor) {
    return overviewUi(monitor).type * overviewResultsTextK();
}

// mission_control_gap is px at the 2160 reference: with a monitor it is that
// monitor's gap, scaled by the space factor.
inline float overviewMissionControlGap(const PHLMONITOR& monitor = nullptr) {
    static uint64_t frame  = 0;
    static int      value  = 0;
    static bool     filled = false;

    if (!filled || frame != g_overviewFrame) {
        frame  = g_overviewFrame;
        value  = Hyprdrive::Config::getMissionControlGap();
        filled = true;
    }

    return monitor ? sc<float>(value) * overviewUiL(monitor) : sc<float>(value);
}

inline int overviewMissionControlReflowMs() {
    static uint64_t frame  = 0;
    static int      value  = 0;
    static bool     filled = false;

    if (!filled || frame != g_overviewFrame) {
        frame  = g_overviewFrame;
        value  = Hyprdrive::Config::getMissionControlReflowMs();
        filled = true;
    }

    return value;
}

// ...and the two clocks. animElapsedMs divides by the anim_scale slider, which
// is another string-keyed probe, and the grid's reflow and release both read it
// several times per box. getScale is the open-progress denominator and is read
// once per box as well.
inline float overviewAnimScale() {
    static uint64_t frame  = 0;
    static float    value  = 1.F;
    static bool     filled = false;

    if (!filled || frame != g_overviewFrame) {
        frame  = g_overviewFrame;
        value  = Hyprdrive::Motion::Clock::scale();
        filled = true;
    }

    return value;
}

// Motion::Clock::animMs, reading the memoised scale.
inline float overviewAnimElapsedMs(const Time::steady_tp& since) {
    return Hyprdrive::Motion::scaleMs(Hyprdrive::Motion::Clock::realMs(since), overviewAnimScale());
}

inline float overviewOpenScale() {
    static uint64_t frame  = 0;
    static float    value  = 0.F;
    static bool     filled = false;

    if (!filled || frame != g_overviewFrame) {
        frame  = g_overviewFrame;
        value  = Hyprdrive::Config::getScale();
        filled = true;
    }

    return value;
}

} // namespace OvInternal
#include "SearchFilter.hpp"
namespace OvInternal {

// P6i1, ROUND TWO: THE GATE IS SPLIT BY COST, and only the expensive half is
// shadowed -- and, at cutover, cached.
//
// Round one shadowed the whole gate and found 15 divergences over a full suite,
// every one of them `validMapped` flipping inside a single generation:
// `window.close` fires when the close is REQUESTED, the unmap happens after it,
// and `window.destroy` fires later still. Nothing announces the unmap, so no
// bump set can ever cover it. But the properties with that shape -- isHidden,
// validMapped, the pinned+floating pair -- are also the CHEAPEST part of the
// gate, four bool reads off the window, so they are simply re-read on every
// call, forever. Only what actually costs gets a generation key.
//
// This half is that cost: a string match over workspace+title+class+appname,
// and a linear scan of the minimize stash. Both change only through mutators
// that already bump (query edit, session reset, minimize, restore, title,
// class, moveToWorkspace), which is exactly the property a generation key needs.
inline bool overviewMembershipMatchesLive(Search::CSession& S, const PHLWINDOW& WINDOW) {
    // Y9 REVISED (user, 2026-08-06): a minimized window belongs in the overview
    // ONLY while a query is active. With an empty query it stays put away --
    // which is what minimizing it meant -- and this is X58(a)'s original wording
    // restored: "filtering needs to work even on minimized windows".
    //
    // The gate goes HERE and nowhere else on purpose. shouldShowOverviewWindow
    // is the one thing every overview path consults (see the note on it), so
    // putting the rule under it keeps render, hit-test, drag and grid from ever
    // disagreeing about whether a stashed window exists. The workspace-home
    // plumbing in overviewGridWindows and addOverviewWindow stays: it is what
    // puts the window on the RIGHT desktop once a query does bring it back.
    if (S.query.text.empty() && Hyprdrive::Minimize::isMinimized(WINDOW))
        return false;

    return overviewSearchMatches(S, WINDOW);
}

// THE CACHE READ, and the only one. Keyed on WINDOW -- the group's current --
// rather than on the window handed in: every member of a group asks this
// question about the same representative and has to get the same answer.
//
// With the shadow off (the shipping path) a hit returns immediately and nothing
// else in this function runs. With it on, the live answer is computed anyway and
// compared, which is how the bump set gets re-proved after someone adds a
// mutator -- and is why the comparison lives here rather than in a test that
// would have to reconstruct sixty callers to mean anything.
inline bool overviewMembershipMatches(Search::CSession& S, const PHLWINDOW& WINDOW) {
    bool       cached = false;
    const bool HIT    = Membership::lookup(WINDOW.get(), cached);

    if (HIT && !Membership::shadowEnabled())
        return cached;

    const bool LIVE = overviewMembershipMatchesLive(S, WINDOW);

    if (HIT && cached != LIVE)
        Membership::divergence(WINDOW->metadata().appID(), WINDOW->metadata().title(), LIVE);

    Membership::store(WINDOW.get(), LIVE);
    return LIVE;
}

// The search filter hangs off this gate rather than off the grid builder: every
// overview path (render, hit-test, drag, grid) already consults it, so they
// cannot disagree about which windows exist. Dropping a window from the gate
// removes it from the grid too, and the survivors re-lay-out through the U4
// reflow animation at no extra cost.
// Omarchy's screensaver is a real fullscreen terminal (class
// org.omarchy.screensaver). The overview owns the monitor's render pass, so
// that window cannot cover the output while an overview is up. Drop the
// overview immediately; do not wait for the close animation.
inline bool isScreensaverWindow(const PHLWINDOW& window) {
    if (!window)
        return false;
    return window->metadata().appID() == "org.omarchy.screensaver" || window->metadata().initialAppID() == "org.omarchy.screensaver";
}

inline bool shouldShowOverviewWindow(Search::CSession& S, const PHLWINDOW& window) {
    // Z9r5: a window hidden for a dock flight is the proxy's alone -- drawing
    // its tile too would be the double image the spec forbids.
    if (window && window->isHidden())
        return false;

    const auto WINDOW = getOverviewWindowToShow(window);

    if (!WINDOW)
        return false;

    if (SearchBackend::isOverviewSushiWindow(WINDOW->metadata().appID(), WINDOW->backend().pid()))
        return false;

    if (!validMapped(WINDOW))
        return false;

    if (Hyprdrive::Compat::pinned(WINDOW) && WINDOW->isFloating())
        return false;

    return overviewMembershipMatches(S, WINDOW);
}

// THE TILE PREDICATE. A tile is on screen if the membership gate admits it OR
// the grid has promoted it, and BOTH the render and the hit-test ask exactly
// this question -- which is the whole point of the function existing.
//
// They used to ask different ones. The render drew a window when
// `PROMOTED || shouldShowOverviewWindow(window)`; windowAtOverviewPoint asked
// the gate alone. So for as long as a promoted or releasing tile was drawn it
// took no press: the click fell THROUGH it to the workspace CARD underneath and
// switched desktops, which is the user's "the click took me to an empty
// desktop". Measured with the render-list shadow -- 48 RENDER-UNCLICK lines in
// one soak, a drawn tile's own centre hit-testing to another window or to
// nothing at all. B1 says render, hit-test and drag all place a tile through one
// getOverviewWindowBox; this is the same rule applied one step earlier, to
// whether the tile is there at all.
//
// `promoted` hands back WHICH half admitted it, because the render needs that
// anyway (it decides the clip box and suppresses the per-card offset) and asking
// twice is how the two answers drift apart again.
//
// On side effects: overviewGridPromoted arms and clocks the release, and the
// hit-test reaches it now. That is not a new class of call -- the very next line
// of every one of these loops calls getOverviewWindowBox, which has always
// called overviewGridReleasing unconditionally -- and the release clock is
// idempotent within a frame by construction (GridLayout.hpp).
inline bool overviewTileShown(Search::CSession& S, const PHLWINDOW& window, PHLMONITOR monitor, bool* promoted = nullptr) {
    const bool PROMOTED = overviewGridPromoted(S, window, monitor);
    if (promoted)
        *promoted = PROMOTED;

    return PROMOTED || shouldShowOverviewWindow(S, window);
}

// THE MINI PREDICATE. A strip mini answers a DIFFERENT question from a tile:
// not "is this window drawn on this card" but "does this window LIVE on this
// desktop". The two were the same question for as long as a card's render list
// only ever held its own windows, and X58(a)'s homeless promoted window
// (redrawAll) is what breaks the tie: it is listed under the ACTIVE card
// because that is where its TILE is laid out, and drawing its mini there too
// would put a window on a desktop it is not on -- the user report 46bccac
// closed. HOME is the same rule that decides its slot, asked one more time.
inline bool overviewStripMiniShown(Search::CSession& S, const PHLWINDOW& window, const PHLWORKSPACE& workspace) {
    if (!workspace || !shouldShowOverviewWindow(S, window))
        return false;

    return overviewGridHomeWorkspace(window) == Hyprdrive::Compat::id(workspace);
}

inline bool shouldShowPinnedFloatingOverviewWindow(const PHLWINDOW& window) {
    const auto WINDOW = getOverviewWindowToShow(window);

    if (!validMapped(WINDOW))
        return false;

    if (!Hyprdrive::Compat::pinned(WINDOW) || !WINDOW->isFloating())
        return false;

    return true;
}

inline bool surfaceTreeHasFrameCallbacks(SP<CWLSurfaceResource> surface) {
    if (!surface)
        return false;

    bool hasCallbacks = false;
    surface->breadthfirst(
        [&hasCallbacks](SP<CWLSurfaceResource> child, const Vector2D&, void*) {
            if (!child || child->m_current.callbacks.empty())
                return;

            hasCallbacks = true;
        },
        nullptr);

    return hasCallbacks;
}

inline void surfaceTreePresent(SP<CWLSurfaceResource> surface, PHLMONITOR monitor, const Time::steady_tp& now) {
    if (!surface)
        return;

    std::pair<PHLMONITOR, Time::steady_tp> data = {monitor, now};
    surface->breadthfirst([](SP<CWLSurfaceResource> child, const Vector2D&, void* data) {
        if (!child)
            return;

        const auto [MONITOR, NOW] = *sc<std::pair<PHLMONITOR, Time::steady_tp>*>(data);
        child->presentFeedback(NOW, MONITOR, false);
    }, &data);
}

inline bool windowHasOverviewAnimation(const PHLWINDOW& window) {
    if (!window)
        return false;

    return window->positionAnimation()->isBeingAnimated() || window->sizeAnimation()->isBeingAnimated() || window->alpha().isBeingAnimated() ||
        (Hyprdrive::Priv::borderGradient(window) && (Hyprdrive::Priv::borderGradient(window)->m_fadeProgress->isBeingAnimated() ||
                                                     Hyprdrive::Priv::borderGradient(window)->m_angleProgress->isBeingAnimated())) ||
        Hyprdrive::Priv::dimPercent(*window)->isBeingAnimated() ||
        (Hyprdrive::Priv::shadowGradient(window) && Hyprdrive::Priv::shadowGradient(window)->m_fadeProgress->isBeingAnimated());
}

inline bool layerHasOverviewAnimation(const PHLLS& layer) {
    if (!Desktop::View::validMapped(layer))
        return false;

    return layer->positionAnimation()->isBeingAnimated() || layer->sizeAnimation()->isBeingAnimated() || layer->m_alpha.isBeingAnimated();
}

// Workspace thumbnail strip, OVERVIEW_CPP_SPEC §5 D'4 + E. A row of mini
// workspace previews along the top of the focused workspace card. It exists
// because at scale 0.82 the neighbour cards are ~180px slivers: there was
// nothing on screen to aim a drag at, and nowhere for D'4's post-drop preview
// to appear. Minis are real windows rendered small; spec §6 exempts them from
// frost, so this does not reopen section C.
// Memoised per output per drawn frame for the reason the mission-control
// getters above are: overviewStripStackL asks for this THREE times, the grid
// asks for that stack on every box it places, and each ask is two string-keyed
// config probes. Same one-frame ceiling on a `hyprctl reload`.
// The two ceilings above (see the clamp below). The share of the LEFTOVER the
// band may take once the search chrome has been paid for -- 0.40 keeps the grid
// on the long side of the split, which is what makes a preview beat a strip cell
// on the panel this was reported on. The slack is what the stack costs beyond
// the band itself: panelPad - panelPad + dock pad, i.e. the `+8` in
// overviewStripStackL once the algebra is done.
inline constexpr float OVERVIEW_STRIP_MAX_AVAIL_FRAC = 0.40F;
inline constexpr float OVERVIEW_STRIP_STACK_SLACKL   = 8.F;

// The band's ceiling with the LEFTOVER term left out, which is what breaks the
// cycle the two ceilings would otherwise make: the full height below shrinks the
// strip by how much room the results band took, so a results budget that then
// sized itself against the LIVE strip would feed its own growth -- band up,
// strip down, leftover up, band up again. overviewResultsBandTarget asks this
// one instead, and it depends on nothing the band can move.
inline float overviewStripBandCeilingL(PHLMONITOR monitor) {
    if (!monitor || !Hyprdrive::Config::getStrip())
        return 0.F;

    const float H = sc<float>(Hyprdrive::Config::getStripHeight());
    if (H <= 1.F)
        return 0.F;

    // strip_height is px at the 2160 reference (UiScale.hpp); the screen share
    // stays the ceiling over that.
    return std::min(H * overviewUiL(monitor), sc<float>(monitor->m_size.y) * sc<float>(Hyprdrive::Config::getStripMaxScreenPct()) / 100.F);
}

inline float overviewStripLogicalHeight(Search::CSession& S, PHLMONITOR monitor) {
    if (!monitor)
        return 0.F;

    struct SBandMemo {
        MONITORID id     = MONITOR_INVALID;
        uint64_t  frame  = 0;
        double    monH   = 0.0;
        float     chrome = 0.F; // search row + results band: the band shrinks under them
        float     value  = 0.F;
        bool      filled = false;
    };

    static std::array<SBandMemo, 4> MEMOS;
    static size_t                   next = 0;

    // The search chrome above the strip, read straight off the publish rather
    // than through overviewSearchLogicalHeight/overviewResultsLogicalHeight --
    // both are declared below this point, and this is the same two fields.
    const auto& PUB    = S.layoutOn(monitor->m_id);
    const float CHROME = std::max(0.F, PUB.rowL) + std::max(0.F, PUB.bandH);

    const uint64_t FRAME = overviewFrameOn(monitor);
    for (const auto& MEMO : MEMOS) {
        if (MEMO.filled && MEMO.id == monitor->m_id && MEMO.frame == FRAME && MEMO.monH == monitor->m_size.y && MEMO.chrome == CHROME)
            return MEMO.value;
    }

    float value = 0.F;
    if (Hyprdrive::Config::getStrip()) {
        const float H    = sc<float>(Hyprdrive::Config::getStripHeight());
        const float MONH = sc<float>(monitor->m_size.y);
        value            = H > 1.F ? H : 0.F;

        // A CEILING, not a cliff. This used to read `H < monH/2 ? H : 0`, which
        // answered a strip configured too tall by switching the strip OFF -- the
        // one outcome nobody asks for. Clamp instead.
        //
        // The ceiling itself is the user's (2026-09-22): a strip cell must never
        // be bigger than the window previews underneath it, and on a 900px panel
        // the stock 260 made one strip cell (166px) taller than the grid's whole
        // remaining height (146px). It is a share of the screen, so it means the
        // same thing on every panel.
        if (value > 1.F) {
            value = overviewStripBandCeilingL(monitor);

            // ...and a second ceiling for when the results panel is up, which is
            // exactly when the grid is starved: the band may take only a share of
            // what is left after the search chrome. Rides the results band's own
            // ease, so the strip gives its room up in step with the panel that
            // took it rather than snapping a frame later.
            // ...and only while there ARE previews. With nothing matched the
            // grid is empty, the panel has taken the room on purpose, and
            // clamping the strip here would shrink it to protect tiles that do
            // not exist.
            const float AVAIL = MONH - CHROME - overviewMissionControlGap(monitor) - OVERVIEW_STRIP_STACK_SLACKL * overviewUiL(monitor);
            if (PUB.gridTiles > 0 && AVAIL > 1.F)
                value = std::min(value, AVAIL * OVERVIEW_STRIP_MAX_AVAIL_FRAC);

            value = std::max(0.F, value);
        }
    }

    auto& slot  = MEMOS[next];
    next        = (next + 1) % MEMOS.size();
    slot.id     = monitor->m_id;
    slot.frame  = FRAME;
    slot.monH   = monitor->m_size.y;
    slot.chrome = CHROME;
    slot.value  = value;
    slot.filled = true;

    return value;
}

// Strip cells sit in the reserved band with this pad on every side. The panel
// around them is a fixed 10px (same as the reference). The empty space between
// the search pill and that panel is the chrome gap the grid must match below
// the strip -- otherwise the leftover band + mission-control gap reads as a
// hole between the strip and the windows.
inline constexpr float OVERVIEW_STRIP_BAND_PAD_FRAC = 0.18F;
inline constexpr float OVERVIEW_STRIP_PANELPADL     = 10.F;

// The spacing above, at THIS monitor's proportions (UiScale.hpp): the plate's
// padding, the strip's cell gap (strip_gap is px at the 2160 reference) and the
// pad under a docked pill all follow the space factor.
inline float overviewStripPanelPadL(const PHLMONITOR& monitor) {
    return OVERVIEW_STRIP_PANELPADL * overviewUiL(monitor);
}
inline float overviewStripGapL(const PHLMONITOR& monitor) {
    return sc<float>(Hyprdrive::Config::getStripGap()) * overviewUiL(monitor);
}
inline float overviewSearchDockPadL(const PHLMONITOR& monitor) {
    return OVERVIEW_SEARCH_DOCKPADL * overviewUiL(monitor);
}
// The search row at rest: the pill at the type factor, its two margins at the
// space factor -- 48 + 8 + 8 = 64 at the reference.
inline float overviewSearchRowRestL(const PHLMONITOR& monitor) {
    return OVERVIEW_PILL_HL * overviewUiT(monitor) + (OVERVIEW_SEARCH_ROWHL - OVERVIEW_PILL_HL) * overviewUiL(monitor);
}

inline float overviewStripPadL(Search::CSession& S, PHLMONITOR monitor) {
    return overviewStripLogicalHeight(S, monitor) * OVERVIEW_STRIP_BAND_PAD_FRAC;
}

inline float overviewChromeGapL(Search::CSession& S, PHLMONITOR monitor) {
    const float PAD = overviewStripPadL(S, monitor);
    return std::max(0.F, PAD - overviewStripPanelPadL(monitor) + overviewSearchDockPadL(monitor));
}

// Search/results, then the drawn strip panel, then one chrome gap. The grid
// starts immediately after this; it must not also add mission_control_gap.
inline float overviewStripStackL(Search::CSession& S, PHLMONITOR monitor) {
    const float BAND = overviewStripLogicalHeight(S, monitor);
    if (BAND <= 0.F)
        return 0.F;

    // The plate as the strip step measured it, when there is one. The band is a
    // reservation and the plate is usually shorter; stacking on the band leaves
    // the difference as a hole the user reads as "the windows sit too low".
    if (monitor) {
        if (const float PLATE = S.layoutOn(monitor->m_id).stripPlateL; PLATE > 0.F)
            return PLATE + overviewChromeGapL(S, monitor);
    }

    const float PAD   = overviewStripPadL(S, monitor);
    const float CELLH = std::max(0.F, BAND - 2.F * PAD);
    return PAD + CELLH + overviewStripPanelPadL(monitor) + overviewChromeGapL(S, monitor);
}

// X10 + the pill row's published height. OVERVIEW_SEARCH_ROWHL and the value
// itself live in SearchSession.hpp: the row is written by the search render step
// from the pill's ACTUAL landed foot, so it is part of the published layout and
// not a free-standing global.
inline float overviewSearchLogicalHeight(Search::CSession& S, PHLMONITOR monitor) {
    return monitor ? S.layoutOn(monitor->m_id).rowL : 0.F;
}

// X50: how far down the monitor the top chrome reaches, in logical global px.
// The WORK AREA is no help: measured 2026-08-06, the rice's bar sets no
// exclusive zone -- `hyprctl monitors` reports reserved [0,0,0,0] while
// `quickshell:bar` occupies the top 63px -- so a dock target read from
// workArea() puts the pill UNDER the bar, which this pass draws after the whole
// overview. That is X10's occlusion finding reached from the other side, and it
// is what the first X50 build did.
// Only WIDE surfaces pinned to the monitor's top edge count: the same rice puts
// 250px screenCorners up there, and docking below one of those is a 23px move.
//
// A bar is CHROME: something the pointer can use. A click-through surface up
// there is decoration, however big -- Serpantinum's voice glow is a full-width
// top layer 200px taller than its bar with an empty input region, and counting
// it striped a quarter of the screen 'hover to exit scratchpad' (owner, fedora,
// 2026-12-16). And a bar floated off the edge by a margin (the same shell's
// sits 4px down) is still the bar pinned to the top.
constexpr float TOP_CHROME_SLACKL = 16.F; // a bar's own top margin, at most

inline bool isTopChromeLayer(const PHLLS& ls, const PHLMONITOR& monitor) {
    if (!monitor || !Desktop::View::validMapped(ls))
        return false;
    const auto& GEOM = ls->m_geometry;
    if (sc<float>(GEOM.w) < sc<float>(monitor->m_size.x) * 0.5F || sc<float>(GEOM.h) > sc<float>(monitor->m_size.y) / 3.F)
        return false;
    if (sc<float>(GEOM.y) > sc<float>(monitor->m_position.y) + TOP_CHROME_SLACKL)
        return false;
    const auto WLS  = ls->wlSurface();
    const auto SURF = WLS ? WLS->resource() : nullptr;
    // An unset input region is infinite, and 0.56 keeps that as a flag over an
    // EMPTY region: the flag first, or every ordinary bar reads click-through.
    return !SURF || SURF->m_current.inputIsInfinite || !SURF->m_current.input.empty();
}

inline float overviewTopChromeBottomL(PHLMONITOR monitor) {
    if (!monitor)
        return 0.F;

    float bottom = sc<float>(monitor->m_position.y);
    for (const auto LEVEL : {ZWLR_LAYER_SHELL_V1_LAYER_TOP, ZWLR_LAYER_SHELL_V1_LAYER_OVERLAY}) {
        for (auto const& lsRef : monitor->m_layerSurfaceLayers[LEVEL]) {
            const auto LS = lsRef.lock();
            if (isTopChromeLayer(LS, monitor))
                bottom = std::max(bottom, sc<float>(LS->m_geometry.y + LS->m_geometry.h));
        }
    }

    return bottom;
}

} // namespace OvInternal
#include "SearchBand.hpp"
namespace OvInternal {

// The axis helpers. They used to be defined at the bottom of this file with a
// forward declaration up here, because getOverviewWindowBox needs them; as
// one-line forwarders they can simply be defined where they are first needed.
inline Vector2D axisOffsetVector(float offset, Hyprdrive::Config::ELayout layout) {
    return OvGeom::axisOffsetVector(offset, axisOf(layout));
}

inline float axisValue(const Vector2D& vector, Hyprdrive::Config::ELayout layout) {
    return OvGeom::axisValue(vector, axisOf(layout));
}

inline float axisSize(const Vector2D& size, Hyprdrive::Config::ELayout layout) {
    return OvGeom::axisSize(size, axisOf(layout));
}

// THE transform, and the reason B1 holds: render, hit-test and drag all place a
// tile by calling this. The arithmetic itself is OverviewGeometry's and is
// unit-tested in tests/unit/geometry_test.cpp; what stays here is the monitor
// lookup, so no call site had to learn a new vocabulary.
inline CBox getOverviewBox(CBox box, PHLMONITOR monitor, float scale, const Vector2D& viewOffset, float offset, Hyprdrive::Config::ELayout layout,
                           bool round = true) {
    return OvGeom::overviewBox(box, viewportOf(monitor, scale), scale, viewOffset, offset, axisOf(layout), round);
}

inline CBox getOverviewGlobalBox(CBox globalBox, PHLMONITOR monitor, float scale, const Vector2D& viewOffset, float offset, Hyprdrive::Config::ELayout layout,
                                 bool round = true) {
    return OvGeom::overviewGlobalBox(globalBox, viewportOf(monitor, scale), scale, viewOffset, offset, axisOf(layout), round);
}

// X22: the top chrome -- search pill, results panel, workspace strip -- is
// STATIC SCREEN FURNITURE. It goes through the SAME transform as the cards but
// with a zero view offset, so it keeps the open/close scale (and with it the
// inset from the monitor's top edge that keeps it clear of the layer-shell bar
// -- X10's occlusion finding stands) while refusing to pan with the desktops.
inline const Vector2D OVERVIEW_CHROME_NO_PAN = {};

// The pair overviewGridSlot answers with. A single if-init-statement can only
// declare one thing, and both halves are needed inside the branch.
struct SGridSlot {
    CBox slot;
    bool promoted = false;
};

inline float getWorkspaceRenderedPitch(PHLMONITOR monitor, float scale, Hyprdrive::Config::ELayout layout);

// A CARD'S GRID, PUSHED TOWARD THE CENTRE CARD (user, 2026-09-30): only the
// inner edge of a neighbouring card is on screen, so its grid is aligned to that
// edge (a gap in) instead of centred, and its windows are in reach. The push is
// scaled by how far the card is off centre RIGHT NOW -- its offset minus the
// animated pan, over the card pitch -- so a card sliding in eases from pushed to
// centred and nothing jumps at a keypress. `slot` is the card's own grid slot.
inline CBox overviewCardGridPush(Search::CSession& S, CBox slot, const PHLWORKSPACE& workspace, PHLMONITOR monitor, float scale, const Vector2D& viewOffset, float offset,
                                 Hyprdrive::Config::ELayout layout) {
    const bool   HORIZ = layout == Hyprdrive::Config::ELayout::HORIZONTAL;
    const double MS    = std::max(monitor->m_scale, 0.01F);
    const double PITCH = getWorkspaceRenderedPitch(monitor, scale, layout);
    const double D     = offset - (HORIZ ? viewOffset.x : viewOffset.y) * scale * MS;
    const double T     = PITCH > 1.0 ? std::clamp(std::abs(D) / PITCH, 0.0, 1.0) : 0.0;
    if (T < 0.001)
        return slot;

    double lo = 1e18, hi = -1e18;
    for (const auto& W : overviewMainGridWindows(S, workspace, monitor)) {
        if (CBox b; overviewGridLayout(S, workspace, monitor, W, b)) {
            lo = std::min(lo, HORIZ ? b.x : b.y);
            hi = std::max(hi, HORIZ ? b.x + b.w : b.y + b.h);
        }
    }
    if (!(lo < hi))
        return slot;

    constexpr double EDGE  = 24.0; // logical px in from the card's edge
    const double     START = HORIZ ? monitor->m_position.x : monitor->m_position.y;
    const double     END   = START + (HORIZ ? monitor->m_size.x : monitor->m_size.y);
    const double     SHIFT = (D > 0.0 ? (START + EDGE) - lo : (END - EDGE) - hi) * T;
    if (HORIZ)
        slot.x += SHIFT;
    else
        slot.y += SHIFT;
    return slot;
}

// THE BOX A WINDOW HAS ON ITS OWN CARD, while that card is a neighbour of the
// active one: its slot in that card's grid, pushed toward the centre card
// (pre-transform, logical; the card's offset is applied by the transform). The
// steady path below draws exactly this, and the search hand-off (promotion
// out of it, release back into it) is measured against it -- it is ONE
// function so the two can never disagree again.
inline bool overviewHomeCardSlot(Search::CSession& S, const PHLWINDOW& window, PHLMONITOR monitor, float scale, const Vector2D& viewOffset, float offset,
                                 Hyprdrive::Config::ELayout layout, CBox& out) {
    const auto HOME = window ? window->m_workspace : nullptr;
    if (!(overviewMissionControlOn() && S.query.text.empty() && HOME && !Hyprdrive::Compat::isSpecial(HOME.get()) && monitor->m_activeWorkspace && HOME != monitor->m_activeWorkspace &&
          HOME->m_monitor == monitor))
        return false;
    CBox slot;
    if (!overviewGridLayout(S, HOME, monitor, window, slot))
        return false;
    out = overviewCardGridPush(S, slot, HOME, monitor, scale, viewOffset, offset, layout);
    return true;
}

// A card offset (rendered px along the strip's axis) said in logical px, the
// unit of the boxes the grid eases: the transform scales by overview scale x
// monitor scale before it adds the offset, so this is the same translation.
inline Vector2D overviewCardShift(PHLMONITOR monitor, float scale, float offset, Hyprdrive::Config::ELayout layout) {
    if (const float UNIT = scale * std::max(monitor->m_scale, 0.01F); UNIT > 0.01F && std::abs(offset) > 0.01F)
        return axisOffsetVector(offset / UNIT, layout);
    return {};
}

inline CBox getOverviewWindowBox(Search::CSession& S, const PHLWINDOW& window, PHLMONITOR monitor, float scale, const Vector2D& viewOffset, float offset, Hyprdrive::Config::ELayout layout,
                                 bool round = true, const CBox* geometryOverride = nullptr) {
    if (!window)
        return {};

    // OVERVIEW_CPP_SPEC 13.5 X17. geometryOverride lets a caller push a SNAPSHOT
    // of a window's desktop geometry through the grid transform below. Everything
    // the user can see or hit goes through this function; anything that maps raw
    // desktop geometry itself lands somewhere the tile is not.
    auto geometry = geometryOverride ? *geometryOverride : window->geometricBox(Desktop::View::IGeometric::GEOMETRIC_CURRENT);

    // F3-b outbound. It has just stopped matching, so it owns no slot and
    // overviewGridSlot says no, but it is still drawn on the active card for one
    // release. It travels to the box its OWN CARD draws it at -- the slot in
    // that card's grid when the card wears one (overviewHomeCardSlot), else its
    // real rect -- at the card's offset (overviewCardShift), asked again every
    // frame so a card that is itself moving is followed (GridReflowModel.hpp
    // follows()). The frame the release expires then draws the identical box
    // down the ordinary path below and the handover is invisible.
    //
    // It aimed at the real rect even when the card wears a grid (owner,
    // 2026-11-26, a 4K recording at 60 fps: the released window flew to a big
    // card past the right edge -- its scrolling-layout column on desktop 2 --
    // and the next frame it was a small thumbnail in desktop 2's grid: "snaps
    // into where it's visible on desktop 2 instead of smoothly going there").
    //
    // `exiting` picks the house accel curve: an exit accelerates (Apple
    // motion law, user law). See gridReflowEase for the measurement.
    if (overviewGridReleasing(S, window, monitor)) {
        const Vector2D SHIFT = overviewCardShift(monitor, scale, offset, layout);
        CBox           home  = geometry;
        if (CBox slot; overviewHomeCardSlot(S, window, monitor, scale, viewOffset, offset, layout, slot))
            home = slot;

        Vector2D   shift;
        const CBox EASED = gridReflowBox(monitor, window, Hyprdrive::GridReflow::handoffHome(home, SHIFT), nullptr, false, true, SHIFT, nullptr, &shift);
        geometry         = Hyprdrive::GridReflow::handoffGeometry(geometry, EASED, shift, overviewGridProgress(scale));
        offset           = 0.F;
    } else if (SGridSlot hit; overviewGridSlot(S, window, monitor, hit.slot, &hit.promoted)) {
        // The B2 answer comes back OUT of the slot lookup. It used to be asked
        // for again here, which re-walked the promotable test and re-armed the
        // release map for a value the line above had already settled.
        const CBox& slot     = hit.slot;
        const bool  PROMOTED = hit.promoted;

        // F3-b-i: a promoted tile enters from the place it is DRAWN on its own
        // desktop's card -- the box the frame before drew it at
        // (gridLastHomeDrawn), card offset included. It used to enter from its
        // NEW slot carried over to that card, a tile of the wrong size in the
        // wrong place there, so the first promoted frame jumped. With no such
        // frame (it was not drawn: filtered out, or its card culled) the old
        // seed stands; it is not on screen to jump from.
        CBox            enterFrom;
        Vector2D        enterShift;
        const CBox*     enterPtr      = nullptr;
        const Vector2D* enterShiftPtr = nullptr;
        if (PROMOTED) {
            if (CBox drawn; gridLastHomeDrawn(window, monitor, drawn, enterShift)) {
                enterFrom     = Hyprdrive::GridReflow::handoffHome(drawn, enterShift);
                enterPtr      = &enterFrom;
                enterShiftPtr = &enterShift;
            } else if (std::abs(offset) > 0.01F) {
                if (const float UNIT = scale * std::max(monitor->m_scale, 0.01F); UNIT > 0.01F) {
                    enterFrom = slot;
                    enterFrom.translate(axisOffsetVector(offset / UNIT, layout));
                    enterPtr = &enterFrom;
                }
            }
        }

        // The card that just became active is still sliding in: keep its grid
        // pushed by how far off centre it still is (overviewCardGridPush), or
        // its windows would jump to the centre at the keypress.
        CBox placed = slot;
        if (!PROMOTED && S.query.text.empty() && window->m_workspace)
            placed = overviewCardGridPush(S, slot, window->m_workspace, monitor, scale, viewOffset, offset, layout);
        Vector2D   shift;
        const CBox EASED = gridReflowBox(monitor, window, placed, enterPtr, PROMOTED, false, {}, enterShiftPtr, &shift);
        geometry         = Hyprdrive::GridReflow::handoffGeometry(geometry, EASED, shift, overviewGridProgress(scale));

        // The active card sits at offset 0. A promoted tile must ignore the
        // caller's per-workspace offset or it lands off-screen beside it.
        if (PROMOTED)
            offset = 0.F;
    } else if (const auto HOME = window->m_workspace; overviewMissionControlOn() && S.query.text.empty() && HOME && !Hyprdrive::Compat::isSpecial(HOME) &&
               monitor->m_activeWorkspace && HOME != monitor->m_activeWorkspace && HOME->m_monitor == monitor) {
        // THE NEIGHBOURING CARDS WEAR THE SAME GRID (user, 2026-09-30). Only the
        // active card's windows were laid out as a grid under the strip; the
        // cards beside it showed their desktops' raw layout, so stepping to one
        // with the keyboard reshaped every window as the grid moved onto it --
        // a shrink the motion blur then smeared across the pan. Each card now
        // solves its own grid, the same way and under the same chrome, and just
        // rides its card offset: a desktop switch only slides.
        if (CBox slot; overviewHomeCardSlot(S, window, monitor, scale, viewOffset, offset, layout, slot)) {
            gridNoteHomeDrawn(window, monitor, slot, overviewCardShift(monitor, scale, offset, layout));
            geometry = Hyprdrive::Motion::lerp(geometry, slot, overviewGridProgress(scale));
        }
    }

    return getOverviewGlobalBox(geometry, monitor, scale, viewOffset, offset, layout, round);
}

inline CBox getOverviewDragWindowBox(Search::CSession& S, const PHLWINDOW& window, PHLMONITOR monitor, float scale, const Vector2D& viewOffset, float offset, Hyprdrive::Config::ELayout layout,
                                     bool round = true) {
    if (!window)
        return {};

    const auto TARGET = window->layoutTarget();
    if (window->grouping().group() && TARGET)
        return getOverviewGlobalBox(TARGET->position(), monitor, scale, viewOffset, offset, layout, round);

    return getOverviewWindowBox(S, window, monitor, scale, viewOffset, offset, layout, round);
}

inline float overviewPointDistanceSqToBox(const Vector2D& point, const CBox& box) {
    return OvGeom::pointDistanceSqToBox(point, box);
}

inline Vector2D getOverviewMousePosLocal(PHLMONITOR monitor) {
    if (!monitor)
        return {};

    return (g_pInputManager->getMouseCoordsInternal() - monitor->m_position) * monitor->m_scale;
}

inline bool isOverviewPointerOnMonitor(PHLMONITOR monitor) {
    const auto overview = monitor ? scrollOverviewAt(g_pInputManager->getMouseCoordsInternal()) : SP<IOverview>{};
    return overview && overview->pMonitor.lock() == monitor;
}

inline CBox getOverviewWorkspaceBox(PHLMONITOR monitor, float scale, const Vector2D& viewOffset, float offset, Hyprdrive::Config::ELayout layout) {
    return OvGeom::overviewWorkspaceBox(viewportOf(monitor, scale), scale, viewOffset, offset, axisOf(layout));
}

inline CBox getWorkspaceGlobalBox(PHLWORKSPACE workspace, PHLMONITOR fallbackMonitor) {
    const auto MONITOR = workspace && workspace->m_monitor ? workspace->m_monitor.lock() : fallbackMonitor;
    if (!MONITOR)
        return {};

    return {MONITOR->m_position, MONITOR->m_size};
}

inline CBox centerBoxInWorkspace(CBox box, PHLWORKSPACE workspace, PHLMONITOR fallbackMonitor) {
    return OvGeom::centerBoxIn(box, getWorkspaceGlobalBox(workspace, fallbackMonitor));
}

inline CBox clampBoxToWorkspace(CBox box, PHLWORKSPACE workspace, PHLMONITOR fallbackMonitor, float margin = 0.F) {
    return OvGeom::clampBoxTo(box, getWorkspaceGlobalBox(workspace, fallbackMonitor), margin);
}

inline CBox resizedOverviewBoxFromCorner(const CBox& originalBox, const Vector2D& delta, Layout::eRectCorner corner, const Vector2D& minSizePx,
                                         const std::optional<Vector2D>& maxSizePx) {
    return OvGeom::resizedBoxFromCorner(originalBox, delta, sc<uint8_t>(corner), minSizePx, maxSizePx);
}

inline CBox clampResizedOverviewBoxToWorkspace(const CBox& box, const CBox& workspaceBox, Layout::eRectCorner corner, float marginPx) {
    return OvGeom::clampResizedBoxTo(box, workspaceBox, sc<uint8_t>(corner), marginPx);
}

inline bool overviewBoxIntersectsMonitor(const CBox& box, PHLMONITOR monitor) {
    return monitor && OvGeom::boxIntersectsViewport(box, viewportOf(monitor));
}

inline bool overviewBoxFullyVisibleOnMonitor(const CBox& box, PHLMONITOR monitor) {
    return monitor && OvGeom::boxFullyVisibleInViewport(box, viewportOf(monitor));
}

inline double overviewBoxIntersectionArea(const CBox& a, const CBox& b) {
    return OvGeom::boxIntersectionArea(a, b);
}

inline double overviewBoxArea(const CBox& box) {
    return OvGeom::boxArea(box);
}

inline double overviewBoxCenterDistanceSquared(const CBox& a, const CBox& b) {
    return OvGeom::boxCenterDistanceSquared(a, b);
}

inline CBox getPinnedFloatingOverviewWindowBox(PHLMONITOR monitor, const PHLWINDOW& window, float targetOverviewScale, float animationProgress, float* renderScale) {
    if (!monitor || !window) {
        if (renderScale)
            *renderScale = 1.F;
        return {};
    }

    const auto MONITORSCALE = monitor->m_scale;
    const auto WINDOWSIZE   = window->size(Desktop::View::IGeometric::GEOMETRIC_CURRENT) * MONITORSCALE;
    if (WINDOWSIZE.x <= 0 || WINDOWSIZE.y <= 0) {
        if (renderScale)
            *renderScale = 1.F;
        return {};
    }

    const CBox WINDOWBOX = {(window->position(Desktop::View::IGeometric::GEOMETRIC_CURRENT) - monitor->m_position) * MONITORSCALE, WINDOWSIZE};
    const auto MONITORW  = sc<float>(monitor->m_size.x * MONITORSCALE);
    const auto MONITORH  = sc<float>(monitor->m_size.y * MONITORSCALE);

    const std::array<CBox, 4> QUADRANTS = {
        CBox{0.F, 0.F, MONITORW / 2.F, MONITORH / 2.F},
        CBox{MONITORW / 2.F, 0.F, MONITORW / 2.F, MONITORH / 2.F},
        CBox{0.F, MONITORH / 2.F, MONITORW / 2.F, MONITORH / 2.F},
        CBox{MONITORW / 2.F, MONITORH / 2.F, MONITORW / 2.F, MONITORH / 2.F},
    };

    size_t bestQuadrant = 0;
    double bestArea     = -1.0;
    for (size_t i = 0; i < QUADRANTS.size(); ++i) {
        const auto AREA = overviewBoxIntersectionArea(WINDOWBOX, QUADRANTS[i]);
        if (AREA <= bestArea)
            continue;

        bestQuadrant = i;
        bestArea     = AREA;
    }

    const bool RIGHT  = bestQuadrant == 1 || bestQuadrant == 3;
    const bool BOTTOM = bestQuadrant == 2 || bestQuadrant == 3;

    const auto FULLBOX = monitor->logicalBox();
    const auto WORKBOX = monitor->logicalBoxMinusReserved();

    const float RESERVEDLEFT   = std::max(0.F, sc<float>(WORKBOX.x - FULLBOX.x)) * MONITORSCALE;
    const float RESERVEDTOP    = std::max(0.F, sc<float>(WORKBOX.y - FULLBOX.y)) * MONITORSCALE;
    const float RESERVEDRIGHT  = std::max(0.F, sc<float>((FULLBOX.x + FULLBOX.width) - (WORKBOX.x + WORKBOX.width))) * MONITORSCALE;
    const float RESERVEDBOTTOM = std::max(0.F, sc<float>((FULLBOX.y + FULLBOX.height) - (WORKBOX.y + WORKBOX.height))) * MONITORSCALE;

    const auto WORKSPACEGAP       = sc<float>(Hyprdrive::Config::getWorkspaceGap()) * MONITORSCALE;
    const auto RESERVEDWIDTH      = RIGHT ? RESERVEDRIGHT : RESERVEDLEFT;
    const auto CALCULATEDWIDTH    = std::max(1.F, sc<float>((MONITORW - MONITORW * targetOverviewScale) / 2.F - 2.F * WORKSPACEGAP - RESERVEDWIDTH));
    const auto CALCULATEDSCALE    = CALCULATEDWIDTH / sc<float>(WINDOWSIZE.x);
    const auto WINDOWRENDERSCALE  = std::min(1.F, std::max(CALCULATEDSCALE, targetOverviewScale));
    const auto PROGRESS           = std::clamp(animationProgress, 0.F, 1.F);
    const auto CURRENTRENDERSCALE = 1.F + (WINDOWRENDERSCALE - 1.F) * PROGRESS;
    const auto TARGETWIDTH       = sc<float>(WINDOWSIZE.x) * CURRENTRENDERSCALE;
    const auto TARGETHEIGHT      = sc<float>(WINDOWSIZE.y) * CURRENTRENDERSCALE;

    if (renderScale)
        *renderScale = CURRENTRENDERSCALE;

    const float X = RIGHT ? MONITORW - TARGETWIDTH - WORKSPACEGAP - RESERVEDRIGHT : WORKSPACEGAP + RESERVEDLEFT;
    const float Y = BOTTOM ? MONITORH - TARGETHEIGHT - WORKSPACEGAP - RESERVEDBOTTOM : WORKSPACEGAP + RESERVEDTOP;

    CBox box = {{X, Y}, {TARGETWIDTH, TARGETHEIGHT}};

    box.x = WINDOWBOX.x + (box.x - WINDOWBOX.x) * PROGRESS;
    box.y = WINDOWBOX.y + (box.y - WINDOWBOX.y) * PROGRESS;
    box.round();

    return box;
}

inline std::chrono::milliseconds getOverviewIdleFrameInterval() {
    const int fps = std::clamp<int>(Hyprdrive::Config::getValue<int>("misc:render_unfocused_fps"), 1, 240);
    return std::chrono::milliseconds(std::max(1, 1000 / fps));
}

inline constexpr std::chrono::milliseconds OVERVIEW_WINDOW_FRAME_INTERVAL = std::chrono::milliseconds(33);

// ADAPTIVE PREVIEWS (user, 2026-09-19: previews should "update each window frame
// in the strip once every 2 seconds, and if it does detect a movement ... keep
// streaming the live window continuously").
//
// THE CHANGE DETECTOR IS THE CLIENT, NOT A PIXEL COMPARE. A Wayland client only
// paints when it is handed a frame callback, and when it does paint it commits
// damage -- which arrives at shouldHandleSurfaceDamage. So "poll it and see if
// it changed" is "hand it ONE callback and see whether damage comes back", and
// costs nothing: no readback, no texture copy, no comparison. Diffing the
// rendered frames would mean pulling every preview off the GPU twice a second
// to find out what the client already told us for free.
//
// A tile therefore sits in one of two states. POLLING: one frame callback every
// POLL_INTERVAL, which is the whole cost of a window nobody is watching change.
// STREAMING: frames at the usual OVERVIEW_WINDOW_FRAME_INTERVAL, entered the
// moment damage comes back.
//
// STREAMING IS HELD FOR QUIET_TIMEOUT FROM THE LAST DAMAGE, NOT FROM THE FIRST
// (user, 2026-09-19: "if there's any damage on a window it should continue
// streaming it live for 10 more seconds, during which if there's more damage it
// should continue extending its streaming time"). Every commit rewrites the
// window's lastChange, so the hold is a SLIDING ten seconds: a window that keeps
// painting -- a video, a build log, a spinner -- never falls out of streaming,
// and one that paints once is carried for ten seconds afterwards in case it was
// the first frame of something rather than the only one. Ten seconds of 33ms
// frames is the deliberate price of never showing a still of a window that is
// actually moving; the poll interval is what keeps the other tiles free.
inline constexpr std::chrono::milliseconds OVERVIEW_PREVIEW_POLL_INTERVAL = std::chrono::milliseconds(2000);
inline constexpr std::chrono::milliseconds OVERVIEW_PREVIEW_QUIET_TIMEOUT = std::chrono::milliseconds(10000);
// EVERY WINDOW IS LIVE FOR THE FIRST FEW SECONDS, whatever the poll says. Two
// cases, one rule: a window that just arrived on a desktop has to redraw at its
// new size, and a window this overview is seeing for the FIRST time is one the
// user has just opened the overview to look at -- a two-second wait would show
// them the old buffer inside the new frame. COverview is constructed fresh
// per open (main.cpp), so previewPulses starts empty and first sight is every
// window, every time the overview comes up. Longer than the dock's RETILED_MS,
// which covers only the retile itself and not a client that reflows a beat later.
inline constexpr std::chrono::milliseconds OVERVIEW_PREVIEW_MOVE_GRACE   = std::chrono::milliseconds(3000);

// How many clients may be woken in one frame once the open animation has landed.
// Two is a ramp of a few frames for a busy desktop and is invisible; waking all
// of them in one frame is the stutter this exists to avoid.
inline constexpr size_t OVERVIEW_WAKES_PER_FRAME = 2;

// How rarely a completely idle overview will still repaint itself outright.
// See realtimePreviewTimerCallback: the idle pulse sends frame callbacks
// without damaging, and this is the floor that keeps the few POLLED things on
// screen (the dock's favourites file, the trash icon's name) arriving.
inline constexpr std::chrono::milliseconds OVERVIEW_IDLE_REPAINT_FLOOR = std::chrono::milliseconds(1000);

// Card shadow + corner-rounding helpers moved to OverviewChrome.hpp
// (included at the top of this file) so the dock can use them without
// pulling this whole header. They stay in namespace OvInternal.

inline float getWorkspaceRenderedPitch(PHLMONITOR monitor, float scale, Hyprdrive::Config::ELayout layout) {
    return OvGeom::workspaceRenderedPitch(viewportOf(monitor), scale, axisOf(layout), sc<float>(Hyprdrive::Config::getWorkspaceGap()));
}

inline float getWorkspaceLogicalPitch(PHLMONITOR monitor, float scale, Hyprdrive::Config::ELayout layout) {
    return OvGeom::workspaceLogicalPitch(viewportOf(monitor), scale, axisOf(layout), sc<float>(Hyprdrive::Config::getWorkspaceGap()));
}

inline bool overviewBoxesEqual(const CBox& a, const CBox& b) {
    return OvGeom::boxesEqual(a, b);
}

inline bool moveOverviewScrollingTargetToWorkspaceEdge(const SP<Layout::ITarget>& target, int side);
inline bool moveOverviewScrollingTargetNextToWindow(const SP<Layout::ITarget>& target, const PHLWINDOW& anchor, const std::string& direction);

inline double overviewTargetDirectionDelta(const SP<Layout::ITarget>& target, const PHLWINDOW& anchor, const std::string& direction) {
    if (!target || !anchor || !anchor->layoutTarget())
        return 0.0;

    const auto TARGETCENTER = target->position().middle();
    const auto ANCHORCENTER = anchor->layoutTarget()->position().middle();

    if (direction == "l" || direction == "r")
        return TARGETCENTER.x - ANCHORCENTER.x;

    return TARGETCENTER.y - ANCHORCENTER.y;
}

inline void moveOverviewTargetOneStep(const SP<Layout::ITarget>& target, const std::string& direction) {
    if (!target || direction.empty())
        return;

    g_layoutManager->moveInDirection(target, direction, true);
}

inline Layout::Tiled::CScrollingAlgorithm* overviewScrollingAlgorithmForTarget(const SP<Layout::ITarget>& target) {
    if (!target || !target->space() || !target->space()->algorithm())
        return nullptr;

    return dc<Layout::Tiled::CScrollingAlgorithm*>(target->space()->algorithm()->m_tiled.get());
}

inline Layout::Tiled::CScrollingAlgorithm* overviewScrollingAlgorithmForWorkspace(const PHLWORKSPACE& workspace) {
    if (!workspace || !workspace->space() || !workspace->space()->algorithm())
        return nullptr;

    return dc<Layout::Tiled::CScrollingAlgorithm*>(workspace->space()->algorithm()->m_tiled.get());
}

inline bool isWorkspaceScrolling(const PHLWORKSPACE& workspace) {
    return overviewScrollingAlgorithmForWorkspace(workspace) != nullptr;
}

inline CBox getOverviewWorkspaceUsableBox(const PHLWORKSPACE& workspace, PHLMONITOR monitor, float scale, const Vector2D& viewOffset, float offset,
                                          Hyprdrive::Config::ELayout layout) {
    if (!workspace || !monitor)
        return {};

    if (const auto ALGO = overviewScrollingAlgorithmForWorkspace(workspace); ALGO && ALGO->m_scrollingData && ALGO->m_scrollingData->controller) {
        const auto USABLE = ALGO->usableArea();
        return getOverviewBox(USABLE, monitor, scale, viewOffset, offset, layout);
    }

    if (!workspace->space())
        return getOverviewWorkspaceBox(monitor, scale, viewOffset, offset, layout);

    auto USABLE = workspace->space()->workArea();
    USABLE.translate(-monitor->m_position);
    USABLE.w = std::max(USABLE.w, 1.0);
    USABLE.h = std::max(USABLE.h, 1.0);

    return getOverviewBox(USABLE, monitor, scale, viewOffset, offset, layout);
}

inline double clampOverviewScrollingOffset(Layout::Tiled::CScrollingAlgorithm* algo, double offset) {
    if (!algo || !algo->m_scrollingData)
        return offset;

    const double MAXOFFSET = std::max(0.0, algo->m_scrollingData->maxWidth() - algo->primaryViewportSize());
    return std::clamp(offset, 0.0, MAXOFFSET);
}

// A SCROLLING DESKTOP WHOSE COLUMNS FIT THE SCREEN HAS EXACTLY ONE RIGHT CAMERA:
// centred. Hyprland re-centres only when the content is STRICTLY narrower than
// the viewport (ScrollTapeController::calculateCameraOffset, `maxExtent <
// usablePrimary`), and a lone column under scrolling:fullscreen_on_one_column
// is exactly as wide as the viewport -- so whatever offset that desktop had
// when it became a single column is kept forever, and the window sits pushed
// part-way off the screen (user, 2026-09-16: "the tiling kicks part of the
// window off screen ... as if the monitor boundary was partly offscreen";
// measured: a lone 1416px foot at x=374 on a 1440px output). Several paths
// leave such an offset behind -- a tape pan or swipe on a desktop with nothing
// to scroll, a column taken out directly by the overview's drop code, a desktop
// laid out on a wider output -- so this does not chase them: it restores the
// one invariant they all break, and only where nothing can legitimately scroll.
// Returns whether it moved the camera.
inline bool normalizeFittingScrollingOffset(const PHLWORKSPACE& workspace) {
    const auto ALGO = overviewScrollingAlgorithmForWorkspace(workspace);
    if (!ALGO || !ALGO->m_scrollingData || !ALGO->m_scrollingData->controller)
        return false;

    auto& controller = *ALGO->m_scrollingData->controller;
    // A drag or an inhibitor owns the camera on purpose; leave it to them.
    if (controller.stripCount() == 0 || controller.isBeingDragged() || controller.getScrollInhibitor().isInhibited)
        return false;

    const auto   USABLE    = ALGO->usableArea();
    const double PRIMARY   = controller.getPrimary(USABLE.size());
    const double MAXEXTENT = controller.calculateMaxExtent(USABLE, Hyprdrive::Config::getValue<bool>("scrolling:fullscreen_on_one_column"));
    if (PRIMARY <= 0.0 || MAXEXTENT > PRIMARY + 0.5)
        return false; // something to scroll: every offset in range is a real position

    const double CENTRED = std::round((MAXEXTENT - PRIMARY) / 2.0);
    if (std::abs(controller.getOffset() - CENTRED) < 0.5)
        return false;

    controller.setOffset(CENTRED);
    ALGO->m_scrollingData->recalculate(true);
    return true;
}

inline bool moveOverviewScrollingTargetToWorkspaceEdge(const SP<Layout::ITarget>& target, int side) {
    if (!target || side == 0)
        return false;

    const auto ALGO = overviewScrollingAlgorithmForTarget(target);
    if (!ALGO || !ALGO->m_scrollingData)
        return false;

    const auto TDATA = ALGO->dataFor(target);
    if (!TDATA)
        return false;

    const auto SRC_COL = TDATA->column.lock();
    if (!SRC_COL)
        return false;

    const auto SRC_COL_WIDTH = SRC_COL->getColumnWidth();
    SRC_COL->remove(target);

    const int64_t INSERT_AFTER = side < 0 ? -1 : sc<int64_t>(ALGO->m_scrollingData->columns.size()) - 1;
    const auto    NEW_COL      = ALGO->m_scrollingData->add(INSERT_AFTER, SRC_COL_WIDTH);
    NEW_COL->add(TDATA);
    ALGO->m_scrollingData->centerOrFitCol(NEW_COL);
    ALGO->m_scrollingData->recalculate();
    ALGO->focusTargetUpdate(target);

    return true;
}

inline bool moveOverviewScrollingTargetNextToWindow(const SP<Layout::ITarget>& target, const PHLWINDOW& anchor, const std::string& direction) {
    if (!target || !anchor || !anchor->layoutTarget() || direction.empty())
        return false;

    const auto ALGO = overviewScrollingAlgorithmForTarget(target);
    if (!ALGO || !ALGO->m_scrollingData)
        return false;

    const auto TDATA      = ALGO->dataFor(target);
    const auto ANCHORDATA = ALGO->dataFor(anchor->layoutTarget());
    if (!TDATA || !ANCHORDATA)
        return false;

    const auto SRC_COL    = TDATA->column.lock();
    const auto ANCHOR_COL = ANCHORDATA->column.lock();
    if (!SRC_COL || !ANCHOR_COL)
        return false;

    const bool PRIMARYHORIZONTAL = ALGO->m_scrollingData->controller && ALGO->m_scrollingData->controller->isPrimaryHorizontal();
    const bool MOVINGCOLUMN      = PRIMARYHORIZONTAL ? direction == "l" || direction == "r" : direction == "u" || direction == "d";
    const bool STACKINGCOLUMN    = PRIMARYHORIZONTAL ? direction == "u" || direction == "d" : direction == "l" || direction == "r";

    if (MOVINGCOLUMN) {
        const auto SRC_COL_WIDTH = SRC_COL->getColumnWidth();
        SRC_COL->remove(target);

        const auto ANCHOR_COL_IDX = ALGO->m_scrollingData->idx(ANCHOR_COL);
        if (ANCHOR_COL_IDX < 0)
            return false;

        const bool    INSERT_BEFORE = direction == "l" || direction == "u";
        const int64_t INSERT_AFTER  = INSERT_BEFORE ? ANCHOR_COL_IDX - 1 : ANCHOR_COL_IDX;
        const auto    NEW_COL      = ALGO->m_scrollingData->add(INSERT_AFTER, SRC_COL_WIDTH);
        NEW_COL->add(TDATA);
        ALGO->m_scrollingData->centerOrFitCol(NEW_COL);
        ALGO->m_scrollingData->recalculate();
        ALGO->focusTargetUpdate(target);

        return true;
    }

    if (!STACKINGCOLUMN)
        return false;

    SRC_COL->remove(target);

    const auto ANCHOR_IDX    = ANCHOR_COL->idx(anchor->layoutTarget());
    const bool INSERT_BEFORE = direction == "l" || direction == "u";
    const int  INSERT_AFTER  = INSERT_BEFORE ? sc<int>(ANCHOR_IDX) - 1 : sc<int>(ANCHOR_IDX);
    ANCHOR_COL->add(TDATA, INSERT_AFTER);
    ALGO->m_scrollingData->centerOrFitCol(ANCHOR_COL);
    ALGO->m_scrollingData->recalculate();
    ALGO->focusTargetUpdate(target);

    return true;
}

inline void moveOverviewTargetNextToWindow(const SP<Layout::ITarget>& target, const PHLWINDOW& anchor, const std::string& direction) {
    if (!target || !anchor || direction.empty())
        return;

    if (moveOverviewScrollingTargetNextToWindow(target, anchor, direction))
        return;

    const auto PREVFALLBACK = Hyprdrive::Config::getValue<int>("binds:window_direction_monitor_fallback");
    Hyprdrive::Config::setValue("binds:window_direction_monitor_fallback", 0);
    auto restoreFallback   = Hyprutils::Utils::CScopeGuard([PREVFALLBACK] {
        Hyprdrive::Config::setValue("binds:window_direction_monitor_fallback", PREVFALLBACK);
    });

    const bool WANT_NEGATIVE = direction == "l" || direction == "u";
    const auto FORWARD       = direction;
    const auto BACKWARD      = direction == "l" ? "r" : direction == "r" ? "l" : direction == "u" ? "d" : "u";

    auto isDesiredSide = [&] {
        const auto DELTA = overviewTargetDirectionDelta(target, anchor, direction);
        return WANT_NEGATIVE ? DELTA < 0.0 : DELTA > 0.0;
    };

    for (size_t i = 0; i < 64 && isDesiredSide(); ++i) {
        const auto WORKSPACE = target->workspace();
        const auto BEFORE    = target->position();

        moveOverviewTargetOneStep(target, BACKWARD);

        if (target->workspace() != WORKSPACE || overviewBoxesEqual(BEFORE, target->position()))
            break;

        if (!isDesiredSide()) {
            moveOverviewTargetOneStep(target, FORWARD);
            return;
        }
    }

    for (size_t i = 0; i < 64 && !isDesiredSide(); ++i) {
        const auto WORKSPACE = target->workspace();
        const auto BEFORE    = target->position();

        moveOverviewTargetOneStep(target, FORWARD);

        if (target->workspace() != WORKSPACE || overviewBoxesEqual(BEFORE, target->position()))
            break;
    }
}

// X6: Hyprland's optimized blur FB is baked from the background+bottom pass, so
// it only ever holds the WALLPAPER -- never the overview backdrop, which this
// plugin draws later in its own pass. Layer-shell frost sampled from it is
// therefore stale the whole time the overview is open. Windows already dodge
// this via blockOverviewWindowBlurOptimization(); layers need the same.
// ponytail: blanket -- every top/overlay surface goes live for as long as the
// overview is open, measured +0.9pp GPU busy. If that ever matters, block only
// the surfaces whose box intersects the backdrop, or bake a second optimized FB
// that includes it instead of paying per-frame.
inline void blockOverviewLayerBlurOptimization(size_t firstElement) {
    if (!Hyprdrive::Config::getValue<bool>("plugin:hyprdrive:live_layer_frost"))
        return;

    auto& passElements = g_pHyprRenderer->context().m_pass.m_passElements;
    for (size_t i = firstElement; i < passElements.size(); ++i) {
        const auto& passElement = passElements[i];
        if (!passElement.element)
            continue;

        auto* surfacePassElement = dc<CSurfacePassElement*>(passElement.element.get());
        if (!surfacePassElement || !surfacePassElement->m_data.pLS)
            continue;

        surfacePassElement->m_data.blockBlurOptimization = true;
    }
}

inline void renderOverviewLayerLevel(PHLMONITOR monitor, uint32_t layer, const CBox& workspaceBox, float renderScale, const Time::steady_tp& now, float alpha = 1.F) {
    if (!monitor)
        return;

    bool pushedRenderHints = false;
    const bool MODULATEALPHA = alpha < 0.999F;

    for (auto const& ls : monitor->m_layerSurfaceLayers[layer]) {
        const auto LAYER = ls.lock();
        if (!Desktop::View::validMapped(LAYER))
            continue;

        if (!pushedRenderHints) {
            Render::SRenderModifData modif;
            modif.modifs.emplace_back(Render::SRenderModifData::RMOD_TYPE_SCALE, renderScale);
            modif.modifs.emplace_back(Render::SRenderModifData::RMOD_TYPE_TRANSLATE, workspaceBox.pos());

            g_pHyprRenderer->context().m_pass.add(makeUnique<CRendererHintsPassElement>(CRendererHintsPassElement::SData{.renderModif = modif}));
            pushedRenderHints = true;
        }

		auto& lsAlpha = LAYER->alpha()[Desktop::View::LS_ALPHA_FADE];
        float previousAlpha = 1.F;
        if (MODULATEALPHA && lsAlpha->value()) {
			previousAlpha = lsAlpha->value();
			lsAlpha->setValueAndWarp(previousAlpha * std::clamp(alpha, 0.F, 1.F));
		}

        g_pHyprRenderer->renderLayer(g_pHyprRenderer->context(), LAYER, monitor, now);

        if (MODULATEALPHA && lsAlpha->value())
			lsAlpha->setValueAndWarp(previousAlpha);
    }

    if (pushedRenderHints)
        g_pHyprRenderer->context().m_pass.add(makeUnique<CRendererHintsPassElement>(CRendererHintsPassElement::SData{.renderModif = Render::SRenderModifData{}}));
}

inline void focusOverviewFullscreenWindowIfActiveWorkspace(const PHLWINDOW& fullscreenWindow_, const PHLWORKSPACE& workspace, PHLMONITOR monitor) {
    const auto FULLSCREENWINDOW = getOverviewWindowToShow(fullscreenWindow_);

    if (!monitor || !workspace || workspace != monitor->m_activeWorkspace || !validMapped(FULLSCREENWINDOW) || FULLSCREENWINDOW->m_workspace != workspace)
        return;

    if (Desktop::focusState()->window() == FULLSCREENWINDOW)
        return;

    Desktop::focusState()->fullWindowFocus(FULLSCREENWINDOW, Desktop::FOCUS_REASON_DESKTOP_STATE_CHANGE, nullptr, true);
}

inline void syncWorkspaceGeometry(const PHLWORKSPACE& workspace) {
    if (!workspace || !workspace->space())
        return;

    for (const auto& targetRef : workspace->space()->targets()) {
        const auto TARGET = targetRef.lock();
        if (TARGET)
            TARGET->warpPositionSize();
    }
}

inline PHLWINDOW getOverviewFullscreenVisibilityWindow(Search::CSession& S, const PHLWORKSPACE& workspace, const PHLWINDOW& fallback) {
    const auto FULLSCREENWINDOW = workspace ? getOverviewWindowToShow(Fullscreen::controller()->getFullscreenWindow(workspace)) : PHLWINDOW{};

    if (shouldShowOverviewWindow(S, FULLSCREENWINDOW) && FULLSCREENWINDOW->m_workspace == workspace)
        return FULLSCREENWINDOW;

    return getOverviewWindowToShow(fallback);
}

// THE FULLSCREEN PATH: a fullscreen window on a non-scrolling desktop drawn,
// hit-tested, navigated and framed ON ITS OWN, its tiled neighbours skipped.
// That is exactly how such a desktop looks, so it is right when the overview
// draws a desktop as a scaled picture of itself.
//
// It is WRONG in mission control, where every window owns a grid slot --
// overviewGridWindows has no fullscreen rule, so the neighbours still got their
// slots and the skip left them as empty holes: "fullscreen apps make the other
// windows invisible" (user, 2026-09-12). Eight sites each carried their own copy
// of the test, so the mode was never asked at any of them; this is now the only
// place it is decided.
//
// The fullscreen window when that path applies; null when every window gets its
// own tile.
inline PHLWINDOW overviewFullscreenPathWindow(Search::CSession& S, const PHLWORKSPACE& workspace) {
    // The memoised read, so every overview decision in one frame answers the
    // same thing about mission control -- the grid below asks it too.
    if (!workspace || isWorkspaceScrolling(workspace) || overviewMissionControlOn())
        return nullptr;

    const auto FULLSCREENWINDOW = getOverviewWindowToShow(Fullscreen::controller()->getFullscreenWindow(workspace));
    return shouldShowOverviewWindow(S, FULLSCREENWINDOW) && FULLSCREENWINDOW->m_workspace == workspace ? FULLSCREENWINDOW : nullptr;
}

} // namespace OvInternal

// The trailing `using namespace OvInternal;` used to live here so the moved code
// needed no edits -- but at file scope in a header it leaks the whole namespace
// into every TU that includes this. Each consumer opts in for itself now (right
// after the include), so a future includer decides its own qualification.

