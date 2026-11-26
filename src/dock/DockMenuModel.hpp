#pragma once

// The dock menu's pure parts (user, 2026-11-11: "add a maximize and fullscreen
// option and always open in fullscreen in the context menu but design it such
// that it's intuitive and space saving"): the per-app id lists behind "Always
// Open in", the decision whether a window that just opened is one of them, and
// the boxes of a row cut into segments. No compositor types, so the host tests
// (tests/unit/dock_menu_model_test.cpp) build it alone.

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <istream>
#include <string>
#include <vector>

namespace Hyprdrive::Dock::MenuModel {

    // An id list file: one desktop id per line, trailing blanks and CRs
    // dropped, empty lines skipped. The format the empty-desktop list has had
    // since 2026-10-29, so a file written by an older build reads the same.
    inline std::vector<std::string> parseIdLines(std::istream& in) {
        std::vector<std::string> ids;
        std::string              line;
        while (std::getline(in, line)) {
            while (!line.empty() && (line.back() == '\r' || line.back() == ' ' || line.back() == '\t'))
                line.pop_back();
            if (!line.empty())
                ids.emplace_back(line);
        }
        return ids;
    }

    // `ids` with `id` taken out if it was there, else added at the end. An
    // empty id changes nothing (an app no desktop entry claims has no id).
    inline std::vector<std::string> toggledId(std::vector<std::string> ids, const std::string& id) {
        if (id.empty())
            return ids;
        if (const auto IT = std::ranges::find(ids, id); IT != ids.end())
            ids.erase(IT);
        else
            ids.emplace_back(id);
        return ids;
    }

    inline std::string serializeIds(const std::vector<std::string>& ids) {
        std::string out;
        for (const auto& I : ids)
            out += I + "\n";
        return out;
    }

    // A window that just opened, as the "Always Open in" chips see it.
    struct SOpenedWindow {
        bool listed   = false; // its app's id is on the list
        bool floating = false; // a dialog, a splash, picture-in-picture
        bool child    = false; // it has a parent window
        bool modal    = false;
        bool special  = false; // on a special workspace (a scratchpad)
        bool applied  = false; // already sent fullscreen once: never again
    };
    // Only an app's MAIN windows, the same test the empty-desktop list uses,
    // and once per window: a window the user took out of fullscreen stays out.
    inline bool shouldOpenFullscreen(const SOpenedWindow& w) {
        return w.listed && !w.floating && !w.child && !w.modal && !w.special && !w.applied;
    }

    // A segment of a row, in the row's pixels. Empty (w == 0) when it would be
    // under 2 px or not finite: the caller draws nothing and hit-tests nothing.
    struct SSpan {
        double x = 0, w = 0;
    };
    inline SSpan guarded(double x, double w) {
        if (!std::isfinite(x) || !std::isfinite(w) || w < 2.0)
            return {};
        return {std::round(x), std::round(w)};
    }

    // [x0, x0 + width) cut into `n` equal segments with `gap` between them --
    // the Maximize | Fullscreen row. Each edge is rounded on its own, so the
    // segments tile without a 1 px seam drifting between them.
    inline std::vector<SSpan> splitSpan(double x0, double width, int n, double gap) {
        std::vector<SSpan> out;
        if (n <= 0 || !std::isfinite(x0) || !std::isfinite(width) || !std::isfinite(gap))
            return out;
        const double EACH = (width - gap * (n - 1)) / n;
        for (int i = 0; i < n; ++i) {
            const double L = std::round(x0 + i * (EACH + gap));
            const double R = std::round(x0 + i * (EACH + gap) + EACH);
            out.push_back(guarded(L, R - L));
        }
        return out;
    }

    // Chips of the given widths laid right to left, the last ending at
    // `right`, `gap` between -- the "Always Open in" row's toggles.
    inline std::vector<SSpan> chipsEndingAt(double right, const std::vector<double>& widths, double gap) {
        std::vector<SSpan> out(widths.size());
        double             x = right;
        for (size_t k = widths.size(); k-- > 0;) {
            const double W = std::round(widths[k]);
            out[k]         = guarded(x - W, W);
            x -= W + gap;
        }
        return out;
    }

