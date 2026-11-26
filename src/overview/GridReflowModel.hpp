#pragma once

// THE GRID REFLOW, the pure half: the per-window ease that carries a tile to
// its grid slot, and the filter that decides which window size the grid lays
// a window out with. No compositor, no config, no clock of its own (the
// caller hands in "now" and how to measure elapsed time), so
// tests/unit/grid_reflow_test.cpp runs it on the host. GridLayout.cpp is the
// live half.
//
// WHY IT IS SPLIT INTO A STEP AND A PEEK (two public reports, 2026-11: "opened
// apps just shake weirdly" in the overview; "windows ... almost vibrating,
// random twitchy motion where they move to the side and get slightly bigger
// before going back"). A reporter's video, frame by frame: with the pointer
// still, one tile shrinks by 2-7 px for 1-5 frames and eases back over
// ~100-170 ms while its row neighbour slides 3-4 px, at irregular intervals.
// That is exactly what the old gridReflowBox produced when ONE box query saw
// the window ~15 px smaller: every query -- hit-testing, damage, commit
// handlers, tooltips, the drag -- could re-aim the window's one shared ease
// (from = where it is, to = the query's slot, start = now), the next frame
// re-aimed it back, and the house decel curve's steep start showed part of the
// jump on the very first frame: an instant jump, then an eased return.
//
// So the ease now has ONE owner. step() -- advance, seed, retarget -- is only
// ever run by the overview's own frame (GridLayout.hpp: SGridOwnerScope);
// every other caller gets peek(), which is const and answers "where is this
// tile drawn right now" without moving anything. A query can no longer start
// an ease, whatever the window's size happens to read at that instant.
//
// And the size the grid lays a window out with is filtered (SSizeTrack): a
// change of the animation's GOAL is taken by the frame only when it has moved
// by more than rounding noise AND stayed moved for SIZE_SETTLE_MS; from then
// on the grid follows the animated value toward that goal, as it always did,
// for no longer than the animation lasts. A
// client that resizes itself and back within a frame or two, a configure in
// flight and the animation out and back: none of them reach the grid.

#include "MotionMath.hpp"

#include <algorithm>
#include <cmath>
#include <cstdint>

namespace Hyprdrive::GridReflow {

    using Hyprutils::Math::CBox;
    using Hyprutils::Math::Vector2D;

    // A slot that moved by no more than this (logical px, on any edge) is the
    // same slot. Unchanged from the old Geometry::boxesDiffer: the slots are
    // computed in float from the filtered sizes below, so they carry no
    // device-pixel rounding of their own; the noise lives in the INPUT, and
    // that is where it is filtered.
    inline constexpr double SLOT_NOISE_PX = 0.5;

    // A window size that changed by no more than this (logical px, per axis)
    // is the same size. One device pixel is 1/scale logical px, so this covers
    // the logical<->device rounding of a client's size at every scale >= 1
    // (1.25: 0.8 px, 1.6: 0.625 px). A tile laid out 1 px off its window's
    // aspect is invisible -- the texture is scaled into the slot either way.
    inline constexpr double SIZE_NOISE_PX = 1.0;

    // How long a new window size must persist before the grid takes it. Long
    // enough that a client resizing itself and back (the size flicker the
    // reports describe lasted under a frame) never reaches the layout; short
    // enough to read as "the tiles follow the window". A genuine resize
    // reflows this much later, with the reflow's own duration and curve.
    inline constexpr double SIZE_SETTLE_MS = 50.0;

    inline bool slotsDiffer(const CBox& a, const CBox& b) {
        return std::abs(a.x - b.x) > SLOT_NOISE_PX || std::abs(a.y - b.y) > SLOT_NOISE_PX || std::abs(a.w - b.w) > SLOT_NOISE_PX || std::abs(a.h - b.h) > SLOT_NOISE_PX;
    }

