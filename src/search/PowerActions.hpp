#pragma once

// POWER AND SESSION ACTIONS IN THE SEARCH (user, 2026-11-26: "universal
// logout, lock session, reboot and shutdown buttons when I search for them in
// search, regardless of OS"; Hibernate added the same day).
//
// Typing "lock", "log out", "restart", "shut down" or "hibernate" (or one of
// their other names, below) puts the matching action row in the results.
// Which program a row runs is decided when it RUNS, from what is installed:
//
//   Lock       omarchy-system-lock (Omarchy) -> loginctl lock-session when an
//              idle daemon that answers it runs (hypridle, swayidle) ->
//              hyprlock. Nothing else: `loginctl lock-session` only asks
//              logind to send Lock, and with no daemon of this user to answer
//              it the screen stays as it was (marketplace review, 2026-12-04).
//              So with none of the three there is no Lock row, and a Lock run
//              that finds none (the daemon quit since) runs nothing and leaves
//              the overview up. The idle daemon counts only when it belongs to
//              this compositor's session (sameSession), and a Lock that runs
//              leaves the overview up too: the session lock itself closes it
//              (onSessionLock), so a command that locks nothing leaves the
//              overview where it was (marketplace review, 2026-12-05).
//   Log Out    omarchy-system logout (Omarchy 4) -> omarchy-system-logout
//              (Omarchy 3) -> uwsm stop (a uwsm session) -> Hyprland's own
//              exit through hyprctl -> loginctl terminate-session $XDG_SESSION_ID
//   Restart    omarchy-system reboot -> omarchy-system-reboot -> systemctl
//              reboot -> loginctl reboot
//   Shut Down  omarchy-system shutdown -> omarchy-system-shutdown -> systemctl
//              poweroff -> loginctl poweroff
//   Hibernate  systemctl hibernate -> loginctl hibernate (Omarchy has no
//              command of its own: its menu runs `systemctl hibernate` too);
//              shown only while logind says CanHibernate == "yes"
//
// Every command is a FIXED argv: the program's absolute path and literal
// words. Nothing typed reaches it (marketplace review, #11012: no text is ever
// spliced into a shell line), and there is no shell at all.
//
// Lock runs on the first Enter. The other four ask first: the first Enter (or
// click) turns the row into "Press Enter again to shut down", and only a second
// one on the same row, within CONFIRM_MS, runs it. Escape, an edit of the query
// or the selection moving off the row cancels, and so does the timeout.
//
// This header has no state of the compositor's and no I/O except access():
// tests/unit/power_actions_test.cpp checks all of it on the host.

#include "MotionClock.hpp"

#include <algorithm>
#include <array>
#include <chrono>
#include <cmath>
#include <cstdint>
#include <functional>
#include <optional>
#include <string>
#include <string_view>
#include <unistd.h>
#include <vector>

namespace Hyprdrive::Power {

    enum class EAction : uint8_t {
        None = 0,
        Lock,
        Logout,
        Restart,
        ShutDown,
        Hibernate,
    };

    struct STerm {
        std::string_view text;
        // The query has to be at least this long (spaces not counted) before
        // the term offers its row: "suspend to disk" must not answer "susp".
        size_t minLength = 3;
    };

    struct SDef {
        EAction                     action;
        std::string_view            id;      // the row's id
        std::string_view            label;
        std::array<std::string_view, 3> icons; // icon-theme names, first found wins
        std::string_view            confirm; // "" = runs on the first Enter
        std::vector<STerm>          terms;
        // Omarchy's own menu rows for the same thing: hidden from a typed
        // search while this row shows, so one query never offers two Shut Downs.
        std::vector<std::string_view> menuIds;
    };

