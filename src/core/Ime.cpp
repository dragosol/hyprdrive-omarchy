// See Ime.hpp.
#include "Ime.hpp"

#include "Config.hpp"
#include "TextInputUtf8.hpp"

#include <hyprland/src/Compositor.hpp>
#include <hyprland/src/debug/log/Logger.hpp>
#include <hyprland/src/desktop/state/FocusState.hpp>
#include <hyprland/src/desktop/view/LayerSurface.hpp>
#include <hyprland/src/desktop/view/WLSurface.hpp>
#include <hyprland/src/event/EventBus.hpp>
#include <hyprland/src/output/Monitor.hpp>
#include <hyprland/src/state/MonitorState.hpp>
#include <hyprland/src/managers/SeatManager.hpp>
#include <hyprland/src/managers/SessionLockManager.hpp>
#include <hyprland/src/managers/input/InputManager.hpp>
#include <hyprland/src/protocols/core/Compositor.hpp>
#include <hyprland/src/render/Renderer.hpp>
#include <hyprland/src/render/pass/RectPassElement.hpp>
#include <hyprland/src/managers/XWaylandManager.hpp>

#include <array>
#include <cerrno>
#include <chrono>
#include <cmath>
#include <cstring>
#include <dlfcn.h>
#include <fcntl.h>
#include <format>
#include <signal.h>
#include <spawn.h>
#include <sys/socket.h>
#include <sys/stat.h>
#include <sys/syscall.h>
#include <unistd.h>

extern char** environ;

namespace Hyprdrive::Ime {
    namespace {
        using clock = std::chrono::steady_clock;

        constexpr const char* KEY       = "plugin:hyprdrive:general:input_method";
        constexpr const char* NAMESPACE = "hyprdrive-ime";
        // A key handed to the input method with no word back from the helper
        // in this long: it is stuck, and the fields go back to the old keys.
        constexpr int PONG_MS = 1000;
        // Three deaths in this long and it is not started again until the
        // setting is turned off and on (or the plugin reloads).
        constexpr auto FAIL_WINDOW = std::chrono::seconds(60);
        constexpr int  FAIL_LIMIT  = 3;

        struct SCaret {
            bool        known = false;
            std::string monitor;
            int         x = 0, y = 0, h = 0; // logical, output-local
        };

        struct SState {
            // the process
            pid_t            pid    = -1;
            int              pidfd  = -1;
            int              fd     = -1; // our end of the socketpair
            wl_event_source* source = nullptr;
            bool             ready  = false;
            std::string      inBuf;

            // the surface
            unsigned long             serial  = 0;     // of the current open
            bool                      open    = false; // asked for
            bool                      mapped  = false;
            bool                      focus   = false; // the text input entered it
            EField                    field   = EField::None;
            SCaret                    sent;            // the caret the helper has
            WP<CWLSurfaceResource>    surface;         // ours, once Hyprland mapped it
            WP<CWLSurfaceResource>    prevFocus;       // Desktop::focusState()->surface() at the open
            bool                      prevFocusWasSet = false;
            std::string               preedit;
            EField                    preeditField = EField::None;

            // giving up
            bool                           failedThisField = false; // died during this field's session
            std::vector<clock::time_point> deaths;
            bool                           gaveUp      = false;
            bool                           noHelper    = false; // not installed
            bool                           settingWas  = true;

            // the watchdog
            unsigned long     pingN      = 0;
            unsigned long     pongN      = 0;
            clock::time_point pingAt{};
            bool              pingOut    = false;
            wl_event_source*  timer      = nullptr;
            wl_event_source*  idle       = nullptr;

            bool replaying = false;
            int  replayed  = 0, commits = 0, passed = 0; // counters, for the report
        };

        SState                                               g;
        std::array<SFieldOps, 5>                             g_ops;
        std::array<SCaret, 5>                                g_carets;
        std::function<EField()>                              g_resolver;
        std::function<void(uint32_t, bool, uint32_t)>        g_replay;
        std::function<bool(uint32_t, bool)>                  g_passRule;
        CHyprSignalListener                                  g_layerOpened, g_layerClosed, g_reloaded;
        const std::string                                    EMPTY;

