// Pointer and keyboard input: hit tests, drag-reorder, press, click,
// scroll, the menu's keys and clicks, and the info-poll timer.
#include "IdentityLive.hpp"
#include "DockParts.hpp"
#include "MotionCurves.hpp"
#include "Ime.hpp"

namespace Hyprdrive::Dock {
using namespace DockDetail;


void feedPointerMotion(const Vector2D& delta) {
    const auto POINT = g_pInputManager->getMouseCoordsInternal();

    for (const auto& MONITOR : State::monitorState()->monitors()) {
        if (!MONITOR)
            continue;

        auto&      R   = g_reveal[MONITOR->m_id];
        const auto BOX = MONITOR->logicalBox();

        // Pressure does not carry: leave the barrier, or the monitor, and the
        // push starts again from zero.
        // A held pointer presses nothing: its cursor is parked on the lock point.
        if (pointerHeldByClient() || !BOX.containsPoint(POINT) || POINT.y < BOX.y + BOX.h - EDGE_BAND)
            R.pressure = 0.F;
        else
            R.pressure += sc<float>(std::max(0.0, delta.y)); // only DOWNWARD motion presses a bottom edge

        // Not updateAutohide: this must also pump the frame that the flip it may
        // have just armed needs, and damageIfChanged is where that lives.
        damageIfChanged(MONITOR);
    }
}
namespace DockDetail {

// Deliberately the overview's own threshold: two drags on one screen that start
// at different distances would read as one of them being sticky.
float dragThresholdPx(PHLMONITOR monitor) {
    return Config::getDragThreshold() * std::max(monitor ? sc<float>(monitor->m_scale) : 1.F, 0.01F);
}

// The favourite slots, in draw order. Only these take part in a reorder: a
// running app that is not pinned has no stored position to move, and the
// stretch of pill it occupies means "after the last favourite" -- which is what
// size() is.
std::vector<size_t> favoriteSlots(const SLayout& layout) {
    std::vector<size_t> out;
    for (size_t i = 0; i < layout.items.size(); ++i)
        if (layout.items[i].favorite || layout.items[i].placed)
            out.emplace_back(i);
    return out;
}

std::vector<size_t> stackSlots(const SLayout& layout) {
    std::vector<size_t> out;
    for (size_t i = 0; i < layout.items.size(); ++i)
        if (layout.items[i].stack && !layout.items[i].placeholder)
            out.emplace_back(i);
    return out;
}

bool draggingStack() {
    return g_dockDrag.drag && !g_dockDrag.drag->stackPath.empty();
}

int caretIndex() {
    return g_dockDrag.drag && g_dockDrag.drag->live ? g_dockDrag.drag->insert : g_dockDrag.foreignInsert;
}

// V3. The dragged icon's box THIS FRAME: the cell it came out of, carried to
// where the pointer is and clamped to the monitor so it cannot be dragged off
// the screen edge and become impossible to see coming back.
CBox ghostBoxAt(PHLMONITOR monitor, const CBox& home, const Vector2D& grab, const Vector2D& at) {
    if (!monitor || home.width < 1)
        return {};

    const float MONW = sc<float>(monitor->m_size.x) * monitor->m_scale;
    const float MONH = sc<float>(monitor->m_size.y) * monitor->m_scale;
    const float W    = sc<float>(home.width);
    const float H    = sc<float>(home.height);

    return CBox{std::clamp(sc<float>(at.x - grab.x), 0.F, std::max(0.F, MONW - W)), std::clamp(sc<float>(at.y - grab.y), 0.F, std::max(0.F, MONH - H)), W, H}.round();
}

// V3. Is a dragged icon being drawn under the pointer right now? Only once it
// is OFF the pill: over the pill the gesture is X32's reorder, which already
// says what it is doing with the insertion caret, and a second icon floating
// over the row it is being inserted into would be two answers to one question.
bool ghostShowing() {
    return g_dockDrag.drag && g_dockDrag.drag->live && g_dockDrag.drag->insert < 0 && !g_dockDrag.drag->icon.empty();
}

bool ghostFlying() {
    return g_dockDrag.ghostHome.has_value();
}

// Where the caret sits for an insertion index: hard against the left edge of
// the icon that would follow it, or past the last favourite when it is the end.
CBox caretBox(const SLayout& layout, int index, float scale) {
    // A stack drag's caret runs over the stack cells, not the favourites.
    const auto SLOTS = draggingStack() && !foldersAnywhere() ? stackSlots(layout) : favoriteSlots(layout);
    if (index < 0 || SLOTS.empty())
        return {};

    const float W = std::max(2.F, std::round(3.F * scale));
    const auto& REF = layout.items[SLOTS[std::min(sc<size_t>(index), SLOTS.size() - 1)]].iconBox;
    const bool  END = sc<size_t>(index) >= SLOTS.size();

    const double X = END ? REF.x + REF.width + ITEM_MARGIN_X * scale - W / 2.0 : REF.x - ITEM_MARGIN_X * scale - W / 2.0;
    return CBox{X, REF.y, W, REF.height}.round();
}
}


CBox cellHitBox(const CBox& iconBox, float scale) {
    return hoverBox(iconBox, scale);
}

bool pillContains(PHLMONITOR monitor, const Vector2D& point) {
    if (!monitor)
        return false;

    const auto PILL = layout(monitor).pill;
    return PILL.width >= 1 && PILL.height >= 1 && PILL.containsPoint(point);
}

SDropHit dropCellAt(PHLMONITOR monitor, const Vector2D& point, bool folderOffer) {
    using DockDropModel::ECell;
    SDropHit hit;
    if (!pillContains(monitor, point))
        return hit;
    const auto LAYOUT = layout(monitor);

    // The gap index: the midpoint rule over the REAL stacks. The placeholder is
    // not one of them, so while it sits under the pointer its neighbours are
    // pushed clear of it and the index holds still.
    const auto SLOTS = stackSlots(LAYOUT);
    hit.gapIndex     = sc<int>(SLOTS.size());
    for (size_t k = 0; k < SLOTS.size(); ++k)
        if (point.x < LAYOUT.items[SLOTS[k]].iconBox.x + LAYOUT.items[SLOTS[k]].iconBox.width / 2.0) {
            hit.gapIndex = sc<int>(k);
            break;
        }

    hit.cell        = folderOffer ? ECell::Gap : ECell::App;
    const auto ITEM = std::ranges::find_if(LAYOUT.items, [&](const SItem& item) { return hoverBox(item.iconBox, monitor->m_scale).containsPoint(point); });
    if (ITEM == LAYOUT.items.end())
        return hit;
    if (ITEM->placeholder)
        return hit; // Gap for a folder
    if (ITEM->stack && ITEM->stackDir) {
        // A folder is dropped INTO a stack only at its middle; its outer
        // quarters open a gap beside it, or no stack could ever be passed.
        const double REL = (point.x - ITEM->iconBox.x) / std::max(1.0, ITEM->iconBox.width);
        if (!folderOffer || (REL > 0.25 && REL < 0.75)) {
            hit.cell      = ECell::Stack;
            hit.stackPath = ITEM->stackPath;
        }
        return hit;
    }
    if (!ITEM->stack && ITEM->uri == "trash:///") {
        hit.cell = ECell::Trash;
        return hit;
    }
    if (!folderOffer)
        hit.cell = ECell::App;
    return hit;
}

bool uiContains(PHLMONITOR monitor, const Vector2D& point) {
    // EVERY dock surface, not just the pill. "The hover-preview plate is only
    // reached after the pointer is already on the pill" was true of the path,
    // not of where the pointer then IS: once it moved up onto the plate the
    // pill test failed, and the overview lit the tile BEHIND the preview as if
    // the preview were not there (user, 2026-09-29). Same for the context menu
    // and a stack's fan/pane.
    return occupiesPointer(monitor, point);
}

bool menuScroll(PHLMONITOR monitor, const Vector2D& point, bool up) {
    if (!menuContains(monitor, point))
        return false;
    // One row a tick; renderMenu clamps it to the list. A touchpad sends a
    // stream of small events: a short dead time keeps it a row at a time.
    static Time::steady_tp s_last{};
    if (elapsedMs(s_last) >= 35.F) {
        s_last = Time::steadyNow();
        g_menu->scrollTop += up ? -1 : 1;
        if (g_menu->scrollTop < 0)
            g_menu->scrollTop = 0;
        for (const auto& M : State::monitorState()->monitors())
            if (M && M->m_id == g_menu->monitor)
                g_pHyprRenderer->damageMonitor(M);
    }
    return true;
}

bool scroll(PHLMONITOR monitor, const Vector2D& point, bool up) {
    // The stack pane floats above everything else of the dock's (2026-09-24:
    // its wheel ticks were going to the window under it).
    if (Stacks::scroll(monitor, point, up))
        return true;
    // The context menu's window list (it scrolls when it would not fit).
    if (menuScroll(monitor, point, up))
        return true;
    if (!pillContains(monitor, point))
        return occupiesPointer(monitor, point); // hover plate / menu: swallow, do not leak

    const auto ACTION = Config::getValue<std::string>(KEY_SCROLL_ACTION);
    if (ACTION != "cycle-windows" && ACTION != "switch-workspace")
        return true; // `do-nothing` still SWALLOWS: the pill is not a window.

    // The dead time is checked before the hit-test and after the action, so a
    // swallowed tick does not start the clock and `do-nothing` never does. One
    // clock for both actions, as in the reference -- they can never both be on.
    static Time::steady_tp s_last{};
    static bool            s_seen = false;

    if (s_seen && elapsedMs(s_last) < SCROLL_DEAD_MS)
        return true;

    s_last = Time::steadyNow();
    s_seen = true;

    if (ACTION == "switch-workspace") {
        // `activeWs.get_neighbor(direction)`: up is the PREVIOUS workspace, and
        // an edge is a no-op rather than a wrap -- get_neighbor hands back the
        // same workspace when there is nothing past it.
        const auto ACTIVE = monitor->m_activeWorkspace;
        if (!ACTIVE)
            return true;

        const WORKSPACEID WANTED = Hyprdrive::Compat::id(ACTIVE) + (up ? -1 : 1);
        for (const auto& CANDIDATE : State::workspaceState()->workspaces()) {
            const auto TARGET = CANDIDATE.lock();
            if (TARGET && Hyprdrive::Compat::id(TARGET) == WANTED && TARGET != ACTIVE) {
                monitor->changeWorkspace(TARGET, false, true, !Hyprdrive::Compat::isSpecial(TARGET));
                break;
            }
        }

        return true;
    }

    // `cycle-windows` is an ICON action: the reference binds it to the AppIcon,
    // so the pill's own background does nothing under this setting. It still
    // swallowed the tick above, which is the point of the pill.
    const auto LAYOUT = layout(monitor);
    const auto ITEM   = std::ranges::find_if(LAYOUT.items, [&](const SItem& item) { return hoverBox(item.iconBox, monitor->m_scale).containsPoint(point); });
    if (ITEM == LAYOUT.items.end())
        return true;

    cycleOrActivate(*ITEM, up);
    if (g_dockSeatHeld)
        stealDockSeat();
    return true;
}

void showOverlay() {
    if (!Config::getValue<bool>(KEY_HOT_KEYS))
        return;

    // `_optionalNumberOverlay`: the extra shortcut is registered at all only
    // when one of the two is on, and each effect is gated again on its own key
    // inside `_showOverlay`. With both off this is a no-op, which is why the
    // deadline is not moved rather than moved and then ignored twice.
    if (!Config::getValue<bool>(KEY_HOTKEY_OVERLAY) && !Config::getValue<bool>(KEY_HOTKEY_DOCK))
        return;

    const float SECS = std::max(0.F, Config::getValue<float>(KEY_SHORTCUT_SECS));
    g_overlayUntil   = Time::steadyNow() + std::chrono::milliseconds(sc<int>(std::round(SECS * 1000.F)));

    // A keypress is not a frame, and render.pre only fires inside one, so the
    // first repaint has to be asked for here. Every monitor, because the
    // reference shows the numbers on every dock it has, not just the focused
    // one.
    for (const auto& MONITOR : State::monitorState()->monitors()) {
        if (MONITOR)
            damageIfChanged(MONITOR);
    }
}
namespace DockDetail {

// THE POINTER GOES WITH THE FOCUS (user, 2026-11-09: "make clicking the app
// or dock preview on the dock immediately focus cursor on the app in
// question", a toggle in the dock settings; then: "clicking its icon will
// minimize ... ctrl-clicking it should also focus it ... it needs to CENTER
// the cursor on it"): a window preview click, or a Ctrl+click on an icon,
// that brings a window forward puts the pointer on its middle -- where it lands, so it rides a
// desktop switch or a canvas pan. Not while the overview is up (its close
// places the pointer itself), not when the click focused nothing new.
bool pointerFollowsClick() {
    return Config::getValue<bool>("plugin:hyprdrive:dock:pointer_to_window");
}

void pointerToWindow(const PHLWINDOW& window) {
    if (!window || !Desktop::View::validMapped(window) || Minimize::isMinimized(window) || Desktop::focusState()->window() != window)
        return;
    const CBox BOX{window->m_realPosition->goal(), window->m_realSize->goal()};
    if (BOX.width >= 1 && BOX.height >= 1)
        Pointer::pointerController()->warpTo(BOX.middle(), true);
}
}

static bool clickImpl(PHLMONITOR monitor, const Vector2D& point, bool shift, bool middle, bool ctrl);

bool click(PHLMONITOR monitor, const Vector2D& point, bool shift, bool middle, bool ctrl) {
    // The app clicked, and its windows, BEFORE the click changes the dock: the
    // pointer follows only to one of them (a click that minimizes hands the
    // focus to some other window, and the pointer stays on the dock).
    std::vector<PHLWINDOW> mine;
    // Only a Ctrl+click (user, 2026-11-09: a plain click on the icon is the
    // minimize/restore toggle, and the pointer has to stay on the dock for
    // the next one).
    if (monitor && ctrl && !middle && pointerFollowsClick()) {
        const auto LAYOUT = layout(monitor);
        const auto ITEM   = std::ranges::find_if(LAYOUT.items, [&](const SItem& item) { return hoverBox(item.iconBox, monitor->m_scale).containsPoint(point); });
        if (ITEM != LAYOUT.items.end() && !ITEM->stack && ITEM->uri.empty())
            mine = itemWindows(*ITEM);
    }
    const auto BEFORE  = Desktop::focusState()->window();
    const bool HANDLED = clickImpl(monitor, point, shift, middle, ctrl);
    if (HANDLED && !mine.empty() && !scrollOverviewForMonitor(monitor)) {
        const auto NOW = Desktop::focusState()->window();
        if (NOW && NOW != BEFORE && std::ranges::find(mine, NOW) != mine.end())
            pointerToWindow(NOW);
    }
    return HANDLED;
}

static bool clickImpl(PHLMONITOR monitor, const Vector2D& point, bool shift, bool middle, bool ctrl) {
    if (!monitor)
        return false;

    const auto LAYOUT = layout(monitor);
    if (LAYOUT.pill.width < 1 || LAYOUT.pill.height < 1)
        return false;

    // X33. The middle button reaches ICONS only. A preview is one window and
    // "launch a new one" is not a thing to do to it, and Show Applications is a
    // button rather than an app -- the reference's middle-click lives on the
    // AppIcon and nowhere else.
    if (middle) {
        const auto ITEM =
            std::ranges::find_if(LAYOUT.items, [&](const SItem& item) { return hoverBox(item.iconBox, monitor->m_scale).containsPoint(point); });
        if (ITEM == LAYOUT.items.end())
            return false;

        applyClickAction(monitor, *ITEM, Config::getValue<std::string>(shift ? KEY_SHIFT_MIDDLE : KEY_MIDDLE_CLICK), shift);
        return true;
    }

    // X32 Show Applications. Ahead of the icons because its cell is laid out
    // like one and would otherwise have to be excluded from their search.
    if (!LAYOUT.showApps.empty() && hoverBox(LAYOUT.showApps, monitor->m_scale).containsPoint(point)) {
        // The app GRID this opens is G5's, and G5 is not built. What X32 owns is
        // the button: its slot, its edge, and the fact that it opens the surface
        // apps are searched from. So on the desktop it opens the overview; with
        // the overview already up there is nothing further to show yet, and it
        // deliberately does NOT toggle it shut -- a button that closes the thing
        // it is supposed to open would be worse than one that waits for G5.
        //
        // A fresh open from the dock starts CLEAN (orchestrator, 2026-08-11).
        // The button is the other way into the surface the dispatcher opens,
        // and it was the only one that did not begin a new search session --
        // so a query typed into a previous open survived a close and came back
        // with it. The reset belongs here, at the entry point, and NOT inside
        // openOverview(): that is also the reopen path for a toggle landing on
        // a closing overview, where dropping the filter would pop the windows
        // it was hiding back into a close animation already under way.
        // Gate: tests/gates/x32_showapps_fresh.
        // Show Overview / Exit Overview (user, 2026-09-24): the same button
        // opens the overview from the desktop and, inside it, takes you back.
        if (const auto OVERVIEW = scrollOverviewForMonitor(monitor); !OVERVIEW) {
            resetSearchSession();
            openScrollOverview(monitor);
        } else
            OVERVIEW->close();

        return true;
    }

    // Hit-test the same cell the hover highlight lights up, so what looks
    // clickable is what is clickable.
    const auto ITEM = std::ranges::find_if(LAYOUT.items, [&](const SItem& item) { return hoverBox(item.iconBox, monitor->m_scale).containsPoint(point); });
    if (ITEM == LAYOUT.items.end())
        return false;

    // SUPER / ALT / CTRL held: "open it in an empty workspace" when it is not
    // running. Read HERE, not in activateItem -- SUPER+number hotkeys go
    // through activateItem too, with SUPER held by definition.
    const Input::ModifierMask MODS = g_pInputManager ? g_pInputManager->getModsFromAllKBs() : Input::ModifierMask{HL_MODIFIER_NONE};
    const bool     EMPTY = ctrl || static_cast<bool>(MODS & (HL_MODIFIER_META | HL_MODIFIER_ALT | HL_MODIFIER_CTRL));
    // A folder: the fan (or grid) and the file manager are its two opens, and
    // Super picks the one its view does not (View in Files: click = the file
    // manager, Super+click = the fan; the other views the other way round).
    if (ITEM->stack && ITEM->stackDir && !ITEM->uri.empty()) {
        bool files = false;
        for (const auto& S : Stacks::all())
            if (S.path == ITEM->stackPath)
                files = S.view == StackModel::EView::Files;
        if (static_cast<bool>(MODS & HL_MODIFIER_META) != files) {
            Locations::activate(ITEM->uri);
            return true;
        }
    }
    activateItem(monitor, *ITEM, shift, ctrl, EMPTY);
    return true;
}

int dropIndexAt(PHLMONITOR monitor, const Vector2D& point) {
    if (!monitor)
        return -1;

    const auto LAYOUT = layout(monitor);
    if (LAYOUT.pill.width < 1 || !LAYOUT.pill.containsPoint(point))
        return -1;

    const auto SLOTS = favoriteSlots(LAYOUT);
    for (size_t k = 0; k < SLOTS.size(); ++k) {
        // The MIDPOINT, not the edge. Dropping on an icon's left half puts the
        // dragged app before it; an edge test leaves a dead strip between icons
        // where the drop has no answer at all.
        const auto& BOX = LAYOUT.items[SLOTS[k]].iconBox;
        if (point.x < BOX.x + BOX.width / 2.0)
            return sc<int>(k);
    }

    return sc<int>(SLOTS.size());
}

// Where a dragged STACK would land among the stacks: the same midpoint rule as
// dropIndexAt, over the stack cells only. -1 off the pill.
int stackDropIndexAt(PHLMONITOR monitor, const Vector2D& point) {
    if (!monitor)
        return -1;
    const auto LAYOUT = layout(monitor);
    if (LAYOUT.pill.width < 1 || !LAYOUT.pill.containsPoint(point))
        return -1;
    const auto SLOTS = stackSlots(LAYOUT);
    for (size_t k = 0; k < SLOTS.size(); ++k) {
        const auto& BOX = LAYOUT.items[SLOTS[k]].iconBox;
        if (point.x < BOX.x + BOX.width / 2.0)
            return sc<int>(k);
    }
    return sc<int>(SLOTS.size());
}

bool showAppsContains(PHLMONITOR monitor, const Vector2D& point) {
    if (!monitor)
        return false;

    const auto LAYOUT = layout(monitor);
    return !LAYOUT.showApps.empty() && hoverBox(LAYOUT.showApps, monitor->m_scale).containsPoint(point);
}

void pinAt(const std::string& desktopId, int index) {
    if (desktopId.empty() || index < 0)
        return;

    auto& FAV = favorites();

    // Where the id sits TODAY, counted the way `index` is counted. Removing the
    // dragged icon shifts everything after it one place left, so a move to a
    // later slot would otherwise land one short of the caret the user saw.
    int from = -1;
    for (int seen = 0; const auto& ID : FAV) {
        if (!drawnFavorite(ID))
            continue;
        if (Hyprdrive::AppIdentity::sameApp(ID, desktopId)) {
            from = seen;
            break;
        }
        ++seen;
    }

    if (from >= 0) {
        std::erase_if(FAV, [&](const std::string& F) { return Hyprdrive::AppIdentity::sameApp(F, desktopId); });
        if (from < index)
            --index;
    }

    // `index` counts DRAWN favourites, but the store also holds ids this machine
    // does not provide -- the seed is the user's HOST list. Walk the store to
    // find the position the index-th drawn favourite occupies, so the undrawn
    // ones keep their places instead of being silently reordered around.
    size_t at = FAV.size();
    for (size_t i = 0, seen = 0; i < FAV.size(); ++i) {
        if (!drawnFavorite(FAV[i]))
            continue;
        if (seen == sc<size_t>(index)) {
            at = i;
            break;
        }
        ++seen;
    }

    FAV.insert(FAV.begin() + sc<long>(at), desktopId);
    writeFavorites();
}

void unpin(const std::string& desktopId) {
    if (desktopId.empty())
        return;

    if (std::erase_if(favorites(), [&](const std::string& F) { return Hyprdrive::AppIdentity::sameApp(F, desktopId); }) > 0)
        writeFavorites();
}

void beginDesktopTearOut(PHLMONITOR monitor, const PHLWINDOW& window, const CBox& home) {
    if (!monitor || !window)
        return;

    // FIRST, before the move and the focus below change it: the window the user
    // was working in is what the drop tiles beside (Placement.hpp).
    Placement::noteDragAnchor(Desktop::focusState()->window());

    // INTO THE SCRATCHPAD WHEN ONE IS SHOWN (owner, fedora, 2026-12-18: "when
    // I am in scratchpad and I try to drag an app out of dock previews into
    // scratchpad it hides scratchpad instead"). The window went to the desktop
    // under it, and focusing a window outside a shown special hides it. Now it
    // joins the scratchpad the user is looking at -- unless its app is never
    // to go there (Get Info), which keeps the old way.
    const auto SHOWN = Scratchpad::shownOn(monitor);
    if (SHOWN && !windowNeverScratchpad(window)) {
        if (window->m_workspace != SHOWN)
            Scratchpad::moveWindowTo(window, SHOWN);
    } else if (const auto ACTIVE = monitor->m_activeWorkspace; ACTIVE && window->m_workspace != ACTIVE)
        Desktop::globalWindowController()->moveWindowToWorkspace(window, ACTIVE);

    const float SCALE = std::max(monitor->m_scale, 0.01F);
    if (home.width >= 1.0 && home.height >= 1.0 && window->m_realSize && window->m_realPosition) {
        window->m_realPosition->m_Value = Vector2D{home.x / SCALE + monitor->m_position.x, home.y / SCALE + monitor->m_position.y};
        window->m_realSize->m_Value     = Vector2D{std::max(4.0, home.width / SCALE), std::max(4.0, home.height / SCALE)};
    }

    Desktop::focusState()->fullWindowFocus(window, Desktop::FOCUS_REASON_DESKTOP_STATE_CHANGE);

    if (const auto TARGET = window->layoutTarget(); TARGET && g_layoutManager && g_layoutManager->dragController()) {
        g_layoutManager->dragController()->dragBegin(TARGET, MBIND_MOVE);
        g_dockNativeDrag = true;
    }
}


// A damped spring released from full depth at rest: 1 at t=0 with zero
// velocity, swinging through 0 into a small negative overshoot and settling.
float releaseResponse(float ms) {
    if (ms <= 0.F)
        return 1.F;
    if (ms >= RELEASE_SETTLE_MS)
        return 0.F;

    const float T     = ms / 1000.F;
    const float ROOT  = std::sqrt(1.F - RELEASE_ZETA * RELEASE_ZETA);
    const float OMEGD = RELEASE_OMEGA * ROOT;
    return std::exp(-RELEASE_ZETA * RELEASE_OMEGA * T) * (std::cos(OMEGD * T) + (RELEASE_ZETA / ROOT) * std::sin(OMEGD * T));
}

// 1 fully pressed, 0 at rest, NEGATIVE during the release overshoot.
float pressDepth(MONITORID monitor, const std::string& subject) {
    if (!g_press || g_press->monitor != monitor || g_press->subject != subject)
        return 0.F;

    const float IN = Hyprdrive::Motion::outQuint(std::clamp(elapsedMs(g_press->since) / PRESS_IN_MS, 0.F, 1.F));
    if (!g_press->released)
        return IN;

    // upAt can still be in the future: a quick click finishing its press-in.
    const float SINCEUP = elapsedMs(g_press->upAt);
    return SINCEUP < 0.F ? IN : releaseResponse(SINCEUP);
}

Vector2D pressAt(MONITORID monitor, const std::string& subject) {
    return g_press && g_press->monitor == monitor && g_press->subject == subject ? g_press->at : Vector2D{};
}

bool pressAnimating(MONITORID monitor) {
    if (!g_press)
        return false;

    // THE EXPIRY IS NOT GATED ON THE MONITOR, and the order matters. Whichever
    // dock renders next retires a press that has finished, so a press cannot
    // outlive an output that has gone quiet -- which would leave that pill
    // holding a squish nothing was left to spring back.
    if (g_press->released && elapsedMs(g_press->upAt) >= RELEASE_SETTLE_MS + PRESS_TAIL_MS) {
        g_press.reset();
        return false;
    }

    // ...but only the pill that was pressed is the one moving.
    if (g_press->monitor != monitor)
        return false;

    // Held and fully in: nothing moves, so nothing needs a frame.
    if (!g_press->released)
        return elapsedMs(g_press->since) < PRESS_IN_MS;

    return true;
}

// Normalised against the icon itself, clamped: the hover box is a little larger
// than the icon, and a point in its margin leans fully, not beyond.
Vector2D normalizedIn(const CBox& icon, const Vector2D& point) {
    return {std::clamp((point.x - (icon.x + icon.width / 2.0)) / std::max(icon.width / 2.0, 1.0), -1.0, 1.0),
            std::clamp((point.y - (icon.y + icon.height / 2.0)) / std::max(icon.height / 2.0, 1.0), -1.0, 1.0)};
}

// The pointer as DockTilt's hover wants it: over this cell, or not at all.
std::optional<Vector2D> pointerIn(const CBox& icon, const Vector2D& mouse, double scale) {
    if (icon.width < 1 || icon.height < 1 || !hoverBox(icon, scale).containsPoint(mouse))
        return std::nullopt;
    return normalizedIn(icon, mouse);
}

void pressBegin(PHLMONITOR monitor, const Vector2D& point) {
    g_press.reset();
    if (!monitor)
        return;

    const auto LAYOUT = layout(monitor);

    std::string subject;
    CBox        icon;
    if (const auto ITEM = std::ranges::find_if(LAYOUT.items, [&](const SItem& item) { return hoverBox(item.iconBox, monitor->m_scale).containsPoint(point); });
        ITEM != LAYOUT.items.end()) {
        subject = ITEM->subject;
        icon    = ITEM->iconBox;
    } else if (!LAYOUT.showApps.empty() && hoverBox(LAYOUT.showApps, monitor->m_scale).containsPoint(point)) {
        subject = "show-apps";
        icon    = LAYOUT.showApps;
    }

    if (subject.empty() || icon.width < 1 || icon.height < 1)
        return;

    g_press = SPress{.subject = subject, .monitor = monitor->m_id, .since = Time::steadyNow(), .at = normalizedIn(icon, point)};
}

void pressEnd() {
    if (!g_press || g_press->released)
        return;

    g_press->released = true;
    g_press->upAt     = std::max(Time::steadyNow(), g_press->since + std::chrono::milliseconds(sc<int>(PRESS_IN_MS)));
}

bool dragBegin(PHLMONITOR monitor, const Vector2D& point) {
    g_dockDrag.drag.reset();

    if (!monitor)
        return false;

    const auto LAYOUT = layout(monitor);
    const auto ITEM   = std::ranges::find_if(LAYOUT.items, [&](const SItem& item) { return hoverBox(item.iconBox, monitor->m_scale).containsPoint(point); });
    if (ITEM == LAYOUT.items.end() || (ITEM->desktopId.empty() && !ITEM->stack))
        return false;

    g_dockDrag.drag = SDockDrag{.id        = ITEM->desktopId,
                                .monitor   = monitor->m_id,
                                .start     = point,
                                .icon      = ITEM->icon,
                                .home      = ITEM->iconBox,
                                .grab      = point - Vector2D{ITEM->iconBox.x, ITEM->iconBox.y},
                                .at        = point,
                                .stackPath = ITEM->stack ? ITEM->stackPath : std::string{}};
    return true;
}

bool dragMove(PHLMONITOR monitor, const Vector2D& point) {
    if (!monitor)
        return false;

    // A preview being torn out owns the motion; it goes live on the same
    // threshold the icon drag uses, so the two gestures cannot feel different.
    if (g_dockDrag.panel) {
        g_dockDrag.panel->at = point;
        if (!g_dockDrag.panel->live) {
            const float T = dragThresholdPx(monitor);
            if (g_dockDrag.panel->start.distanceSq(point) <= T * T)
                return false;

            // HAND OFF, and stop owning the gesture. Past the threshold this is
            // the REAL window being dragged -- not a ghost of it -- so the dock
            // gets out of the way entirely and the drag machinery that already
            // knows how to shrink at the dock boundary and minimize on a drop
            // back into it takes over. The dock's job was to say which window
            // and from which box.
            const auto WINDOW = g_dockDrag.panel->window.lock();
            const CBox HOME   = g_dockDrag.panel->home;
            g_dockDrag.panel.reset();
            if (!WINDOW)
                return false;

            dismissHoverPanelNow();

            // A MINIMIZED window is stashed: it sits on the stash workspace with
            // no tile, so the overview's drag refuses it (shouldShowOverviewWindow
            // / layoutTarget both fail) and the desktop's has no target to hand
            // Hyprland -- which is why tearing one out did nothing whatsoever.
            // Un-stash it first and the rest of the gesture is the ordinary one.
            // The dock panel lists minimized windows on purpose (itemWindows
            // includes them, so a minimized window is reachable from its icon),
            // so this is a case the tear-out has to answer for, not reject.
            if (Minimize::isMinimized(WINDOW))
                Minimize::restore(WINDOW);

            if (const auto OVERVIEW = scrollOverviewForMonitor(monitor)) {
                // Same story for a window the SEARCH hides (user, 2026-09-24:
                // dragging another app's preview under Show Windows "refuses to
                // do it"): the filter goes, and the drag is the ordinary one.
                overviewAdmitWindow(WINDOW);
                OVERVIEW->beginWindowDragFrom(WINDOW, HOME); // grows out of the cell
                // IMMEDIATELY, not on the next frame. The overview syncs this
                // flag once per frame (Overview.cpp, end of render), and a
                // release that lands before that frame would be claimed by the
                // dock's own ladder instead of ending the drag -- leaving
                // drag.activeWindow set forever. A window held in that state is
                // excluded from the overview's tiles (it is meant to be drawn as
                // the drag proxy), so it goes invisible with no way back.
                setWindowDragActive(true);
            } else
                beginDesktopTearOut(monitor, WINDOW, HOME);
            return true;
        }
        return true;
    }

    if (!g_dockDrag.drag)
        return false;

    g_dockDrag.drag->at = point;

    if (!g_dockDrag.drag->live) {
        const float T = dragThresholdPx(monitor);
        if (g_dockDrag.drag->start.distanceSq(point) <= T * T)
            return false;

        g_dockDrag.drag->live = true;
        // Past the threshold it is a DRAG: the ghost carries the icon now, and
        // the cell it left must not stay pressed in behind it.
        pressEnd();
    }

    g_dockDrag.drag->insert = g_dockDrag.drag->stackPath.empty() || foldersAnywhere() ? dropIndexAt(monitor, point) : stackDropIndexAt(monitor, point);
    return true;
}

void dragCancel() {
    pressEnd();
    g_dockDrag.drag.reset();
    g_dockDrag.panel.reset();
}

bool dragPending() {
    return g_dockDrag.drag.has_value() || g_dockDrag.panel.has_value();
}

bool dragging() {
    return (g_dockDrag.drag && g_dockDrag.drag->live) || (g_dockDrag.panel && g_dockDrag.panel->live);
}

void setForeignInsert(int index) {
    g_dockDrag.foreignInsert = index;
}

bool openMenu(PHLMONITOR monitor, const Vector2D& point) {
    closeMenu();

    if (!monitor)
        return false;

    const auto LAYOUT = layout(monitor);
    if (LAYOUT.pill.empty())
        return false;

    // The same cell the hover highlight and the left-click use, so the three
    // gestures cannot disagree about which icon is under the pointer.
    const auto ITEM = std::ranges::find_if(LAYOUT.items, [&](const SItem& item) { return hoverBox(item.iconBox, monitor->m_scale).containsPoint(point); });
    if (ITEM == LAYOUT.items.end())
        return false;

    g_menuGhost.reset();
    g_menu = SMenu{.monitor = monitor->m_id, .item = *ITEM, .anchor = ITEM->iconBox, .box = {}, .rows = buildRows(*ITEM, monitor)};
    g_menu->openedAt = Time::steadyNow();
    return true;
}

// THE WINDOW'S OWN MENU, off a right-click on its preview in the hover pane.
// The pane stays up under it (Dock.cpp's PANELWANTED), the cell is what the
// plate grows out of, and the item is the pane's app, so the rows act as the
// app menu's rows for that window would.
bool openWindowMenu(PHLMONITOR monitor, const Vector2D& point) {
    if (!monitor || !g_hover.panel || !panelContains(monitor, point))
        return false;
    const auto CELL = panelCellAt(monitor, point);
    if (!CELL || !CELL->second)
        return false;
    closeMenu();

    const auto& P      = *g_hover.panel;
    const auto  LAYOUT = layout(monitor);
    SItem       item;
    if (const auto IT = std::ranges::find_if(LAYOUT.items, [&](const SItem& i) { return i.wmClass == P.wmClass && i.desktopId == P.desktopId && i.scratchpadName == P.scratchpadName; });
        IT != LAYOUT.items.end())
        item = *IT;
    else {
        item.wmClass        = P.wmClass;
        item.desktopId      = P.desktopId;
        item.scratchpadName = P.scratchpadName;
    }

    g_menuGhost.reset();
    g_menu = SMenu{.monitor = monitor->m_id, .item = item, .anchor = CELL->first, .box = {}, .rows = buildWindowRows(item, CELL->second, monitor)};
    g_menu->windowScope = true;
    g_menu->scope       = CELL->second;
    g_menu->openedAt    = Time::steadyNow();
    return true;
}

// A window's app as the dock knows it: the dock's own item when it shows one
// (its desktop id, its scratchpad), else one made from the window's class --
// as openWindowMenu makes the hover pane's.
static SItem itemForWindow(const PHLMONITOR& monitor, const PHLWINDOW& window) {
    const auto CLASS = Hyprdrive::AppIdentity::groupKey(window);
    for (const auto& I : layout(monitor).items)
        if (I.wmClass == CLASS && I.uri.empty() && !I.stack)
            return I;
    SItem item;
    item.wmClass   = CLASS;
    item.desktopId = AppSearch::idForClass(CLASS);
    return item;
}

bool runWindowAction(PHLMONITOR monitor, const PHLWINDOW& window, EWindowAction action) {
    if (!monitor || !window || !window->m_isMapped)
        return false;
    SRow row;
    row.window    = window;
    row.oneWindow = true;
    switch (action) {
        case EWindowAction::Go: row.kind = ERow::Window; break;
        case EWindowAction::MoveEmptyWorkspace: row.kind = ERow::MoveEmptyWorkspace; break;
        case EWindowAction::MoveScratchpad: row.kind = ERow::MoveScratchpad; break;
        case EWindowAction::Fullscreen: row.kind = ERow::Fullscreen; break;
        case EWindowAction::Minimize: row.kind = ERow::MinimizeAll; break;
        case EWindowAction::Show: row.kind = ERow::RestoreAll; break;
        case EWindowAction::Close: row.kind = ERow::CloseWindow; break;
    }
    activateRow(monitor, itemForWindow(monitor, window), row);
    return true;
}

bool windowHasInfo(const PHLWINDOW& window) {
    return window && !AppSearch::idForClass(Hyprdrive::AppIdentity::groupKey(window)).empty();
}

bool windowNeverScratchpad(const PHLWINDOW& window) {
    return window && neverMovesToScratchpad(AppSearch::idForClass(Hyprdrive::AppIdentity::groupKey(window)));
}

// Get Info off an overview tile's menu: the dock menu in its Get Info view (the
// same rows, checks and package lookup), hanging off the tile. Its Back is the
// dock's: the app's own menu.
bool openWindowInfo(PHLMONITOR monitor, const CBox& anchor, const PHLWINDOW& window) {
    if (!monitor || !window || !windowHasInfo(window))
        return false;
    const auto ITEM = itemForWindow(monitor, window);
    closeMenu();
    g_menuGhost.reset();
    const CBox ANCHOR{anchor.x, anchor.y, std::max(1.0, anchor.width), std::max(1.0, anchor.height)};
    g_menu = SMenu{.monitor = monitor->m_id, .item = ITEM, .anchor = ANCHOR, .box = {}, .rows = infoRows(ITEM)};
    g_menu->infoView = true;
    g_menu->infoGen  = AppInfo::generation();
    g_menu->openedAt = Time::steadyNow();
    armInfoPoll();
    g_pHyprRenderer->damageMonitor(monitor);
    return true;
}

// A window closed. Its own menu goes with it; an app menu listing it drops
// its row at the next draw (the window is unmapped by then).
void onWindowClose(const PHLWINDOW& window) {
    if (!g_menu || !window)
        return;
    if (g_menu->windowScope) {
        const auto SCOPE = g_menu->scope.lock();
        if (!SCOPE || SCOPE == window)
            closeMenu();
    } else if (std::ranges::any_of(g_menu->rows, [&](const SRow& r) { return r.kind == ERow::Window && r.window.lock() == window; }))
        g_menu->stale = true;
    else
        return;
    for (const auto& MON : State::monitorState()->monitors())
        if (MON && MON->m_id == (g_menu ? g_menu->monitor : g_menuGhost ? g_menuGhost->menu.monitor : MONITOR_INVALID))
            g_pHyprRenderer->damageMonitor(MON);
}

bool menuOpen() {
    return g_menu.has_value();
}

bool dockMenuOpen() {
    return g_menu && !g_menu->overlay;
}

// THE OVERVIEW'S MENUS (OverlayMenu.hpp). Its items become the dock menu's
// rows one for one -- the keyboard's (row, segment) is an index into both.
static std::vector<SRow> overlayRows(const std::vector<OverlayMenu::SItem>& items) {
    using OverlayMenu::EKind;
    std::vector<SRow> rows;
    rows.reserve(items.size());
    for (const auto& I : items) {
        switch (I.kind) {
            case EKind::Separator: rows.emplace_back(SRow{.kind = ERow::Separator}); break;
            case EKind::Header: rows.emplace_back(SRow{.kind = ERow::Overlay, .label = elide(I.label), .glyph = I.glyph, .hint = I.hint, .inert = true}); break;
            case EKind::Row:
                rows.emplace_back(SRow{.kind = ERow::Overlay, .label = elide(I.label), .exec = I.action, .glyph = I.glyph, .hint = I.hint, .danger = I.danger, .disabled = I.disabled, .widest = I.widest.empty() ? std::string{} : elide(I.widest)});
                break;
            case EKind::Segments: {
                SRow R{.kind = ERow::Overlay, .label = I.label, .segmented = true};
                for (const auto& S : I.segments)
                    R.inlines.push_back({.kind = ERow::Overlay, .glyph = S.glyph, .label = S.label, .on = S.on, .exec = S.action, .disabled = S.disabled});
                rows.emplace_back(std::move(R));
                break;
            }
        }
    }
    return rows;
}

static uint64_t g_overlaySerial = 0;

bool openOverlayMenu(PHLMONITOR monitor, const CBox& anchor, std::vector<OverlayMenu::SItem> items, std::function<OverlayMenu::SReply(const std::string&)> act, bool byKey) {
    if (!monitor || items.empty() || !act)
        return false;
    closeMenu();
    g_menuGhost.reset();
    // The anchor is what the plate hangs off and grows out of, as the dock
    // menu's icon cell is: never empty (a point is a 1x1 box).
    const CBox ANCHOR{anchor.x, anchor.y, std::max(1.0, anchor.width), std::max(1.0, anchor.height)};
    g_menu = SMenu{.monitor = monitor->m_id, .anchor = ANCHOR, .box = {}, .rows = overlayRows(items)};
    g_menu->overlay  = true;
    g_menu->items    = std::move(items);
    g_menu->act      = std::move(act);
    g_menu->serial   = ++g_overlaySerial;
    g_menu->openedAt = Time::steadyNow();
    // Opened from the keyboard (the Menu key, Shift+F10): its first row is
    // lit for Enter, as a desktop's menus do; the pointer takes over once it moves.
    if (byKey) {
        g_menu->keyNav   = true;
        g_menu->key      = OverlayMenu::step(g_menu->items, {}, OverlayMenu::EStep::Down);
        g_menu->keyMouse = (g_pInputManager->getMouseCoordsInternal() - monitor->m_position) * monitor->m_scale;
    }
    g_pHyprRenderer->damageMonitor(monitor);
    return true;
}

bool overlayMenuOpen() {
    return g_menu && g_menu->overlay;
}

uint64_t overlayMenuSerial() {
    return g_menu && g_menu->overlay ? g_menu->serial : 0;
}

// A handler's reply, carried out on the menu it answered for -- if that is
// still the open one: a handler may close the overview (Open), and the
// overview's teardown closes the menu with it.
static void overlayReply(uint64_t serial, OverlayMenu::SReply reply) {
    if (!g_menu || !g_menu->overlay || g_menu->serial != serial)
        return;
    if (!reply.stay) {
        closeMenu();
        return;
    }
    // A text field in the rows' place: the Rename field's row, typing,
    // input method and keys (menuHandleKey), its Enter answered here.
    if (!reply.field.empty()) {
        menuRowsReplaced(*g_menu);
        g_menu->editing      = true;
        g_menu->editText.clear();
        g_menu->editFresh    = false;
        g_menu->overlayField = std::move(reply.field);
        g_menu->items.clear();
        g_menu->key          = {};
        CBox keep            = g_menu->rows.empty() ? CBox{} : g_menu->rows.front().box;
        g_menu->rows         = {SRow{.kind = ERow::StackRenameField, .label = "\u2502", .box = keep, .glyph = reply.fieldGlyph, .hint = reply.fieldHint}};
        TextInput::resetCompose();
        return;
    }
    if (!reply.swap)
        return;
    // In place, like Get Info's view: the rows the pointer is hit-tested
    // against carry their boxes by index, so the hover does not blink.
    auto rows = overlayRows(reply.rows);
    for (size_t i = 0; i < rows.size() && i < g_menu->rows.size(); ++i) {
        rows[i].box = g_menu->rows[i].box;
        if (rows[i].inlines.size() == g_menu->rows[i].inlines.size())
            for (size_t b = 0; b < rows[i].inlines.size(); ++b)
                rows[i].inlines[b].box = g_menu->rows[i].inlines[b].box;
    }
    g_menu->rows  = std::move(rows);
    g_menu->items = std::move(reply.rows);
    if (g_menu->keyNav)
        g_menu->key = OverlayMenu::step(g_menu->items, {}, OverlayMenu::EStep::Down);
}

// Runs the overlay row (and segment) at (row, seg): its action through the
// handler, then the reply. False: nothing there to run.
static bool overlayActivate(int row, int seg) {
    if (!g_menu || !g_menu->overlay || row < 0 || row >= sc<int>(g_menu->rows.size()))
        return false;
    const auto& R = g_menu->rows[sc<size_t>(row)];
    if (R.kind == ERow::Separator || R.disabled || R.inert)
        return false;
    std::string action;
    if (R.segmented) {
        if (seg < 0 || seg >= sc<int>(R.inlines.size()) || R.inlines[sc<size_t>(seg)].disabled)
            return false;
        action = R.inlines[sc<size_t>(seg)].exec;
    } else
        action = R.exec;
    if (action.empty())
        return false;
    // Copied first: the handler can end this menu (and open another).
    const auto ACT    = g_menu->act;
    const auto SERIAL = g_menu->serial;
    for (const auto& MON : State::monitorState()->monitors())
        if (MON && MON->m_id == g_menu->monitor)
            g_pHyprRenderer->damageMonitor(MON);
    overlayReply(SERIAL, ACT(action));
    return true;
}

static bool overlayMenuClick(const Vector2D& point) {
    for (size_t i = 0; i < g_menu->rows.size(); ++i) {
        const auto& R = g_menu->rows[i];
        if (R.kind == ERow::Separator || R.box.empty() || !R.box.containsPoint(point))
            continue;
        int seg = -1;
        for (size_t b = 0; b < R.inlines.size(); ++b)
            if (!R.inlines[b].box.empty() && R.inlines[b].box.containsPoint(point))
                seg = sc<int>(b);
        if (R.segmented && seg < 0)
            return true; // between two segments, or on the caption: nothing
        overlayActivate(sc<int>(i), seg);
        return true;
    }
    return true; // the plate, between rows: the menu stays up
}

// The overlay menu's keys: Up/Down/Left/Right/Home/End walk it
// (OverlayMenu::step), Enter / keypad Enter / Space run the lit row, Escape
// and the Menu key close it. Every other plain key is the menu's while it is
// up -- it is modal -- so nothing types into the search under it.
static bool overlayHandleKey(uint32_t keycode) {
    auto& M = *g_menu;
    const auto damage = [&] {
        for (const auto& MON : State::monitorState()->monitors())
            if (MON && MON->m_id == M.monitor)
                g_pHyprRenderer->damageMonitor(MON);
    };
    switch (keycode) {
        case 29: case 42: case 54: case 56: case 97: case 100: case 125: case 126: return false; // modifiers
        case 1:   // ESC
        case 127: // the Menu key (KEY_COMPOSE)
            damage();
            closeMenu();
            return true;
        case 28: case 96: case 57: // ENTER, KP_ENTER, SPACE
            if (M.keyNav || M.hoverRow >= 0) {
                const int ROW = M.keyNav ? M.key.row : M.hoverRow, SEG = M.keyNav ? M.key.seg : M.hoverInl;
                overlayActivate(ROW, SEG);
            }
            return true;
        default: break;
    }
    std::optional<OverlayMenu::EStep> step;
    switch (keycode) {
        case 103: step = OverlayMenu::EStep::Up; break;
        case 108: step = OverlayMenu::EStep::Down; break;
        case 105: step = OverlayMenu::EStep::Left; break;
        case 106: step = OverlayMenu::EStep::Right; break;
        case 102: step = OverlayMenu::EStep::Home; break;
        case 107: step = OverlayMenu::EStep::End; break;
        default: return true;
    }
    // From where the hover is, when the pointer had it.
    const OverlayMenu::STarget FROM = M.keyNav ? M.key : OverlayMenu::STarget{M.hoverRow, M.hoverInl};
    M.key                           = OverlayMenu::step(M.items, FROM, *step);
    M.keyNav                        = true;
    for (const auto& MON : State::monitorState()->monitors())
        if (MON && MON->m_id == M.monitor)
            M.keyMouse = (g_pInputManager->getMouseCoordsInternal() - MON->m_position) * MON->m_scale;
    damage();
    return true;
}

namespace DockDetail {
bool menuButtonsArmed(SMenu& menu, const Vector2D& point, float scale) {
    if (!menu.guarded)
        return true;
    const double S = std::max(scale, 0.01F);
    if (!MenuModel::buttonsArmed(true, Config::realElapsedMs(menu.guardSince), (point.x - menu.guardAt.x) / S, (point.y - menu.guardAt.y) / S))
        return false;
    menu.guarded = false;
    return true;
}
}

// `hyprdrive:debug dockmenu`: the hover pane's cells and the
// open menu's rows, buttons and row previews, in global LOGICAL px -- where a
// test puts the pointer.
std::string debugMenuReport(PHLMONITOR monitor) {
    if (!monitor)
        return "dockmenu: no monitor";
    const double S   = std::max(monitor->m_scale, 0.01F);
    const auto   BOX = [&](const CBox& b) {
        return std::format("{},{} {}x{}", sc<int>(std::round(b.x / S + monitor->m_position.x)), sc<int>(std::round(b.y / S + monitor->m_position.y)), sc<int>(std::round(b.width / S)),
                           sc<int>(std::round(b.height / S)));
    };
    // Last, the icons of the apps with a class: where a test hovers to open a pane.
    std::string icons;
    for (const auto& I : layout(monitor).items)
        if (I.scratchpad)
            icons += std::format("\n scratchpad {} {}", I.scratchpadName.empty() ? "-" : I.scratchpadName, BOX(I.iconBox));
        else if (!I.wmClass.empty())
            icons += std::format("\n icon {} {}", I.wmClass, BOX(I.iconBox));
        else if (!I.uri.empty())
            icons += std::format("\n location {} {}", I.uri, BOX(I.iconBox));
    std::string out = "dockmenu:";
    if (panelOn(monitor)) {
        out += std::format(" pane {}{}", BOX(g_hover.drawn), g_hover.panel->out ? " (out)" : "");
        for (const auto& [B, W] : g_hover.cells)
            if (const auto L = W.lock())
                out += std::format("\n cell \"{}\" {}", L->metadata().title(), BOX(B));
    } else
        out += " no pane";
    if (!g_menu || g_menu->monitor != monitor->m_id)
        return out + "\n no menu" + icons;
    out += std::format("\n menu {} {} hover {}/{}{}", g_menu->overlay ? "overlay" : g_menu->windowScope ? "window" : "app", BOX(g_menu->box), g_menu->hoverRow, g_menu->hoverInl,
                       g_menu->guarded ? std::format(" guarded {:.0f}ms", Config::realElapsedMs(g_menu->guardSince)) : std::string{});
    // The filter: its query, the selection (row/button, "key" while the keys
    // drive it) and, per row below, " hidden" for a row the query drops.
    const auto FILTERED = menuFilterResult(*g_menu);
    // ...and the pill as drawn ("field none" while there is none).
    out += std::format("\n filter \"{}\" sel {}/{}{}{} pill {:.0f} field {}", g_menu->query, g_menu->sel.row, g_menu->sel.inl, g_menu->keyNav ? " key" : "",
                       FILTERED.none ? " nomatch" : "", g_menu->pillW, g_menu->fieldBox.empty() ? std::string{"none"} : BOX(g_menu->fieldBox));
    for (size_t i = 0; i < g_menu->rows.size(); ++i) {
        const auto& R = g_menu->rows[i];
        if (R.kind == ERow::Separator)
            continue;
        // An overlay menu's row names its action (and the keyboard's row a
        // "key" mark); a dock menu's row the filter drops says " hidden".
        out += std::format("\n row {} kind {} \"{}\" {}{}{}{}{}", i, sc<int>(R.kind), R.label, BOX(R.box), R.exec.empty() ? std::string{} : " action=" + R.exec,
                           R.disabled ? " disabled" : "", FILTERED.show[i] ? "" : " hidden",
                           g_menu->overlay && g_menu->keyNav && g_menu->key.row == sc<int>(i) && g_menu->key.seg < 0 ? " key" : "");
        for (size_t b = 0; b < R.inlines.size(); ++b) {
            const auto& B = R.inlines[b];
            if (B.kind != ERow::Separator && !B.box.empty())
                out += std::format(" | {} {}{}{}{}{}", B.label, BOX(B.box), B.exec.empty() ? std::string{} : " action=" + B.exec, B.disabled ? " disabled" : "", B.on ? " on" : "",
                                   g_menu->overlay && g_menu->keyNav && g_menu->key.row == sc<int>(i) && g_menu->key.seg == sc<int>(b) ? " key" : "");
        }
    }
    // The row preview: its window, the plate as drawn this frame, its side and
    // state (shown / waiting out the grace / leaving).
    if (const auto& P = g_menu->rowPeek; P)
        if (const auto W = P->window.lock())
            out += std::format("\n peek \"{}\" {} {}{}", W->metadata().title(), BOX(P->drawn), P->left ? "left" : "right", P->out ? " (out)" : P->leaving ? " (grace)" : "");
    return out + icons;
}

void closeMenu() {
    if (g_menu && !g_menu->box.empty() && menuAnimOn() && !g_menu->editing) {
        const float P = menuOpenP(*g_menu);
        g_menuGhost   = SMenuGhost{.menu = std::move(*g_menu), .closedAt = Time::steadyNow(), .from = std::min(P, 1.F)};
        g_menuGhost->menu.closedAt = g_menuGhost->closedAt;
    }
    g_menu.reset();
}

// TYPE TO FILTER (owner, 2026-11-26): with `dock:menu_filter` on, any open
// menu hears typing, Backspace, the arrows, Return and Escape (menuFilterKey);
// off, only the Rename field takes the keyboard, as before.
bool menuWantsKeyboard() {
    return g_menu && (g_menu->editing || menuFilterOn());
}

static void menuFilterSet(SMenu& M, std::string next);

// TYPE TO FILTER (owner, 2026-11-26; `dock:menu_filter`, on by default):
// while a menu is open, typed text filters its rows, Backspace widens again,
// Up/Down step through the rows the query keeps (wrapping), Right/Left walk a
// window row's buttons (Left past the first returns to the row; a split row's
// segments are its stops), Return acts on the selection -- or, with a query
// and nothing selected, on the first match -- and Escape clears a query before
// it closes. Only plain keys reach here (KeyRouter: no Super/Ctrl/Alt chord,
// no desktop key), and only while a menu is open; Tab, F-keys and the rest go
// where they were going.
namespace {
    PHLMONITOR menuMonitor(const SMenu& M) {
        for (const auto& MON : State::monitorState()->monitors())
            if (MON && MON->m_id == M.monitor)
                return MON;
        return nullptr;
    }
    std::string menuAppName(const SItem& item) {
        if (!item.uri.empty() || item.stack)
            return item.locationName;
        if (const auto* ENTRY = AppSearch::entryForId(itemDesktopId(item)); ENTRY && !ENTRY->name.empty())
            return ENTRY->name;
        if (const auto* ID = item.wmClass.starts_with("hd:") ? Hyprdrive::AppIdentity::forKey(item.wmClass) : nullptr)
            return ID->displayName;
        return item.wmClass;
    }
    // The rows as the keys see them: stops on a row the query keeps that does
    // something -- not a separator, a dimmed row, an info line or the field.
    std::vector<MenuModel::SNavRow> menuNavRows(const SMenu& M) {
        const auto                      F = menuFilterResult(M);
        std::vector<MenuModel::SNavRow> nav(M.rows.size());
        for (size_t i = 0; i < M.rows.size(); ++i) {
            const auto& R = M.rows[i];
            nav[i].selectable = F.show[i] && R.kind != ERow::Separator && !R.disabled && R.kind != ERow::InfoLine && R.kind != ERow::StackRenameField;
            nav[i].segmented  = R.segmented;
            for (const auto& B : R.inlines)
                nav[i].buttons.push_back(B.kind != ERow::Separator);
            if (R.segmented && MenuModel::firstButton(nav[i]) < 0)
                nav[i].selectable = false;
        }
        return nav;
    }
    // A window row the keys landed on that the scrolled list has out of view
    // comes into it.
    void scrollToSelection(SMenu& M) {
        if (M.scrollRows <= 0 || M.sel.row < 0 || M.sel.row >= sc<int>(M.rows.size()) || M.rows[M.sel.row].kind != ERow::Window)
            return;
        const auto F    = menuFilterResult(M);
        int        rank = 0;
        for (int i = 0; i < M.sel.row; ++i)
            if (M.rows[i].kind == ERow::Window && F.show[i])
                ++rank;
        if (rank < M.scrollTop)
            M.scrollTop = rank;
        else if (rank >= M.scrollTop + M.scrollRows)
            M.scrollTop = rank - M.scrollRows + 1;
    }
    void markKeyNav(SMenu& M, const PHLMONITOR& mon) {
        M.keyNav = true;
        if (mon && g_pInputManager)
            M.keyNavAt = (g_pInputManager->getMouseCoordsInternal() - mon->m_position) * mon->m_scale;
    }
    bool menuFilterKey(SMenu& M, uint32_t keycode) {
        const auto MON    = menuMonitor(M);
        const auto DAMAGE = [&] {
            if (MON)
                g_pHyprRenderer->damageMonitor(MON);
        };
        switch (keycode) {
            case 29: case 42: case 54: case 56: case 97: case 100: case 125: case 126: return false; // modifiers
            default: break;
        }
        if (keycode == 1) { // ESC: the query first, then the menu
            if (MenuModel::escapeAction(M.query) == MenuModel::EEscape::ClearFilter) {
                M.query.clear();
                TextInput::resetCompose();
                M.sel = M.keyNav ? MenuModel::keepOrFirst(menuNavRows(M), M.sel) : MenuModel::SSel{};
                DAMAGE();
                return true;
            }
            DAMAGE();
            closeMenu();
            return true;
        }
        const auto NAV = [&](MenuModel::ENav dir) {
            M.sel = MenuModel::navMove(menuNavRows(M), M.keyNav ? M.sel : MenuModel::SSel{}, dir);
            markKeyNav(M, MON);
            scrollToSelection(M);
            DAMAGE();
            return true;
        };
        switch (keycode) {
            case 103: return NAV(MenuModel::ENav::Up);
            case 108: return NAV(MenuModel::ENav::Down);
            case 105: return M.keyNav ? NAV(MenuModel::ENav::Left) : true;
            case 106: return M.keyNav ? NAV(MenuModel::ENav::Right) : true;
            default: break;
        }
        if (keycode == 28 || keycode == 96) { // RETURN, KP ENTER
            auto sel = M.keyNav ? M.sel : MenuModel::SSel{};
            if (sel.row < 0 && !MenuModel::trimmedQuery(M.query).empty())
                sel = MenuModel::keepOrFirst(menuNavRows(M), {});
            if (sel.row < 0 || sel.row >= sc<int>(M.rows.size()) || !MON)
                return true;
            const auto& R   = M.rows[sel.row];
            const CBox  BOX = sel.inl >= 0 && sel.inl < sc<int>(R.inlines.size()) ? R.inlines[sel.inl].box : R.box;
            if (BOX.empty())
                return true; // not on screen this frame (scrolled, still unfolding): nothing to press
            DAMAGE();
            menuActivate(MON, sc<size_t>(sel.row), sel.inl, BOX.middle());
            return true;
        }
        std::string next = M.query;
        if (keycode == 14) { // BACKSPACE
            if (next.empty())
                return true;
            TextInput::popCodepoint(next);
        } else if (const auto K = TextInput::keyFor(overviewActiveXkbState(), keycode); K.consume) {
            if (K.text.empty())
                return true; // a compose sequence still open
            if (MenuModel::trimmedQuery(next + K.text).empty())
                return true; // whitespace never starts a query (as the overview's search)
            next += K.text;
        } else
            return false;
        menuFilterSet(M, std::move(next));
        return true;
    }
}

// The filter's query becomes `next` (a key, or an input method's commit).
static void menuFilterSet(SMenu& M, std::string next) {
    if (next == M.query)
        return;
    const auto MON = menuMonitor(M);
    if (M.appName.empty())
        M.appName = menuAppName(M.item);
    M.query = std::move(next);
    // Typing selects the first match, so Return opens it; erasing keeps
    // the selection while its row is still there.
    M.sel = MenuModel::keepOrFirst(menuNavRows(M), M.keyNav ? M.sel : MenuModel::SSel{});
    if (MenuModel::trimmedQuery(M.query).empty() && !M.keyNav)
        M.sel = {};
    else
        markKeyNav(M, MON);
    scrollToSelection(M);
    if (MON)
        g_pHyprRenderer->damageMonitor(MON);
}

// What an overlay menu's field holds at most, in bytes.
static constexpr size_t OVERLAY_FIELD_MAX = 512;

// The Rename field's text gets `text` (a key, or an input method's commit):
// typing over the untouched name replaces it, as any rename field does.
static void renameType(SMenu& M, const std::string& text) {
    if (M.editFresh)
        M.editText.clear();
    // An overlay menu's field (Add Tag…) takes a line, not a document.
    if (M.overlay && M.editText.size() + text.size() > OVERLAY_FIELD_MAX)
        return;
    M.editText += text;
    M.editFresh          = false;
    M.rows.front().label = M.editText + "\u2502";
    for (const auto& MON : State::monitorState()->monitors())
        if (MON && MON->m_id == M.monitor)
            g_pHyprRenderer->damageMonitor(MON);
}

// 1: the open menu's filter takes typing, 2: its Rename field does, 0: neither
// (no menu, an overlay menu, the filter off).
int menuTextField() {
    if (!g_menu)
        return 0;
    if (g_menu->editing)
        return 2; // the Rename field, or an overlay menu's (Add Tag…)
    if (g_menu->overlay)
        return 0;
    return menuFilterOn() ? 1 : 0;
}

// The two fields' input method (Ime.hpp).
void registerMenuIme() {
    using Hyprdrive::Ime::EField;
    const auto DAMAGE = [] {
        if (!g_menu)
            return;
        for (const auto& MON : State::monitorState()->monitors())
            if (MON && MON->m_id == g_menu->monitor)
                g_pHyprRenderer->damageMonitor(MON);
    };
    Hyprdrive::Ime::setField(EField::DockFilter,
                             {.insert =
                                  [](const std::string& text) {
                                      if (menuTextField() != 1)
                                          return;
                                      auto& M = *g_menu;
                                      if (MenuModel::trimmedQuery(M.query + text).empty())
                                          return; // whitespace never starts a query
                                      menuFilterSet(M, M.query + text);
                                  },
                              .erase =
                                  [](size_t bytes) {
                                      if (menuTextField() != 1)
                                          return;
                                      std::string next = g_menu->query;
                                      TextInput::eraseBytesBefore(next, bytes);
                                      menuFilterSet(*g_menu, std::move(next));
                                  },
                              .changed = DAMAGE,
                              .text    = [] { return g_menu ? g_menu->query : std::string{}; }});
    Hyprdrive::Ime::setField(EField::DockRename,
                             {.insert =
                                  [](const std::string& text) {
                                      if (menuTextField() == 2)
                                          renameType(*g_menu, text);
                                  },
                              .erase =
                                  [](size_t bytes) {
                                      if (menuTextField() != 2)
                                          return;
                                      auto& M = *g_menu;
                                      if (M.editFresh)
                                          M.editText.clear();
                                      else
                                          TextInput::eraseBytesBefore(M.editText, bytes);
                                      M.editFresh = false;
                                      renameType(M, "");
                                  },
                              .changed = DAMAGE,
                              .text    = [] { return g_menu ? g_menu->editText : std::string{}; }});
}

// The Rename field's keys. Enter saves (an unchanged or empty name restores the
// folder's own), Esc cancels, and every other key belongs to the field while it
// is up -- nothing typed at it reaches the window underneath. Without the field,
// the filter's keys (menuFilterKey) when `dock:menu_filter` is on, else none.
bool menuHandleKey(uint32_t keycode) {
    if (!menuWantsKeyboard())
        return false;
    auto& M = *g_menu;
    if (M.overlay && !M.editing)
        return overlayHandleKey(keycode);
    if (M.overlay && (keycode == 28 || keycode == 96)) { // ENTER, KP_ENTER: the field's text to its handler
        const auto ACT    = M.act;
        const auto SERIAL = M.serial;
        const auto ACTION = M.overlayField + M.editText;
        TextInput::resetCompose();
        for (const auto& MON : State::monitorState()->monitors())
            if (MON && MON->m_id == M.monitor)
                g_pHyprRenderer->damageMonitor(MON);
        overlayReply(SERIAL, ACT ? ACT(ACTION) : OverlayMenu::SReply{});
        return true;
    }
    if (!M.editing)
        return menuFilterOn() && menuFilterKey(M, keycode);
    if (keycode == 28) { // ENTER
        const auto BASE = Stacks::labelFor(M.item.stackPath);
        Stacks::setLabel(M.item.stackPath, M.editText == BASE ? std::string{} : M.editText);
        closeMenu();
        return true;
    }
    if (keycode == 1) { // ESC
        closeMenu();
        return true;
    }
    switch (keycode) {
        case 29: case 42: case 54: case 56: case 97: case 100: case 125: case 126: return false; // modifiers
        default: break;
    }
    if (keycode == 14) { // BACKSPACE: on the untouched name, clears it all
        if (M.editFresh)
            M.editText.clear();
        else
            TextInput::popCodepoint(M.editText);
    } else if (const auto K = TextInput::keyFor(overviewActiveXkbState(), keycode); K.consume) {
        renameType(M, K.text);
        return true;
    } else
        return true;
    M.editFresh = false;
    M.rows.front().label = M.editText + "\u2502";
    for (const auto& MON : State::monitorState()->monitors())
        if (MON && MON->m_id == M.monitor)
            g_pHyprRenderer->damageMonitor(MON);
    return true;
}

bool menuContains(PHLMONITOR monitor, const Vector2D& point) {
    return g_menu && monitor && g_menu->monitor == monitor->m_id && !g_menu->box.empty() && g_menu->box.containsPoint(point);
}
namespace DockDetail {