    inline const std::vector<SDef>& defs() {
        static const std::vector<SDef> DEFS = {
            {EAction::Lock, "power.lock", "Lock", {"system-lock-screen", "", ""}, "",
             {{"lock"}, {"lock screen"}, {"lock session"}}, {"system.lock"}},
            {EAction::Logout, "power.logout", "Log Out", {"system-log-out", "", ""}, "Press Enter again to log out",
             {{"log out"}, {"logout"}, {"log off"}, {"logoff"}, {"sign out"}, {"signout"}}, {"system.logout"}},
            {EAction::Restart, "power.restart", "Restart", {"system-reboot", "", ""}, "Press Enter again to restart",
             {{"restart"}, {"reboot"}}, {"system.reboot"}},
            {EAction::ShutDown, "power.shutdown", "Shut Down", {"system-shutdown", "", ""}, "Press Enter again to shut down",
             {{"shut down"}, {"shutdown"}, {"power off"}, {"poweroff"}}, {"system.shutdown", "system.poweroff"}},
            {EAction::Hibernate, "power.hibernate", "Hibernate", {"system-hibernate", "system-suspend-hibernate", "system-shutdown"}, "Press Enter again to hibernate",
             {{"hibernate"}, {"suspend to disk", 9}}, {"system.hibernate"}},
        };
        return DEFS;
    }

    inline const SDef* def(EAction a) {
        for (const auto& D : defs())
            if (D.action == a)
                return &D;
        return nullptr;
    }

    inline bool needsConfirm(EAction a) {
        const auto* D = def(a);
        return D && !D->confirm.empty();
    }

    // ---- the query -------------------------------------------------------------

    // Lower case (ASCII), '-' and '_' read as spaces, runs of white space as one,
    // trimmed.
    inline std::string normalize(std::string_view in) {
        std::string out;
        bool        space = false;
        for (const char RAW : in) {
            char c = RAW;
            if (c == '-' || c == '_' || c == '\t' || c == '\n')
                c = ' ';
            if (c == ' ') {
                space = !out.empty();
                continue;
            }
            if (space)
                out += ' ';
            space = false;
            out += (c >= 'A' && c <= 'Z') ? static_cast<char>(c - 'A' + 'a') : c;
        }
        return out;
    }

    inline std::string compact(std::string_view s) {
        std::string out;
        for (const char C : s)
            if (C != ' ')
                out += C;
        return out;
    }

    // The query is the START of one of the action's names -- spaces optional
    // ("shutd", "shut d", "logo") -- and at least the term's minimum long.
    // Prefix only, like a menu row's label: a query that goes on past the name
    // ("lockscreen wallpaper", "restart waybar") is about something else.
    inline bool termMatches(const STerm& t, std::string_view normQuery) {
        const auto QC = compact(normQuery);
        if (QC.size() < t.minLength)
            return false;
        const std::string TERM{t.text};
        return std::string_view{TERM}.starts_with(normQuery) || std::string_view{compact(TERM)}.starts_with(QC);
    }

    inline std::vector<EAction> match(std::string_view query) {
        std::vector<EAction> out;
        const auto           Q = normalize(query);
        if (Q.empty())
            return out;
        for (const auto& D : defs()) {
            for (const auto& T : D.terms) {
                if (termMatches(T, Q)) {
                    out.push_back(D.action);
                    break;
                }
            }
        }
        return out;
    }

    // ---- which program -----------------------------------------------------------

    using FResolve = std::function<std::string(std::string_view)>;

    // name -> absolute path of an executable on `pathEnv`'s directories (then
    // `home`/.local/bin), or "". The same lookup as `command -v`, without a fork.
    inline std::string resolveIn(std::string_view name, std::string_view pathEnv, std::string_view home) {
        if (name.empty() || name.find('/') != std::string_view::npos)
            return {};
        std::vector<std::string> dirs;
        for (size_t pos = 0; pos <= pathEnv.size();) {
            const auto SEP = pathEnv.find(':', pos);
            const auto DIR = pathEnv.substr(pos, SEP == std::string_view::npos ? std::string_view::npos : SEP - pos);
            // Only absolute directories: an empty or relative PATH entry means
            // "the current directory", which is nothing a power action trusts.
            if (!DIR.empty() && DIR.front() == '/')
                dirs.emplace_back(DIR);
            if (SEP == std::string_view::npos)
                break;
            pos = SEP + 1;
        }
        if (!home.empty() && home.front() == '/')
            dirs.push_back(std::string{home} + "/.local/bin");
        for (const auto& D : dirs) {
            const std::string FULL = D + "/" + std::string{name};
            if (access(FULL.c_str(), X_OK) == 0)
                return FULL;
        }
        return {};
    }