        size_t idx(EField f) {
            return static_cast<size_t>(f);
        }

        const char* fieldName(EField f) {
            switch (f) {
                case EField::None: return "none";
                case EField::Search: return "search";
                case EField::DockFilter: return "dockfilter";
                case EField::DockRename: return "dockrename";
                case EField::Stack: return "stack";
            }
            return "?";
        }

        bool settingOn() {
            static auto& ON = Config::valueRef<Hyprlang::INT>(KEY);
            return *ON != 0;
        }

        bool imeRegistered() {
            return g_pInputManager && !g_pInputManager->m_relay.m_inputMethod.expired();
        }

        bool locked() {
            return g_pSessionLockManager && g_pSessionLockManager->isSessionLocked();
        }

        std::string helperPath() {
            if (const char* E = std::getenv("HYPRDRIVE_IME_HELPER"); E && *E)
                return access(E, X_OK) == 0 ? std::string{E} : std::string{};
            Dl_info info{};
            if (dladdr(reinterpret_cast<void*>(&helperPath), &info) == 0 || !info.dli_fname)
                return {};
            std::string so  = info.dli_fname;
            const auto  CUT = so.rfind('/');
            if (CUT == std::string::npos)
                return {};
            const std::string CAND = so.substr(0, CUT) + "/hyprdrive-ime";
            struct stat       st {};
            return stat(CAND.c_str(), &st) == 0 && S_ISREG(st.st_mode) && access(CAND.c_str(), X_OK) == 0 ? CAND : std::string{};
        }

        void damageAll() {
            if (!g_pHyprRenderer || !g_pCompositor)
                return;
            for (const auto& M : State::monitorState()->monitors())
                if (M)
                    g_pHyprRenderer->damageMonitor(M);
        }

        void send(const std::string& line) {
            if (g.fd < 0)
                return;
            const std::string L = line + "\n";
            // Short lines on a socket nobody else writes: a full buffer means
            // the helper stopped reading, which the watchdog deals with.
            (void)::send(g.fd, L.data(), L.size(), MSG_DONTWAIT | MSG_NOSIGNAL);
        }

        void setPreedit(const std::string& text) {
            if (text == g.preedit && (text.empty() || g.preeditField == g.field))
                return;
            const EField WAS = g.preeditField;
            g.preedit        = text;
            g.preeditField   = text.empty() ? EField::None : g.field;
            for (const EField F : {WAS, g.preeditField})
                if (F != EField::None && g_ops[idx(F)].changed)
                    g_ops[idx(F)].changed();
            damageAll();
        }

        // ------------------------------------------------------------ focus
        // Opening put the keyboard on the helper's surface (Hyprland focuses an
        // on-demand layer when it maps). Closing puts it back where it was:
        // the surface Hyprland's focus state had, and -- under an open
        // overview -- no seat focus at all, as the overview keeps it.
        void giveFocusBack() {
            const auto SURF = g.surface.lock();
            if (!SURF || !g_pSeatManager)
                return;
            if (Desktop::focusState()->surface() == SURF && !locked()) {
                const auto PREV = g.prevFocus.lock();
                // A surface that went away meanwhile: Hyprland's own refocus on
                // the unmap picks the window, as it would for any layer.
                if (PREV || !g.prevFocusWasSet)
                    Desktop::focusState()->rawSurfaceFocus(PREV);
            }
            if (g_pSeatManager->m_state.pointerFocus == SURF)
                g_pSeatManager->setPointerFocus(nullptr, {});
        }

        void afterUnmap();

