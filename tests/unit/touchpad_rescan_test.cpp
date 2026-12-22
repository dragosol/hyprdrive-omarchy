// TouchpadRescan (#23): rescanning inside swipe.begin is deferred by one
// Wayland event-loop turn, coalesced across rapid calls, cancelled when a
// synchronous rescan runs first, and torn down cleanly at plugin shutdown.
#include "TouchpadRescan.hpp"

#include <cstdio>
#include <fstream>
#include <sstream>
#include <string>

using namespace Hyprdrive::TouchpadRescan;

static int g_fail = 0, g_checks = 0;
static void check(bool ok, const std::string& what) {
    ++g_checks;
    if (!ok) {
        ++g_fail;
        std::printf("FAIL: %s\n", what.c_str());
    }
}

int main() {
    wl_event_loop* loop = wl_event_loop_create();
    check(loop != nullptr, "wl_event_loop created");
    if (!loop)
        return 1;

    CScheduler sched;
    int        calls = 0;

    // 1. Null guards.
    check(!sched.schedule(nullptr, [&] { ++calls; }), "1: null loop refused");
    check(!sched.schedule(loop, nullptr), "1: null callback refused");
    check(!sched.pending() && calls == 0, "1: nothing armed or called");

    // 2. Deferral & coalescing: never fires synchronously; multiple calls fire once.
    check(sched.schedule(loop, [&] { ++calls; }), "2: first schedule succeeds");
    check(sched.pending() && calls == 0, "2: not invoked synchronously");
    for (int i = 0; i < 5; ++i)
        check(sched.schedule(loop, [&] { calls += 100; }), "2: repeated schedule coalesces");
    check(calls == 0, "2: still not invoked before dispatch");

    wl_event_loop_dispatch(loop, 50);
    check(calls == 1 && !sched.pending(), "2: ran exactly once on the next event-loop turn");

    // 3. Re-arming after a turn fires again (and callback may re-schedule safely).
    check(sched.schedule(loop, [&] {
        ++calls;
        sched.schedule(loop, [&] { ++calls; });
    }), "3: re-arm succeeds");
    wl_event_loop_dispatch(loop, 50);
    check(calls == 2 && sched.pending(), "3: re-scheduled from inside callback");
    wl_event_loop_dispatch(loop, 50);
    check(calls == 3 && !sched.pending(), "3: chained turn ran once");

    // 4. cancel() disarms a pending rescan (e.g. direct rescan() ran first).
    check(sched.schedule(loop, [&] { ++calls; }), "4: arm before cancel");
    sched.cancel();
    check(!sched.pending(), "4: cancel clears pending");
    wl_event_loop_dispatch(loop, 15);
    check(calls == 3, "4: cancelled rescan never fires");

    // 5. shutdown() removes the timer source cleanly (PLUGIN_EXIT).
    check(sched.schedule(loop, [&] { ++calls; }), "5: arm before shutdown");
    sched.shutdown();
    check(!sched.pending(), "5: shutdown clears pending");
    wl_event_loop_dispatch(loop, 15);
    check(calls == 3, "5: shut-down scheduler never fires");

    // 6. Regression guard: FingerSwipe's swipe.begin listener defers rescan
    //    instead of calling TouchpadRaw::rescan() synchronously (#23).
    std::ifstream f("src/input/FingerSwipe.cpp");
    std::stringstream buf;
    buf << f.rdbuf();
    const std::string SRC = buf.str();
    const auto        BEG = SRC.find("g_swipeBegin =");
    const auto        END = SRC.find("g_swipeUpdate =", BEG);
    check(BEG != std::string::npos && END != std::string::npos, "6: found g_swipeBegin in FingerSwipe.cpp");
    if (BEG != std::string::npos && END != std::string::npos) {
        const std::string BODY = SRC.substr(BEG, END - BEG);
        check(BODY.find("TouchpadRaw::scheduleRescan()") != std::string::npos,
              "6: g_swipeBegin calls TouchpadRaw::scheduleRescan()");
        check(BODY.find("TouchpadRaw::rescan()") == std::string::npos,
              "6: g_swipeBegin never calls synchronous TouchpadRaw::rescan()");
    }

    wl_event_loop_destroy(loop);
    std::printf("touchpad_rescan_test: %d checks, %d failed\n", g_checks, g_fail);
    return g_fail ? 1 : 0;
}
