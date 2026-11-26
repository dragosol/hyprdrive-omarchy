#pragma once

// The power and session actions' side that touches the system (PowerRun.cpp):
// the facts PowerActions.hpp chooses a command from, the cached "can this
// machine hibernate?" answer, the rows a query gets, and the run itself. No
// compositor type in here either: tests/unit/power_actions_test.cpp links it
// with its own host and stub programs on PATH.

#include "PowerActions.hpp"
#include "SearchBackend.hpp"

#include <cstdint>
#include <functional>
#include <string>
#include <vector>

namespace Hyprdrive::Power {

    // What this file asks the plugin. Every one may be null: null `enabled`
    // means on, null `omarchy` off, null `luaConfig` off; null `lockHandler`
    // and `canHibernate` use the real probes (/proc, logind over D-Bus).
    struct SHost {
        bool (*enabled)()      = nullptr; // search:power_actions
        bool (*omarchy)()      = nullptr;
        bool (*luaConfig)()    = nullptr;
        bool (*lockHandler)()  = nullptr; // a test's stand-in for the /proc scan
        int (*canHibernate)()  = nullptr; // a test's stand-in: 1 yes, 0 no, -1 not known yet
        void (*log)(const std::string& line) = nullptr;
    };
    void setHost(const SHost& host);

    // Called (from the probe's thread) when the hibernate answer changes, so the
    // results can be rebuilt; main.cpp hands it the search's wake fd.
    void setReadyCallback(std::function<void()> cb);

    // Moves whenever something the rows depend on (other than the query) does:
    // the hibernate answer. Folded into the results memo's key.
    uint64_t generation();

    // The facts as they are now. `lock`: also look for an idle daemon (a /proc
    // scan, cached for two seconds) -- only Lock's command depends on it.
    SFacts currentFacts(bool lock = true);

    // 1 / 0 / -1 (not known yet: the probe was started and has not answered).
    // Never blocks: the logind call runs on a worker, at most once a minute.
    int canHibernate();

    // The rows `query` gets, in the menu's row shape (kind Action, `power` set,
    // no actionCommand). Empty when the setting is off or nothing matches.
    std::vector<SearchBackend::SSearchItem> rows(const std::string& query);

    // Runs the action's command with no shell, its argv chosen now. False when
    // nothing here can do it (logged). `argvOut`, when given, gets what ran.
    bool run(EAction action, std::vector<std::string>* argvOut = nullptr);

    // PLUGIN_EXIT: joins the hibernate probe.
    void shutdown();
}