        void closeSurface(const char* why) {
            if (!g.open)
                return;
            giveFocusBack();
            send(std::format("close {}", g.serial));
            Log::logger->log(Log::DEBUG, Log::logFnName(), "[hyprdrive] ime: close {} ({})", g.serial, why);
            g.open   = false;
            g.mapped = false;
            g.focus  = false;
            g.field  = EField::None;
            g.sent   = {};
            setPreedit("");
        }

        // ------------------------------------------------------------ the process
        void stopProcess(const char* why, bool died) {
            const bool WASOPEN = g.open;
            const auto SURF    = g.surface.lock();
            if (g.open)
                giveFocusBack();
            g.open = g.mapped = g.focus = false;
            g.field                     = EField::None;
            g.sent                      = {};
            if (g.source) {
                wl_event_source_remove(g.source);
                g.source = nullptr;
            }
            if (g.fd >= 0) {
                close(g.fd); // EOF on its stdin: it exits
                g.fd = -1;
            }
            if (g.pidfd >= 0) {
                // Ours by construction (a pidfd cannot name a reused pid): a
                // helper that is still there after the EOF is a stuck one.
                if (died || std::string_view{why} == "unresponsive")
                    syscall(SYS_pidfd_send_signal, g.pidfd, SIGKILL, nullptr, 0);
                close(g.pidfd);
                g.pidfd = -1;
            }
            if (g.pid > 0)
                Log::logger->log(died ? Log::WARN : Log::INFO, Log::logFnName(), "[hyprdrive] ime: helper {} stopped ({})", g.pid, why);
            g.pid     = -1;
            g.ready   = false;
            g.inBuf.clear();
            g.pingOut = false;
            setPreedit("");
            if (died) {
                g.failedThisField = true;
                const auto NOW    = clock::now();
                std::erase_if(g.deaths, [&](const auto& T) { return NOW - T > FAIL_WINDOW; });
                g.deaths.push_back(NOW);
                if (sc<int>(g.deaths.size()) >= FAIL_LIMIT) {
                    g.gaveUp = true;
                    Log::logger->log(Log::ERR, Log::logFnName(), "[hyprdrive] ime: the helper died {} times in a minute; input methods in Hyprdrive's fields are off until general:input_method is "
                                               "turned off and on",
                                     FAIL_LIMIT);
                }
            }
            // Its surface goes with its connection; Hyprland's unmap refocus runs
            // then, and afterUnmap() settles the seat after it.
            if (WASOPEN && SURF)
                afterUnmap();
        }

        void onLine(const std::string& line);

        int onReadable(int fd, uint32_t mask, void*) {
            char buf[4096];
            for (;;) {
                const ssize_t N = ::read(fd, buf, sizeof buf);
                if (N > 0) {
                    g.inBuf.append(buf, sc<size_t>(N));
                    continue;
                }
                if (N < 0 && errno == EINTR)
                    continue;
                if (N < 0 && (errno == EAGAIN || errno == EWOULDBLOCK))
                    break;
                // EOF or an error: the helper is gone.
                stopProcess("exited", true);
                return 0;
            }
            size_t at = 0;
            for (size_t nl; (nl = g.inBuf.find('\n', at)) != std::string::npos; at = nl + 1) {
                onLine(g.inBuf.substr(at, nl - at));
                if (g.fd < 0)
                    return 0; // the line stopped it
            }
            g.inBuf.erase(0, at);
            if (g.inBuf.size() > 65536)
                g.inBuf.clear();
            (void)mask;
            return 0;
        }

