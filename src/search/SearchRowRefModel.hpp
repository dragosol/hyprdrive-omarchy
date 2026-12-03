#pragma once

// WHICH RESULT A PRESS, A KEY OR A MENU MEANT, after the list has moved under
// it (marketplace review, 2026-12-03: "a row index from the displayed results
// is used to run an action against the latest result list; a background
// refresh can move a different item into that index").
//
// The results refresh on their own -- the file search, the GNOME providers,
// the agents and the web row answer over the next frames -- so between a press
// and its release, between the frame that drew the highlight and the Enter
// that runs it, or while a result's menu is open, the row at an index can
// become a different result. The row memo (SearchRows.hpp) gives every row a
// KEY (which result it is: kind, id, path, name) and a GENERATION (bumped
// whenever the list's keys change); whatever is aimed at a row keeps both, and
// is resolved here against the list as it is NOW:
//
//   same generation        the list has not changed: the index stands;
//   another generation     the row with that key, wherever it is now (of two
//                          rows with one key, the one nearest the old index);
//                          no such row -- it is gone -- is -1, and the caller
//                          does nothing: NEVER the row that slid into the index.
//
// The keyboard's selection follows its row the same way (followRow); when its
// row is gone it stays on the index, as it always did, but a list nobody has
// seen yet is not what Enter runs (selectionUnseen). No compositor types:
// tests/unit/search_row_ref_test.cpp builds it alone.

#include <cstddef>
#include <cstdint>
#include <string>

namespace Search {

    // A result as something aimed at it: the list generation it was taken
    // from, its index in that list, and its key. index -1 = nothing.
    struct SRowRef {
        uint64_t    gen   = 0;
        int         index = -1;
        std::string key;
    };

    // `ref` resolved against the list as it is now: generation `gen`, `n`
    // rows, keyAt(i) the key of row i. The row's index, or -1.
    template <class KeyAt>
    int resolveRowRef(const SRowRef& ref, uint64_t gen, size_t n, KeyAt keyAt) {
        if (ref.index < 0)
            return -1;
        if (gen != 0 && ref.gen == gen)
            return static_cast<size_t>(ref.index) < n ? ref.index : -1;
        if (ref.key.empty())
            return -1;
        int  best     = -1;
        long bestDist = 0;
        for (size_t i = 0; i < n; ++i) {
            if (keyAt(i) != ref.key)
                continue;
            const long DIST = static_cast<long>(i) > ref.index ? static_cast<long>(i) - ref.index : ref.index - static_cast<long>(i);
            if (best < 0 || DIST < bestDist) {
                best     = static_cast<int>(i);
                bestDist = DIST;
            }
        }
        return best;
    }

    // Where a selection at `index` in the old list (oldN rows, oldKeyAt) is in
    // the new one (newN rows, newKeyAt). `lost` when its row is not there: the
    // index is then kept as it was (the selection's old fallback).
    struct SFollow {
        int  index = -1;
        bool lost  = false;
    };
    template <class OldKeyAt, class NewKeyAt>
    SFollow followRow(int index, size_t oldN, OldKeyAt oldKeyAt, size_t newN, NewKeyAt newKeyAt) {
        if (index < 0 || static_cast<size_t>(index) >= oldN)
            return {.index = index};
        const int NOW = resolveRowRef(SRowRef{.gen = 0, .index = index, .key = std::string{oldKeyAt(static_cast<size_t>(index))}}, 0, newN, newKeyAt);
        if (NOW < 0)
            return {.index = index, .lost = true};
        return {.index = NOW};
    }

    // The selection's row left the list in generation `lostGen` (0 = never),
    // and the last frame drawn showed generation `shownGen`: until a frame
    // shows a list at least that new, the index points at a row that was
    // never drawn highlighted, so Enter must not run it. Generations only grow.
    inline bool selectionUnseen(uint64_t lostGen, uint64_t shownGen) {
        return lostGen != 0 && lostGen > shownGen;
    }

} // namespace Search
