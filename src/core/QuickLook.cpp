#include "QuickLook.hpp"
#include "Config.hpp"
#include "Launch.hpp"
#include "DebugPaths.hpp"

#include <hyprland/src/Compositor.hpp>
#include <hyprland/src/desktop/view/window/Window.hpp>
#include <hyprland/src/desktop/state/WindowState.hpp>
#include <hyprland/src/event/EventBus.hpp>

#include <hyprutils/os/Process.hpp>

#include <gio/gio.h>
#include <systemd/sd-bus.h>
#include <unistd.h>

#include <algorithm>
#include <chrono>
#include <cstdio>
#include <cstdlib>
#include <format>
#include <sstream>
#include <string>
#include <vector>

namespace Hyprdrive::QuickLook::Detail {
    std::vector<const void*> fadeoutsNow();
    bool                     retargetNewFadeout(const std::vector<const void*>& before, const CBox& item);
    void                     suppressActivation(const PHLWINDOW& w); // 0.57: m_requestSuppression is private
}

namespace Hyprdrive::QuickLook {

    namespace {
        constexpr const char* SUSHI_CLASS = "org.gnome.NautilusPreviewer";
        constexpr const char* FOLIO_CLASS = "folio-preview";

        using clock = std::chrono::steady_clock;

        // What Hyprdrive asked for.
        std::string         g_path;               // shown (or on its way); "" = nothing
        EApp                g_app = EApp::None;   // the previewer g_path went to
        std::optional<CBox> g_from;               // the item it grows out of / shrinks into
        clock::time_point   g_askedAt{};          // the last show(): a previewer mapping soon after is ours
        PHLWINDOWREF        g_win;                // the preview window, once mapped
        PHLWINDOWREF        g_closingWin;         // close() sent to it: its unmap is ours, not the user's
        std::optional<CBox> g_shrinkInto;         // where the closing window goes

        // Folio: a process per file. The newest launch is the one wanted;
        // an older one that maps late is closed on sight.
        std::vector<pid_t> g_folioPids;
        pid_t              g_folioWant = 0;
        PHLWINDOWREF       g_folioOld;            // the swapped-out window, closed once the new one maps

        std::function<void(const PHLWINDOW&)> g_placer;
        std::function<void()>                 g_onClosed;

        CHyprSignalListener g_open, g_openLate, g_closeL, g_resize;
        wl_event_source*    g_shrinkTimer = nullptr;
        PHLWINDOWREF        g_shrinkWin;
        std::vector<const void*> g_fadeoutsBefore; // the fadeouts there were as it unmapped

        void trace(const std::string& what) {
            if (!getenv("HYPRDRIVE_QUICKLOOK_TRACE"))
                return;
            if (FILE* f = std::fopen((std::string(getenv("XDG_RUNTIME_DIR") ? getenv("XDG_RUNTIME_DIR") : "/tmp") + "/hyprdrive-quicklook.log").c_str(), "a")) {
                std::fprintf(f, "%s\n", what.c_str());
                std::fclose(f);
            }
        }

        bool keepsPointer() {
            return Hyprdrive::Config::getValue<bool>("plugin:hyprdrive:quick_look_keeps_pointer");
        }
        bool fromItem() {
            return Hyprdrive::Config::getValue<bool>("plugin:hyprdrive:quick_look_from_item");
        }

        bool sushiInstalled() {
            std::vector<std::string> dirs = {std::string(g_get_user_data_dir())};
            for (const char* const* D = g_get_system_data_dirs(); D && *D; ++D)
                dirs.emplace_back(*D);
            for (const auto& D : dirs)
                if (g_file_test((D + "/dbus-1/services/org.gnome.NautilusPreviewer.service").c_str(), G_FILE_TEST_EXISTS))
                    return true;
            return false;
        }

        // Omarchy's Folio is the `folio` binary (the unrelated GNOME notes app
        // of the same package name installs com.toolstack.Folio instead).
        std::string folioBinary() {
            const char*       ENV = std::getenv("PATH");
            std::stringstream dirs(ENV && *ENV ? ENV : "/usr/local/bin:/usr/bin:/bin");
            for (std::string dir; std::getline(dirs, dir, ':');) {
                const auto CANDIDATE = (dir.empty() ? std::string{"."} : dir) + "/folio";
                if (access(CANDIDATE.c_str(), X_OK) == 0)
                    return CANDIDATE;
            }
            return {};
        }