        bool spawn() {
            const std::string HELPER = helperPath();
            if (HELPER.empty()) {
                if (!g.noHelper)
                    Log::logger->log(Log::WARN, "[hyprdrive] ime: hyprdrive-ime is not installed beside the plugin (make install puts it there); input methods are not used "
                                                "in Hyprdrive's fields");
                g.noHelper = true;
                return false;
            }
            g.noHelper = false;
            int sv[2];
            if (socketpair(AF_UNIX, SOCK_STREAM | SOCK_CLOEXEC, 0, sv) != 0)
                return false;
            // The child's end must land on 0 and 1 as new, inheritable fds.
            if (sv[1] <= 2) {
                const int MOVED = fcntl(sv[1], F_DUPFD_CLOEXEC, 3);
                close(sv[1]);
                sv[1] = MOVED;
            }
            if (sv[1] < 0) {
                close(sv[0]);
                return false;
            }
            posix_spawn_file_actions_t acts;
            posix_spawnattr_t          attr;
            posix_spawn_file_actions_init(&acts);
            posix_spawn_file_actions_adddup2(&acts, sv[1], STDIN_FILENO);
            posix_spawn_file_actions_adddup2(&acts, sv[1], STDOUT_FILENO);
            posix_spawnattr_init(&attr);
            sigset_t none, defaults;
            sigemptyset(&none);
            sigemptyset(&defaults);
            for (const int SIG : {SIGPIPE, SIGINT, SIGTERM, SIGHUP, SIGQUIT, SIGCHLD, SIGUSR1, SIGUSR2})
                sigaddset(&defaults, SIG);
            posix_spawnattr_setsigmask(&attr, &none);
            posix_spawnattr_setsigdefault(&attr, &defaults);
            posix_spawnattr_setflags(&attr, POSIX_SPAWN_SETSIGMASK | POSIX_SPAWN_SETSIGDEF | POSIX_SPAWN_SETSID);
            std::string bin    = HELPER;
            char*       argv[] = {bin.data(), nullptr};
            pid_t       pid    = -1;
            const int   RC     = posix_spawn(&pid, HELPER.c_str(), &acts, &attr, argv, environ);
            posix_spawn_file_actions_destroy(&acts);
            posix_spawnattr_destroy(&attr);
            close(sv[1]);
            if (RC != 0) {
                close(sv[0]);
                Log::logger->log(Log::ERR, Log::logFnName(), "[hyprdrive] ime: could not start {}: {}", HELPER, std::strerror(RC));
                return false;
            }
            fcntl(sv[0], F_SETFL, fcntl(sv[0], F_GETFL) | O_NONBLOCK);
            g.fd     = sv[0];
            g.pid    = pid;
            g.pidfd  = sc<int>(syscall(SYS_pidfd_open, pid, 0));
            g.ready  = false;
            g.source = wl_event_loop_add_fd(g_pCompositor->m_wlEventLoop, g.fd, WL_EVENT_READABLE | WL_EVENT_HANGUP | WL_EVENT_ERROR, onReadable, nullptr);
            Log::logger->log(Log::INFO, Log::logFnName(), "[hyprdrive] ime: started {} (pid {})", HELPER, pid);
            return true;
        }

        // ------------------------------------------------------------ open / move
        void sendOpen(EField field, const SCaret& C) {
            g.serial++;
            g.open            = true;
            g.mapped          = false;
            g.focus           = false;
            g.field           = field;
            g.sent            = C;
            g.prevFocus       = Desktop::focusState()->surface();
            g.prevFocusWasSet = !!g.prevFocus;
            send(std::format("open {} {} {} {} {}", g.serial, C.monitor.empty() ? std::string{"-"} : C.monitor, C.x, C.y, std::max(1, C.h)));
            Log::logger->log(Log::DEBUG, Log::logFnName(), "[hyprdrive] ime: open {} for {} at {} {},{} h {}", g.serial, fieldName(field), C.monitor, C.x, C.y, C.h);
        }

        void sendMove(const SCaret& C) {
            g.sent = C;
            send(std::format("move {} {} {} {}", g.serial, C.x, C.y, std::max(1, C.h)));
        }

        bool sameCaret(const SCaret& A, const SCaret& B) {
            return A.known == B.known && A.monitor == B.monitor && A.x == B.x && A.y == B.y && A.h == B.h;
        }

