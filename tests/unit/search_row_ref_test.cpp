// Host test for SearchRowRefModel.hpp: a press, a key or a menu aimed at a
// search result still means that result after the list moved under it. The
// same generation keeps the index; another resolves by key -- moved up, moved
// down, at its index with a different list around it; a key gone is -1 and
// never the row that slid into its index; of two rows with one key, the one
// nearest; an empty key or a -1 index is nothing. The selection follows its
// row, keeps its index (lost) when the row is gone; selectionUnseen until a
// frame shows a list at least that new.
#include "SearchRowRefModel.hpp"

#include <cstdio>
#include <string>
#include <vector>

using namespace Search;
using V = std::vector<std::string>;

static int g_checks = 0, g_failed = 0;
#define CHECK(c)                                                                                                                                                                   \
    do {                                                                                                                                                                           \
        ++g_checks;                                                                                                                                                                \
        if (!(c)) {                                                                                                                                                                \
            ++g_failed;                                                                                                                                                            \
            std::fprintf(stderr, "FAIL %s:%d: %s\n", __FILE__, __LINE__, #c);                                                                                                      \
        }                                                                                                                                                                          \
    } while (0)

static int resolve(const SRowRef& ref, uint64_t gen, const V& rows) {
    return resolveRowRef(ref, gen, rows.size(), [&](size_t i) -> const std::string& { return rows[i]; });
}
static SFollow follow(int index, const V& was, const V& now) {
    return followRow(index, was.size(), [&](size_t i) -> const std::string& { return was[i]; }, now.size(), [&](size_t i) -> const std::string& { return now[i]; });
}

int main() {
    const V      A{"alpha", "beta", "gamma"};
    const SRowRef BETA{.gen = 4, .index = 1, .key = "beta"};

    // The same generation: the index stands (in range), whatever the keys.
    CHECK(resolve(BETA, 4, A) == 1);
    CHECK(resolve(BETA, 4, V{"x", "y", "z"}) == 1);
    CHECK(resolve(SRowRef{.gen = 4, .index = 5, .key = "beta"}, 4, A) == -1);

    // A new generation: by key, wherever it went.
    CHECK(resolve(BETA, 5, V{"new", "alpha", "beta", "gamma"}) == 2); // a row inserted above: it moved down
    CHECK(resolve(BETA, 5, V{"beta", "gamma"}) == 0);                 // the row above left: it moved up
    CHECK(resolve(BETA, 5, V{"gamma", "beta", "alpha"}) == 1);        // re-ranked around it
    // Gone: -1, never the successor that slid into index 1.
    CHECK(resolve(BETA, 5, V{"alpha", "gamma"}) == -1);
    CHECK(resolve(BETA, 5, V{"alpha", "BETA", "gamma"}) == -1); // keys are exact
    CHECK(resolve(BETA, 5, V{}) == -1);
    // Two rows with its key: the nearest to where it was.
    CHECK(resolve(SRowRef{.gen = 1, .index = 3, .key = "d"}, 2, V{"d", "a", "b", "c", "x", "d"}) == 5);
    CHECK(resolve(SRowRef{.gen = 1, .index = 1, .key = "d"}, 2, V{"d", "a", "b", "c", "x", "d"}) == 0);
    // Nothing aimed at nothing.
    CHECK(resolve(SRowRef{}, 5, A) == -1);
    CHECK(resolve(SRowRef{.gen = 4, .index = -1, .key = "beta"}, 4, A) == -1);
    CHECK(resolve(SRowRef{.gen = 4, .index = 1, .key = ""}, 5, A) == -1);
    // A ref never stamped (gen 0) against a list of gen 0 (never built): by key.
    CHECK(resolve(SRowRef{.gen = 0, .index = 0, .key = "gamma"}, 0, A) == 2);

    // The selection follows its row.
    CHECK(follow(1, A, V{"new", "alpha", "beta"}).index == 2 && !follow(1, A, V{"new", "alpha", "beta"}).lost);
    CHECK(follow(0, A, V{"beta", "alpha"}).index == 1);
    // ...and keeps its index, lost, when the row is gone.
    {
        const auto F = follow(1, A, V{"alpha", "gamma", "delta"});
        CHECK(F.index == 1 && F.lost);
    }
    // No selection, or one past the old list: left alone.
    CHECK(follow(-1, A, V{"alpha"}).index == -1 && !follow(-1, A, V{"alpha"}).lost);
    CHECK(follow(7, A, V{"alpha"}).index == 7 && !follow(7, A, V{"alpha"}).lost);

    // Enter's guard: lost in generation 6, the last frame showed 5 -- unseen;
    // a frame of 6 (or later) shows it -- seen. Never lost -- never unseen.
    CHECK(selectionUnseen(6, 5));
    CHECK(!selectionUnseen(6, 6));
    CHECK(!selectionUnseen(6, 9));
    CHECK(!selectionUnseen(0, 0));
    CHECK(!selectionUnseen(0, 3));
    // Lost in 6, rebuilt again to 7 before any frame: still unseen.
    CHECK(selectionUnseen(6, 5));

    std::printf("search_row_ref_test: %d checks, %d failed\n", g_checks, g_failed);
    return g_failed ? 1 : 0;
}
