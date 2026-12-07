#include "PowerRun.hpp"

#include "Launch.hpp"
#include "Workers.hpp"

#include <hyprutils/os/Process.hpp>

#include <algorithm>
#include <atomic>
#include <chrono>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <mutex>
#include <systemd/sd-bus.h>
#include <sys/stat.h>
#include <unistd.h>

using namespace Hyprutils::OS;

namespace Hyprdrive::Power {

    namespace {
        SHost                 g_host;
        std::function<void()> g_ready;
        std::mutex            g_readyMutex;

        std::atomic<uint64_t> g_generation{1};

        // The hibernate answer: -1 not known, 0 no, 1 yes.
        std::atomic<int>                      g_canHibernate{-1};
        std::chrono::steady_clock::time_point g_probedAt{};
        bool                                  g_probed = false;
        Hyprdrive::Workers::Worker            g_probe;
        std::mutex                            g_probeMutex;

        void log(const std::string& line) {
            if (g_host.log)
                g_host.log(line);
            else
                std::cerr << "[hyprdrive] " << line << std::endl;
        }

        // An idle daemon OF THIS USER AND THIS SESSION that runs its lock
        // command on logind's Lock signal (another user's hypridle answers
        // another session, and so does this user's, started for another
        // compositor: sameSession).
        bool scanLockHandler() {
            std::error_code ec;
            const uid_t     ME   = getuid();
            const char*     SIG  = std::getenv("HYPRLAND_INSTANCE_SIGNATURE");
            const char*     WDPY = std::getenv("WAYLAND_DISPLAY");
            for (const auto& E : std::filesystem::directory_iterator("/proc", ec)) {
                const auto NAME = E.path().filename().string();
                if (NAME.empty() || NAME.front() < '0' || NAME.front() > '9')
                    continue;
                struct stat st {};
                if (stat(E.path().c_str(), &st) != 0 || st.st_uid != ME)
                    continue;
                std::ifstream f(E.path() / "comm");
                std::string   comm;
                if (!std::getline(f, comm))
                    continue;
                if (comm != "hypridle" && comm != "swayidle")
                    continue;
                // Its environment: a few KiB; at most 64 KiB is read.
                std::ifstream env(E.path() / "environ", std::ios::binary);
                std::string   blob(64 * 1024, '\0');
                env.read(blob.data(), static_cast<std::streamsize>(blob.size()));
                blob.resize(static_cast<size_t>(std::max<std::streamsize>(0, env.gcount())));
                if (sameSession(blob, SIG ? SIG : "", WDPY ? WDPY : ""))
                    return true;
            }
            return false;
        }

        bool lockHandlerCached() {
            if (g_host.lockHandler)
                return g_host.lockHandler();
            static std::chrono::steady_clock::time_point at{};
            static bool                                  have = false, value = false;
            const auto                                   NOW  = std::chrono::steady_clock::now();
            if (!have || NOW - at > std::chrono::seconds(2)) {
                value = scanLockHandler();
                at    = NOW;
                have  = true;
            }
            return value;
        }

        // logind's own answer: "yes" only when hibernation would work now
        // (swap, resume device, and no AllowHibernation=no drop-in -- which is
        // how Omarchy turns sleep off).
        int askLogind() {
            sd_bus* bus = nullptr;
            if (sd_bus_open_system(&bus) < 0 || !bus)
                return 0;
            sd_bus_set_method_call_timeout(bus, 2'000'000);
            sd_bus_error    err   = SD_BUS_ERROR_NULL;
            sd_bus_message* reply = nullptr;
            int             out   = 0;
            if (sd_bus_call_method(bus, "org.freedesktop.login1", "/org/freedesktop/login1", "org.freedesktop.login1.Manager", "CanHibernate", &err, &reply, "") >= 0) {
                const char* s = nullptr;
                if (sd_bus_message_read(reply, "s", &s) >= 0 && s)
                    out = std::string_view{s} == "yes" ? 1 : 0;
            }
            sd_bus_error_free(&err);
            sd_bus_message_unref(reply);
            sd_bus_flush_close_unref(bus);
            return out;
        }