    inline bool sizesDiffer(const Vector2D& a, const Vector2D& b) {
        return std::abs(a.x - b.x) > SIZE_NOISE_PX || std::abs(a.y - b.y) > SIZE_NOISE_PX;
    }

    // ------------------------------------------------------------------ ease

    template <class TP>
    struct SEase {
        CBox     from;
        CBox     to;
        TP       start{};
        uint64_t lastFrame    = 0;
        bool     promotedLast = false;
        // THE CARD SHIFT (search hand-off, below): how far the window's raw
        // desktop rect is carried with it, eased with the same T as the box.
        // Zero for every tile that never leaves its own card.
        Vector2D fromShift{};
        Vector2D toShift{};
        // The curve and length this ease was STARTED with. The tile is where
        // THIS ease has it, so "where is it now" is asked with these, never
        // with the next question's -- a promotion cancelled half way read its
        // decel ease through the release's accel curve and jumped back.
        // 0 = not recorded (an event seed): the ask's.
        bool  exiting    = false;
        float durationMs = 0.F;
    };

    // One box question. `frame` is the asking monitor's overview frame count,
    // `durationMs` the reflow (or release) duration, `exiting` picks the curve.
    struct SAsk {
        CBox        slot;
        const CBox* enterFrom  = nullptr;
        bool        promoted   = false;
        bool        exiting    = false;
        uint64_t    frame      = 0;
        float       durationMs = 0.F;
        // The card shift this tile should end with, and (with enterFrom) the
        // one it starts with on a seed. See handoffGeometry.
        Vector2D        shift{};
        const Vector2D* enterShift = nullptr;
    };

    enum class EStep : uint8_t {
        SEEDED,     // first sight (or back after an absence): drawn at its start
        RETARGETED, // the slot moved: re-aimed from where the tile is
        MOVING,     // still easing toward an unchanged slot
        SETTLED,    // at its slot
    };

    // Where the ease has the tile at `elapsedMs` since its start.
    template <class TP, class Ease>
    CBox easeAt(const SEase<TP>& e, float elapsedMs, float durationMs, bool exiting, const Ease& ease) {
        const float T = ease(elapsedMs / durationMs, exiting);
        return Hyprdrive::Motion::lerp(e.from, e.to, T);
    }

    // The ease's own curve, and the shift it carries, at `elapsedMs`.
    template <class TP>
    float easeDuration(const SEase<TP>& e, const SAsk& ask) {
        return e.durationMs > 0.F ? e.durationMs : ask.durationMs;
    }
    template <class TP, class Ease>
    float easeT(const SEase<TP>& e, const SAsk& ask, float elapsedMs, const Ease& ease) {
        return ease(elapsedMs / easeDuration(e, ask), e.durationMs > 0.F ? e.exiting : ask.exiting);
    }
    inline Vector2D lerpShift(const Vector2D& a, const Vector2D& b, float t) {
        return a + (b - a) * t;
    }
    inline bool shiftsDiffer(const Vector2D& a, const Vector2D& b) {
        return std::abs(a.x - b.x) > SLOT_NOISE_PX || std::abs(a.y - b.y) > SLOT_NOISE_PX;
    }

    // A RELEASE FOLLOWS ITS END (owner, 2026-11-26: the released window "snaps
    // into where it's visible on desktop 2 instead of smoothly going there").
    // A release ends on the box the window is drawn at on its own card, and
    // that box can move while the tile travels (the strip panning, the card's
    // edge push easing). Re-aiming restarts the clock, and a target that moves
    // every frame never let the release arrive before its clock ran out: it
    // cut at the end. So while a release runs, a moved end is FOLLOWED -- same
    // start, same clock, same curve, only `to` moves -- and on its last frame
    // the tile is exactly where its own card draws it.
    template <class TP>
    bool follows(const SEase<TP>& e, const SAsk& ask) {
        return ask.exiting && e.exiting && e.durationMs > 0.F;
    }