        sd_bus* bus() {
            static sd_bus* s_bus = nullptr;
            if (!s_bus && sd_bus_default_user(&s_bus) < 0)
                s_bus = nullptr;
            return s_bus;
        }

        // No reply awaited: Sushi is D-Bus activated, and the first preview of
        // a session would otherwise wait on a fork + exec on the compositor's
        // thread. The flush pushes the queued message out now.
        void sushiCall(const char* method, const char* uri) {
            sd_bus* B = bus();
            if (!B)
                return;
            sd_bus_message* m = nullptr;
            if (sd_bus_message_new_method_call(B, &m, "org.gnome.NautilusPreviewer", "/org/gnome/NautilusPreviewer", "org.gnome.NautilusPreviewer2", method) < 0)
                return;
            // ShowFile(s uri, s windowHandle, b closeIfAlreadyShown, s activationToken).
            // closeIfAlreadyShown is FALSE: the toggle is decided here, the same
            // way for both previewers, from what this end asked for.
            if (uri && sd_bus_message_append(m, "ssbs", uri, "", 0, "") < 0) {
                sd_bus_message_unref(m);
                return;
            }
            sd_bus_message_set_expect_reply(m, 0);
            if (sd_bus_send(B, m, nullptr) >= 0)
                sd_bus_flush(B);
            sd_bus_message_unref(m);
        }

        void folioLaunch(const std::string& path) {
            const auto BIN = folioBinary();
            if (BIN.empty())
                return;
            // A preview, not an app launch: through uwsm-app when there is one
            // (its own scope), but NOT Launch::wrap -- that tells Intent the
            // user launched an app, whose window may take the focus.
            std::string              binary = BIN;
            std::vector<std::string> args   = {"preview", "--", path};
            if (const auto& APP = Launch::uwsmApp(); !APP.empty()) {
                args.insert(args.begin(), {"--", binary});
                binary = APP;
            }
            Hyprutils::OS::CProcess proc(binary, args);
            if (!proc.runAsync())
                return;
            // uwsm-app and systemd-run --scope exec in place: the pid is folio's.
            g_folioWant = proc.pid();
            g_folioPids.push_back(g_folioWant);
            trace(std::format("folio launch pid {} {}", g_folioWant, path));
        }

        // The window's box at its goal, shrunk to the item's box with the
        // window's own shape, centred on the item: the grow starts from inside
        // the icon instead of stretching the preview to a square.
        CBox fitInto(const CBox& item, const Vector2D& size) {
            const double K = std::min(item.w / std::max(1.0, size.x), item.h / std::max(1.0, size.y));
            const double W = std::max(1.0, size.x * K), H = std::max(1.0, size.y * K);
            return CBox{item.x + (item.w - W) / 2.0, item.y + (item.h - H) / 2.0, W, H};
        }

        void growFromItem(const PHLWINDOW& w) {
            if (!g_from || !fromItem())
                return;
            const Vector2D GOALPOS = w->positionAnimation()->goal(), GOALSIZE = w->sizeAnimation()->goal();
            const CBox     START   = fitInto(*g_from, GOALSIZE);
            w->positionAnimation()->setValueAndWarp(START.pos());
            w->sizeAnimation()->setValueAndWarp(START.size());
            *w->positionAnimation() = GOALPOS;
            *w->sizeAnimation()     = GOALSIZE;
            trace(std::format("grow {} from {:.0f},{:.0f} {:.0f}x{:.0f}", w->metadata().appID(), START.x, START.y, START.w, START.h));
        }

        // Unmapped: Hyprland fades a snapshot of the window out (its own
        // fadeout object, made right after this window's close event). Aimed
        // at the item, it goes back into it.
        int shrinkTick(void*) {
            if (g_shrinkInto) {
                const bool OK = Detail::retargetNewFadeout(g_fadeoutsBefore, *g_shrinkInto);
                trace(std::format("shrink into {:.0f},{:.0f} {}", g_shrinkInto->x, g_shrinkInto->y, OK ? "done" : "no fadeout"));
            }
            g_shrinkWin.reset();
            g_shrinkInto.reset();
            g_fadeoutsBefore.clear();
            return 0;
        }