        int onTimer(void*) {
            reconcile();
            if (g.pingOut && clock::now() - g.pingAt > std::chrono::milliseconds(PONG_MS)) {
                Log::logger->log(Log::ERR, Log::logFnName(), "[hyprdrive] ime: no answer from the helper in {} ms; back to the fields' own keys", PONG_MS);
                stopProcess("unresponsive", true);
            }
            if (g.timer && (g.pid > 0 || g.open))
                wl_event_source_timer_update(g.timer, 100);
            return 0;
        }

        void armTimer() {
            if (!g_pCompositor)
                return;
            if (!g.timer)
                g.timer = wl_event_loop_add_timer(g_pCompositor->m_wlEventLoop, onTimer, nullptr);
            if (g.timer)
                wl_event_source_timer_update(g.timer, 100);
        }

        void onIdle(void*) {
            g.idle = nullptr; // an idle source goes once it has run
            reconcile();
        }

        void scheduleReconcile() {
            if (g.idle || !g_pCompositor)
                return;
            g.idle = wl_event_loop_add_idle(g_pCompositor->m_wlEventLoop, onIdle, nullptr);
        }

        // ------------------------------------------------------------ after the unmap
        // Hyprland, unmapping a layer that had the keyboard, hands the seat to
        // its focus state's surface. Under an open overview the seat has no
        // keyboard focus (stealOverviewKeyboard); put that back.
        void onUnmapIdle(void*);
        wl_event_source* g_unmapIdle = nullptr;
        std::function<bool()> g_overviewHoldsKeyboard; // set by the overview side

        void onUnmapIdle(void*) {
            g_unmapIdle = nullptr;
            if (locked() || !g_pSeatManager)
                return;
            if (g.open && g.surface.lock())
                return; // a new open meanwhile has the keyboard
            if (g_overviewHoldsKeyboard && g_overviewHoldsKeyboard() && g_pSeatManager->m_state.keyboardFocus)
                g_pSeatManager->setKeyboardFocus(nullptr);
        }

        void afterUnmap() {
            if (!g_unmapIdle && g_pCompositor)
                g_unmapIdle = wl_event_loop_add_idle(g_pCompositor->m_wlEventLoop, onUnmapIdle, nullptr);
        }

        // ------------------------------------------------------------ helper lines
        std::string unescape(std::string_view s) {
            std::string out;
            out.reserve(s.size());
            for (size_t i = 0; i < s.size(); ++i) {
                if (s[i] != '\\' || i + 1 >= s.size()) {
                    out += s[i];
                    continue;
                }
                const char N = s[++i];
                out += N == 'n' ? '\n' : N == 'r' ? '\r' : N;
            }
            return out;
        }

        // "word serial rest" -> serial, rest; false when it is not the current open's.
        bool current(std::string_view rest, std::string_view& tail) {
            const auto SP = rest.find(' ');
            const auto S  = rest.substr(0, SP);
            tail          = SP == std::string_view::npos ? std::string_view{} : rest.substr(SP + 1);
            return g.open && std::to_string(g.serial) == S;
        }