    // Would the owner reseed this entry? `known` is "the entry belongs to this
    // window" (a recycled address must not inherit a dead window's ease).
    // Unknown; or done and not drawn last frame (it left the grid and came
    // back); or it just crossed onto the active card (search promotion).
    template <class TP>
    bool needsSeed(const SEase<TP>& e, bool known, const SAsk& ask, float elapsedMs) {
        if (!known)
            return true;
        const bool INFLIGHT = elapsedMs < ask.durationMs;
        const bool UNDRAWN  = !INFLIGHT && ask.frame - e.lastFrame > 1;
        // A tile released a moment ago and matching again is still drawn
        // where its release has it: it turns around from there (retarget),
        // it is not put back on its own card (seed) -- that was a jump.
        const bool JOINED = ask.promoted && !e.promotedLast && !e.exiting;
        return UNDRAWN || JOINED;
    }

    // THE OWNER'S STEP: the only function that moves an ease. `elapsed(tp)` is
    // the animation-clock time since `tp` (the caller's anim_scale applies),
    // `ease(t, exiting)` the reflow curve. The arithmetic and its order are the
    // old gridReflowBox's, line for line; what changed is who may call it.
    template <class TP, class Elapsed, class Ease>
    EStep step(SEase<TP>& e, bool known, const SAsk& ask, const TP& now, const Elapsed& elapsed, const Ease& ease, CBox& out, Vector2D* shiftOut = nullptr) {
        if (needsSeed(e, known, ask, known ? elapsed(e.start) : 0.F)) {
            const CBox     START       = ask.enterFrom ? *ask.enterFrom : ask.slot;
            const Vector2D START_SHIFT = ask.enterFrom && ask.enterShift ? *ask.enterShift : ask.shift;
            e = SEase<TP>{START, ask.slot, now, ask.frame, ask.promoted, START_SHIFT, ask.shift, ask.exiting, ask.durationMs};
            out = START;
            if (shiftOut)
                *shiftOut = START_SHIFT;
            return EStep::SEEDED;
        }

        e.lastFrame    = ask.frame;
        e.promotedLast = ask.promoted;

        const float ELAPSED = elapsed(e.start);
        float       T       = easeT(e, ask, ELAPSED, ease);
        const bool  MOVED   = slotsDiffer(ask.slot, e.to) || shiftsDiffer(ask.shift, e.toShift);
        const bool  TURNED  = e.durationMs > 0.F && ask.exiting != e.exiting;

        if (MOVED && !TURNED && follows(e, ask)) {
            e.to      = ask.slot; // same clock, same start: only the end moved
            e.toShift = ask.shift;
        } else if (MOVED || TURNED) {
            e.from       = Hyprdrive::Motion::lerp(e.from, e.to, T); // retarget from where the tile actually is
            e.fromShift  = lerpShift(e.fromShift, e.toShift, T);
            e.to         = ask.slot;
            e.toShift    = ask.shift;
            e.start      = now;
            e.exiting    = ask.exiting;
            e.durationMs = ask.durationMs;
            out          = e.from;
            if (shiftOut)
                *shiftOut = e.fromShift;
            return EStep::RETARGETED;
        }

        out = Hyprdrive::Motion::lerp(e.from, e.to, T);
        if (shiftOut)
            *shiftOut = lerpShift(e.fromShift, e.toShift, T);
        return T < 1.F ? EStep::MOVING : EStep::SETTLED;
    }

