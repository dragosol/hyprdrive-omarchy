#include "PluginParts.hpp"
#include "FunctionHooks.hpp"
#include "IdentityDebug.hpp"
#include "SearchPrefs.hpp"
#include "Ime.hpp"
#include "QuickLook.hpp"
using namespace PluginDetail;

namespace PluginDetail {
// `hyprctl dispatch 'hl.plugin.hyprdrive.debug("frames")'` -- why is each
// monitor being asked to repaint right now?
//
// Why this is permanent rather than another probe build: a monitor that
// repaints when nothing moves is the most expensive bug class in this plugin
// (measured 2026-09-15: DP-1 held near 100 fps by a settled overview), and
// every hunt for one so far has cost a stress rig, a custom build and -- twice
// -- the user's session. Reading the answer out of the live compositor costs
// nothing when nobody asks.
//
// The report comes back as `.error` so plain `hyprctl dispatch` prints it; a
// dispatcher has no other way to say anything back. It is also written to the
// Hyprland log for whoever reads that instead.
SDispatchResult onDebugDispatcher(std::string arg) {
    auto& S = g_overviewRegistry.search;
    CConstVarList     data(arg, 0, 's', true);
    const std::string TOPIC = std::string{data[0]};
    // `gesture state`: how many overviews are open, and the modifiers held --
    // the line native's synthetic-gesture topic reports, which the shared
    // behaviour gates read ("N overview(s) open"). This build has no synthetic
    // gestures (native's DebugGesture), so a script is refused.
    if (TOPIC == "gesture") {
        if (data.size() > 1 && data[1] == "state") {
            size_t open = 0;
            for (const auto& O : scrollOverviews())
                if (O && !O->isClosing())
                    ++open;
            return {.success = false,
                    .error   = std::format("hyprdrive gesture: {} overview(s) open, mods {}", open, g_pInputManager ? static_cast<uint32_t>(g_pInputManager->getModsFromAllKBs()) : 0)};
        }
        return {.success = false, .error = "hyprdrive:debug gesture: only `gesture state` in this build (no synthetic gestures)"};
    }
    // `activate <class>`: exactly a left click on that app's dock icon, for the
    // nested test rig (whose dock no real pointer can reach).
    if (TOPIC == "activate") {
        const std::string CLASS = data.size() > 1 ? std::string{data[1]} : std::string{};
        if (!Hyprdrive::Dock::debugActivate(Desktop::focusState()->monitor(), CLASS))
            return {.success = false, .error = std::format("hyprdrive:debug activate: no dock item for class {}", CLASS)};
        return {};
    }
    // `quicklook show|toggle <path> [x y w h]` / `quicklook close [x y w h]` /
    // `quicklook state`: Space's preview (QuickLook.hpp) as the stack fan
    // drives it, the box being the item's (global logical px), for the
    // nested rig whose dock no real pointer can reach.
    if (TOPIC == "quicklook") {
        const std::string  VERB = data.size() > 1 ? std::string{data[1]} : std::string{};
        auto               box  = [&](size_t at) -> std::optional<CBox> {
            if (data.size() < at + 4)
                return std::nullopt;
            try {
                return CBox{std::stod(std::string{data[at]}), std::stod(std::string{data[at + 1]}), std::stod(std::string{data[at + 2]}), std::stod(std::string{data[at + 3]})};
            } catch (...) { return std::nullopt; }
        };
        if (VERB == "show" || VERB == "toggle")
            Hyprdrive::QuickLook::show(data.size() > 2 ? std::string{data[2]} : std::string{}, VERB == "toggle", box(3));
        else if (VERB == "close")
            Hyprdrive::QuickLook::close(box(2));
        const auto APP = Hyprdrive::QuickLook::app();
        return {.success = false,
                .error   = std::format("quicklook app={} shown={}", APP == Hyprdrive::QuickLook::EApp::Sushi ? "sushi" : APP == Hyprdrive::QuickLook::EApp::Folio ? "folio" : "none",
                                     Hyprdrive::QuickLook::shownPath())};
    }
    // `movehere <class>`: the dock menu's "Move to this workspace" on that
    // app's window, to the focused monitor's desktop.
    if (TOPIC == "movehere") {
        const std::string CLASS = data.size() > 1 ? std::string{data[1]} : std::string{};
        if (!Hyprdrive::Dock::debugMoveHere(Desktop::focusState()->monitor(), CLASS))
            return {.success = false, .error = std::format("hyprdrive:debug movehere: no window of class {}", CLASS)};
        return {};
    }
    // `tile <class>`: where that app's window is drawn in the focused
    // monitor's open overview (monitor-local render px), so a test clicks it
    // with a real pointer instead of guessing at a screenshot.
    if (TOPIC == "tile") {
        const std::string CLASS   = data.size() > 1 ? std::string{data[1]} : std::string{};
        const auto        MONITOR = Desktop::focusState()->monitor();
        const auto        OV      = MONITOR ? openScrollOverviewForMonitor(MONITOR) : nullptr;
        if (!OV)
            return {.success = false, .error = "hyprdrive:debug tile: no open overview"};
        for (const auto& W : Desktop::windowState()->windows()) {
            if (!W || !W->mapped() || W->metadata().appID() != CLASS)
                continue;
            const auto B = OV->tileBox(W);
            if (B.width < 1 || B.height < 1)
                continue;
            return {.success = false, .error = std::format("tile {} {} {} {} {}", CLASS, sc<int>(B.x), sc<int>(B.y), sc<int>(B.width), sc<int>(B.height))};
        }
        return {.success = false, .error = std::format("hyprdrive:debug tile: no tile for class {}", CLASS)};
    }
    // `drawn <class>`: where the last tile pass DREW that app's window (the
    // same px as `tile`). `tile` asks the layout again; this is what is on the
    // screen, so a jump the layout would not make shows here and not there.
    if (TOPIC == "drawn") {
        const std::string CLASS   = data.size() > 1 ? std::string{data[1]} : std::string{};
        const auto        MONITOR = Desktop::focusState()->monitor();
        const auto        OV      = MONITOR ? openScrollOverviewForMonitor(MONITOR) : nullptr;
        if (!OV)
            return {.success = false, .error = "hyprdrive:debug drawn: no open overview"};
        for (const auto& W : Desktop::windowState()->windows()) {
            if (!W || !W->mapped() || W->metadata().appID() != CLASS)
                continue;
            const auto B = OV->drawnTileBox(W);
            if (B.width < 1 || B.height < 1)
                continue;
            return {.success = false, .error = std::format("drawn {} {} {} {} {}", CLASS, sc<int>(B.x), sc<int>(B.y), sc<int>(B.width), sc<int>(B.height))};
        }
        return {.success = false, .error = std::format("hyprdrive:debug drawn: no drawn tile for class {}", CLASS)};
    }
    // `probe_draw on|off`: while on, every time a tile's window is drawn the
    // HOVERED tile's box is asked for, from inside that draw (Window.hpp
    // g_midDrawProbe) -- the box query a real session makes mid-draw and the
    // rig does not (#9, #7). A test instrument; off by default.
    // `probe_draw self`: every draw asks for the box of the window it is
    // drawing -- in the strip too, where that window is drawn as a mini (#10).
    if (TOPIC == "probe_draw") {
        const std::string MODE = data.size() > 1 ? std::string{data[1]} : std::string{};
        if (MODE == "self") {
            OverviewWindow::g_midDrawProbe = [](const PHLWINDOW& drawn) {
                const auto MONITOR = drawn ? drawn->m_monitor.lock() : nullptr;
                if (const auto OV = MONITOR ? openScrollOverviewForMonitor(MONITOR) : nullptr)
                    (void)OV->tileBox(drawn);
            };
            return {.success = false, .error = "probe_draw self"};
        }
        if (MODE != "on") {
            OverviewWindow::g_midDrawProbe = nullptr;
            return {.success = false, .error = "probe_draw off"};
        }
        OverviewWindow::g_midDrawProbe = [](const PHLWINDOW& drawn) {
            const auto HOVERED = Hyprdrive::TileChrome::hovered();
            if (!HOVERED || HOVERED == drawn)
                return;
            const auto MONITOR = HOVERED->m_monitor.lock();
            if (const auto OV = MONITOR ? openScrollOverviewForMonitor(MONITOR) : nullptr)
                (void)OV->tileBox(HOVERED);
        };
        return {.success = false, .error = "probe_draw on"};
    }
    // `hooks`: every Hyprland function the plugin hooked, in creation order
    // (FunctionHooks.hpp) -- owner, name, address, demangled signature.
    if (TOPIC == "hooks") {
        const auto  LINES  = Hyprdrive::FunctionHooks::dump();
        std::string report = std::format("hyprdrive hooks: {}", LINES.size());
        for (const auto& L : LINES)
            report += "\n" + L;
        return {.success = false, .error = report};
    }
    // `identity`: per mapped window, what AppIdentity's fast tier resolves
    // from Hyprland's in-memory fields (IdentityDebug.hpp). Inspection only.
    if (TOPIC == "identity")
        return {.success = false, .error = Hyprdrive::AppIdentity::debugReport()};
    // `xgeom`: XGeometry's view of the focused window right now.
    if (TOPIC == "xgeom")
        return {.success = false, .error = "xgeom " + Hyprdrive::XGeometry::status()};
    // `ripple [x y]`: the hot corner's ripple on the focused monitor, from its
    // top-left corner or from global logical (x, y) -- the rig has no pointer
    // that can reach a corner.
    if (TOPIC == "ripple") {
        auto MONITOR = Desktop::focusState()->monitor();
        if (!MONITOR)
            return {.success = false, .error = "hyprdrive:debug ripple: no monitor"};
        Vector2D origin = MONITOR->logicalBox().pos();
        if (data.size() > 2) {
            try {
                origin = Vector2D{std::stod(std::string{data[1]}), std::stod(std::string{data[2]})};
            } catch (...) { return {.success = false, .error = "hyprdrive:debug ripple: x y must be numbers"}; }
            // The monitor the point is on (a corner sits on the box's edge).
            for (const auto& M : State::monitorState()->monitors())
                if (M && M->m_enabled && M->logicalBox().copy().expand(1).containsPoint(origin))
                    MONITOR = M;
        }
        Hyprdrive::Ripple::trigger(MONITOR, origin);
        return {};
    }
    // `scratchpad`: exactly a click on the overview's Scratchpad cell -- show
    // the default scratchpad, then close the overview (the test rig's trigger).
    if (TOPIC == "scratchpad") {
        const auto MONITOR = Desktop::focusState()->monitor();
        Hyprdrive::Scratchpad::show(Hyprdrive::Scratchpad::ensureDefault(MONITOR));
        if (const auto OV = scrollOverviewForMonitor(MONITOR))
            OV->close();
        return {};
    }
    // `type <text>` / `type`: set the open overview's search query as if typed
    // (empty clears it) -- the rig has no keyboard that reaches the overview.
    // `motion`: which animation:curve preset the engine is ACTUALLY using, and
    // the three curves at t = 0.25 / 0.5 -- a preset that reads as the house
    // one here is not reaching the animations.
    // `dockmenu`: the dock's hover pane cells and its open menu's row boxes.
    // `stripclean`: the overview strip's Clean Up button (box, state, bump).
    if (TOPIC == "stripclean")
        return {.success = false, .error = overviewStripCleanupReport(nullptr)};
    // `ime`: the input-method helper and the field it serves (Ime.hpp).
    if (TOPIC == "ime")
        return {.success = false, .error = Hyprdrive::Ime::report()};
    if (TOPIC == "dockmenu")
        return {.success = false, .error = Hyprdrive::Dock::debugMenuReport(Desktop::focusState()->monitor())};
    // `menutrace [clear]`: the context menus' last frames (Dock::menuTraceReport).
    if (TOPIC == "menutrace")
        return {.success = false, .error = Hyprdrive::Dock::menuTraceReport(data.size() > 1 && data[1] == "clear")};
    // `searchprefs`: the search's pins, hidden results and lessons (SearchPrefs.hpp):
    // the file, the counts, what is still owed to it.
    if (TOPIC == "searchprefs")
        return {.success = false, .error = Hyprdrive::SearchPrefs::report()};
    // `attention <address>`: the window asks for attention the way an
    // xdg-activation request does (Hyprland's own CWindow::activate, which
    // focuses only with misc:focus_on_activate) -- the rig's clients cannot ask.
    // Then the window's urgent flag and who has focus, for the gate to read.
    if (TOPIC == "attention") {
        const std::string ADDR = data.size() > 1 ? std::string{data[1]} : std::string{};
        PHLWINDOW  target;
        for (const auto& W : Desktop::windowState()->windows())
            if (W && W->m_isMapped && std::format("{:x}", rc<uintptr_t>(W.get())) == (ADDR.starts_with("0x") ? ADDR.substr(2) : ADDR))
                target = W;
        if (!target)
            return {.success = false, .error = "attention: no mapped window " + ADDR};
        target->activate(false);
        const auto F = Desktop::focusState()->window();
        return {.success = false, .error = std::format("attention: urgent {} focused {}", Hyprdrive::Compat::urgent(target) ? 1 : 0, F == target ? 1 : 0)};
    }
    // `rows`: each monitor's row of desktops -- Omarchy's workspace blocks on
    // or off, the block file as read, guests and stale records, members and visitors.
    if (TOPIC == "rows")
        return {.success = false, .error = Hyprdrive::Rows::debugReport()};
    if (TOPIC == "glass") {
        const auto C = Hyprdrive::Config::dockBackgroundColor();
        return {.success = false, .error = std::format("hyprdrive glass: tint #{:02x}{:02x}{:02x} alpha {:.3f}", sc<int>(std::round(C.r * 255)), sc<int>(std::round(C.g * 255)),
                                                       sc<int>(std::round(C.b * 255)), C.a)};
    }
    // `bartint`: the light-bar decision per monitor -- the bar's measured
    // coverage and text colour, eligible or not, the progress it was drawn at.
    if (TOPIC == "bartint")
        return {.success = false, .error = Hyprdrive::BarTint::debugReport()};
    if (TOPIC == "windows")
        return {.success = false, .error = Hyprdrive::SizeAck::report()};
    // `mosaicstack`: Mosaic's stack hold (mosaic:stack_columns) -- the drag,
    // the window held over and the zone, the hold, the group's light.
    if (TOPIC == "mosaicstack")
        return {.success = false, .error = Hyprdrive::Mosaic::stackReport()};
    // `desktop`: the desktop strip -- moving or idle, its row, where it is.
    if (TOPIC == "desktop")
        return {.success = false, .error = "hyprdrive " + Hyprdrive::DesktopSwitch::debugReport()};
    if (TOPIC == "motion") {
        using Hyprdrive::Motion::ERole;
        const auto E = [](ERole r, float t) { return Hyprdrive::Motion::ease(r, t); };
        return {.success = false,
                .error   = std::format("hyprdrive motion: house={} decel(.25)={:.3f} decel(.5)={:.3f} accel(.5)={:.3f} pop(.5)={:.3f} | blur minimize {:.3f}@.25 swipe {:.3f}@.25",
                                       Hyprdrive::Motion::housePreset(), E(ERole::DECEL, 0.25F), E(ERole::DECEL, 0.5F), E(ERole::ACCEL, 0.5F), E(ERole::POP, 0.5F),
                                       Hyprdrive::FlightBlur::amount(Hyprdrive::FlightBlur::ESite::MINIMIZE, 0.25F),
                                       Hyprdrive::FlightBlur::amount(Hyprdrive::FlightBlur::ESite::SWIPE, 0.25F)) +
                       // Per blur site since the last `motion` read (which resets them):
                       // asked / smeared / drawn, trail length, shutter (FlightBlur.hpp).
                       " || " + Hyprdrive::FlightBlur::debugReport(true)};
    }
    // `mem`: what hyprdrive holds on the GPU, as far as it can count it.
    if (TOPIC == "mem") {
        const auto [N, BYTES] = OverviewWindow::texturePrefilterCacheBytes();
        std::string report    = std::format("hyprdrive mem: prefilter {} entries {:.1f} MiB", N, BYTES / 1048576.0);
        for (const auto& M : State::monitorState()->monitors())
            if (M)
                report += std::format("  | {} {}x{} full-screen RGBA8 = {:.1f} MiB", M->m_name, (int)M->m_transformedSize.x, (int)M->m_transformedSize.y,
                                      M->m_transformedSize.x * M->m_transformedSize.y * 4.0 / 1048576.0);
        report += Hyprdrive::wallpaperStashReport();
        return {.success = false, .error = report};
    }
    // `exclusive`: the layer surfaces holding the keyboard EXCLUSIVELY. While
    // any is mapped Hyprland refuses every window focus (rawWindowFocus) --
    // clicks and typing on windows go nowhere, the overview and dock still work
    // (user, 2026-11-06, after a lock + unlock). Names who holds it.
    if (TOPIC == "exclusive") {
        std::string report = std::format("hyprdrive exclusive: {}", g_pInputManager ? g_pInputManager->m_exclusiveKeyboardLSes.size() : 0);
        if (g_pInputManager)
            for (const auto& REF : g_pInputManager->m_exclusiveKeyboardLSes) {
                const auto LS = REF.lock();
                if (!LS) {
                    report += " | (expired)";
                    continue;
                }
                const auto MON = LS->m_monitor.lock();
                const pid_t pid = LS->getPID();
                report += std::format(" | ns={} pid={} mon={} mapped={} layer={} box={},{} {}x{}", LS->m_namespace, pid, MON ? MON->m_name : std::string{"(none)"},
                                      LS->mapped() ? 1 : 0, LS->m_layer, (int)LS->m_geometry.x, (int)LS->m_geometry.y, (int)LS->m_geometry.width, (int)LS->m_geometry.height);
            }
        return {.success = false, .error = report};
    }
    // `lockstate`: the lock and the overview search, for the lock gate
    // (tests/rig/headless/lock_gate.sh). The query's LENGTH, never its text.
    if (TOPIC == "lockstate")
        return {.success = false,
                .error   = std::format("hyprdrive lockstate: locked={} overviews={} accepting={} qlen={}", hyprdriveSessionLocked() ? 1 : 0, scrollOverviews().size(),
                                       overviewAcceptsSearch() ? 1 : 0, S.query.text.size())};
    // `search`: the search session and each overview's last published search
    // frame -- query, zone, selection, rows, pill, band, hit boxes (read-only).
    if (TOPIC == "search")
        return {.success = false, .error = overviewSearchReport()};
    if (TOPIC == "type") {
        const std::string Q = data.size() > 1 ? std::string{data[1]} : std::string{};
        S.query.text   = Q;
        S.query.active = !Q.empty();
        S.nav.zone     = EOverviewNavZone::Search;
        S.nav.intent   = ESearchIntent::Typing;
        afterQueryEdit(S);
        for (const auto& overview : scrollOverviews())
            if (overview)
                overview->damage();
        return {};
    }
    // `press <evdev keycode>`: one key through the overview search's own press
    // handler, as if typed -- the path `type` skips. For gates (the easter
    // egg's trigger counts presses, not queries).
    if (TOPIC == "press") {
        if (data.size() < 2)
            return {.success = false, .error = "press needs an evdev keycode"};
        try {
            const auto CODE = sc<uint32_t>(std::stoul(std::string{data[1]}));
            if (Hyprdrive::KeyboardCat::active())
                Hyprdrive::KeyboardCat::handleKey(CODE);
            else
                handleSearchPress(S, CODE);
        } catch (...) { return {.success = false, .error = "press needs an evdev keycode"}; }
        for (const auto& overview : scrollOverviews())
            if (overview)
                overview->damage();
        return {};
    }
    if (TOPIC != "frames")
        return {.success = false, .error = "hyprdrive:debug frames|mem|identity|activate <class>|movehere <class>|drawn <class>|probe_draw on|self|off|scratchpad|search|type [text]|press <keycode>"};

    std::string report = "hyprdrive frames:";
    for (const auto& monitor : State::monitorState()->monitors()) {
        if (!monitor)
            continue;

        report += "\n  " + monitor->m_name + std::format(" @{:.2f}Hz: ", monitor->m_refreshRate) + COverview::frameCadence(monitor->m_id);

        if (const auto OVERVIEW = scrollOverviewForMonitor(monitor)) {
            report += "\n  " + OVERVIEW->frameDebugLine();
            continue;
        }

        std::string line = "\n  " + monitor->m_name + " [desktop]";
        if (const auto DOCK = Hyprdrive::Dock::frameReason(monitor))
            line += std::string(" dock:") + DOCK;
        else
            line += " idle";
        report += line;
    }

    // Also to a file: the report is multi-line and a Lua error goes through
    // hyprctl's own formatting, so this is the copy that is always readable.
    const std::string STATEDIR = std::string{std::getenv("HOME") ? std::getenv("HOME") : "/tmp"} + "/.local/state/hyprdrive";
    std::filesystem::create_directories(STATEDIR);
    if (std::ofstream out(STATEDIR + "/frames.txt", std::ios::trunc); out.is_open())
        out << report << "\n";

    return {.success = false, .error = report};
}
} // namespace PluginDetail
