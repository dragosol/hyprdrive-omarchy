#pragma once

// THE OVERVIEW'S MENUS, AS DATA (owner, 2026-11-26: "a context menu inside
// overview, for both desktop strip and search results, with useful options").
// They are the dock's context menu -- the same plate, rows, hover lift, open
// and close motion, frost and outline (DockMenu.cpp renderMenuOne), the same
// press handling (DockInput::handleMenu) and Escape -- opened over the
// overview instead of over the dock. What a caller outside the dock hands it
// is this: plain rows with an action string each, no dock or compositor types,
// so the overview's menu builders (OverviewMenuModel.hpp) and their host tests
// (tests/unit/overview_menu_model_test.cpp) need nothing else.

#include <cstdint>
#include <string>
#include <vector>

namespace Hyprdrive::OverlayMenu {

    enum class EKind : uint8_t {
        Row,       // a button: `action` runs when it is clicked or Enter is pressed on it
        Separator, // a hairline between groups
        Header,    // a dim title row: names what the menu is for, not clickable
        Segments,  // a row of segments (`segments`), each a button of its own: Move Left | Move Right
    };

    struct SItem {
        EKind       kind = EKind::Row;
        std::string label;
        std::string glyph;  // a Nerd Font codepoint (MenuGlyph in DockParts.hpp), "" for none
        std::string hint;   // dim, at the right: a key, a count, a "›"
        std::string action; // what the caller's handler is told (Row, and each segment)
        bool        danger   = false; // drawn in the warning colour (Close All Windows)
        bool        disabled = false; // greyed, not clickable, skipped by the keyboard
        bool        on       = false; // a segment that is the current choice (the desktop's layout)
        // A label this row may show later in its place (Close All Windows'
        // "Click again to close 3 windows"): the plate is measured for it too
        // when the menu is built, so it does not widen under the click.
        std::string widest;
        // EKind::Segments: the row's own caption ("Layout"; empty: the row is
        // split into equal segments) and its segments (EKind::Row items).
        std::vector<SItem> segments;
    };

    inline SItem row(std::string label, std::string action, std::string glyph = {}, std::string hint = {}) {
        return SItem{.kind = EKind::Row, .label = std::move(label), .glyph = std::move(glyph), .hint = std::move(hint), .action = std::move(action)};
    }
    inline SItem separator() {
        return SItem{.kind = EKind::Separator};
    }
    inline SItem header(std::string label, std::string hint = {}) {
        return SItem{.kind = EKind::Header, .label = std::move(label), .hint = std::move(hint), .disabled = true};
    }

    // What the menu does after a row ran. The handler answers; the menu obeys.
    struct SReply {
        bool               stay = false; // keep the menu up (a confirm, a submenu)
        bool               swap = false; // ...showing `rows` instead (in place, where it is)
        std::vector<SItem> rows;
        // ...or one text field in their place (Add Tag…), the dock's Rename
        // field: typing (and an input method) goes into it, Enter sends
        // `field` + the text typed to the handler, Escape closes the menu.
        std::string        field;
        std::string        fieldHint;  // dim, at the right ("↵ add")
        std::string        fieldGlyph;
    };
    inline SReply close() {
        return {};
    }
    inline SReply stayWith(std::vector<SItem> rows) {
        return SReply{.stay = true, .swap = true, .rows = std::move(rows)};
    }
    inline SReply askText(std::string action, std::string hint, std::string glyph = {}) {
        return SReply{.stay = true, .field = std::move(action), .fieldHint = std::move(hint), .fieldGlyph = std::move(glyph)};
    }

    // The keyboard's walk over a menu: the targets, in order -- every enabled
    // Row, and every enabled segment of a Segments row -- as (row, segment)
    // pairs, segment -1 for a plain row. Shared by the dock's key handler and
    // the host test, so what Up/Down/Left/Right reach is tested once.
    struct STarget {
        int row = -1, seg = -1;
        bool operator==(const STarget&) const = default;
    };
    inline std::vector<STarget> targets(const std::vector<SItem>& items) {
        std::vector<STarget> out;
        for (size_t i = 0; i < items.size(); ++i) {
            const auto& I = items[i];
            if (I.kind == EKind::Row && !I.disabled && !I.action.empty())
                out.push_back({static_cast<int>(i), -1});
            else if (I.kind == EKind::Segments)
                for (size_t s = 0; s < I.segments.size(); ++s)
                    if (!I.segments[s].disabled && !I.segments[s].action.empty())
                        out.push_back({static_cast<int>(i), static_cast<int>(s)});
        }
        return out;
    }

    // One key's step from `at` (none: {-1,-1}). Up/Down go to the previous /
    // next ROW (landing on a Segments row's lit segment, else its first);
    // Left/Right walk the segments of the row it is on, and do nothing on a
    // plain row. With nothing selected, Down picks the first target and Up the
    // last. The ends stop (no wrap), as the dock's menus do not wrap either.
    enum class EStep : uint8_t { Up, Down, Left, Right, Home, End };
    inline STarget step(const std::vector<SItem>& items, STarget at, EStep key) {
        const auto ALL = targets(items);
        if (ALL.empty())
            return {};
        const auto landOn = [&](int row) {
            STarget first{};
            for (const auto& T : ALL) {
                if (T.row != row)
                    continue;
                if (first.row < 0)
                    first = T;
                if (T.seg >= 0 && items[static_cast<size_t>(row)].segments[static_cast<size_t>(T.seg)].on)
                    return T;
            }
            return first;
        };
        if (key == EStep::Home)
            return landOn(ALL.front().row);
        if (key == EStep::End)
            return landOn(ALL.back().row);
        size_t idx = ALL.size();
        for (size_t i = 0; i < ALL.size(); ++i)
            if (ALL[i] == at)
                idx = i;
        if (idx == ALL.size())
            return key == EStep::Up ? landOn(ALL.back().row) : key == EStep::Down ? landOn(ALL.front().row) : at;
        switch (key) {
            case EStep::Down:
                for (size_t i = idx + 1; i < ALL.size(); ++i)
                    if (ALL[i].row != at.row)
                        return landOn(ALL[i].row);
                return at;
            case EStep::Up:
                for (size_t i = idx; i-- > 0;)
                    if (ALL[i].row != at.row)
                        return landOn(ALL[i].row);
                return at;
            case EStep::Left: return idx > 0 && ALL[idx - 1].row == at.row ? ALL[idx - 1] : at;
            case EStep::Right: return idx + 1 < ALL.size() && ALL[idx + 1].row == at.row ? ALL[idx + 1] : at;
            default: return at;
        }
    }
}