    // THE READ everyone else gets: where the tile is drawn right now. Const,
    // so no caller can re-aim anything. A slot that differs from the ease's
    // target is NOT followed here -- the owner decides on its next frame
    // whether that change is real. `e` is null when there is no entry.
    template <class TP, class Elapsed, class Ease>
    CBox peek(const SEase<TP>* e, bool known, const SAsk& ask, const Elapsed& elapsed, const Ease& ease, Vector2D* shiftOut = nullptr) {
        if (!e || needsSeed(*e, known, ask, known ? elapsed(e->start) : 0.F)) {
            if (shiftOut)
                *shiftOut = ask.enterFrom && ask.enterShift ? *ask.enterShift : ask.shift;
            return ask.enterFrom ? *ask.enterFrom : ask.slot; // what the owner will seed
        }
        const float T = easeT(*e, ask, elapsed(e->start), ease);
        // A release's moved end is followed by the owner (step), so the read
        // answers what that frame will draw.
        const bool FOLLOW = follows(*e, ask) && !(e->durationMs > 0.F && ask.exiting != e->exiting);
        if (shiftOut)
            *shiftOut = lerpShift(e->fromShift, FOLLOW ? ask.shift : e->toShift, T);
        return Hyprdrive::Motion::lerp(e->from, FOLLOW ? ask.slot : e->to, T);
    }

    // ------------------------------------------------------------------ search hand-off
    //
    // A window the search promotes off another desktop's card into the active
    // grid, and released back (OVERVIEW_CPP_SPEC B2 / F3-b). On its own card
    // it is drawn at `home` (its slot in that card's grid, pre-transform,
    // logical) with the card's offset; promoted, at offset 0. `shift` is that
    // card offset said in logical px (offset / (overview scale * monitor
    // scale), along the strip's axis) -- the transform is linear in it, so
    // home + shift at offset 0 is the very box the card draws.
    //
    // The overview's open progress `p` blends every tile between its raw
    // desktop rect and its grid box: on its own card that is
    // lerp(raw, home, p) + shift. A promoted tile carries a share of the
    // shift on its raw rect too, eased with the same T as the box, so at
    // EVERY p (an overview still opening while the query is typed) its seed
    // and its release end are that card's box exactly.
    inline CBox handoffGeometry(const CBox& raw, const CBox& eased, const Vector2D& shift, float progress) {
        CBox r = raw;
        r.translate(shift);
        return Hyprdrive::Motion::lerp(r, eased, progress);
    }
    // `home` said in the active card's frame.
    inline CBox handoffHome(CBox home, const Vector2D& shift) {
        home.translate(shift);
        return home;
    }

    // ------------------------------------------------------------------ size