    // A window row's buttons, laid left to right so the last ends at `right`,
    // each `btn` square-ish px wide, touching (the row's own hover chip gives
    // them their spacing). Always `n` slots, so the buttons line up down the
    // list; a slot left empty is still a slot.
    inline std::vector<SSpan> rowButtons(double right, double btn, size_t n) {
        std::vector<SSpan> out;
        if (!std::isfinite(right) || !std::isfinite(btn))
            return std::vector<SSpan>(n);
        for (size_t b = 0; b < n; ++b)
            out.push_back(guarded(std::round(right - btn * static_cast<double>(n - b)), std::round(btn)));
        return out;
    }

    // A window row's buttons in two groups (owner, 2026-11-26: maximize and
    // fullscreen "beside the app when there's more than 1 window of that app
    // open"): the first `first` slots (its moves and close) as rowButtons
    // lays them, then a `gap`, then the rest (Maximize, Fullscreen) ending at
    // `right`. `first` >= n is rowButtons exactly.
    inline std::vector<SSpan> rowButtonsGrouped(double right, double btn, size_t n, size_t first, double gap) {
        if (first >= n || !std::isfinite(gap))
            return rowButtons(right, btn, n);
        auto tail = rowButtons(right, btn, n - first);
        auto head = rowButtons(right - btn * static_cast<double>(n - first) - std::max(0.0, gap), btn, first);
        head.insert(head.end(), tail.begin(), tail.end());
        return head;
    }

    // WHERE MAXIMIZE AND FULLSCREEN GO in an app's menu (owner, 2026-11-26:
    // "maximize and fullscreen buttons don't make sense to show independently
    // when there's more than one window open ... when only 1 app open, makes
    // sense to have those buttons"). By the app's window count: none, the
    // standalone split row (one window, and only while it is out on a desktop,
    // as before), or two buttons on every window row.
    enum class ESizeControls : uint8_t {
        None,
        Standalone,
        PerRow,
    };
    inline ESizeControls sizeControls(size_t windows, bool onlyWindowOnDesktop) {
        if (windows == 0)
            return ESizeControls::None;
        if (windows == 1)
            return onlyWindowOnDesktop ? ESizeControls::Standalone : ESizeControls::None;
        return ESizeControls::PerRow;
    }
    // What a size control does and says for a window in that state: the
    // restore variant once it is already maximized (fullscreen).
    struct SSizeFace {
        bool        on = false;
        const char* label = "";
    };
    inline SSizeFace maximizeFace(bool maximized) {
        return {maximized, maximized ? "Restore" : "Maximize"};
    }
    inline SSizeFace fullscreenFace(bool fullscreen) {
        return {fullscreen, fullscreen ? "Exit Fullscreen" : "Fullscreen"};
    }

    // The two buttons a window row gets when the app has more than one
    // window, at the end of its other buttons: Maximize then Fullscreen, each
    // with its glyph and name for the window's state. A window that is not out
    // on a desktop (minimized, in a scratchpad) gets two empty slots, so the
    // buttons still line up down the list -- the same rule the standalone row
    // has always had. Templated on the menu's own row-button type so the host
    // test builds it with stand-ins.
    template <class Inline, class Kind>
    void appendSizeButtons(std::vector<Inline>& out, bool sizable, bool maximized, bool fullscreen, Kind maximizeKind, Kind fullscreenKind, Kind emptyKind,
                           const char* glyphMax, const char* glyphRestore, const char* glyphFull, const char* glyphExit) {
        const auto MAX = maximizeFace(maximized);
        const auto FUL = fullscreenFace(fullscreen);
        Inline     m{}, f{};
        m.kind  = sizable ? maximizeKind : emptyKind;
        m.glyph = maximized ? glyphRestore : glyphMax;
        m.label = MAX.label;
        m.on    = sizable && MAX.on;
        f.kind  = sizable ? fullscreenKind : emptyKind;
        f.glyph = fullscreen ? glyphExit : glyphFull;
        f.label = FUL.label;
        f.on    = sizable && FUL.on;
        out.push_back(std::move(m));
        out.push_back(std::move(f));
    }
    // What a size button asks for: the mode to set, given what it is (true:
    // Maximize, false: Fullscreen) and the window's state now -- the toggle
    // activateRow makes.
    enum class ESizeMode : uint8_t {
        None,
        Maximized,
        Fullscreen,
    };
    inline ESizeMode sizeRequest(bool maximizeButton, bool maximized, bool fullscreen) {
        if (maximizeButton)
            return maximized ? ESizeMode::None : ESizeMode::Maximized;
        return fullscreen ? ESizeMode::None : ESizeMode::Fullscreen;
    }
    // A press on a menu target, as menuClick hands it on: the button's kind
    // with ITS row's window (inl -1: the row's own kind).
    template <class Row>
    auto pickFor(const Row& row, int inl) {
        struct SPick {
            decltype(row.kind)   kind;
            decltype(row.window) window;
        };
        if (inl >= 0 && static_cast<size_t>(inl) < row.inlines.size())
            return SPick{row.inlines[static_cast<size_t>(inl)].kind, row.window};
        return SPick{row.kind, row.window};
    }