    // What the choice of command depends on, gathered by the caller.
    struct SFacts {
        bool        omarchy     = false; // Omarchy's commands are preferred when present
        bool        lockHandler = false; // an idle daemon that answers `loginctl lock-session` runs
        bool        uwsm        = false; // this compositor runs as uwsm's WM unit
        bool        luaConfig   = false; // Hyprland reads a Lua config (hyprctl eval, not dispatch)
        std::string sessionId;           // $XDG_SESSION_ID
        FResolve    resolve;
    };

    // AN IDLE DAEMON OF THIS SESSION (marketplace review, 2026-12-05): one that
    // answers logind's Lock for this compositor, not one this user runs for
    // another session. `environ` is the daemon's /proc/<pid>/environ (NUL
    // separated); it belongs here when its HYPRLAND_INSTANCE_SIGNATURE is this
    // compositor's, or -- with no signature known here -- its WAYLAND_DISPLAY is
    // ours. Neither known here: not ours.
    inline bool sameSession(std::string_view environ, std::string_view signature, std::string_view waylandDisplay) {
        const auto VALUE = [&](std::string_view key) -> std::optional<std::string_view> {
            size_t at = 0;
            while (at < environ.size()) {
                size_t end = environ.find('\0', at);
                if (end == std::string_view::npos)
                    end = environ.size();
                const auto E = environ.substr(at, end - at);
                if (E.size() > key.size() && E.starts_with(key) && E[key.size()] == '=')
                    return E.substr(key.size() + 1);
                at = end + 1;
            }
            return std::nullopt;
        };
        if (!signature.empty())
            return VALUE("HYPRLAND_INSTANCE_SIGNATURE") == signature;
        if (!waylandDisplay.empty())
            return VALUE("WAYLAND_DISPLAY") == waylandDisplay;
        return false;
    }