    int infoPollCb(void*) {
        if (!g_menu || !g_menu->infoView)
            return 0;
        for (const auto& MON : State::monitorState()->monitors())
            if (MON && MON->m_id == g_menu->monitor)
                g_pHyprRenderer->damageMonitor(MON);
        if (AppInfo::generation() == g_menu->infoGen && g_infoPoll)
            wl_event_source_timer_update(g_infoPoll, 60);
        return 0;
    }
}

void armInfoPoll() {
    if (!g_infoPoll)
        g_infoPoll = wl_event_loop_add_timer(g_pCompositor->m_wlEventLoop, infoPollCb, nullptr);
    if (g_infoPoll)
        wl_event_source_timer_update(g_infoPoll, 60);
}

void stopUrgentHopTimer() {
    if (g_hopTimer) {
        wl_event_source_remove(g_hopTimer);
        g_hopTimer = nullptr;
    }
}

void stopInfoPoll() {
    if (g_infoPoll) {
        wl_event_source_remove(g_infoPoll);
        g_infoPoll = nullptr;
    }
}

bool menuClick(PHLMONITOR monitor, const Vector2D& point) {
    if (!menuContains(monitor, point))
        return false;
    if (g_menu->overlay)
        return overlayMenuClick(point);

    const auto ROW = std::ranges::find_if(g_menu->rows, [&](const SRow& row) { return row.kind != ERow::Separator && !row.box.empty() && row.box.containsPoint(point); });
    if (ROW == g_menu->rows.end())
        return false; // the plate, between rows: swallowed by the caller, menu stays up

    int inl = -1;
    for (size_t b = 0; b < ROW->inlines.size(); ++b)
        if (!ROW->inlines[b].box.empty() && ROW->inlines[b].box.containsPoint(point)) {
            inl = sc<int>(b);
            break;
        }
    return menuActivate(monitor, sc<size_t>(ROW - g_menu->rows.begin()), inl, point);
}

namespace DockDetail {
bool menuActivate(PHLMONITOR monitor, size_t rowIndex, int inl, const Vector2D& point) {
    if (!g_menu || rowIndex >= g_menu->rows.size())
        return false;
    const auto ROW = g_menu->rows.begin() + sc<std::ptrdiff_t>(rowIndex);

    // A window row's button: the move it names, for that row's window.
    const auto MON     = monitor;
    const bool ARMED   = menuButtonsArmed(*g_menu, point, MON ? MON->m_scale : 1.F);
    if (inl >= 0 && sc<size_t>(inl) < ROW->inlines.size()) {
        const auto& B = ROW->inlines[sc<size_t>(inl)];
        if (!ARMED)
            return true; // just after a close: the row that slid under the pointer is not clicked
        if (B.kind == ERow::Separator)
            return true; // an empty slot: not a button, and not the row either
        const auto ITEM = g_menu->item;
        const auto P    = MenuModel::pickFor(*ROW, inl); // the button's kind, ITS row's window
        SRow       PICK{.kind = P.kind, .label = B.label, .window = P.window};
        // An "Always Open in" chip is a setting, not an action: it flips and
        // the menu stays up, the chip lit (or not) where the pointer is.
        if (B.kind == ERow::AlwaysEmptyWorkspace || B.kind == ERow::AlwaysFullscreen || B.kind == ERow::AlwaysScratchpad) {
            activateRow(monitor, ITEM, PICK);
            // Re-read in place, not rebuilt: the rows keep the boxes the
            // pointer is being hit-tested against, so the hover does not blink.
            const auto ID = itemDesktopId(ITEM);
            for (auto& C : ROW->inlines)
                C.on = C.kind == ERow::AlwaysFullscreen     ? opensInFullscreen(ID) :
                       C.kind == ERow::AlwaysEmptyWorkspace ? opensInEmptyDesktop(ID) :
                       C.kind == ERow::AlwaysScratchpad     ? opensInScratchpad(ID) :
                                                              C.on;
            return true;
        }
        // A window row's close: the menu stays up for the app's other
        // windows, and the row leaves it once the window has really gone
        // (onWindowClose; a client that asks its user first keeps its row).
        // The last window's close is Quit's flow: the menu goes with it.
        if (B.kind == ERow::CloseWindow && !g_menu->windowScope) {
            const auto MINE   = ROW->window.lock();
            const bool OTHERS = std::ranges::any_of(g_menu->rows, [&](const SRow& r) {
                const auto W = r.kind == ERow::Window ? r.window.lock() : PHLWINDOW{};
                return W && W != MINE && W->mapped();
            });
            if (OTHERS) {
                g_menu->guarded    = true;
                g_menu->guardSince = Time::steadyNow();
                g_menu->guardAt    = point;
                activateRow(monitor, ITEM, PICK);
                return true;
            }
        }
        closeMenu();
        activateRow(monitor, ITEM, PICK);
        return true;
    }
    if (ROW->segmented)
        return true; // between two segments, or on the row's own label: nothing

    // Get Info / Back: the menu stays up and changes what it shows.
    // Dock stacks A: Empty Folder asks first, in place; Rename becomes a field.
    if (ROW->kind == ERow::StackEmptyAsk) {
        const auto N = StackReader::listing(g_menu->item.stackPath).entries.size();
        menuRowsReplaced(*g_menu);
        g_menu->rows = {
            SRow{.kind = ERow::InfoLine, .label = "Move " + std::to_string(N) + (N == 1 ? " item" : " items") + " to Trash?", .glyph = MenuGlyph::TRASH},
            SRow{.kind = ERow::Separator},
            SRow{.kind = ERow::StackEmptyCancel, .label = "Cancel", .glyph = MenuGlyph::BACK},
            SRow{.kind = ERow::StackEmptyConfirm, .label = "Move to Trash", .glyph = MenuGlyph::TRASH, .danger = true},
        };
        return true;
    }
    // Empty Trash asks first when Nautilus will not: without it the empty is
    // `gio trash --empty`, which deletes for good and asks nothing.
    if (ROW->kind == ERow::EmptyTrash && !ROW->disabled && !Locations::emptyTrashAsksFirst()) {
        const auto N = Locations::trashCount();
        menuRowsReplaced(*g_menu);
        g_menu->rows = {
            SRow{.kind = ERow::InfoLine, .label = N ? "Delete " + std::to_string(N) + (N == 1 ? " item" : " items") + " for good?" : std::string{"Empty the Trash for good?"}, .glyph = MenuGlyph::TRASH},
            SRow{.kind = ERow::Separator},
            SRow{.kind = ERow::StackEmptyCancel, .label = "Cancel", .glyph = MenuGlyph::BACK},
            SRow{.kind = ERow::EmptyTrashConfirm, .label = "Empty Trash", .glyph = MenuGlyph::TRASH, .danger = true},
        };
        return true;
    }
    if (ROW->kind == ERow::StackEmptyCancel) {
        menuRowsReplaced(*g_menu);
        g_menu->rows = buildRows(g_menu->item, monitor);
        return true;
    }
    if (ROW->kind == ERow::StackRename) {
        menuRowsReplaced(*g_menu);
        g_menu->editing   = true;
        g_menu->editText  = g_menu->item.locationName;
        g_menu->editFresh = true;
        g_menu->rows     = {SRow{.kind = ERow::StackRenameField, .label = g_menu->editText + "\u2502", .glyph = MenuGlyph::PENCIL, .hint = "type to rename \u00b7 \u21b5 save"}};
        return true;
    }
    if (ROW->kind == ERow::StackRenameField || ROW->kind == ERow::InfoLine || ROW->disabled)
        return true; // the field and the question are not buttons

    // A setting, like the "Always Open in" chips: it flips and the menu stays
    // on Get Info, the check drawn (or gone) where the pointer is.
    if (ROW->kind == ERow::InfoHideDockFs) {
        toggleHideDockInFullscreen(ROW->exec);
        ROW->glyph = hidesDockInFullscreen(ROW->exec) ? MenuGlyph::CHECK : "";
        return true;
    }
    if (ROW->kind == ERow::InfoNeverScratchpad) {
        toggleNeverScratchpad(ROW->exec);
        ROW->glyph = neverMovesToScratchpad(ROW->exec) ? MenuGlyph::CHECK : "";
        return true;
    }
    // Hidden, the app's icon and previews are gone: the menu goes with them.
    if (ROW->kind == ERow::InfoHideFromDock) {
        const auto ID = ROW->exec;
        closeMenu();
        dismissHoverPanelNow(); // a preview's menu: its pane is the app's
        toggleHiddenFromDock(ID);
        return true;
    }
    // The attention pair: exclusive, so both rows are re-read.
    if (ROW->kind == ERow::InfoAttnFocus || ROW->kind == ERow::InfoAttnNever) {
        const auto ID = ROW->exec;
        toggleAttention(ID, ROW->kind == ERow::InfoAttnNever);
        for (auto& R : g_menu->rows) {
            if (R.kind == ERow::InfoAttnFocus && R.exec == ID)
                R.glyph = focusesOnAttention(ID) && !neverAsksAttention(ID) ? MenuGlyph::CHECK : "";
            else if (R.kind == ERow::InfoAttnNever && R.exec == ID)
                R.glyph = neverAsksAttention(ID) ? MenuGlyph::CHECK : "";
        }
        return true;
    }
    if (ROW->kind == ERow::Details || ROW->kind == ERow::InfoBack) {
        const bool INFO    = ROW->kind == ERow::Details;
        const auto ITEM    = g_menu->item;
        menuRowsReplaced(*g_menu);
        g_menu->infoView   = INFO;
        g_menu->infoGen    = AppInfo::generation();
        g_menu->rows       = INFO ? infoRows(ITEM) : buildRows(ITEM, monitor);
        if (INFO)
            armInfoPoll();
        return true;
    }

    // Copied before the menu goes away: activating a row can close the overview,
    // and g_menu must not be read through after that.
    const auto ITEM = g_menu->item;
    const auto PICK = *ROW;
    closeMenu();

    activateRow(monitor, ITEM, PICK);
    return true;
}
}
}