    // TYPE TO FILTER (owner, 2026-11-26: "a filter on dock context menus that
    // filters windows and options"). A query matches a row when it is a
    // substring of any of the row's texts, case folded (ASCII, as the stack
    // pane's filter), surrounding blanks of the query ignored.
    inline std::string foldCase(std::string s) {
        for (auto& c : s)
            if (c >= 'A' && c <= 'Z')
                c = static_cast<char>(c - 'A' + 'a');
        return s;
    }
    inline std::string trimmedQuery(const std::string& q) {
        size_t a = 0, b = q.size();
        while (a < b && (q[a] == ' ' || q[a] == '\t'))
            ++a;
        while (b > a && (q[b - 1] == ' ' || q[b - 1] == '\t'))
            --b;
        return q.substr(a, b - a);
    }
    inline bool rowMatches(const std::string& query, const std::vector<std::string>& texts) {
        const auto Q = foldCase(trimmedQuery(query));
        if (Q.empty())
            return true;
        return std::ranges::any_of(texts, [&](const std::string& t) { return foldCase(t).find(Q) != std::string::npos; });
    }

    // A row as the filter sees it: a separator, or a row with the texts it
    // answers to (a window: its title and the app's name; an option: its
    // label, and a split row's or chip row's segment labels too).
    struct SFilterRow {
        bool                     separator = false;
        std::vector<std::string> texts;
    };
    struct SFilterResult {
        std::vector<bool> show;          // per row
        bool              none = false;  // a query and nothing left: the "No matches" row
        bool              active = false; // a query at all
    };
    // Every row with no query. With one, the matching rows, and a separator
    // only between two shown rows, never two in a row, never at either end.
    inline SFilterResult filterRows(const std::vector<SFilterRow>& rows, const std::string& query) {
        SFilterResult out;
        out.show.assign(rows.size(), true);
        out.active = !trimmedQuery(query).empty();
        if (!out.active)
            return out;
        size_t shown = 0;
        int    pendingSep = -1;
        bool   any = false;
        for (size_t i = 0; i < rows.size(); ++i) {
            out.show[i] = false;
            if (rows[i].separator) {
                if (any && pendingSep < 0)
                    pendingSep = static_cast<int>(i);
                continue;
            }
            if (!rowMatches(query, rows[i].texts))
                continue;
            if (pendingSep >= 0)
                out.show[pendingSep] = true;
            pendingSep  = -1;
            out.show[i] = true;
            any         = true;
            ++shown;
        }
        out.none = shown == 0;
        return out;
    }

    // A ROW FOLDING AWAY AND BACK, 0 (gone) .. 1 (full height): eased with
    // smoothstep over `ms`, and turned round from the level it has, so typing
    // and erasing as fast as one likes never jumps a row (motion rules 1, 2).
    // Times in ms on any one clock.
    struct SFold {
        float  from = 1.F, to = 1.F;
        double start = 0.0;
        float  level(double nowMs, float ms) const {
            if (!(ms > 0.F) || !std::isfinite(nowMs))
                return to;
            const double T = std::clamp((nowMs - start) / ms, 0.0, 1.0);
            const float  E = static_cast<float>(T * T * (3.0 - 2.0 * T));
            return from + (to - from) * E;
        }
        bool running(double nowMs, float ms) const {
            return ms > 0.F && std::isfinite(nowMs) && nowMs - start < ms && from != to;
        }
        void aim(float target, double nowMs, float ms) {
            if (target == to)
                return;
            from  = level(nowMs, ms);
            to    = target;
            start = nowMs;
        }
        static SFold at(float v) {
            return {v, v, 0.0};
        }
    };