        void onLine(const std::string& line) {
            const auto       SP   = line.find(' ');
            const std::string WHAT = line.substr(0, SP);
            std::string_view  rest = SP == std::string::npos ? std::string_view{} : std::string_view{line}.substr(SP + 1);
            std::string_view  tail;
            g.pingOut = false; // any word from it is a sign of life
            if (WHAT == "pong") {
                g.pongN = std::strtoul(std::string{rest}.c_str(), nullptr, 10);
                return;
            }
            if (WHAT == "ready") {
                g.ready = true;
                reconcile();
                return;
            }
            if (!current(rest, tail))
                return; // about an open that is gone
            if (WHAT == "mapped")
                g.mapped = true;
            else if (WHAT == "closed") {
                g.mapped = false;
                g.focus  = false;
                g.open   = false; // the compositor closed it (its output went): opened again below
                setPreedit("");
                scheduleReconcile();
            } else if (WHAT == "focus") {
                g.focus = tail == "1";
                if (!g.focus)
                    setPreedit("");
                Log::logger->log(Log::DEBUG, Log::logFnName(), "[hyprdrive] ime: focus {} ({})", g.focus ? 1 : 0, fieldName(g.field));
            } else if (WHAT == "preedit") {
                // "<begin> <end> <text>"
                const auto A = tail.find(' ');
                const auto B = A == std::string_view::npos ? A : tail.find(' ', A + 1);
                setPreedit(B == std::string_view::npos ? std::string{} : unescape(tail.substr(B + 1)));
            } else if (WHAT == "commit") {
                const std::string TEXT = unescape(tail);
                g.commits++;
                if (!TEXT.empty() && g.field != EField::None && g_ops[idx(g.field)].insert)
                    g_ops[idx(g.field)].insert(TEXT);
                scheduleReconcile();
            } else if (WHAT == "delete") {
                const size_t BEFORE = std::strtoul(std::string{tail}.c_str(), nullptr, 10);
                if (BEFORE > 0 && g.field != EField::None && g_ops[idx(g.field)].erase)
                    g_ops[idx(g.field)].erase(BEFORE);
            } else if (WHAT == "key") {
                unsigned code = 0, state = 0;
                if (std::sscanf(std::string{tail}.c_str(), "%u %u", &code, &state) == 2 && g_replay) {
                    g.replayed++;
                    g.replaying = true;
                    g_replay(code, state != 0, sc<uint32_t>(std::chrono::duration_cast<std::chrono::milliseconds>(clock::now().time_since_epoch()).count()));
                    g.replaying = false;
                    scheduleReconcile();
                }
            }
        }
    }

    void setField(EField field, SFieldOps ops) {
        g_ops[idx(field)] = std::move(ops);
    }
    void setResolver(std::function<EField()> resolver) {
        g_resolver = std::move(resolver);
    }
    void setReplay(std::function<void(uint32_t, bool, uint32_t)> replay) {
        g_replay = std::move(replay);
    }
    void setPassRule(std::function<bool(uint32_t, bool)> rule) {
        g_passRule = std::move(rule);
    }
    bool passes(uint32_t keycode, bool pressed) {
        return !g.replaying && g_passRule && routing() && g_passRule(keycode, pressed);
    }
    void setOverviewHoldsKeyboard(std::function<bool()> fn) {
        g_overviewHoldsKeyboard = std::move(fn);
    }

    void reconcile() {
        if (!g_pCompositor)
            return;
        const bool ON = settingOn();
        if (ON && !g.settingWas) {
            g.gaveUp = false; // off and on again: a fresh start
            g.deaths.clear();
            g.noHelper = false;
        }
        g.settingWas = ON;

        EField want = ON && !g.gaveUp && imeRegistered() && !locked() && g_resolver ? g_resolver() : EField::None;
        if (want == EField::None)
            g.failedThisField = false; // the next field starts over
        else if (g.failedThisField)
            want = EField::None; // the helper died under this one: its own keys to the end

        if (want == EField::None) {
            if (g.open)
                closeSurface("no field");
            // An idle helper is kept for the next field; turned off, it goes.
            if (g.pid > 0 && (!ON || g.gaveUp))
                stopProcess("off", false);
            return;
        }

        if (g.pid <= 0) {
            if (g.noHelper || !spawn())
                return;
            armTimer();
            return; // "ready" calls back
        }
        if (!g.ready)
            return;

        const SCaret& C = g_carets[idx(want)];
        if (!C.known)
            return; // its first frame will say where
        if (!g.open || g.sent.monitor != C.monitor) {
            if (g.open)
                closeSurface("monitor");
            sendOpen(want, C);
            armTimer();
            return;
        }
        // UNDER AN OPEN OVERVIEW the keyboard is nobody's but the overview's:
        // it nulls the seat itself as it goes (stealOverviewKeyboard), and a
        // query that hides the focused window unfocuses it (focus none). The
        // field's surface takes the keyboard back, as the overview would have.
        // Not outside the overview: there Hyprland moves the keyboard with the
        // pointer, and taking it back on every move would fight it -- the
        // field reads the keys itself meanwhile (routing() is off).
        if (const auto SURF = g.surface.lock(); SURF && g.mapped && !holdsKeyboard() && !locked() && g_overviewHoldsKeyboard && g_overviewHoldsKeyboard()) {
            const auto NOW    = Desktop::focusState()->surface();
            g.prevFocus       = NOW;
            g.prevFocusWasSet = !!NOW;
            Desktop::focusState()->rawSurfaceFocus(SURF);
            if (NOW && g_pXWaylandManager)
                g_pXWaylandManager->activateSurface(NOW, true);
            Log::logger->log(Log::DEBUG, Log::logFnName(), "[hyprdrive] ime: took the keyboard back ({})", holdsKeyboard() ? "ok" : "refused");
        }
        if (g.field != want) {
            // Another field: the same surface, moved, its composition dropped.
            g.field = want;
            setPreedit("");
            send(std::format("reset {}", g.serial));
        }
        if (!sameCaret(C, g.sent))
            sendMove(C);
    }