    // The size the grid lays one window out with.
    //
    // A REAL CHANGE KEEPS ITS OLD MOTION (owner, 2026-11-11: the timings are
    // intentional). Before the fix the grid read the size animation's current
    // value, so a resize moved the tiles for the whole of Hyprland's size
    // animation and then eased -- 765 ms on the rig for a -300x-200 resize --
    // and a window closing in the overview let the survivors grow with their
    // own retile. That motion is kept: once a change is ADOPTED the grid
    // FOLLOWS the animated value toward THAT goal, exactly as it used to, and
    // holds the goal when it lands. What it no longer follows is a change that
    // never got adopted: the goal flicked away and back within SIZE_SETTLE_MS,
    // and the animation's way out and back again. Following from the first
    // sight of a new goal would follow exactly that -- the twitch -- so a real
    // change starts moving the tiles SIZE_SETTLE_MS late and ends on the same
    // frame as before (the animation's end, then the ease).
    //
    // THE FOLLOW IS SCOPED AND BOUNDED (a tester, 2026-11-11: one adoption,
    // then a 30 ms flicker every 100-600 ms with a long size animation -- each
    // flicker restarted the animation before it landed, the follow never
    // ended, and every later flicker moved the tile; 57 retargets in 12 s).
    // The follow belongs to the adopted goal only:
    //   - the goal moves elsewhere mid-follow: the value now heads for a goal
    //     nobody adopted, so the follow ENDS (DIVERTED) and the grid holds the
    //     adopted goal -- the end of the very animation it was following, so
    //     the tile goes nowhere the adopted change would not have taken it.
    //     The new goal is a candidate like any other: pending, then adopted
    //     (and followed) or rejected;
    //   - the value never lands (a goal jittering within SIZE_NOISE_PX keeps
    //     restarting it): the follow ends after `followCapMs` of real time
    //     (CAPPED), 1.5x the window's own size animation (GridLayout.cpp);
    //   - and it ends, as before, on the frame the value reaches the goal
    //     (LANDED).
    // After any of the three the grid holds the adopted goal.
    //
    // A SIZE THAT FLAPS BETWEEN TWO VALUES (hysteresis). A change held longer
    // than SIZE_SETTLE_MS is adopted -- an 80 ms or a 300 ms flicker included,
    // and each one moved the tile out and back. One such out-and-back is a
    // fact (the window really was that size for a while); the same two sizes
    // trading places again and again is noise to the user, whatever its
    // amplitude. So: an adoption that RETURNS to the size adopted before the
    // previous one, within FLAP_WINDOW_MS of it, LATCHES the track; while
    // latched a change must hold for FLAP_SETTLE_MS instead of SIZE_SETTLE_MS;
    // the latch lets go after LATCH_QUIET_MS with the goal on the adopted size
    // (any departure, adopted or not, restarts that wait). Chosen over a
    // pixel-amplitude rule because the pattern, not the size of the step, is
    // what makes it noise, and because its cost is bounded and simple: a real,
    // lasting resize while latched is taken FLAP_SETTLE_MS after it happens
    // instead of SIZE_SETTLE_MS, and a window that genuinely keeps changing,
    // each size held longer than that, is still followed.
    //
    // A SMALL CHANGE WAITS LONGER (the reporter's window, 2026-11-11: a
    // floating Wayland mpv at scale 1.5 whose size Hyprland takes from its
    // commits; events ~1.5 physical px, held 16-500 ms, two sizes a pixel or
    // two apart). A change of at most SMALL_SIZE_PX per axis must hold for
    // SMALL_SETTLE_MS before it is taken -- longer than any such event -- so
    // it never reaches the grid, not even once; a lasting change that small
    // is taken SMALL_SETTLE_MS late, when a tile moving a pixel is not
    // something anyone waits for. A bigger change (measured from the first
    // frame the goal left the adopted size) keeps SIZE_SETTLE_MS.
    inline constexpr double SMALL_SIZE_PX   = 2.0;
    inline constexpr double SMALL_SETTLE_MS = 600.0;
    inline constexpr double FLAP_WINDOW_MS = 1000.0;
    inline constexpr double FLAP_SETTLE_MS = 400.0;
    inline constexpr double LATCH_QUIET_MS = 3000.0;
    // No size animation readable: a generous fixed bound on a follow.
    inline constexpr double FOLLOW_CAP_FALLBACK_MS = 1000.0;

    enum class EFollowEnd : uint8_t {
        NONE,
        LANDED,   // the value reached the goal
        CAPPED,   // followCapMs of real time ran out first
        DIVERTED, // the goal moved elsewhere: hold the adopted goal
    };

    template <class TP>
    struct SSizeTrack {
        Vector2D   adopted; // the goal the grid has taken
        Vector2D   pending; // a goal it has seen, not taken yet
        Vector2D   input;   // what the grid lays the window out with
        TP         since{}; // the frame the goal first left `adopted`
        bool       hasPending = false;
        bool       following  = false; // input = the animated value toward `adopted`
        TP         followSince{};
        EFollowEnd followEnd = EFollowEnd::NONE; // why the last follow ended
        uint64_t   lastFrame = 0;
        // hysteresis
        Vector2D before;            // the size adopted before `adopted`
        bool     hasBefore = false; // ...if there was one this sighting
        TP       adoptedAt{};
        TP       quietSince{}; // the last frame the goal was away from `adopted`
        bool     latched = false;
    };

    enum class ESize : uint8_t {
        FIRST,     // first sight (or back after an absence): taken as is
        STEADY,    // unchanged (within SIZE_NOISE_PX)
        PENDING,   // changed, not for long enough yet: the grid keeps the old size
        ADOPTED,   // changed and stayed changed: the grid takes it now
        FOLLOWING, // an adopted change still animating toward its goal: the grid follows the value
        REJECTED,  // changed and came back before the settle time: never reached the grid
    };

