// Host test for MosaicStackModel.hpp: Mosaic's stacks in columns (mosaic:stack_columns).
// A stack is one item to the packer and comes back as one column; a desktop
// without stacks packs exactly as before; the hold arms after its time on one
// target and zone only; join / prune keep the order the drop showed and a
// stack of one dissolves; the packer stays inside its budget with stacks.
#include "MosaicStackModel.hpp"
#include "MosaicCanvas.hpp"

#include <chrono>
#include <cstdio>

using namespace Hyprdrive::MosaicStack;
using Hyprdrive::MosaicPack::SRect;

static int  checks = 0, failed = 0;
static void expect(bool ok, const char* what) {
    ++checks;
    if (!ok) {
        ++failed;
        std::printf("FAIL %s\n", what);
    }
}
static bool overlapX(const SRect& a, const SRect& b) {
    return a.x < b.x + b.w && b.x < a.x + a.w;
}
static bool overlaps(const SRect& a, const SRect& b) {
    return overlapX(a, b) && a.y < b.y + b.h && b.y < a.y + a.h;
}

int main() {
    const double GAP = 10;
    const SRect  AREA{0, 0, 1920, 1080};

    // ---- items(): no stacks = the windows themselves, same order, same sizes
    {
        const std::vector<SRect> S{{0, 0, 700, 450}, {0, 0, 600, 400}, {0, 0, 500, 300}};
        const auto               IT = items(S, std::vector<SMember>(3), GAP);
        bool                     same = IT.sizes.size() == 3 && !IT.any;
        for (size_t i = 0; same && i < 3; ++i)
            same = IT.sizes[i].w == S[i].w && IT.sizes[i].h == S[i].h && IT.who[i].size() == 1 && IT.who[i][0] == i && IT.itemOf[i] == i;
        expect(same, "no stacks: items are the windows, 1:1, in order");
        // and packEased on them is bit-identical to packing the windows
        const auto A = Hyprdrive::MosaicPack::packEased(S, AREA, std::nullopt, GAP, nullptr);
        const auto B = Hyprdrive::MosaicPack::packEased(IT.sizes, AREA, std::nullopt, GAP, nullptr);
        bool       eq = A && B && A->size() == B->size();
        if (eq) {
            const auto E = expand(IT, *B, S, GAP);
            for (size_t i = 0; eq && i < E.size(); ++i)
                eq = E[i].x == (*A)[i].x && E[i].y == (*A)[i].y && E[i].w == (*A)[i].w && E[i].h == (*A)[i].h;
        }
        expect(eq, "no stacks: the packed arrangement is exactly the old one");
        // a member list too short (or a lone stack id) changes nothing either
        std::vector<SMember> M(3);
        M[1] = {.stack = 7, .order = 0};
        const auto IT2 = items(S, M, GAP);
        expect(IT2.sizes.size() == 3 && !IT2.any && IT2.sizes[1].w == 600 && IT2.sizes[1].h == 400, "a stack id on one window alone is no stack");
    }

    // ---- items() + expand(): a stack is one item, comes back as one column
    {
        const std::vector<SRect> S{{0, 0, 700, 450}, {0, 0, 600, 400}, {0, 0, 500, 300}, {0, 0, 640, 360}};
        std::vector<SMember>     M(4);
        M[1] = {.stack = 3, .order = 1}; // 1 below 3
        M[3] = {.stack = 3, .order = 0};
        const auto IT = items(S, M, GAP);
        expect(IT.sizes.size() == 3 && IT.any, "two windows in a stack: three items for four windows");
        expect(IT.itemOf[1] == IT.itemOf[3] && IT.itemOf[1] == 1, "the stack takes the place of its first window in arrival order");
        expect(IT.sizes[1].w == 640 && IT.sizes[1].h == 400 + 360 + GAP, "the stack item: widest window wide, both tall and the gap");
        expect(IT.who[1].size() == 2 && IT.who[1][0] == 3 && IT.who[1][1] == 1, "top to bottom by order, not arrival");
        const auto P = Hyprdrive::MosaicPack::packEased(IT.sizes, AREA, std::nullopt, GAP, nullptr);
        expect(P.has_value(), "the items pack");
        if (P) {
            const auto E = expand(IT, *P, S, GAP);
            expect(overlapX(E[1], E[3]), "the two share one column (x ranges overlap)");
            expect(E[3].y + E[3].h + GAP == E[1].y, "3 directly above 1, one gap between");
            expect(E[3].w == 640 && E[3].h == 360 && E[1].w == 600 && E[1].h == 400, "each keeps its own size");
            expect(E[1].x + E[1].w / 2 == E[3].x + E[3].w / 2, "centred across the column");
            bool apart = true;
            for (size_t i = 0; i < E.size(); ++i)
                for (size_t j = i + 1; j < E.size(); ++j)
                    apart &= !overlaps(E[i], E[j]);
            expect(apart, "no two windows overlap");
        }
    }

    // ---- zoneAt()
    {
        const SRect B{100, 100, 600, 400}; // zone depth 120
        expect(zoneAt(B, 400, 105, GAP) == EZone::ABOVE, "top edge: above");
        expect(zoneAt(B, 400, 215, GAP) == EZone::ABOVE, "within the top 30%: above");
        expect(zoneAt(B, 400, 95, GAP) == EZone::ABOVE, "in the gap above: above");
        expect(zoneAt(B, 400, 300, GAP) == EZone::NONE, "the middle: an ordinary drop");
        expect(zoneAt(B, 400, 490, GAP) == EZone::BELOW, "the bottom: below");
        expect(zoneAt(B, 400, 509, GAP) == EZone::BELOW, "in the gap below: below");
        expect(zoneAt(B, 400, 520, GAP) == EZone::NONE, "past the gap: nothing");
        expect(zoneAt(B, 90, 105, GAP) == EZone::NONE, "beside the window: nothing");
        expect(zoneDepth(100) == 48 && zoneDepth(80) == 40 && zoneDepth(1000) == 300, "zone depth: 30%, at least 48 px, at most half");
    }

    // ---- step(): the hold's clock
    {
        using namespace std::chrono;
        const TP T0 = steady_clock::now();
        int      a = 0, b = 0;
        SHold    h;
        expect(step(h, &a, EZone::BELOW, T0, 2000, false) == 2000 && !h.armed, "a new target starts the count");
        expect(step(h, &a, EZone::BELOW, T0 + milliseconds(1999), 2000, false) > 0 && !h.armed, "under 2 s: not armed");
        expect(step(h, &a, EZone::BELOW, T0 + milliseconds(2000), 2000, false) == 0 && h.armed, "2 s on the same target and zone: armed");
        expect(step(h, &a, EZone::ABOVE, T0 + milliseconds(2100), 2000, false) > 0 && !h.armed, "another zone of the same window: starts over");
        expect(step(h, &b, EZone::BELOW, T0 + milliseconds(2200), 2000, false) > 0 && !h.armed, "another window: starts over");
        expect(step(h, nullptr, EZone::NONE, T0 + milliseconds(2300), 2000, false) < 0 && !h.armed, "over nothing: no hold");
        // reversal: back on the lit target while it still shows
        step(h, &a, EZone::BELOW, T0 + milliseconds(3000), 2000, false);
        step(h, &a, EZone::BELOW, T0 + milliseconds(5000), 2000, false);
        expect(h.armed, "armed again after a full hold");
        step(h, nullptr, EZone::NONE, T0 + milliseconds(5100), 2000, true);
        expect(step(h, &a, EZone::BELOW, T0 + milliseconds(5200), 2000, true) == 0 && h.armed, "back while the highlight is still fading out: armed at once");
        step(h, nullptr, EZone::NONE, T0 + milliseconds(5300), 2000, false);
        expect(step(h, &a, EZone::BELOW, T0 + milliseconds(5400), 2000, false) > 0 && !h.armed, "back after it faded out: the whole hold again");
        // spam: any number of quick in/outs never arms early
        SHold s;
        bool  early = false;
        for (int k = 0; k < 200; ++k) {
            step(s, (k % 2) ? &a : nullptr, (k % 2) ? EZone::ABOVE : EZone::NONE, T0 + milliseconds(k * 15), 2000, false);
            early |= s.armed;
        }
        expect(!early, "spam: quick in and out never arms");
    }

    // ---- join() / prune()
    {
        long long            next = 0;
        std::vector<SMember> M(4);
        join(M, 0, 2, EZone::BELOW, next);
        expect(M[0].stack != 0 && M[0].stack == M[2].stack && M[0].order == 0 && M[2].order == 1, "join below: target on top, mover under");
        join(M, 0, 3, EZone::ABOVE, next);
        expect(M[3].stack == M[0].stack && M[3].order == 0 && M[0].order == 1 && M[2].order == 2, "join above the top: a three-high stack, in the order shown");
        join(M, 2, 1, EZone::ABOVE, next);
        expect(M[1].order == 2 && M[2].order == 3, "join between two: lands there");
        // dragged out: the entry is gone; the rest stay a stack
        M.erase(M.begin() + 1);
        prune(M);
        expect(M[0].stack != 0 && M[1].stack != 0 && M[2].stack != 0 && M[2].order == 0 && M[1].order == 2, "one out of four: still a stack of three, renumbered");
        // down to one: dissolves
        M.push_back({}); // a lone window beside it
        M.erase(M.begin() + 0);
        M.erase(M.begin() + 0);
        prune(M);
        expect(M.size() == 2 && M[0].stack == 0 && M[1].stack == 0, "a stack of one dissolves");
        // a stack held for a trip keeps its lone member
        std::vector<SMember> T(2);
        T[0] = {.stack = 9, .order = 0};
        prune(T, {9});
        expect(T[0].stack == 9, "a stack away on a trip is kept");
        // join into itself, out of range: nothing
        std::vector<SMember> U(2);
        join(U, 0, 0, EZone::BELOW, next);
        join(U, 0, 5, EZone::BELOW, next);
        join(U, 0, 1, EZone::NONE, next);
        expect(U[0].stack == 0 && U[1].stack == 0, "no join onto itself, out of range or with no zone");
        // moving from one stack to another
        std::vector<SMember> V(4);
        join(V, 0, 1, EZone::BELOW, next);
        join(V, 2, 3, EZone::BELOW, next);
        join(V, 0, 3, EZone::ABOVE, next);
        prune(V);
        expect(V[3].stack == V[0].stack && V[2].stack == 0, "moved to another stack: the one it left (now one) dissolves");
    }

    // ---- BOUNDED: a stack is one item, so 20 windows in 7 stacks pack faster than 20 alone
    {
        std::vector<SRect>   S;
        std::vector<SMember> M(20);
        for (size_t i = 0; i < 20; ++i) {
            S.push_back({0, 0, 300.0 + 37.0 * static_cast<double>(i % 5), 150.0 + 23.0 * static_cast<double>(i % 3)});
            if (i < 14)
                M[i] = {.stack = static_cast<long long>(i / 2 + 1), .order = static_cast<double>(i % 2)};
        }
        const SRect UHD{0, 0, 3840, 2160};
        auto        T0 = std::chrono::steady_clock::now();
        size_t      n  = 0;
        for (int k = 0; k < 5; ++k) {
            const auto IT = items(S, M, GAP);
            n             = IT.sizes.size();
            const auto P  = Hyprdrive::MosaicPack::packEased(IT.sizes, UHD, std::nullopt, GAP, nullptr);
            if (P)
                (void)expand(IT, *P, S, GAP);
        }
        const double MS = std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - T0).count() / 5.0;
        T0              = std::chrono::steady_clock::now();
        const auto IT   = items(S, M, GAP);
        (void)Hyprdrive::MosaicPack::packCanvas(IT.sizes, AREA, std::nullopt, GAP, true, nullptr);
        const double CMS = std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - T0).count();
        std::printf("  20 windows in 7 stacks = %zu items: pack %.2f ms, canvas %.2f ms\n", n, MS, CMS);
        expect(n == 13, "20 windows, 7 stacks of two: 13 items");
        expect(MS < 25.0, "20 windows with stacks pack under the 25 ms budget");
        expect(CMS < 40.0, "and on the canvas under its 40 ms budget");
    }

    std::printf("mosaic_stack_model_test: %d checks, %d failed\n", checks, failed);
    return failed ? 1 : 0;
}