    void closeNow() {
        if (g.open)
            closeSurface("closing");
    }

    bool routing() {
        return g.pid > 0 && g.open && g.focus && settingOn() && imeRegistered() && holdsKeyboard();
    }

    bool replaying() {
        return g.replaying;
    }

    void notePassedKey() {
        g.passed++;
        if (g.pingOut || g.fd < 0)
            return;
        g.pingOut = true;
        g.pingAt  = clock::now();
        send(std::format("ping {}", ++g.pingN));
        armTimer();
    }

    bool holdsKeyboard() {
        const auto SURF = g.surface.lock();
        return SURF && g_pSeatManager && g_pSeatManager->m_state.keyboardFocus == SURF;
    }

    bool isHelperSurface(const SP<CWLSurfaceResource>& surface) {
        return surface && surface == g.surface.lock();
    }

    const std::string& preedit(EField field) {
        return field != EField::None && field == g.preeditField ? g.preedit : EMPTY;
    }

    void noteCaret(EField field, const PHLMONITOR& monitor, const CBox& caretPx) {
        if (field == EField::None || !monitor)
            return;
        const double S = monitor->m_scale > 0 ? monitor->m_scale : 1.0;
        SCaret       C{.known   = true,
                       .monitor = monitor->m_name,
                       .x       = sc<int>(std::lround(caretPx.x / S)),
                       .y       = sc<int>(std::lround(caretPx.y / S)),
                       .h       = std::max(1, sc<int>(std::lround(caretPx.height / S)))};
        auto&        OLD = g_carets[idx(field)];
        // The same caret as last frame, and the helper already there for it
        // (or given up on): nothing to do. A field drawn again at a caret it
        // had before still has to be opened.
        if (sameCaret(OLD, C) && ((g.open && g.field == field) || !settingOn() || !imeRegistered() || g.gaveUp || g.noHelper || g.failedThisField))
            return;
        OLD = C;
        // Not from inside the frame: the open or move it may start waits for the loop.
        scheduleReconcile();
    }

    void drawUnderline(const CBox& clip, float x0, float x1, float y, float scale, const CHyprColor& color, float alpha) {
        if (x1 - x0 < 1.F || alpha <= 0.F || !g_pHyprRenderer)
            return;
        CRectPassElement::SRectData d;
        d.box   = CBox{std::round(x0), std::round(y), std::round(x1 - x0), std::max(1.0, std::round(1.0 * scale))};
        d.color = color.modifyA(color.a * alpha);
        if (!clip.empty())
            d.box = d.box.intersection(clip);
        if (d.box.width < 1 || d.box.height < 1)
            return;
        g_pHyprRenderer->context().m_pass.add(makeUnique<CRectPassElement>(d));
    }