    // A logind session id is short and plain; anything else is not passed on.
    inline bool plainSessionId(std::string_view id) {
        if (id.empty() || id.size() > 64)
            return false;
        return std::ranges::all_of(id, [](char c) { return (c >= '0' && c <= '9') || (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || c == '_' || c == '-'; });
    }

    // The argv to run, argv[0] an absolute path; empty when nothing here can do it.
    inline std::vector<std::string> argvFor(EAction a, const SFacts& f) {
        if (!f.resolve)
            return {};
        const auto with = [&](std::string_view prog, std::initializer_list<std::string_view> args) -> std::vector<std::string> {
            const auto PATH = f.resolve(prog);
            if (PATH.empty() || PATH.front() != '/')
                return {};
            std::vector<std::string> out{PATH};
            for (const auto A : args)
                out.emplace_back(A);
            return out;
        };
        // The first candidate that resolves.
        const auto first = [](std::initializer_list<std::vector<std::string>> cands) -> std::vector<std::string> {
            for (const auto& C : cands)
                if (!C.empty())
                    return C;
            return {};
        };

        switch (a) {
            case EAction::Lock:
                return first({
                    f.omarchy ? with("omarchy-system-lock", {}) : std::vector<std::string>{},
                    f.lockHandler ? with("loginctl", {"lock-session"}) : std::vector<std::string>{},
                    with("hyprlock", {}),
                });
            case EAction::Logout:
                return first({
                    f.omarchy ? with("omarchy-system", {"logout"}) : std::vector<std::string>{},
                    f.omarchy ? with("omarchy-system-logout", {}) : std::vector<std::string>{},
                    f.uwsm ? with("uwsm", {"stop"}) : std::vector<std::string>{},
                    f.luaConfig ? with("hyprctl", {"eval", "return hl.dispatch(hl.dsp.exit())"}) : with("hyprctl", {"dispatch", "exit"}),
                    plainSessionId(f.sessionId) ? with("loginctl", {"terminate-session", f.sessionId}) : std::vector<std::string>{},
                });
            case EAction::Restart:
                return first({
                    f.omarchy ? with("omarchy-system", {"reboot"}) : std::vector<std::string>{},
                    f.omarchy ? with("omarchy-system-reboot", {}) : std::vector<std::string>{},
                    with("systemctl", {"reboot"}),
                    with("loginctl", {"reboot"}),
                });
            case EAction::ShutDown:
                return first({
                    f.omarchy ? with("omarchy-system", {"shutdown"}) : std::vector<std::string>{},
                    f.omarchy ? with("omarchy-system-shutdown", {}) : std::vector<std::string>{},
                    with("systemctl", {"poweroff"}),
                    with("loginctl", {"poweroff"}),
                });
            case EAction::Hibernate:
                return first({
                    with("systemctl", {"hibernate"}),
                    with("loginctl", {"hibernate"}),
                });
            case EAction::None: break;
        }
        return {};
    }

    // "omarchy-system reboot": the row's subtitle -- the program's name and its
    // words, so the row says what it will run on THIS machine.
    inline std::string describe(const std::vector<std::string>& argv) {
        if (argv.empty())
            return {};
        std::string out;
        const auto  SLASH = argv[0].rfind('/');
        out               = SLASH == std::string::npos ? argv[0] : argv[0].substr(SLASH + 1);
        // Hyprland's exit, either form ("dispatch exit", or the Lua eval line
        // that read as code in the row): "hyprctl exit".
        if (out == "hyprctl" && argv.size() == 3 && (argv[2] == "exit" || argv[2].find("hl.dsp.exit()") != std::string::npos))
            return out + " exit";
        for (size_t i = 1; i < argv.size(); ++i) {
            const auto& W = argv[i];
            out += ' ';
            out += W.find(' ') == std::string::npos ? W : "'" + W + "'";
        }
        return out;
    }

    // ---- asking first ------------------------------------------------------------

    inline constexpr std::chrono::milliseconds CONFIRM_MS{4000};
    inline constexpr float                     CONFIRM_EASE_MS = 180.F;

    enum class EStep : uint8_t {
        Run, // run it now
        Arm, // the row now asks; nothing ran
    };

    // The confirmation, as navigation state. A row is ARMED for one action at
    // one row index for one query text; anything that changes those -- a move
    // of the selection, an edit, Escape, the timeout -- ends it (reconcile()).
    // The ease is kept on both edges, so the label fades in on the first Enter
    // and back out when it ends, from wherever it was: arming again mid-fade
    // starts from the level it has, never from zero.
    class CConfirm {
      public:
        using Clock = std::chrono::steady_clock;

        EStep press(EAction a, int index, const std::string& query, Clock::time_point now) {
            reconcile(index, query, now);
            if (!needsConfirm(a))
                return EStep::Run;
            if (armedFor(a, index, query, now)) {
                end(now);
                return EStep::Run;
            }
            const float FROM = level(index, now);
            m_armed          = a;
            m_index          = index;
            m_query          = query;
            m_armedAt        = now;
            // Back-dated by the level the row already had (a re-arm mid fade-out).
            // (through the speed setting: so many ms of fade, in real time).
            const float PER_MS = Hyprdrive::Motion::scaleMs<float>(1000.F, Hyprdrive::Motion::Clock::scale()) / 1000.F;
            const float REALMS = PER_MS > 0.F ? FROM * CONFIRM_EASE_MS / PER_MS : 0.F;
            m_easeFrom       = now - std::chrono::microseconds(sc_us(std::min(REALMS, 60'000.F) * 1000.F));
            m_last           = a;
            m_lastIndex      = index;
            return EStep::Arm;
        }

        bool armed(Clock::time_point now) const {
            return m_armed != EAction::None && now - m_armedAt < CONFIRM_MS;
        }

        bool armedFor(EAction a, int index, const std::string& query, Clock::time_point now) const {
            return armed(now) && m_armed == a && m_index == index && m_query == query;
        }

        EAction armedAction() const {
            return m_armed;
        }

        int armedIndex() const {
            return m_index;
        }

        // Ends an armed confirmation that no longer holds: the selection is
        // elsewhere (`selection` -1 = no result is selected), the query changed,
        // or the time ran out. Returns true when it ended one.
        bool reconcile(int selection, const std::string& query, Clock::time_point now) {
            if (m_armed == EAction::None)
                return false;
            if (now - m_armedAt >= CONFIRM_MS) {
                end(m_armedAt + CONFIRM_MS);
                return true;
            }
            if (selection != m_index || query != m_query) {
                end(now);
                return true;
            }
            return false;
        }

        // Escape. True when there was something to cancel.
        bool cancel(Clock::time_point now) {
            if (!armed(now)) {
                if (m_armed != EAction::None)
                    end(m_armedAt + CONFIRM_MS);
                return false;
            }
            end(now);
            return true;
        }

        // 0 = the row's own label, 1 = the question; eased both ways.
        float level(int index, Clock::time_point now) const {
            if (index < 0 || index != m_lastIndex || m_last == EAction::None)
                return 0.F;
            if (m_armed != EAction::None && now - m_armedAt < CONFIRM_MS)
                return ease(animMs(now, m_easeFrom) / CONFIRM_EASE_MS);
            if (m_armed != EAction::None) // timed out, not yet reconciled
                return 1.F - ease(animMs(now, m_armedAt + CONFIRM_MS) / CONFIRM_EASE_MS);
            return m_endLevel * (1.F - ease(animMs(now, m_endedAt) / CONFIRM_EASE_MS));
        }

        // The action whose question row `index` shows (fading in or out).
        EAction shownAt(int index) const {
            return index >= 0 && index == m_lastIndex ? m_last : EAction::None;
        }

        // A fade is running: the overview needs frames until it lands.
        bool easing(Clock::time_point now) const {
            if (m_last == EAction::None)
                return false;
            if (m_armed != EAction::None) {
                if (now - m_armedAt >= CONFIRM_MS)
                    return animMs(now, m_armedAt + CONFIRM_MS) < CONFIRM_EASE_MS + 20.F;
                return animMs(now, m_easeFrom) < CONFIRM_EASE_MS + 20.F;
            }
            return m_endLevel > 0.F && animMs(now, m_endedAt) < CONFIRM_EASE_MS + 20.F;
        }

        // When it times out, for a timer that repaints the fade back (nothing
        // else asks for a frame then). Clock::time_point{} when not armed.
        Clock::time_point expiresAt() const {
            return m_armed == EAction::None ? Clock::time_point{} : m_armedAt + CONFIRM_MS;
        }

      private:
        // The fade runs through the motion speed setting (MotionClock.hpp), as
        // every hand-timed animation does: slower with a larger scale, a snap
        // with animations off. The 4 s deadline is wall-clock: it is a timeout.
        static float animMs(Clock::time_point now, Clock::time_point then) {
            return Hyprdrive::Motion::Clock::animMsBetween<float>(now, then);
        }
        static float ease(float t) {
            t = std::clamp(t, 0.F, 1.F);
            return t * t * (3.F - 2.F * t);
        }
        static int64_t sc_us(float v) {
            return static_cast<int64_t>(std::lround(v));
        }

        void end(Clock::time_point at) {
            m_endLevel = level(m_index, at);
            m_endedAt  = at;
            m_armed    = EAction::None;
            m_query.clear();
        }

        EAction           m_armed = EAction::None;
        int               m_index = -1;
        std::string       m_query;
        Clock::time_point m_armedAt{}, m_easeFrom{}, m_endedAt{};
        float             m_endLevel  = 0.F;
        EAction           m_last      = EAction::None; // the question last shown, for its fade out
        int               m_lastIndex = -1;
    };
}
