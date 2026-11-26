#pragma once

// THE SEARCH FIELDS' SPRINGS, pure (no Hyprland types) so host tests drive
// them: Qt's SpringAnimation as the overview's search pill moves (cut from
// SearchField.hpp by pure code motion, 2026-11-26), the PondFluid constants,
// and the TYPE-TO-FILTER PILL's step -- the stack fan's filter field
// (2026-10-08) and the dock menu's (owner, 2026-11-26: "with the same
// animations as all the other filters in hyprdrive") call the same one.

#include "MotionClock.hpp"

#include <algorithm>
#include <cmath>

// PondFluid.qml: widthSpring / widthDamping, mass 1.1, epsilon 0.4 -- and
// slideSpring / slideDamping for the text sliding under the cap.
struct SFieldSprings {
    static constexpr float WIDTH_SPRING = 4.0F, WIDTH_DAMPING = 0.44F, WIDTH_MASS = 1.1F, WIDTH_EPSILON = 0.4F;
    static constexpr float SLIDE_SPRING = 4.6F, SLIDE_DAMPING = 0.30F, SLIDE_MASS = 1.0F, SLIDE_EPSILON = 0.4F;
};

// Qt's SpringAnimation, ported rather than approximated, so the field moves
// exactly like the PondFluid pill it copies: fixed 16ms steps, velocity grows by
// (spring * distance - damping * velocity) / mass, and the value snaps home once
// both speed and distance are under epsilon. Returns whether it is still moving.
// `dtMs` is the time this frame actually covers. Qt's own step is written for a
// fixed 16ms tick -- velocity gains (spring * distance - damping * velocity) /
// mass per tick and the value advances by velocity * 0.016 -- so both halves are
// scaled by how many ticks this frame is worth. At exactly 16ms the arithmetic
// is unchanged; at 16.67ms (60Hz), 10ms (100Hz) or a late frame it is the same
// curve sampled where the frame is, which is what "adapt to the monitor's
// refresh rate" means for a spring (user, 2026-09-19).
inline bool qtSpringStep(float& value, float& velocity, float target, float spring, float damping, float mass, float epsilon, float dtMs) {
    // FRAME-RATE INDEPENDENCE (user, 2026-09-19: the search animations are
    // "still choppy"). This was ONE explicit Euler step whose size WAS the
    // frame time -- clamp(dt,1,64)/16 -- so a 16ms frame stepped 1.0, a 120Hz
    // frame 0.5, and a late 64ms frame took a SINGLE step of 4.0. Explicit
    // Euler error grows with the square of the step, so the one frame that was
    // already late is also the frame the spring overshot and snapped back:
    // a hitch got amplified into a visible lurch instead of being absorbed.
    //
    // Substepping at a fixed 4ms makes the motion identical at any frame rate
    // and through a stall. The per-substep formula is unchanged, so the tuned
    // PondFluid constants keep their meaning at the 16ms frame they were
    // tuned on.
    constexpr float STEPMS = 4.F;

    // A snapping animation clock (MotionClock.hpp): on the goal, at rest.
    if (Hyprdrive::Motion::isSnapDt(dtMs)) {
        value    = target;
        velocity = 0.F;
        return false;
    }

    for (float remaining = std::clamp(dtMs, 0.F, 64.F); remaining > 0.F;) {
        const float H     = std::min(STEPMS, remaining);
        const float TICKS = H / 16.F;
        remaining -= H;

        velocity += ((spring * (target - value) - damping * velocity) / mass) * TICKS;
        value += velocity * 0.016F * TICKS;
    }

    if (std::abs(velocity) < epsilon && std::abs(target - value) < epsilon) {
        value    = target;
        velocity = 0.F;
        return false;
    }

    return true;
}

// THE TYPE-TO-FILTER PILL (the stack fan's field beside the fan, the dock
// menu's at the bottom of its plate, centred): nothing while there is no
// query; with one, the pill springs out to the query's width (`contentL`, the
// letters as last drawn) plus its padding (`padL` each end) and breathing room
// (`endRoomL`), capped at `maxL`, and the text past the cap slides left on
// the slide spring; cleared, it springs back to nothing. All logical px.
// Returns whether either spring is still moving.
inline bool stepFilterPill(float& widthL, float& widthV, float& scrollL, float& scrollV, bool queried, float contentL, float maxL, float padL, float endRoomL, float dtMs) {
    using M          = SFieldSprings;
    const float FULL = std::ceil(2.F * padL + contentL + endRoomL);
    const float WANT = !queried ? 0.F : std::min(FULL, std::max(2.F * padL, maxL));
    const float OVER = !queried ? 0.F : std::max(0.F, FULL - WANT);
    bool        mv   = qtSpringStep(widthL, widthV, WANT, M::WIDTH_SPRING, M::WIDTH_DAMPING, M::WIDTH_MASS, M::WIDTH_EPSILON, dtMs);
    mv |= qtSpringStep(scrollL, scrollV, OVER, M::SLIDE_SPRING, M::SLIDE_DAMPING, M::SLIDE_MASS, M::SLIDE_EPSILON, dtMs);
    return mv;
}