    void init() {
        g = {};
        // Hyprland focused it as it mapped (an on-demand layer): note which
        // surface it is, and keep the window behind looking active -- it has
        // lost only the keys, as under the overview it always has.
        g_layerOpened = Event::bus()->m_events.layer.opened.listen([](PHLLS ls) {
            if (!ls || ls->m_namespace != NAMESPACE || g.pid <= 0 || !ls->wlSurface())
                return;
            const auto SURF = ls->wlSurface()->resource();
            if (!SURF)
                return;
            pid_t pid = -1;
            if (const auto CLIENT = SURF->client(); CLIENT)
                wl_client_get_credentials(CLIENT, &pid, nullptr, nullptr);
            if (pid != g.pid)
                return;
            g.surface = SURF;
            if (const auto PREV = g.prevFocus.lock(); PREV && g_pXWaylandManager)
                g_pXWaylandManager->activateSurface(PREV, true);
            Log::logger->log(Log::DEBUG, Log::logFnName(), "[hyprdrive] ime: mapped, keyboard {}", holdsKeyboard() ? "ours" : "elsewhere");
        });
        g_layerClosed = Event::bus()->m_events.layer.closed.listen([](PHLLS ls) {
            if (!ls || ls->m_namespace != NAMESPACE || !ls->wlSurface())
                return;
            if (ls->wlSurface()->resource() == g.surface.lock()) {
                g.surface.reset();
                afterUnmap();
            }
        });
        g_reloaded = Event::bus()->m_events.config.reloaded.listen([] { reconcile(); });
    }

    void shutdown() {
        if (g.open)
            closeSurface("unload");
        stopProcess("unload", false);
        for (auto* S : {&g.timer, &g.idle, &g_unmapIdle}) {
            if (*S) {
                wl_event_source_remove(*S);
                *S = nullptr;
            }
        }
        g_layerOpened.reset();
        g_layerClosed.reset();
        g_reloaded.reset();
        g_resolver = nullptr;
        g_replay   = nullptr;
        g_passRule = nullptr;
        g_overviewHoldsKeyboard = nullptr;
        for (auto& O : g_ops)
            O = {};
    }

    std::string report() {
        const auto SURF = g.surface.lock();
        std::string out = std::format("hyprdrive ime: setting={} registered={} helper={} pid={} ready={} open={} serial={} mapped={} focus={} routing={} holds={} field={} "
                                      "want={} preedit=\"{}\" preeditField={} caret={}:{},{},{} gaveUp={} deaths={} failedThisField={} replayed={} commits={} passed={} "
                                      "ping={}/{} surface={}",
                                      settingOn() ? 1 : 0, imeRegistered() ? 1 : 0, helperPath().empty() ? "none" : "yes", g.pid, g.ready ? 1 : 0, g.open ? 1 : 0, g.serial,
                                      g.mapped ? 1 : 0, g.focus ? 1 : 0, routing() ? 1 : 0, holdsKeyboard() ? 1 : 0, fieldName(g.field),
                                      fieldName(g_resolver ? g_resolver() : EField::None), g.preedit, fieldName(g.preeditField), g.sent.monitor, g.sent.x, g.sent.y, g.sent.h,
                                      g.gaveUp ? 1 : 0, g.deaths.size(), g.failedThisField ? 1 : 0, g.replayed, g.commits, g.passed, g.pongN, g.pingN, SURF ? 1 : 0);
        const EField SHOWN = g.field != EField::None ? g.field : (g_resolver ? g_resolver() : EField::None);
        out += std::format(" text=\"{}\"", SHOWN != EField::None && g_ops[idx(SHOWN)].text ? g_ops[idx(SHOWN)].text() : std::string{});
        const auto KB = g_pSeatManager ? g_pSeatManager->m_state.keyboardFocus.lock() : nullptr;
        out += std::format(" seatKb={} focusState={}", KB ? (KB == SURF ? "ime" : "other") : "none",
                           Desktop::focusState()->surface() ? (Desktop::focusState()->surface() == SURF ? "ime" : "other") : "none");
        return out;
    }
}
