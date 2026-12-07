// Host test for the overview search's power and session actions
// (src/search/PowerActions.hpp, PowerRun.cpp):
//
//   * which query offers which row, and which does not ("lockscreen wallpaper"
//     never offers Shut Down);
//   * the command each action resolves to, per environment: Omarchy 4
//     (omarchy-system <action>), Omarchy 3 (omarchy-system-<action>), plain
//     Arch/Fedora (systemctl, uwsm, hyprctl, hyprlock), no systemctl (loginctl
//     only), nothing at all -- every one a scratch PATH of stub programs;
//   * the "Press Enter again" state machine on a synthetic clock: one press
//     runs nothing destructive, the second runs, Escape / an edit / a move of
//     the selection / the timeout each cancel, and the fade goes both ways;
//   * the rows and the run end to end: PowerRun.cpp spawns the chosen argv
//     (no shell) and each stub records the argv it got -- the canary that
//     shows exactly what ran, and that nothing typed is in it.
//
// NOTHING REAL RUNS: PATH and HOME point at the scratch tree only, every
// argv[0] is checked to be inside it before anything is spawned, and the test
// aborts if not. No logout, lock, reboot or power-off can reach this machine.
#include "PowerActions.hpp"
#include "PowerRun.hpp"
#include "Workers.hpp"
#include "Launch.hpp"

#include <chrono>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <map>
#include <set>
#include <sstream>
#include <string>
#include <thread>
#include <unistd.h>
#include <vector>

namespace fs = std::filesystem;
using namespace Hyprdrive::Power;

