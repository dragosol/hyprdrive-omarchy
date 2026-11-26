// Host test for the search hand-off (GridReflowModel.hpp: the ease, its card
// shift, handoffGeometry/handoffHome; OverviewInternal.hpp getOverviewWindowBox
// drives them): a window the overview search promotes off a neighbouring
// desktop's card into the active grid, and releases back when the query is
// cleared.
//
// THE REPORT (owner, 2026-11-26, a 3840x2160 recording at 60 fps): herdr on
// desktop 2, overview on desktop 1, type to filter for it, clear the filter.
// "the animation where it moves out puts it in a place that it's not on
// desktop 2 at the tail end of the animation so it snaps into where it's
// visible on desktop 2 instead of smoothly going there". The release aimed at
// the window's raw desktop rect (its scrolling column, a big box past the
// right edge) while desktop 2's card draws it at its slot in that card's grid
// (small, in the peeking column); the promotion started from the active
// slot's shape carried to that card.
//
// Each frame is computed the way getOverviewWindowBox computes it, through the
// real transform (OverviewGeometry.cpp) with rounding, so the numbers are
// monitor-local render px:
//   on its own card   G(lerp(raw, home, p), cardOffset)
//   promoted          G(handoffGeometry(raw, eased, shift, p), 0)
//   releasing         the same, aimed at handoffHome(home, shift)
// The CONTROL is the old pipeline, verbatim in its statements (oldReflowBox:
// the reflow before this change; release aimed at raw + shift, promotion
// seeded from the active slot + shift). Every hand-off check must FAIL on it;
// a control that stopped failing would mean this test can no longer see the
// bug.
#include "GridReflowModel.hpp"
#include "OverviewGeometry.hpp"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <functional>
#include <vector>

using namespace Hyprdrive::GridReflow;
namespace OvGeom = Hyprdrive::Geometry;

