#pragma once

// STACKS IN COLUMNS (owner, 2026-11-26: "a toggle to enable stacking items in
// columns -- mosaic clusters stuff normally ... but if a user begins dragging
// and holding windows under/above other windows for more than 2 seconds, those
// windows would be highlighted in a group and they can create a vertical
// stack. they can obviously cancel by moving away from the group or by
// re-arranging the windows in mosaic"). mosaic:stack_columns, off by default.
//
// A stack is one column: its windows top to bottom in the order the drop
// showed, each at its own mosaic size, centred across the column, the inner
// gap between them. To the packer a stack is ONE item -- as wide as its widest
// window, as tall as all of them and the gaps -- so the packer's bounds and its
// timing (mosaic_pack_test's budgets) are those of the item count, never more
// than the window count. The cluster around it is Mosaic's as ever, in
// whatever direction mode the desktop is in.
//
// Pure (no compositor): the windows -> items fold and back, where over a
// window a held drag counts as above or below it, the hold's clock, and the
// stack edits (join, leave, a stack of one dissolving). Host test:
// tests/unit/mosaic_stack_model_test.cpp. The compositor half is
// MosaicStackHold.cpp (the hold under a Super+drag, the highlight) and
// CMosaicAlgorithm (MosaicParts.hpp: membership, the packer's input).

#include "MosaicPack.hpp"

#include <algorithm>
#include <chrono>
#include <cstddef>
#include <vector>

namespace Hyprdrive::MosaicStack {
    using MosaicPack::SRect;
    inline size_t sc_size(std::ptrdiff_t v) {
        return static_cast<size_t>(v);
    }

    // A window's stack: 0 = none. `order` sorts a stack top to bottom.
    struct SMember {
        long long stack = 0;
        double    order = 0;
    };

    // The packer's input: one item per lone window, one per stack.
    struct SItems {
        std::vector<SRect>               sizes;  // per item, at (0,0)
        std::vector<std::vector<size_t>> who;    // per item, its windows top to bottom (input indices)
        std::vector<size_t>              itemOf; // per window, its item
        bool                             any = false; // a stack among them (else items == windows, 1:1)
    };

    // Windows (sizes, in the layout's arrival order) -> items. A stack takes
    // the place of its first window in that order, so a desktop without
    // stacks packs EXACTLY as before: the same sizes, the same order.
    inline SItems items(const std::vector<SRect>& sizes, const std::vector<SMember>& members, double gap) {
        SItems out;
        out.itemOf.assign(sizes.size(), 0);
        const auto STACKOF = [&](size_t i) { return i < members.size() ? members[i].stack : 0LL; };
        std::vector<long long> seen; // stack ids already placed, parallel to their item index
        std::vector<size_t>    seenItem;
        for (size_t i = 0; i < sizes.size(); ++i) {
            const long long S = STACKOF(i);
            if (S == 0) {
                out.itemOf[i] = out.sizes.size();
                out.sizes.push_back({0, 0, sizes[i].w, sizes[i].h});
                out.who.push_back({i});
                continue;
            }
            const auto IT = std::ranges::find(seen, S);
            if (IT != seen.end()) {
                const size_t K = seenItem[sc_size(IT - seen.begin())];
                out.who[K].push_back(i);
                out.itemOf[i] = K;
                continue;
            }
            seen.push_back(S);
            seenItem.push_back(out.sizes.size());
            out.itemOf[i] = out.sizes.size();
            out.sizes.push_back({});
            out.who.push_back({i});
        }
        // Each stack: its windows top to bottom (order, then arrival), and its size.
        for (size_t k = 0; k < out.who.size(); ++k) {
            auto& W = out.who[k];
            if (W.size() < 2) {
                if (W.size() == 1 && STACKOF(W[0]) != 0)
                    out.sizes[k] = {0, 0, sizes[W[0]].w, sizes[W[0]].h};
                continue;
            }
            out.any = true;
            std::ranges::stable_sort(W, [&](size_t a, size_t b) { return members[a].order < members[b].order; });
            double w = 0, h = 0;
            for (const size_t I : W) {
                w = std::max(w, sizes[I].w);
                h += sizes[I].h;
            }
            h += gap * MosaicPack::sc_double(W.size() - 1);
            out.sizes[k] = {0, 0, w, h};
        }
        return out;
    }

    // Items packed (`placed`, per item) -> each window's rect: a stack's
    // windows top to bottom from its item's top, each centred across it.
    inline std::vector<SRect> expand(const SItems& it, const std::vector<SRect>& placed, const std::vector<SRect>& sizes, double gap) {
        std::vector<SRect> out(sizes.size());
        for (size_t k = 0; k < it.who.size() && k < placed.size(); ++k) {
            const auto& R = placed[k];
            const auto& W = it.who[k];
            if (W.size() == 1) {
                out[W[0]] = R;
                continue;
            }
            double y = R.y;
            for (const size_t I : W) {
                out[I] = {R.x + (R.w - sizes[I].w) / 2.0, y, sizes[I].w, sizes[I].h};
                y += sizes[I].h + gap;
            }
        }
        return out;
    }