    // The owner's per-frame look at one window's size: its animation's `goal`
    // and current `value`. `realElapsedMs(tp)` is wall-clock ms since `tp`: a
    // filter on the input is not an animation, so anim_scale does not stretch
    // it. `followCapMs` bounds a follow in real time. `immediate` takes a real
    // change at once (the overview's own resize handle: the user is the one
    // changing it, every frame). The caller learns of follow ends and latch
    // changes by comparing `following` / `latched` before and after.
    template <class TP, class Elapsed>
    ESize observe(SSizeTrack<TP>& t, bool known, const Vector2D& goal, const Vector2D& value, uint64_t frame, const TP& now, const Elapsed& realElapsedMs,
                  double followCapMs, bool immediate = false) {
        // Taking a change: follow its animation if there is one left.
        const auto TAKE = [&](ESize result) {
            if (result != ESize::FIRST) {
                t.before    = t.adopted;
                t.hasBefore = true;
            }
            t.adopted     = goal;
            t.adoptedAt   = now;
            t.quietSince  = now;
            t.hasPending  = false;
            t.following   = value != goal;
            t.followSince = now;
            t.followEnd   = EFollowEnd::NONE;
            t.input       = t.following ? value : goal;
            return result;
        };
        const auto ENDFOLLOW = [&](EFollowEnd why) {
            t.following = false;
            t.followEnd = why;
            t.input     = t.adopted;
        };

        if (!known || frame - t.lastFrame > 1) {
            // First sight: what the grid always read, the value (an overview
            // opened over a window mid-animation follows it, as before).
            t           = SSizeTrack<TP>{};
            t.lastFrame = frame;
            return TAKE(ESize::FIRST);
        }
        t.lastFrame = frame;

        if (!sizesDiffer(goal, t.adopted)) {
            const bool HAD = t.hasPending;
            t.hasPending   = false;
            if (t.following) {
                // Exactly the old input until the animation lands (Hyprland
                // warps the value onto the goal on its last tick) -- or until
                // the bound runs out.
                if (value == goal)
                    ENDFOLLOW(EFollowEnd::LANDED);
                else if (realElapsedMs(t.followSince) >= followCapMs)
                    ENDFOLLOW(EFollowEnd::CAPPED);
                else {
                    t.input = value;
                    return ESize::FOLLOWING;
                }
                return ESize::STEADY;
            }
            t.input = t.adopted; // NOT the value: it may be animating back from a flicker
            if (t.latched && !HAD && realElapsedMs(t.quietSince) >= LATCH_QUIET_MS)
                t.latched = false;
            return HAD ? ESize::REJECTED : ESize::STEADY;
        }

        // The goal is away from the adopted one.
        t.quietSince = now;
        if (t.following)
            ENDFOLLOW(EFollowEnd::DIVERTED);

        if (immediate)
            return TAKE(ESize::ADOPTED);

        t.input = t.adopted;
        if (!t.hasPending) {
            t.hasPending = true;
            t.pending    = goal;
            t.since      = now;
            return ESize::PENDING;
        }

        t.pending = goal;
        const bool   SMALL  = std::abs(goal.x - t.adopted.x) <= SMALL_SIZE_PX && std::abs(goal.y - t.adopted.y) <= SMALL_SIZE_PX;
        const double SETTLE = std::max(t.latched ? FLAP_SETTLE_MS : SIZE_SETTLE_MS, SMALL ? SMALL_SETTLE_MS : SIZE_SETTLE_MS);
        if (realElapsedMs(t.since) < SETTLE)
            return ESize::PENDING;
        // Back to the size before the last adoption, soon after it: a flap.
        if (t.hasBefore && !sizesDiffer(goal, t.before) && realElapsedMs(t.adoptedAt) <= FLAP_WINDOW_MS)
            t.latched = true;
        return TAKE(ESize::ADOPTED);
    }

} // namespace Hyprdrive::GridReflow