static int g_checks = 0, g_failed = 0;
#define CHECK(c)                                                                                                                                                                   \
    do {                                                                                                                                                                           \
        ++g_checks;                                                                                                                                                                \
        if (!(c)) {                                                                                                                                                                \
            ++g_failed;                                                                                                                                                            \
            std::printf("FAIL %s:%d %s\n", __FILE__, __LINE__, #c);                                                                                                               \
        }                                                                                                                                                                          \
    } while (0)

using V = std::vector<std::string>;

static std::set<EAction> matched(const std::string& q) {
    const auto M = match(q);
    return {M.begin(), M.end()};
}

static fs::path g_root;

static void stub(const fs::path& bin, const std::string& name) {
    fs::create_directories(bin);
    // Records its own argv, one word per line, in $HD_CANARY_DIR/<name>.
    // Shell builtins only: PATH holds nothing but these stubs. The last line
    // marks the record complete.
    std::ofstream(bin / name) << "#!/bin/sh\n"
                                 "{ for a in \"$0\" \"$@\"; do printf '%s\\n' \"$a\"; done; printf -- '--end--\\n'; } > \"$HD_CANARY_DIR/" << name << "\"\n";
    fs::permissions(bin / name, fs::perms::owner_all);
}

static FResolve resolverFor(const fs::path& bin) {
    const std::string P = bin.string();
    return [P](std::string_view n) { return resolveIn(n, P, ""); };
}

static V readCanary(const fs::path& file) {
    for (int i = 0; i < 600; ++i) {
        V             out;
        std::ifstream f(file);
        for (std::string line; std::getline(f, line);)
            out.push_back(line);
        if (!out.empty() && out.back() == "--end--") {
            out.pop_back();
            return out;
        }
        std::this_thread::sleep_for(std::chrono::milliseconds(5));
    }
    return {};
}

// Host stand-ins (PowerRun.hpp SHost).
static bool g_enabled = true, g_omarchy = false, g_lua = false, g_lockHandler = false;
static int  g_hibernate = 1;

int main() {
    g_root = fs::temp_directory_path() / ("hd-power-test-" + std::to_string(getpid()));
    fs::remove_all(g_root);
    fs::create_directories(g_root);

    // ---- the query -> the rows ------------------------------------------------
    CHECK(matched("lock") == std::set<EAction>{EAction::Lock});
    CHECK(matched("loc") == std::set<EAction>{EAction::Lock});
    CHECK(matched("Lock Screen") == std::set<EAction>{EAction::Lock});
    CHECK(matched("lockscreen") == std::set<EAction>{EAction::Lock});
    CHECK(matched("logout") == std::set<EAction>{EAction::Logout});
    CHECK(matched("log out") == std::set<EAction>{EAction::Logout});
    CHECK(matched("Log-Out") == std::set<EAction>{EAction::Logout});
    CHECK(matched("sign out") == std::set<EAction>{EAction::Logout});
    CHECK(matched("signo") == std::set<EAction>{EAction::Logout});
    CHECK(matched("log") == std::set<EAction>{EAction::Logout});
    CHECK(matched("reboot") == std::set<EAction>{EAction::Restart});
    CHECK(matched("restart") == std::set<EAction>{EAction::Restart});
    CHECK(matched("res") == std::set<EAction>{EAction::Restart});
    CHECK(matched("shutdown") == std::set<EAction>{EAction::ShutDown});
    CHECK(matched("shut down") == std::set<EAction>{EAction::ShutDown});
    CHECK(matched("  SHUT   DOWN ") == std::set<EAction>{EAction::ShutDown});
    CHECK(matched("shutd") == std::set<EAction>{EAction::ShutDown});
    CHECK(matched("power off") == std::set<EAction>{EAction::ShutDown});
    CHECK(matched("poweroff") == std::set<EAction>{EAction::ShutDown});
    CHECK(matched("hibernate") == std::set<EAction>{EAction::Hibernate});
    CHECK(matched("hib") == std::set<EAction>{EAction::Hibernate});
    CHECK(matched("suspend to disk") == std::set<EAction>{EAction::Hibernate});
    CHECK(matched("suspend to") == std::set<EAction>{EAction::Hibernate});
    // Negatives: too short, past the name, or about something else.
    CHECK(matched("lockscreen wallpaper").empty());
    CHECK(!matched("lockscreen wallpaper").contains(EAction::ShutDown));
    CHECK(matched("restart waybar").empty());
    CHECK(matched("shutdown now").empty());
    CHECK(matched("lo").empty());
    CHECK(matched("s").empty());
    CHECK(matched("sh").empty());
    CHECK(matched("").empty());
    CHECK(matched("   ").empty());
    CHECK(matched("susp").empty());     // Suspend's, not Hibernate's
    CHECK(matched("suspend").empty());
    CHECK(matched("screen").empty());   // a screenshot search never offers Lock
    CHECK(matched("blocker").empty());
    CHECK(matched("firefox").empty());
    CHECK(matched("shut down $(touch /tmp/x)").empty());
    // Every action has its row, its icon and (but Lock) its question.
    CHECK(def(EAction::Lock) && def(EAction::Lock)->icons[0] == "system-lock-screen" && !needsConfirm(EAction::Lock));
    CHECK(def(EAction::Logout)->icons[0] == "system-log-out" && def(EAction::Logout)->confirm == "Press Enter again to log out");
    CHECK(def(EAction::Restart)->icons[0] == "system-reboot" && def(EAction::Restart)->confirm == "Press Enter again to restart");
    CHECK(def(EAction::ShutDown)->icons[0] == "system-shutdown" && def(EAction::ShutDown)->confirm == "Press Enter again to shut down");
    CHECK(def(EAction::Hibernate)->icons[0] == "system-hibernate" && def(EAction::Hibernate)->icons[1] == "system-suspend-hibernate" &&
          def(EAction::Hibernate)->icons[2] == "system-shutdown" && needsConfirm(EAction::Hibernate));
    CHECK(def(EAction::Logout)->label == "Log Out" && def(EAction::ShutDown)->label == "Shut Down");

    // ---- which program, per environment ---------------------------------------
    const auto ALL = {EAction::Lock, EAction::Logout, EAction::Restart, EAction::ShutDown, EAction::Hibernate};
    {
        // Omarchy 4: one omarchy-system with the action as its argument.
        const fs::path BIN = g_root / "omarchy4";
        for (const char* N : {"omarchy-system", "omarchy-system-lock", "loginctl", "systemctl", "hyprctl", "uwsm", "hyprlock"})
            stub(BIN, N);
        SFacts f{.omarchy = true, .lockHandler = true, .uwsm = true, .luaConfig = true, .sessionId = "3", .resolve = resolverFor(BIN)};
        const auto B = BIN.string() + "/";
        CHECK(argvFor(EAction::Lock, f) == V{B + "omarchy-system-lock"});
        CHECK(argvFor(EAction::Logout, f) == (V{B + "omarchy-system", "logout"}));
        CHECK(argvFor(EAction::Restart, f) == (V{B + "omarchy-system", "reboot"}));
        CHECK(argvFor(EAction::ShutDown, f) == (V{B + "omarchy-system", "shutdown"}));
        CHECK(argvFor(EAction::Hibernate, f) == (V{B + "systemctl", "hibernate"})); // Omarchy has none of its own
        CHECK(describe(argvFor(EAction::Restart, f)) == "omarchy-system reboot");

        // The same machine read as plain Hyprland: no omarchy-* at all.
        f.omarchy = false;
        CHECK(argvFor(EAction::Lock, f) == (V{B + "loginctl", "lock-session"}));
        CHECK(argvFor(EAction::Logout, f) == (V{B + "uwsm", "stop"}));
        f.uwsm = false;
        CHECK(argvFor(EAction::Logout, f) == (V{B + "hyprctl", "eval", "return hl.dispatch(hl.dsp.exit())"}));
        f.luaConfig = false;
        CHECK(argvFor(EAction::Logout, f) == (V{B + "hyprctl", "dispatch", "exit"}));
        CHECK(argvFor(EAction::Restart, f) == (V{B + "systemctl", "reboot"}));
        CHECK(argvFor(EAction::ShutDown, f) == (V{B + "systemctl", "poweroff"}));
        // No idle daemon to answer lock-session: hyprlock itself.
        f.lockHandler = false;
        CHECK(argvFor(EAction::Lock, f) == V{B + "hyprlock"});
        CHECK(describe(argvFor(EAction::Logout, f)) == "hyprctl exit");
        f.luaConfig = true;
        CHECK(describe(argvFor(EAction::Logout, f)) == "hyprctl exit");
        f.luaConfig = false;
    }
    {
        // Omarchy 3: one command per action.
        const fs::path BIN = g_root / "omarchy3";
        for (const char* N : {"omarchy-system-lock", "omarchy-system-logout", "omarchy-system-reboot", "omarchy-system-shutdown", "systemctl", "loginctl"})
            stub(BIN, N);
        const SFacts f{.omarchy = true, .resolve = resolverFor(BIN)};
        const auto   B = BIN.string() + "/";
        CHECK(argvFor(EAction::Lock, f) == V{B + "omarchy-system-lock"});
        CHECK(argvFor(EAction::Logout, f) == V{B + "omarchy-system-logout"});
        CHECK(argvFor(EAction::Restart, f) == V{B + "omarchy-system-reboot"});
        CHECK(argvFor(EAction::ShutDown, f) == V{B + "omarchy-system-shutdown"});
        CHECK(argvFor(EAction::Hibernate, f) == (V{B + "systemctl", "hibernate"}));
        // Not Omarchy, no hyprlock, no idle daemon: loginctl is here, but
        // lock-session would only ask logind and nothing would answer -- so
        // nothing can lock (no row; a run runs nothing).
        SFacts plain = f;
        plain.omarchy = false;
        CHECK(argvFor(EAction::Lock, plain).empty());
        plain.lockHandler = true;
        CHECK(argvFor(EAction::Lock, plain) == (V{B + "loginctl", "lock-session"}));
    }
    {
        // No systemctl (a non-systemd logind, elogind): loginctl for all of it.
        const fs::path BIN = g_root / "nosystemctl";
        stub(BIN, "loginctl");
        SFacts     f{.sessionId = "c2", .resolve = resolverFor(BIN)};
        const auto B = BIN.string() + "/";
        // Lock through logind only while an idle daemon of this user answers it.
        CHECK(argvFor(EAction::Lock, f).empty());
        f.lockHandler = true;
        CHECK(argvFor(EAction::Lock, f) == (V{B + "loginctl", "lock-session"}));
        f.lockHandler = false;
        CHECK(argvFor(EAction::Logout, f) == (V{B + "loginctl", "terminate-session", "c2"}));
        CHECK(argvFor(EAction::Restart, f) == (V{B + "loginctl", "reboot"}));
        CHECK(argvFor(EAction::ShutDown, f) == (V{B + "loginctl", "poweroff"}));
        CHECK(argvFor(EAction::Hibernate, f) == (V{B + "loginctl", "hibernate"}));
        // Omarchy said yes but its commands are not here: the fallbacks.
        f.omarchy = true;
        CHECK(argvFor(EAction::ShutDown, f) == (V{B + "loginctl", "poweroff"}));
        // A session id that is not a plain word is never passed on.
        f.sessionId = "3; touch /tmp/x";
        CHECK(argvFor(EAction::Logout, f).empty());
        f.sessionId = "";
        CHECK(argvFor(EAction::Logout, f).empty());
        // The idle daemon counts only for this compositor's session.
        using namespace std::string_view_literals;
        const auto ENV = "PATH=/usr/bin\0HYPRLAND_INSTANCE_SIGNATURE=abc_1\0WAYLAND_DISPLAY=wayland-1\0"sv;
        CHECK(sameSession(ENV, "abc_1", "wayland-9"));
        CHECK(!sameSession(ENV, "abc_2", "wayland-1"));        // another Hyprland's daemon
        CHECK(!sameSession(ENV, "abc", ""));                   // a prefix is not the signature
        CHECK(sameSession(ENV, "", "wayland-1"));              // no signature here: the display
        CHECK(!sameSession(ENV, "", "wayland-2"));
        CHECK(!sameSession(ENV, "", ""));                      // nothing known here: not ours
        CHECK(!sameSession("PATH=/usr/bin\0"sv, "abc_1", "wayland-1")); // a daemon with neither
        CHECK(!sameSession("XHYPRLAND_INSTANCE_SIGNATURE=abc_1"sv, "abc_1", ""));
        CHECK(sameSession("HYPRLAND_INSTANCE_SIGNATURE=abc_1"sv, "abc_1", "")); // last entry, no trailing NUL
        CHECK(plainSessionId("3") && plainSessionId("c12") && !plainSessionId("a b") && !plainSessionId("$(id)") && !plainSessionId(std::string(65, '1')));
    }
    {
        // Nothing installed: no command, so no row.
        const fs::path EMPTY = g_root / "empty";
        fs::create_directories(EMPTY);
        const SFacts f{.omarchy = true, .lockHandler = true, .uwsm = true, .sessionId = "3", .resolve = resolverFor(EMPTY)};
        for (const auto A : ALL)
            CHECK(argvFor(A, f).empty());
        CHECK(argvFor(EAction::None, f).empty());
        CHECK(argvFor(EAction::ShutDown, SFacts{}).empty()); // no resolver at all
    }
    {
        // The lookup: absolute PATH entries only, executables only, no names with '/'.
        const fs::path BIN = g_root / "lookup";
        stub(BIN, "systemctl");
        std::ofstream(BIN / "loginctl") << "#!/bin/sh\n"; // not executable
        CHECK(resolveIn("systemctl", BIN.string(), "") == (BIN / "systemctl").string());
        CHECK(resolveIn("loginctl", BIN.string(), "").empty());
        CHECK(resolveIn("systemctl", "relative/dir::" + BIN.string(), "") == (BIN / "systemctl").string());
        CHECK(resolveIn("systemctl", "relative/dir:", "").empty());
        CHECK(resolveIn("../lookup/systemctl", BIN.string(), "").empty());
        CHECK(resolveIn("", BIN.string(), "").empty());
        // ~/.local/bin is the last place looked.
        const fs::path HOME = g_root / "home";
        stub(HOME / ".local/bin", "hyprlock");
        CHECK(resolveIn("hyprlock", BIN.string(), HOME.string()) == (HOME / ".local/bin/hyprlock").string());
    }

    // ---- asking first (synthetic clock) ----------------------------------------
    {
        using C = CConfirm::Clock;
        const C::time_point T0{std::chrono::seconds(1000)};
        const auto          at = [&](int ms) { return T0 + std::chrono::milliseconds(ms); };

        // Lock never asks.
        CConfirm c;
        CHECK(c.press(EAction::Lock, 0, "lock", at(0)) == EStep::Run);
        CHECK(!c.armed(at(0)) && c.level(0, at(0)) == 0.F);

        // One Enter on Shut Down runs nothing: it asks. The second runs.
        CHECK(c.press(EAction::ShutDown, 2, "shutdown", at(0)) == EStep::Arm);
        CHECK(c.armed(at(10)) && c.armedFor(EAction::ShutDown, 2, "shutdown", at(10)));
        CHECK(c.level(2, at(0)) == 0.F);
        CHECK(c.level(2, at(90)) > 0.3F && c.level(2, at(90)) < 0.7F);
        CHECK(c.level(2, at(400)) == 1.F);
        CHECK(c.level(1, at(400)) == 0.F); // another row is untouched
        CHECK(c.easing(at(50)) && !c.easing(at(400)));
        CHECK(c.shownAt(2) == EAction::ShutDown && c.shownAt(1) == EAction::None);
        CHECK(!c.reconcile(2, "shutdown", at(1000)));
        CHECK(c.press(EAction::ShutDown, 2, "shutdown", at(1500)) == EStep::Run);
        CHECK(!c.armed(at(1500)));

        // Each of Restart, Log Out and Hibernate asks the same way.
        for (const auto A : {EAction::Restart, EAction::Logout, EAction::Hibernate}) {
            CConfirm d;
            CHECK(d.press(A, 0, "q", at(0)) == EStep::Arm);
            CHECK(d.press(A, 0, "q", at(100)) == EStep::Run);
        }

        // Escape cancels; a second Escape has nothing to cancel.
        CConfirm e;
        CHECK(e.press(EAction::Restart, 1, "reboot", at(0)) == EStep::Arm);
        CHECK(e.cancel(at(500)));
        CHECK(!e.cancel(at(510)));
        CHECK(!e.armed(at(510)));
        CHECK(e.level(1, at(500)) == 1.F && e.level(1, at(590)) < 1.F && e.level(1, at(590)) > 0.F && e.level(1, at(800)) == 0.F);
        CHECK(e.easing(at(600)) && !e.easing(at(800)));
        CHECK(e.press(EAction::Restart, 1, "reboot", at(900)) == EStep::Arm); // asks again, does not run

        // Typing cancels (the query changed).
        CConfirm t;
        CHECK(t.press(EAction::ShutDown, 0, "shut", at(0)) == EStep::Arm);
        CHECK(t.reconcile(0, "shutd", at(200)));
        CHECK(!t.armed(at(200)));
        CHECK(t.press(EAction::ShutDown, 0, "shutd", at(300)) == EStep::Arm);

        // Moving the selection cancels (keyboard or pointer).
        CConfirm m;
        CHECK(m.press(EAction::ShutDown, 3, "shutdown", at(0)) == EStep::Arm);
        CHECK(m.reconcile(4, "shutdown", at(200)));
        CHECK(m.press(EAction::ShutDown, 3, "shutdown", at(300)) == EStep::Arm);
        CHECK(m.reconcile(-1, "shutdown", at(400))); // back to the field
        // A press on ANOTHER row is a first press there, never the second here.
        CConfirm o;
        CHECK(o.press(EAction::Restart, 1, "re", at(0)) == EStep::Arm);
        CHECK(o.press(EAction::ShutDown, 2, "re", at(100)) == EStep::Arm);
        CHECK(o.armedFor(EAction::ShutDown, 2, "re", at(100)) && !o.armedFor(EAction::Restart, 1, "re", at(100)));
        CHECK(o.press(EAction::Restart, 1, "re", at(200)) == EStep::Arm);

        // The timeout cancels: a second Enter after it asks again.
        CConfirm x;
        CHECK(x.press(EAction::ShutDown, 0, "shutdown", at(0)) == EStep::Arm);
        CHECK(x.expiresAt() == at(static_cast<int>(CONFIRM_MS.count())));
        CHECK(x.armed(at(3990)) && !x.armed(at(4000)));
        CHECK(x.level(0, at(4000)) == 1.F && x.level(0, at(4100)) < 1.F && x.level(0, at(4300)) == 0.F); // fades back by itself
        CHECK(x.easing(at(4050)));
        CHECK(x.press(EAction::ShutDown, 0, "shutdown", at(4100)) == EStep::Arm);
        CHECK(x.press(EAction::ShutDown, 0, "shutdown", at(4200)) == EStep::Run);
        CConfirm y;
        CHECK(y.press(EAction::ShutDown, 0, "shutdown", at(0)) == EStep::Arm);
        CHECK(y.reconcile(0, "shutdown", at(5000)));
        CHECK(y.expiresAt() == C::time_point{});
        CHECK(y.level(0, at(5000)) == 0.F); // ended at the deadline, faded by now

        // Re-armed mid fade-out: it eases from where it is, no pop to zero.
        CConfirm r;
        CHECK(r.press(EAction::ShutDown, 0, "s", at(0)) == EStep::Arm);
        CHECK(r.cancel(at(1000)));
        const float MID = r.level(0, at(1090));
        CHECK(MID > 0.2F && MID < 0.8F);
        CHECK(r.press(EAction::ShutDown, 0, "s", at(1090)) == EStep::Arm);
        CHECK(std::abs(r.level(0, at(1090)) - MID) < 0.05F);
    }

    // ---- the fade follows the motion speed setting -------------------------------
    {
        using C = CConfirm::Clock;
        const C::time_point T0{std::chrono::seconds(2000)};
        const auto          at = [&](int ms) { return T0 + std::chrono::milliseconds(ms); };
        static float        speed = 2.F;
        Hyprdrive::Motion::Clock::g_scaleSource = [] { return speed; };
        CConfirm s;
        CHECK(s.press(EAction::ShutDown, 0, "s", at(0)) == EStep::Arm);
        CHECK(s.level(0, at(180)) > 0.3F && s.level(0, at(180)) < 0.7F); // twice as slow: half way
        CHECK(s.level(0, at(400)) == 1.F && s.easing(at(300)) && !s.easing(at(420)));
        CHECK(s.cancel(at(1000)) && s.level(0, at(1180)) > 0.3F && s.level(0, at(1400)) == 0.F);
        speed = 0.F; // animations off: a snap both ways
        CConfirm z;
        CHECK(z.press(EAction::ShutDown, 0, "s", at(0)) == EStep::Arm);
        CHECK(z.level(0, at(1)) == 1.F && !z.easing(at(1)));
        CHECK(z.cancel(at(10)) && z.level(0, at(11)) == 0.F);
        CHECK(z.armed(at(11)) == false && z.press(EAction::ShutDown, 0, "s", at(20)) == EStep::Arm); // the timeout and steps are unchanged
        CHECK(z.press(EAction::ShutDown, 0, "s", at(3000)) == EStep::Run);
        Hyprdrive::Motion::Clock::g_scaleSource = nullptr;
    }

    // ---- rows and the run, end to end with stub programs ------------------------
    {
        const fs::path BIN    = g_root / "run-bin";
        const fs::path CANARY = g_root / "canary";
        const fs::path HOME   = g_root / "run-home";
        fs::create_directories(CANARY);
        fs::create_directories(HOME);
        for (const char* N : {"omarchy-system", "omarchy-system-lock", "loginctl", "systemctl", "hyprctl", "hyprlock"})
            stub(BIN, N);
        setenv("PATH", BIN.c_str(), 1);
        setenv("HOME", HOME.c_str(), 1);
        setenv("XDG_SESSION_ID", "7", 1);
        setenv("HD_CANARY_DIR", CANARY.c_str(), 1);

        setHost({
            .enabled      = [] { return g_enabled; },
            .omarchy      = [] { return g_omarchy; },
            .luaConfig    = [] { return g_lua; },
            .lockHandler  = [] { return g_lockHandler; },
            .canHibernate = [] { return g_hibernate; },
            .log          = [](const std::string&) {},
        });

        // The guard: every program a run could start is one of the stubs.
        const auto inScratch = [&](const V& argv) { return !argv.empty() && argv[0].starts_with(BIN.string() + "/"); };
        for (const auto A : ALL) {
            for (bool om : {false, true}) {
                g_omarchy = om;
                const auto ARGV = argvFor(A, currentFacts());
                if (!inScratch(ARGV)) {
                    std::printf("ABORT: %s resolved outside the scratch tree\n", ARGV.empty() ? "?" : ARGV[0].c_str());
                    fs::remove_all(g_root);
                    return 2;
                }
            }
        }

        const auto runAndRead = [&](EAction a, const std::string& stubName) {
            fs::remove(CANARY / stubName);
            V ran;
            CHECK(run(a, &ran));
            CHECK(inScratch(ran));
            const V GOT = readCanary(CANARY / stubName);
            CHECK(GOT == ran);
            return GOT;
        };

        // Plain Hyprland, Lua config, an idle daemon running.
        g_omarchy = false, g_lua = true, g_lockHandler = true;
        const auto B = BIN.string() + "/";
        CHECK(runAndRead(EAction::Lock, "loginctl") == (V{B + "loginctl", "lock-session"}));
        CHECK(runAndRead(EAction::Restart, "systemctl") == (V{B + "systemctl", "reboot"}));
        CHECK(runAndRead(EAction::ShutDown, "systemctl") == (V{B + "systemctl", "poweroff"}));
        CHECK(runAndRead(EAction::Hibernate, "systemctl") == (V{B + "systemctl", "hibernate"}));
        if (Hyprdrive::Launch::uwsmApp().empty())
            CHECK(runAndRead(EAction::Logout, "hyprctl") == (V{B + "hyprctl", "eval", "return hl.dispatch(hl.dsp.exit())"}));
        g_lockHandler = false;
        CHECK(runAndRead(EAction::Lock, "hyprlock") == V{B + "hyprlock"});
        // Omarchy.
        g_omarchy = true;
        CHECK(runAndRead(EAction::Lock, "omarchy-system-lock") == V{B + "omarchy-system-lock"});
        CHECK(runAndRead(EAction::Logout, "omarchy-system") == (V{B + "omarchy-system", "logout"}));
        CHECK(runAndRead(EAction::Restart, "omarchy-system") == (V{B + "omarchy-system", "reboot"}));
        CHECK(runAndRead(EAction::ShutDown, "omarchy-system") == (V{B + "omarchy-system", "shutdown"}));
        // Nothing to run with: refused, nothing spawned.
        CHECK(!run(EAction::None));
        // NOTHING HERE CAN LOCK (marketplace review, 2026-12-04): no Omarchy,
        // no hyprlock, no idle daemon -- loginctl alone. No Lock row, and a
        // Lock run (the row from before the daemon quit) spawns nothing and
        // answers false, which keeps the overview up (activatePowerRow).
        {
            const fs::path ONLY = g_root / "loginctl-only";
            stub(ONLY, "loginctl");
            setenv("PATH", ONLY.c_str(), 1);
            g_omarchy = false, g_lockHandler = false;
            fs::remove(CANARY / "loginctl");
            V ran;
            CHECK(rows("lock").empty());
            CHECK(!run(EAction::Lock, &ran));
            CHECK(ran.empty());
            std::this_thread::sleep_for(std::chrono::milliseconds(100));
            CHECK(!fs::exists(CANARY / "loginctl"));
            // The daemon back: the row is there again, and runs lock-session.
            g_lockHandler = true;
            CHECK(rows("lock").size() == 1 && rows("lock")[0].description == "loginctl lock-session");
            const V WANT{ONLY.string() + "/loginctl", "lock-session"};
            CHECK(argvFor(EAction::Lock, currentFacts(true)) == WANT); // a stub in the scratch tree, before it runs
            if (argvFor(EAction::Lock, currentFacts(true)) == WANT) {
                CHECK(run(EAction::Lock, &ran) && ran == WANT);
                CHECK(readCanary(CANARY / "loginctl") == WANT);
            }
            g_lockHandler = false;
            setenv("PATH", BIN.c_str(), 1);
            g_omarchy = true;
        }

        // The rows a query gets: kind Action, no command kept in the row,
        // the action, and this machine's command as the subtitle.
        g_omarchy = true;
        auto R = rows("shut down");
        CHECK(R.size() == 1 && R[0].name == "Shut Down" && R[0].power == static_cast<uint8_t>(EAction::ShutDown) && R[0].id == "power.shutdown");
        CHECK(R.size() == 1 && R[0].actionCommand.empty() && R[0].description == "omarchy-system shutdown" && R[0].icon == "system-shutdown");
        CHECK(R.size() == 1 && R[0].kind == SearchBackend::EItemKind::Action);
        CHECK(rows("lockscreen wallpaper").empty());
        CHECK(rows("lock").size() == 1 && rows("lock")[0].description == "omarchy-system-lock");
        CHECK(rows("logout").size() == 1 && rows("logout")[0].description == "omarchy-system logout");
        CHECK(rows("reboot").size() == 1 && rows("reboot")[0].name == "Restart");
        // Hibernate only while logind says yes.
        g_hibernate = 1;
        CHECK(rows("hibernate").size() == 1 && rows("hibernate")[0].description == "systemctl hibernate");
        g_hibernate = 0;
        CHECK(rows("hibernate").empty());
        g_hibernate = -1;
        CHECK(rows("hibernate").empty());
        // The setting off: no rows at all.
        g_enabled = false;
        CHECK(rows("shutdown").empty() && rows("lock").empty());
        g_enabled = true;
        // A query never reaches an argv: each word of every row's command
        // is the program or one of its fixed words, for hostile input too.
        const std::string HOSTILE = "shutdown $(touch " + (g_root / "pwned").string() + ")";
        CHECK(rows(HOSTILE).empty());
        for (const std::string Q : {"shutdown", "shut d", "lock", "sign out", "reboot", "power off"}) {
            for (const auto& IT : rows(Q)) {
                const auto ARGV = argvFor(static_cast<EAction>(IT.power), currentFacts());
                static const std::set<std::string> FIXED = {"lock-session", "logout", "reboot", "shutdown", "poweroff", "hibernate", "stop", "eval",
                                                            "dispatch", "exit", "return hl.dispatch(hl.dsp.exit())", "terminate-session", "7"};
                for (size_t i = 1; i < ARGV.size(); ++i)
                    CHECK(FIXED.contains(ARGV[i]));
                CHECK(IT.actionCommand.empty());
            }
        }
        CHECK(!fs::exists(g_root / "pwned"));
        // No stub was run by anything but the calls above.
        g_omarchy = false;
        CHECK(rows("restart").size() == 1 && rows("restart")[0].description == "systemctl reboot");
        // No systemctl here: loginctl.
        fs::remove(BIN / "systemctl");
        CHECK(rows("restart").size() == 1 && rows("restart")[0].description == "loginctl reboot");
        CHECK(runAndRead(EAction::ShutDown, "loginctl") == (V{B + "loginctl", "poweroff"}));
        // No hyprctl either (and not in a uwsm session): logind ends the session by id.
        fs::remove(BIN / "hyprctl");
        if (Hyprdrive::Launch::uwsmApp().empty())
            CHECK(runAndRead(EAction::Logout, "loginctl") == (V{B + "loginctl", "terminate-session", "7"}));

        shutdown();
    }

    fs::remove_all(g_root);
    std::printf("power_actions_test: %d checks, %d failed\n", g_checks, g_failed);
    return g_failed == 0 ? 0 : 1;
}