    // WHERE A HELD DRAG COUNTS AS ABOVE OR BELOW A WINDOW: the pointer in its
    // top or bottom ZONE_FRACTION (never less than ZONE_MIN px, never more than
    // half), or in the gap just past that edge. The middle and the sides are
    // the ordinary Mosaic drop -- a drag across a window does not start a hold.
    enum class EZone {
        NONE,
        ABOVE,
        BELOW,
    };
    inline constexpr double ZONE_FRACTION = 0.3;
    inline constexpr double ZONE_MIN      = 48.0;
    inline double           zoneDepth(double h) {
        return std::min(h / 2.0, std::max(ZONE_MIN, h * ZONE_FRACTION));
    }
    inline EZone zoneAt(const SRect& b, double px, double py, double gap) {
        if (b.w <= 0 || b.h <= 0 || px < b.x || px > b.x + b.w)
            return EZone::NONE;
        const double D = zoneDepth(b.h), G = std::max(0.0, gap);
        if (py >= b.y - G && py < b.y + D)
            return EZone::ABOVE;
        if (py > b.y + b.h - D && py <= b.y + b.h + G)
            return EZone::BELOW;
        return EZone::NONE;
    }

    // THE HOLD (real time, never the animation clock: a threshold is not an
    // animation). The same window and the same zone for `holdMs` arms it; any
    // other target, zone or none starts it over. Back on the target it was
    // armed on while its highlight is still fading out (`stillLit`: the
    // highlight's level > 0), it is armed again at once -- the fade reverses
    // from where it is instead of making the hand wait the whole hold again.
    using TP = std::chrono::steady_clock::time_point;
    struct SHold {
        const void* target = nullptr;
        EZone       zone   = EZone::NONE;
        TP          since{};
        bool        armed = false;
        // The last armed target (for the reversal above).
        const void* litTarget = nullptr;
        EZone       litZone   = EZone::NONE;
    };
    // Advance the hold to `now` with the pointer over `target` in `zone`
    // (nullptr / NONE: over nothing that stacks). Returns the real ms left
    // until it arms (0 = armed, -1 = no candidate).
    inline double step(SHold& h, const void* target, EZone zone, TP now, double holdMs, bool stillLit) {
        if (!target || zone == EZone::NONE) {
            h.target = nullptr;
            h.zone   = EZone::NONE;
            h.armed  = false;
            return -1;
        }
        if (target != h.target || zone != h.zone) {
            h.target = target;
            h.zone   = zone;
            h.since  = now;
            h.armed  = stillLit && target == h.litTarget && zone == h.litZone;
        }
        if (!h.armed && std::chrono::duration<double, std::milli>(now - h.since).count() >= holdMs)
            h.armed = true;
        if (h.armed) {
            h.litTarget = target;
            h.litZone   = zone;
            return 0;
        }
        return std::max(0.0, holdMs - std::chrono::duration<double, std::milli>(now - h.since).count());
    }

    // Orders 0..n-1 within every stack, keeping their sequence.
    inline void renumber(std::vector<SMember>& m) {
        std::vector<long long> ids;
        for (const auto& M : m)
            if (M.stack != 0 && std::ranges::find(ids, M.stack) == ids.end())
                ids.push_back(M.stack);
        for (const long long S : ids) {
            std::vector<size_t> idx;
            for (size_t i = 0; i < m.size(); ++i)
                if (m[i].stack == S)
                    idx.push_back(i);
            std::ranges::stable_sort(idx, [&](size_t a, size_t b) { return m[a].order < m[b].order; });
            for (size_t k = 0; k < idx.size(); ++k)
                m[idx[k]].order = MosaicPack::sc_double(k);
        }
    }

    // A STACK OF ONE DISSOLVES: a stack with fewer than two windows left is no
    // stack. `keep`: stacks a window is away from only for now (a fullscreen
    // round trip holds its entry, stack and all, to put it back).
    inline void prune(std::vector<SMember>& m, const std::vector<long long>& keep = {}) {
        for (auto& M : m) {
            if (M.stack == 0 || std::ranges::find(keep, M.stack) != keep.end())
                continue;
            const auto N = std::ranges::count_if(m, [&](const SMember& o) { return o.stack == M.stack; });
            if (N < 2)
                M = {};
        }
        renumber(m);
    }

    // THE DROP: `mover` joins `target`'s stack (a new one when it has none)
    // right above or below it. Out of any stack it was in first.
    inline void join(std::vector<SMember>& m, size_t target, size_t mover, EZone zone, long long& nextId) {
        if (target >= m.size() || mover >= m.size() || target == mover || zone == EZone::NONE)
            return;
        m[mover] = {};
        if (m[target].stack == 0)
            m[target] = {.stack = ++nextId, .order = 0};
        renumber(m);
        m[mover] = {.stack = m[target].stack, .order = m[target].order + (zone == EZone::ABOVE ? -0.5 : 0.5)};
        renumber(m);
    }

}