    // THE MENU'S KEYS while it filters (Up/Down/Left/Right, Return, Escape).
    // A row as the keys see it: whether the selection can stop on it (a shown,
    // enabled row that does something), whether it is a segmented row (its
    // segments are its only stops), and which of its button slots are real.
    struct SNavRow {
        bool              selectable = false;
        bool              segmented  = false;
        std::vector<bool> buttons;
    };
    struct SSel {
        int  row = -1, inl = -1; // inl -1: the row itself
        bool operator==(const SSel&) const = default;
    };
    enum class ENav : uint8_t {
        Up,
        Down,
        Left,
        Right,
    };
    inline int firstButton(const SNavRow& r) {
        for (size_t b = 0; b < r.buttons.size(); ++b)
            if (r.buttons[b])
                return static_cast<int>(b);
        return -1;
    }
    inline SSel landOn(const std::vector<SNavRow>& rows, int i) {
        return {i, rows[static_cast<size_t>(i)].segmented ? firstButton(rows[static_cast<size_t>(i)]) : -1};
    }
    // The selection after one key. Up and Down step to the next selectable
    // row and wrap at the ends (from nothing: Down the first, Up the last).
    // Right walks into a window row's buttons left to right and stops at the
    // last; Left walks back and, past the first, returns to the row. A
    // segmented row's segments are walked the same, never leaving for the row.
    inline SSel navMove(const std::vector<SNavRow>& rows, SSel cur, ENav dir) {
        const int N = static_cast<int>(rows.size());
        if (N == 0)
            return {};
        const bool VALID = cur.row >= 0 && cur.row < N && rows[static_cast<size_t>(cur.row)].selectable;
        if (dir == ENav::Up || dir == ENav::Down) {
            const int STEP = dir == ENav::Down ? 1 : -1;
            int       i    = VALID ? cur.row : (dir == ENav::Down ? -1 : N);
            for (int k = 0; k < N; ++k) {
                i = ((i + STEP) % N + N) % N;
                if (rows[static_cast<size_t>(i)].selectable)
                    return landOn(rows, i);
            }
            return VALID ? cur : SSel{};
        }
        if (!VALID)
            return cur;
        const auto& R = rows[static_cast<size_t>(cur.row)];
        const int   B = static_cast<int>(R.buttons.size());
        if (dir == ENav::Right) {
            for (int b = cur.inl + 1; b < B; ++b)
                if (R.buttons[static_cast<size_t>(b)])
                    return {cur.row, b};
            return cur;
        }
        for (int b = cur.inl - 1; b >= 0; --b)
            if (R.buttons[static_cast<size_t>(b)])
                return {cur.row, b};
        return R.segmented ? cur : SSel{cur.row, -1};
    }
    // The selection once the shown rows changed (a key typed or erased): kept
    // while its row is still selectable, else the first selectable row, else
    // nothing.
    inline SSel keepOrFirst(const std::vector<SNavRow>& rows, SSel cur) {
        if (cur.row >= 0 && cur.row < static_cast<int>(rows.size()) && rows[static_cast<size_t>(cur.row)].selectable)
            return cur;
        for (size_t i = 0; i < rows.size(); ++i)
            if (rows[i].selectable)
                return landOn(rows, static_cast<int>(i));
        return {};
    }
    // ESCAPE (owner, 2026-11-26): the first clears a query, the next closes.
    enum class EEscape : uint8_t {
        ClearFilter,
        Close,
    };
    inline EEscape escapeAction(const std::string& query) {
        return query.empty() ? EEscape::Close : EEscape::ClearFilter;
    }