        bool ours(const PHLWINDOW& w) {
            if (!w || !isPreviewClass(w->metadata().appID()))
                return false;
            if (w->metadata().appID() == FOLIO_CLASS)
                return std::ranges::find(g_folioPids, sc<pid_t>(w->backend().pid())) != g_folioPids.end();
            // Sushi: one window, swapped in place. Ours while Hyprdrive is the
            // one previewing and asked for it lately.
            return g_app == EApp::Sushi && !g_path.empty() && clock::now() - g_askedAt < std::chrono::seconds(10);
        }

        void forget() {
            g_path.clear();
            g_from.reset();
            g_app = EApp::None;
            g_win.reset();
            g_resize.reset();
        }

        // No focus on map, and its activation requests (Sushi presents itself
        // on every ShowFile) neither focus it nor warp the pointer.
        void leaveFocus(const PHLWINDOW& w) {
            if (!keepsPointer())
                return;
            w->m_state |= Desktop::View::WINDOW_STATE_NO_INITIAL_FOCUS;
            Detail::suppressActivation(w);
        }

        void watchResize(const PHLWINDOW& w) {
            g_resize = w->m_events.resize.listen([weak = PHLWINDOWREF{w}]() {
                if (const auto W = weak.lock(); W && g_placer && W == g_win.lock())
                    g_placer(W);
            });
        }

        void onOpen(PHLWINDOW w) {
            if (!ours(w))
                return;
            // Before Hyprland decides the focus (mapWindow, after this event).
            leaveFocus(w);
            trace(std::format("open {} pid {} keeps_pointer {}", w->metadata().appID(), w->backend().pid(), keepsPointer()));
        }

        void onOpenLate(PHLWINDOW w) {
            if (!ours(w))
                return;
            if (w->metadata().appID() == FOLIO_CLASS) {
                const auto PID = sc<pid_t>(w->backend().pid());
                std::erase(g_folioPids, PID);
                // A launch overtaken by a newer one, or one closed before it
                // mapped: it goes as it comes.
                if (PID != g_folioWant || g_path.empty()) {
                    trace(std::format("folio stale pid {}: closed", PID));
                    w->sendClose();
                    return;
                }
                // The swap: the new window takes the old one's place and the
                // old one goes -- Sushi's in-place swap, as near as two
                // windows get. No second grow.
                if (const auto OLD = g_folioOld.lock(); OLD && OLD->mapped()) {
                    g_folioOld.reset();
                    g_win = w;
                    if (g_placer)
                        g_placer(w);
                    else {
                        const Vector2D SIZE = w->sizeAnimation()->goal();
                        const Vector2D MID  = OLD->positionAnimation()->goal() + OLD->sizeAnimation()->goal() / 2.0;
                        w->move(MID - SIZE / 2.0);
                        w->positionAnimation()->warp();
                    }
                    g_closingWin = OLD;
                    OLD->sendClose();
                    trace("folio swap");
                    watchResize(w);
                    return;
                }
            }
            g_win = w;
            if (g_placer)
                g_placer(w);
            growFromItem(w);
            watchResize(w);
        }

        void onClose(PHLWINDOW w) {
            if (!w || !isPreviewClass(w->metadata().appID()))
                return;
            if (g_shrinkWin && g_shrinkWin.lock() == w) {
                g_fadeoutsBefore = Detail::fadeoutsNow();
                if (!g_shrinkTimer)
                    g_shrinkTimer = wl_event_loop_add_timer(g_pCompositor->m_wlEventLoop, shrinkTick, nullptr);
                wl_event_source_timer_update(g_shrinkTimer, 1);
            }
            if (g_closingWin && g_closingWin.lock() == w) {
                g_closingWin.reset();
                return;
            }
            if (w != g_win.lock())
                return;
            // Closed from its own side (Escape in it, its close button).
            trace(std::format("close {} by the user", w->metadata().appID()));
            forget();
            if (g_onClosed)
                g_onClosed();
        }
    }