static int g_checks = 0, g_failed = 0;
#define CHECK(c, ...)                                                                                                                                                              \
    do {                                                                                                                                                                           \
        ++g_checks;                                                                                                                                                                \
        if (!(c)) {                                                                                                                                                                \
            ++g_failed;                                                                                                                                                            \
            std::printf("FAIL %s:%d %s  ", __FILE__, __LINE__, #c);                                                                                                               \
            std::printf(__VA_ARGS__);                                                                                                                                              \
            std::printf("\n");                                                                                                                                                     \
        }                                                                                                                                                                          \
    } while (0)

// ---------------------------------------------------------------- clock + curves
using TP                  = double;
static double     g_now   = 0.0;
static const auto ELAPSED = [](const TP& since) { return static_cast<float>(g_now - since); };
static float      bezier(float x1, float y1, float x2, float y2, float x) {
    const auto AT = [](float p1, float p2, float u) { return 3 * (1 - u) * (1 - u) * u * p1 + 3 * (1 - u) * u * u * p2 + u * u * u; };
    float      lo = 0, hi = 1;
    for (int i = 0; i < 40; ++i) {
        const float MID = (lo + hi) / 2;
        (AT(x1, x2, MID) < x ? lo : hi) = MID;
    }
    return AT(y1, y2, (lo + hi) / 2);
}
// The house pair: decel for an entrance, accel for the release (gridReflowEase).
static const auto EASE = [](float t, bool exiting) {
    const float T = std::clamp(t, 0.F, 1.F);
    if (T >= 1.F)
        return 1.F;
    return exiting ? bezier(0.7F, 0.F, 0.84F, 0.F, T) : bezier(0.16F, 1.F, 0.3F, 1.F, T);
};

static constexpr float  REFLOW_MS  = 300.F;               // mission_control_reflow_ms default
static constexpr float  RELEASE_MS = REFLOW_MS * 0.75F;   // gridReleaseMs (GRID_RELEASE_SPEEDUP)
static constexpr float  GRACE_MS   = 50.F;                // GRID_RELEASE_GRACE_MS
static constexpr double FRAME_MS   = 1000.0 / 60.0;       // the recording's rate

// ---------------------------------------------------------------- the scene (the recording's)
// 3840x2160 at scale 1.5 = 2560x1440 logical; overview scale 0.84, horizontal.
// Desktop 2's card one pitch to the right: only its inner edge peeks in.
static const OvGeom::SViewport VIEW{{0, 0}, {2560, 1440}, 1.5F};
static constexpr float         OVSCALE = 0.84F;
static const float             PITCH   = 3840.F * OVSCALE + 48.F; // rendered px
static const CBox              RAW{12, 52, 1800, 1376};          // herdr's scrolling column on desktop 2
static const CBox              HOME{24, 380, 1100, 700};         // its slot on desktop 2's card, pushed to the card's inner edge
static const CBox              ACTIVE{700, 360, 1160, 720};      // its slot in desktop 1's grid while promoted

struct SScene {
    float p      = 1.F;   // overview open progress
    float offset = PITCH; // desktop 2's card offset, rendered px
    CBox  home   = HOME;  // can move (the card's edge push easing, a pan)
};

static Vector2D shiftOf(const SScene& s) {
    return Vector2D{static_cast<double>(s.offset / (OVSCALE * VIEW.scale)), 0.0};
}
static CBox G(const CBox& b, float offset) {
    return OvGeom::overviewGlobalBox(b, VIEW, OVSCALE, {}, offset, OvGeom::EAxis::HORIZONTAL, true);
}
// The steady path: the window on its own card.
static CBox drawnHome(const SScene& s) {
    return G(Hyprdrive::Motion::lerp(RAW, s.home, s.p), s.offset);
}

static double delta(const CBox& a, const CBox& b) {
    return std::max({std::abs(a.x - b.x), std::abs(a.y - b.y), std::abs(a.w - b.w), std::abs(a.h - b.h)});
}

// ---------------------------------------------------------------- the old pipeline (control)
// GridReflowModel.hpp step() before this change, verbatim in its statements:
// "where is it now" asked with the ASK's curve, a moved slot always restarts
// the clock, a re-promotion always reseeds.
struct SOld {
    bool     alive = false;
    CBox     from, to;
    double   start        = 0;
    uint64_t lastFrame    = 0;
    bool     promotedLast = false;
};
static CBox oldReflow(SOld& e, uint64_t frame, const CBox& slot, const CBox* enterFrom, bool promoted, bool exiting) {
    const float DUR      = exiting ? RELEASE_MS : REFLOW_MS;
    const bool  KNOWN    = e.alive;
    const bool  INFLIGHT = KNOWN && (g_now - e.start) < DUR;
    const bool  UNDRAWN  = KNOWN && !INFLIGHT && frame - e.lastFrame > 1;
    const bool  JOINED   = KNOWN && promoted && !e.promotedLast;
    if (!KNOWN || UNDRAWN || JOINED) {
        const CBox START = enterFrom ? *enterFrom : slot;
        e                = SOld{true, START, slot, g_now, frame, promoted};
        return START;
    }
    e.lastFrame        = frame;
    e.promotedLast     = promoted;
    const float T      = EASE(static_cast<float>(g_now - e.start) / DUR, exiting);
    const CBox  CURRENT = Hyprdrive::Motion::lerp(e.from, e.to, T);
    if (slotsDiffer(slot, e.to)) {
        e.from  = CURRENT;
        e.to    = slot;
        e.start = g_now;
    }
    return CURRENT;
}

// ---------------------------------------------------------------- one tile, either pipeline
enum class EPath { HOME, PROMOTED, RELEASING };

struct STile {
    bool        useOld = false;
    SEase<TP>   ease;
    bool        known = false;
    SOld        old;
    EPath       path = EPath::HOME;
    double      releaseStart = -1;
    // gridNoteHomeDrawn's record
    bool        rec = false;
    uint64_t    recFrame = 0;
    CBox        recSlot;
    Vector2D    recShift;
};

static uint64_t g_frame = 0;

// One owner frame. `matches` is the query state on this frame.
static CBox frame(STile& t, const SScene& s, bool matches) {
    ++g_frame;
    // overviewGridReleasing: armed while matching, started on the first frame
    // the match is gone, over after RELEASE + GRACE.
    if (matches)
        t.path = EPath::PROMOTED, t.releaseStart = -1;
    else if (t.path == EPath::PROMOTED)
        t.path = EPath::RELEASING, t.releaseStart = g_now;
    else if (t.path == EPath::RELEASING && g_now - t.releaseStart > RELEASE_MS + GRACE_MS)
        t.path = EPath::HOME;

    const Vector2D SHIFT = shiftOf(s);
    switch (t.path) {
        case EPath::HOME:
            t.rec = true, t.recFrame = g_frame, t.recSlot = s.home, t.recShift = SHIFT;
            return drawnHome(s);
        case EPath::PROMOTED: {
            if (t.useOld) {
                CBox enter = ACTIVE;
                enter.translate(SHIFT);
                return G(Hyprdrive::Motion::lerp(RAW, oldReflow(t.old, g_frame, ACTIVE, &enter, true, false), s.p), 0);
            }
            CBox            enter;
            Vector2D        enterShift;
            const CBox*     ep  = nullptr;
            const Vector2D* esp = nullptr;
            if (t.rec && g_frame - t.recFrame <= 1) {
                enter = handoffHome(t.recSlot, t.recShift), enterShift = t.recShift, ep = &enter, esp = &enterShift;
            } else {
                enter = ACTIVE;
                enter.translate(SHIFT);
                ep = &enter;
            }
            CBox     out;
            Vector2D shift;
            step(t.ease, t.known, SAsk{ACTIVE, ep, true, false, g_frame, REFLOW_MS, {}, esp}, g_now, ELAPSED, EASE, out, &shift);
            t.known = true;
            return G(handoffGeometry(RAW, out, shift, s.p), 0);
        }
        case EPath::RELEASING: {
            if (t.useOld) {
                CBox home = RAW;
                home.translate(SHIFT);
                return G(Hyprdrive::Motion::lerp(RAW, oldReflow(t.old, g_frame, home, nullptr, false, true), s.p), 0);
            }
            CBox     out;
            Vector2D shift;
            step(t.ease, t.known, SAsk{handoffHome(s.home, SHIFT), nullptr, false, true, g_frame, RELEASE_MS, SHIFT, nullptr}, g_now, ELAPSED, EASE, out, &shift);
            t.known = true;
            return G(handoffGeometry(RAW, out, shift, s.p), 0);
        }
    }
    return {};
}

struct SFrame {
    EPath path;
    CBox  box;
    CBox  homeNow; // where its own card would draw it this very frame
};

// A run: `script(i)` gives (matches, scene) for frame i.
static std::vector<SFrame> run(bool useOld, int frames, const std::function<std::pair<bool, SScene>(int)>& script) {
    STile t;
    t.useOld = useOld;
    std::vector<SFrame> out;
    for (int i = 0; i < frames; ++i) {
        const auto [M, S] = script(i);
        const CBox B      = frame(t, S, M);
        out.push_back({t.path, B, drawnHome(S)});
        g_now += FRAME_MS;
    }
    return out;
}

// The two hand-offs of every cycle: the last released frame against the
// first frame on its own card, and the first promoted frame against where its
// card drew it that frame (the frame before shows the same box unless the
// scene itself moved, which `homeNow` takes out).
struct SHandoffs {
    std::vector<double> release, promote;
    double              releaseFrames = 0; // frames per release (the tile did travel)
};
static SHandoffs handoffs(const std::vector<SFrame>& f) {
    SHandoffs h;
    int       relRun = 0, rels = 0;
    for (size_t i = 1; i < f.size(); ++i) {
        if (f[i].path == EPath::RELEASING)
            ++relRun;
        if (f[i - 1].path == EPath::RELEASING && f[i].path == EPath::HOME) {
            // the release's last frame vs what its card draws on that same
            // frame -- the first card frame continues from exactly there (in
            // a still scene the two frames are the same box)
            h.release.push_back(delta(f[i - 1].box, f[i - 1].homeNow));
            h.releaseFrames += relRun, ++rels, relRun = 0;
        }
        if (f[i - 1].path == EPath::HOME && f[i].path == EPath::PROMOTED)
            h.promote.push_back(delta(f[i].box, f[i].homeNow));
    }
    if (rels)
        h.releaseFrames /= rels;
    return h;
}

static double maxOf(const std::vector<double>& v) {
    return v.empty() ? 1e9 : *std::max_element(v.begin(), v.end());
}

// ---------------------------------------------------------------- the cases
// Three type-then-clear cycles, as in the recording (~5.3, 6.2, 6.7 s).
static std::pair<bool, SScene> cycles(int i) {
    // 10 frames at rest, 25 promoted, 25 released/at rest; three times.
    const int  K = i % 50;
    const bool M = i >= 10 && K >= 10 && K < 35 && i < 160;
    return {M, SScene{}};
}

// The overview still opening while the query is typed, closing while it is cleared.
static std::pair<bool, SScene> opening(int i) {
    SScene s;
    s.p = std::clamp(0.4F + 0.04F * i, 0.F, 1.F);
    if (i >= 40)
        s.p = std::clamp(1.F - 0.03F * (i - 40), 0.35F, 1.F);
    return {i >= 6 && i < 40, s};
}

// The card moving under the release: a pan easing desktop 2's card in, its
// grid's edge push easing toward centred (overviewCardGridPush).
static std::pair<bool, SScene> movingCard(int i) {
    SScene s;
    if (i >= 35) {
        const float T = std::clamp((i - 35) / 30.F, 0.F, 1.F);
        s.offset      = PITCH * (1.F - 0.35F * T);
        s.home.x      = HOME.x + 220.0 * T;
        s.home.y      = HOME.y - 40.0 * T;
    }
    return {i >= 10 && i < 35, s};
}

// Reversals: re-typed into the release; cleared into the promotion. The turn
// frame must draw the tile where it already was on that frame -- the box the
// run that did NOT turn draws then -- and carry on from there.
static double turnJump(bool useOld, int clearAt, int retypeAt, int frames) {
    const auto F      = run(useOld, frames, [&](int i) { return std::pair{i >= 10 && (i < clearAt || i >= retypeAt), SScene{}}; });
    const bool RETYPE = retypeAt < frames;
    const int  T      = RETYPE ? retypeAt : clearAt; // the turning frame
    const auto NOTURN = run(useOld, frames, [&](int i) { return std::pair{i >= 10 && (RETYPE ? i < clearAt : true), SScene{}}; });
    return delta(F[T].box, NOTURN[T].box);
}

int main() {
    constexpr double TOL = 1.0; // render px, after the transform's rounding

    // 1. three cycles at rest, fully open
    {
        const auto NEW = handoffs(run(false, 200, cycles));
        const auto OLD = handoffs(run(true, 200, cycles));
        std::printf("cycles: new release %.1f promote %.1f px (%.1f frames/release) | old release %.1f promote %.1f px\n", maxOf(NEW.release), maxOf(NEW.promote),
                    NEW.releaseFrames, maxOf(OLD.release), maxOf(OLD.promote));
        CHECK(NEW.release.size() == 3 && NEW.promote.size() == 3, "%zu releases %zu promotions", NEW.release.size(), NEW.promote.size());
        CHECK(maxOf(NEW.release) <= TOL, "release hand-off %.1f px", maxOf(NEW.release));
        CHECK(maxOf(NEW.promote) <= TOL, "promotion hand-off %.1f px", maxOf(NEW.promote));
        CHECK(NEW.releaseFrames >= 12, "a release of %.1f frames", NEW.releaseFrames); // it travels, it does not cut
        // control
        CHECK(maxOf(OLD.release) > 50, "CONTROL release hand-off only %.1f px", maxOf(OLD.release));
        CHECK(maxOf(OLD.promote) > 50, "CONTROL promotion hand-off only %.1f px", maxOf(OLD.promote));
    }

    // 2. opening / closing while the query changes (p < 1)
    {
        const auto NEW = handoffs(run(false, 80, opening));
        const auto OLD = handoffs(run(true, 80, opening));
        std::printf("p<1:    new release %.1f promote %.1f px | old release %.1f promote %.1f px\n", maxOf(NEW.release), maxOf(NEW.promote), maxOf(OLD.release),
                    maxOf(OLD.promote));
        CHECK(maxOf(NEW.release) <= TOL, "p<1 release hand-off %.1f px", maxOf(NEW.release));
        CHECK(maxOf(NEW.promote) <= TOL, "p<1 promotion hand-off %.1f px", maxOf(NEW.promote));
        CHECK(maxOf(OLD.release) > 50 && maxOf(OLD.promote) > 50, "CONTROL p<1 %.1f / %.1f px", maxOf(OLD.release), maxOf(OLD.promote));
    }

    // 3. the card moving under the release: the end is followed, not chased
    {
        const auto NEW = handoffs(run(false, 90, movingCard));
        const auto OLD = handoffs(run(true, 90, movingCard));
        std::printf("moving: new release %.1f px (%.1f frames) | old release %.1f px\n", maxOf(NEW.release), NEW.releaseFrames, maxOf(OLD.release));
        CHECK(maxOf(NEW.release) <= TOL, "moving-card release hand-off %.1f px", maxOf(NEW.release));
        CHECK(maxOf(OLD.release) > 50, "CONTROL moving-card %.1f px", maxOf(OLD.release));

        // The pure model alone: a release whose end moves every frame still
        // arrives on its clock. Re-aiming (the old step) restarted it every
        // frame and it was still far off when the release expired.
        SEase<TP> e;
        CBox      out;
        g_now = 0;
        step(e, false, SAsk{ACTIVE, nullptr, true, false, 1, REFLOW_MS}, g_now, ELAPSED, EASE, out);
        g_now = 400;
        step(e, true, SAsk{ACTIVE, nullptr, true, false, 2, REFLOW_MS}, g_now, ELAPSED, EASE, out);
        CBox target = HOME;
        for (uint64_t f = 3; f < 3 + 20; ++f) { // 20 frames > RELEASE_MS: its clock has run out
            g_now += FRAME_MS;
            target.x += 6;
            step(e, true, SAsk{target, nullptr, false, true, f, RELEASE_MS}, g_now, ELAPSED, EASE, out);
        }
        CHECK(delta(out, target) < 0.01, "a followed release ends %.2f px off its moving end", delta(out, target));
    }

    // 4. reversible: re-typed mid-release, cleared mid-promotion
    {
        const double NEWR = turnJump(false, 40, 46, 80), OLDR = turnJump(true, 40, 46, 80);
        const double NEWP = turnJump(false, 16, 999, 60), OLDP = turnJump(true, 16, 999, 60);
        std::printf("turns:  new re-type %.1f clear-mid-promotion %.1f px | old %.1f %.1f px (off where it was on the turning frame)\n", NEWR, NEWP, OLDR, OLDP);
        CHECK(NEWR <= TOL, "re-typed mid-release jumps %.1f px", NEWR);
        CHECK(NEWP <= TOL, "cleared mid-promotion jumps %.1f px", NEWP);
        CHECK(OLDR > 50, "CONTROL re-type jump only %.1f px", OLDR);
        CHECK(OLDP > 20, "CONTROL clear-mid-promotion jump only %.1f px", OLDP);
    }

    // 5. spam: type/clear every 3-7 frames for 4 s, then rest -- it ends on its card
    {
        const auto F = run(false, 300, [](int i) { return std::pair{i < 240 && (i / (3 + (i / 40) % 5)) % 2 == 1, SScene{}}; });
        double     worst = 0;
        for (size_t i = 1; i < F.size(); ++i)
            if (F[i - 1].path != F[i].path && F[i].path == EPath::HOME)
                worst = std::max(worst, delta(F[i - 1].box, F[i].box));
        std::printf("spam:   worst hand-off %.1f px, final %.1f px off its card\n", worst, delta(F.back().box, F.back().homeNow));
        CHECK(F.back().path == EPath::HOME && delta(F.back().box, F.back().homeNow) <= TOL, "spam did not end on its card");
        CHECK(worst <= TOL, "spam hand-off %.1f px", worst);
    }

    // 6. a plain reflow (no shift, never exiting) is unchanged: same boxes as the old step
    {
        SEase<TP> e;
        SOld      o;
        CBox      out;
        double    worst = 0;
        g_now           = 0;
        CBox slot       = ACTIVE;
        for (uint64_t f = 1; f < 60; ++f) {
            if (f == 10 || f == 14 || f == 30)
                slot.x += 140, slot.w -= 30;
            step(e, f > 1, SAsk{slot, nullptr, false, false, f, REFLOW_MS}, g_now, ELAPSED, EASE, out);
            worst = std::max(worst, delta(out, oldReflow(o, f, slot, nullptr, false, false)));
            g_now += FRAME_MS;
        }
        CHECK(worst < 0.001, "a plain reflow moved by %.3f px", worst);
    }

    std::printf("search_handoff_test: %d checks, %d failed\n", g_checks, g_failed);
    return g_failed ? 1 : 0;
}