    // THE WINDOW'S OWN MENU (user, 2026-11-11: "a context menu for window
    // previews too ... functions limited to that window including closing
    // it"), opened over its preview. It hangs ABOVE the preview pane, so the
    // bottom row is the one nearest the pointer: Close, then the window's size
    // and Minimize, then its moves, and its title at the top.
    enum class EWinRow : uint8_t {
        Header, // the title, with where it is
        Separator,
        MoveHere,
        MoveEmptyWorkspace,
        MoveScratchpad,
        Size, // Maximize | Fullscreen
        Minimize,
        Show,
        Close,
    };
    struct SWindowFacts {
        bool elsewhere  = false; // on another desktop than the one the monitor shows (and not minimized)
        bool minimized  = false;
        bool scratchpad = false;
    };
    inline std::vector<EWinRow> windowMenuRows(const SWindowFacts& w) {
        std::vector<EWinRow> r{EWinRow::Header, EWinRow::Separator};
        if (w.elsewhere && !w.minimized)
            r.push_back(EWinRow::MoveHere);
        r.push_back(EWinRow::MoveEmptyWorkspace);
        if (!w.scratchpad)
            r.push_back(EWinRow::MoveScratchpad);
        r.push_back(EWinRow::Separator);
        // The app menu's split row offers itself only for a window out on a
        // desktop; the same rule here.
        if (!w.minimized && !w.scratchpad)
            r.push_back(EWinRow::Size);
        r.push_back(w.minimized ? EWinRow::Show : EWinRow::Minimize);
        r.push_back(EWinRow::Separator);
        r.push_back(EWinRow::Close);
        return r;
    }

    // WHERE A WINDOW ROW'S PREVIEW GOES (user, 2026-11-11: "show me the window
    // preview next to the row (normally to the right of the row)"): `w` x `h`
    // beside the menu, `gap` off it, centred on the row's centre line; to the
    // left when the right has no room, and on whichever side has more when
    // neither does, then clamped to the monitor `edge` px in. Nothing (w == 0)
    // for a box that is not finite or under 2 px.
    struct SRect {
        double x = 0, y = 0, w = 0, h = 0;
    };
    struct SPeekPlace {
        SRect box;
        bool  left = false;
    };
    // `side`: -1 picks (right, left when only that has room); 0 right, 1 left
    // -- a preview already showing keeps its side while it travels.
    inline SPeekPlace peekPlacement(const SRect& menu, double rowCenterY, double w, double h, double gap, double edge, double monW, double monH, int side = -1) {
        for (const double V : {menu.x, menu.y, menu.w, menu.h, rowCenterY, w, h, gap, edge, monW, monH})
            if (!std::isfinite(V))
                return {};
        if (w < 2.0 || h < 2.0)
            return {};
        const double RIGHTX = menu.x + menu.w + gap, LEFTX = menu.x - gap - w;
        const double ROOMR = monW - edge - (RIGHTX + w), ROOML = LEFTX - edge;
        SPeekPlace   out;
        out.left  = side < 0 ? ROOMR < 0.0 && ROOML > ROOMR : side == 1;
        double x  = out.left ? LEFTX : RIGHTX;
        x         = std::clamp(x, edge, std::max(edge, monW - edge - w));
        double y  = std::clamp(rowCenterY - h / 2.0, edge, std::max(edge, monH - edge - h));
        out.box   = {std::round(x), std::round(y), std::round(w), std::round(h)};
        return out;
    }

    // THE CLOSE BUTTON'S GUARD. A row's close removes the row, and the plate,
    // anchored at its bottom, brings the row above down under the resting
    // pointer -- its close button where the one just clicked was, so a quick
    // double-click closed a second window. After such a click the menu's row
    // buttons stay inert (no click, no hover lift or name) until the pointer
    // has MOVED `movePx` from where it clicked or `holdMs` have passed,
    // whichever comes first. True: the buttons answer again.
    inline bool buttonsArmed(bool guarded, double elapsedMs, double dx, double dy, double movePx = 4.0, double holdMs = 400.0) {
        if (!guarded)
            return true;
        if (!std::isfinite(elapsedMs) || !std::isfinite(dx) || !std::isfinite(dy))
            return true; // never strand the menu's buttons on a bad number
        return elapsedMs >= holdMs || std::hypot(dx, dy) >= movePx;
    }
}