    EApp app() {
        const auto WANT = Hyprdrive::Config::getValue<std::string>("plugin:hyprdrive:quick_look_app");
        if (WANT == "sushi")
            return sushiInstalled() ? EApp::Sushi : EApp::None;
        if (WANT == "folio")
            return folioBinary().empty() ? EApp::None : EApp::Folio;
        if (sushiInstalled())
            return EApp::Sushi;
        return folioBinary().empty() ? EApp::None : EApp::Folio;
    }

    bool available() {
        return app() != EApp::None;
    }

    bool isPreviewClass(const std::string& windowClass) {
        return windowClass == SUSHI_CLASS || windowClass == FOLIO_CLASS;
    }

    const std::string& shownPath() {
        return g_path;
    }

    bool active() {
        return !g_path.empty();
    }

    void show(const std::string& path, bool toggle, std::optional<CBox> from) {
        if (path.empty())
            return;
        if (path == g_path) {
            if (toggle)
                close(from);
            return;
        }
        const EApp APP = app();
        if (APP == EApp::None)
            return;
        // Switching previewers (the setting changed): the old one goes first.
        if (!g_path.empty() && g_app != APP)
            close();

        GError* err = nullptr;
        char*   uri = g_filename_to_uri(path.c_str(), nullptr, &err);
        if (!uri) {
            if (err)
                g_error_free(err);
            return;
        }
        const bool SWAP = !g_path.empty();
        g_path          = path;
        g_app           = APP;
        g_askedAt       = clock::now();
        // A swap keeps the place the preview already has: no second grow.
        if (!SWAP)
            g_from = from;
        trace(std::format("show {} via {} swap {}", path, APP == EApp::Sushi ? "sushi" : "folio", SWAP));
        if (APP == EApp::Sushi) {
            // Already up (Nautilus opened it, or a close still unmapping): it
            // swaps in place and presents itself -- ours from here on.
            if (!g_win)
                for (const auto& W : Desktop::windowState()->windows())
                    if (W && W->mapped() && W->metadata().appID() == SUSHI_CLASS && W != g_closingWin.lock()) {
                        leaveFocus(W);
                        g_win = W;
                        watchResize(W);
                        break;
                    }
            sushiCall("ShowFile", uri);
        }
        else {
            if (SWAP)
                g_folioOld = g_win;
            folioLaunch(path);
        }
        g_free(uri);
    }

    void close(std::optional<CBox> into) {
        if (g_path.empty())
            return;
        const auto INTO = into ? into : g_from;
        const auto W    = g_win.lock();
        trace(std::format("close {}", g_path));
        if (W && INTO && fromItem()) {
            g_shrinkInto = INTO;
            g_shrinkWin  = W;
        }
        g_closingWin = W;
        if (g_app == EApp::Sushi)
            sushiCall("Close", nullptr);
        else {
            g_folioWant = 0; // any launch still on its way is stale now
            if (W)
                W->sendClose();
            if (const auto OLD = g_folioOld.lock())
                OLD->sendClose();
            g_folioOld.reset();
        }
        forget();
    }

    void setPlacer(std::function<void(const PHLWINDOW&)> placer) {
        g_placer = std::move(placer);
    }

    void setOnClosed(std::function<void()> onClosed) {
        g_onClosed = std::move(onClosed);
    }

    void init() {
        g_open     = Event::bus()->m_events.window.open.listen([](PHLWINDOW w) { onOpen(w); });
        g_openLate = Event::bus()->m_events.window.openLate.listen([](PHLWINDOW w) { onOpenLate(w); });
        g_closeL   = Event::bus()->m_events.window.close.listen([](PHLWINDOW w) { onClose(w); });
    }

    void shutdown() {
        g_open.reset();
        g_openLate.reset();
        g_closeL.reset();
        g_resize.reset();
        if (g_shrinkTimer) {
            wl_event_source_remove(g_shrinkTimer);
            g_shrinkTimer = nullptr;
        }
        g_placer   = nullptr;
        g_onClosed = nullptr;
        g_win.reset();
        g_closingWin.reset();
        g_folioOld.reset();
        g_shrinkWin.reset();
    }
}