        void notifyReady() {
            g_generation.fetch_add(1);
            std::function<void()> cb;
            {
                std::lock_guard lk(g_readyMutex);
                cb = g_ready;
            }
            if (cb)
                cb();
        }
    }

    void setHost(const SHost& host) {
        g_host = host;
        g_generation.fetch_add(1);
    }

    void setReadyCallback(std::function<void()> cb) {
        std::lock_guard lk(g_readyMutex);
        g_ready = std::move(cb);
    }

    uint64_t generation() {
        return g_generation.load();
    }

    SFacts currentFacts(bool lock) {
        SFacts f;
        f.omarchy     = g_host.omarchy && g_host.omarchy();
        f.luaConfig   = g_host.luaConfig && g_host.luaConfig();
        f.lockHandler = lock && lockHandlerCached();
        f.uwsm        = !Hyprdrive::Launch::uwsmApp().empty();
        if (const char* ID = std::getenv("XDG_SESSION_ID"); ID)
            f.sessionId = ID;
        const char*       PATH = std::getenv("PATH");
        const char*       HOME = std::getenv("HOME");
        const std::string P    = PATH && *PATH ? PATH : "/usr/local/bin:/usr/bin:/bin";
        const std::string H    = HOME ? HOME : "";
        f.resolve              = [P, H](std::string_view name) { return resolveIn(name, P, H); };
        return f;
    }

    int canHibernate() {
        if (g_host.canHibernate)
            return g_host.canHibernate();
        std::lock_guard lk(g_probeMutex);
        const auto      NOW = std::chrono::steady_clock::now();
        if (g_probe.joinable() && !g_probe.done())
            return g_canHibernate.load();
        if (g_probed && NOW - g_probedAt < std::chrono::minutes(1))
            return g_canHibernate.load();
        if (g_probe.joinable())
            g_probe.join(); // its body returned: no wait
        g_probed   = true;
        g_probedAt = NOW;
        g_probe    = Hyprdrive::Workers::start("hd-hibernate", [](std::stop_token) {
            const int ANSWER = askLogind();
            if (g_canHibernate.exchange(ANSWER) != ANSWER)
                notifyReady();
        });
        return g_canHibernate.load();
    }

    std::vector<SearchBackend::SSearchItem> rows(const std::string& query) {
        std::vector<SearchBackend::SSearchItem> out;
        if (g_host.enabled && !g_host.enabled())
            return out;
        const auto MATCHED = match(query);
        if (MATCHED.empty())
            return out;
        const auto FACTS = currentFacts(std::ranges::find(MATCHED, EAction::Lock) != MATCHED.end());
        for (const auto A : MATCHED) {
            if (A == EAction::Hibernate && canHibernate() != 1)
                continue;
            const auto ARGV = argvFor(A, FACTS);
            if (ARGV.empty())
                continue; // nothing here can do it: no row that does nothing
            const auto*                D = def(A);
            SearchBackend::SSearchItem item;
            item.kind        = SearchBackend::EItemKind::Action;
            item.id          = std::string{D->id};
            item.name        = std::string{D->label};
            item.description = describe(ARGV);
            item.icon        = std::string{D->icons[0]};
            item.category    = "System";
            item.power       = static_cast<uint8_t>(A);
            out.push_back(std::move(item));
        }
        return out;
    }

    bool run(EAction action, std::vector<std::string>* argvOut) {
        const auto ARGV = argvFor(action, currentFacts(action == EAction::Lock));
        const auto* D   = def(action);
        if (ARGV.empty() || ARGV[0].empty() || ARGV[0].front() != '/') {
            log(std::string{"power: nothing here can "} + (D ? std::string{D->label} : "?") + "; not run");
            return false;
        }
        if (argvOut)
            *argvOut = ARGV;
        log("power: " + std::string{D ? D->label : "?"} + " runs " + describe(ARGV));
        CProcess proc(ARGV[0], std::vector<std::string>(ARGV.begin() + 1, ARGV.end()));
        return proc.runAsync();
    }

    void shutdown() {
        setReadyCallback(nullptr);
        std::lock_guard lk(g_probeMutex);
        if (g_probe.joinable())
            g_probe.join();
    }
}
