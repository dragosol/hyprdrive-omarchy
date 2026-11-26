#pragma once

// WHAT SEARCH KNOWS ABOUT YOU, its pure parts (owner, 2026-11-26: "suggest
// this result first on filter ... improve search results automatically when
// user frequently searches for something and presses enter on something that
// isn't the first result ... 'never show this'"). The store -- pins, hidden
// results and groups, and what was learned from picks -- its file format, the
// edits made to it, and the ranking that reads it. No I/O and no compositor
// types: tests/unit/search_prefs_test.cpp builds it alone. SearchPrefs.cpp
// keeps the live copy and the file.
//
// THE RULES
//   A query is compared NORMALISED: ASCII letters folded to lower case, the
//   ends trimmed, every run of white space one space ("  Fire Fox " and
//   "fire fox" are one query). Other bytes are kept as they are.
//
//   A stored query P applies to the typed query T when
//     T == P                            (exact),
//     T extends P, |P| >= 2              (typed on past it: "fire" -> "firef"),
//     P extends T, |T| >= 2              (not typed all of it yet: "firef" -> "fi").
//   One letter is never enough to pull a result up. Among the entries that
//   apply, the nearest wins: exact first, then the fewest letters apart, then
//   (a tie) the one typed in full, then the newest.
//
//   PIN ("Suggest First for ..."): that result is ranked first whenever its
//   query applies and the result is among those found. One pin per query: a
//   new pin for the same query replaces the old one.
//
//   LEARNING (search:learn): running a result for a typed query counts one
//   pick of it for that query, and takes one away from every OTHER result
//   learned for the same query (gone at zero), so changing your mind wins
//   back in two picks. A result with LEARN_THRESHOLD picks (2) is ranked first
//   for its query. Picking the row that was already first (Enter straight
//   away) counts too -- for a result already learned it is one more pick, and
//   it takes one from the others -- but it is never a new entry: a query run
//   as it came teaches nothing. Entries not picked for
//   LEARN_EXPIRE_DAYS (60) are forgotten; at most MAX_LEARNED (200) are kept,
//   the least recently used going first.
//
//   NEVER SHOW: a hidden result, or every result of a hidden group, is never
//   listed, typed or browsed. Hiding beats a pin; a pin beats learning.
//
// THE FILE (version 1): text, one record per line, fields separated by tabs,
// a tab / newline / CR / backslash inside a field written \t \n \r \\:
//   hyprdrive-search 1
//   pin    <unix time> <query> <result id> <label>
//   hide   <unix time> <result id or group:NAME> <label>
//   learn  <last unix time> <count> <query> <result id>
// A line that does not parse is skipped, so a damaged file loses only that
// line. A file from a NEWER version is read for nothing and never written
// over (`foreign`): the build that wrote it keeps it.

#include <algorithm>
#include <cctype>
#include <cstdint>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

namespace Hyprdrive::SearchPrefs {

    inline constexpr int     VERSION           = 1;
    inline constexpr int     LEARN_THRESHOLD   = 2;
    inline constexpr int     LEARN_COUNT_CAP   = 50;
    inline constexpr int64_t LEARN_EXPIRE_DAYS = 60;
    inline constexpr int64_t LEARN_EXPIRE_S    = LEARN_EXPIRE_DAYS * 86400;
    inline constexpr size_t  MAX_LEARNED       = 200;
    inline constexpr size_t  MAX_PINS          = 100;
    inline constexpr size_t  MAX_HIDDEN        = 200;
    inline constexpr size_t  MAX_QUERY         = 128; // bytes of a stored query; longer ones are not stored
    inline constexpr size_t  MAX_FIELD         = 4096;
    inline constexpr size_t  MIN_PREFIX        = 2;
    inline constexpr std::string_view HEADER   = "hyprdrive-search";
    inline constexpr std::string_view GROUP    = "group:";

    struct SPin {
        std::string query, id, label;
        int64_t     at = 0;
        bool operator==(const SPin&) const = default;
    };
    struct SHidden {
        std::string id, label; // id: a result's, or "group:<name>"
        int64_t     at = 0;
        bool operator==(const SHidden&) const = default;
    };
    struct SLearned {
        std::string query, id;
        int         count = 0;
        int64_t     last  = 0;
        bool operator==(const SLearned&) const = default;
    };
    struct SStore {
        std::vector<SPin>     pins;
        std::vector<SHidden>  hidden;
        std::vector<SLearned> learned;
        bool                  foreign = false; // written by a newer version: never written over
        size_t                skipped = 0;     // lines that did not parse
        bool operator==(const SStore&) const = default;
    };

    inline std::string normalise(std::string_view q) {
        std::string out;
        out.reserve(q.size());
        bool space = false;
        for (const char C : q) {
            const unsigned char U = static_cast<unsigned char>(C);
            if (U == ' ' || U == '\t' || U == '\n' || U == '\r' || U == '\f' || U == '\v') {
                space = !out.empty();
                continue;
            }
            if (space)
                out += ' ';
            space = false;
            out += (U < 0x80) ? static_cast<char>(std::tolower(U)) : C;
        }
        return out;
    }

    // ---------------------------------------------------------------- file

    inline std::string escapeField(std::string_view s) {
        std::string out;
        out.reserve(s.size());
        for (const char C : s) {
            switch (C) {
                case '\\': out += "\\\\"; break;
                case '\t': out += "\\t"; break;
                case '\n': out += "\\n"; break;
                case '\r': out += "\\r"; break;
                default: out += C;
            }
        }
        return out;
    }
    inline std::optional<std::string> unescapeField(std::string_view s) {
        std::string out;
        out.reserve(s.size());
        for (size_t i = 0; i < s.size(); ++i) {
            if (s[i] != '\\') {
                out += s[i];
                continue;
            }
            if (++i >= s.size())
                return std::nullopt;
            switch (s[i]) {
                case '\\': out += '\\'; break;
                case 't': out += '\t'; break;
                case 'n': out += '\n'; break;
                case 'r': out += '\r'; break;
                default: return std::nullopt;
            }
        }
        return out;
    }

    inline std::vector<std::string_view> splitTabs(std::string_view line) {
        std::vector<std::string_view> out;
        size_t                        at = 0;
        while (true) {
            const size_t T = line.find('\t', at);
            out.push_back(line.substr(at, T == std::string_view::npos ? std::string_view::npos : T - at));
            if (T == std::string_view::npos)
                break;
            at = T + 1;
        }
        return out;
    }

    inline std::optional<int64_t> parseInt(std::string_view s) {
        if (s.empty() || s.size() > 19)
            return std::nullopt;
        int64_t v   = 0;
        size_t  i   = 0;
        bool    neg = false;
        if (s[0] == '-') {
            neg = true;
            i   = 1;
            if (s.size() == 1)
                return std::nullopt;
        }
        for (; i < s.size(); ++i) {
            if (s[i] < '0' || s[i] > '9')
                return std::nullopt;
            v = v * 10 + (s[i] - '0');
        }
        return neg ? -v : v;
    }

    inline SStore parse(std::string_view text) {
        SStore out;
        size_t at    = 0;
        bool   first = true;
        while (at <= text.size()) {
            const size_t NL   = text.find('\n', at);
            auto         line = text.substr(at, NL == std::string_view::npos ? std::string_view::npos : NL - at);
            at                = NL == std::string_view::npos ? text.size() + 1 : NL + 1;
            if (!line.empty() && line.back() == '\r')
                line.remove_suffix(1);
            if (line.empty())
                continue;
            const auto F = splitTabs(line);
            if (first) {
                first = false;
                // "hyprdrive-search N". No header at all: the lines are read as
                // version 1 (a hand-made or truncated file still counts).
                if (line.starts_with(HEADER)) {
                    const auto REST = line.substr(HEADER.size());
                    const auto V    = REST.size() > 1 && REST[0] == ' ' ? parseInt(REST.substr(1)) : std::nullopt;
                    if (!V)
                        ++out.skipped;
                    else if (*V > VERSION) {
                        out.foreign = true;
                        return out;
                    }
                    continue;
                }
            }
            const auto field = [&](size_t i) -> std::optional<std::string> {
                if (i >= F.size() || F[i].size() > MAX_FIELD)
                    return std::nullopt;
                return unescapeField(F[i]);
            };
            bool ok = false;
            if (F[0] == "pin" && F.size() == 5) {
                const auto AT = parseInt(F[1]);
                auto       Q = field(2), ID = field(3), L = field(4);
                if (AT && Q && ID && L && !Q->empty() && !ID->empty()) {
                    out.pins.push_back({normalise(*Q), std::move(*ID), std::move(*L), *AT});
                    ok = true;
                }
            } else if (F[0] == "hide" && F.size() == 4) {
                const auto AT = parseInt(F[1]);
                auto       ID = field(2), L = field(3);
                if (AT && ID && L && !ID->empty()) {
                    out.hidden.push_back({std::move(*ID), std::move(*L), *AT});
                    ok = true;
                }
            } else if (F[0] == "learn" && F.size() == 5) {
                const auto LAST = parseInt(F[1]), N = parseInt(F[2]);
                auto       Q = field(3), ID = field(4);
                if (LAST && N && *N > 0 && Q && ID && !Q->empty() && !ID->empty()) {
                    out.learned.push_back({normalise(*Q), std::move(*ID), static_cast<int>(std::min<int64_t>(*N, LEARN_COUNT_CAP)), *LAST});
                    ok = true;
                }
            }
            if (!ok)
                ++out.skipped;
        }
        // Duplicates a hand edit (or a damaged merge) left: the last wins.
        const auto dedupe = [](auto& v, auto key) {
            for (size_t i = v.size(); i-- > 0;)
                for (size_t j = 0; j < i; ++j)
                    if (key(v[j]) == key(v[i])) {
                        v.erase(v.begin() + static_cast<std::ptrdiff_t>(j));
                        --i;
                        break;
                    }
        };
        dedupe(out.pins, [](const SPin& p) { return p.query; });
        dedupe(out.hidden, [](const SHidden& h) { return h.id; });
        dedupe(out.learned, [](const SLearned& l) { return l.query + '\t' + l.id; });
        return out;
    }

    inline std::string serialize(const SStore& s) {
        std::string out = std::string(HEADER) + " " + std::to_string(VERSION) + "\n";
        for (const auto& P : s.pins)
            out += "pin\t" + std::to_string(P.at) + "\t" + escapeField(P.query) + "\t" + escapeField(P.id) + "\t" + escapeField(P.label) + "\n";
        for (const auto& H : s.hidden)
            out += "hide\t" + std::to_string(H.at) + "\t" + escapeField(H.id) + "\t" + escapeField(H.label) + "\n";
        for (const auto& L : s.learned)
            out += "learn\t" + std::to_string(L.last) + "\t" + std::to_string(L.count) + "\t" + escapeField(L.query) + "\t" + escapeField(L.id) + "\n";
        return out;
    }

    // How a stored query applies to the typed one; lower is nearer. None: not at all.
    struct SMatch {
        bool   applies = false;
        int    exact   = 1; // 0 exact
        size_t apart   = 0; // letters between them
        int    partial = 0; // 0 typed in full (T extends P), 1 not yet (P extends T)
        bool operator<(const SMatch& o) const {
            if (exact != o.exact)
                return exact < o.exact;
            if (apart != o.apart)
                return apart < o.apart;
            return partial < o.partial;
        }
    };
    inline SMatch match(std::string_view stored, std::string_view typed) {
        if (stored.empty() || typed.empty())
            return {};
        if (stored == typed)
            return {.applies = true, .exact = 0};
        if (typed.starts_with(stored) && stored.size() >= MIN_PREFIX)
            return {.applies = true, .exact = 1, .apart = typed.size() - stored.size(), .partial = 0};
        if (stored.starts_with(typed) && typed.size() >= MIN_PREFIX)
            return {.applies = true, .exact = 1, .apart = stored.size() - typed.size(), .partial = 1};
        return {};
    }

    // --------------------------------------------------------------- edits

    // Learned entries past their date go, then the oldest past the cap.
    inline void prune(SStore& s, int64_t now) {
        std::erase_if(s.learned, [&](const SLearned& l) { return l.count <= 0 || now - l.last > LEARN_EXPIRE_S; });
        if (s.learned.size() > MAX_LEARNED) {
            std::stable_sort(s.learned.begin(), s.learned.end(), [](const SLearned& a, const SLearned& b) { return a.last > b.last; });
            s.learned.resize(MAX_LEARNED);
        }
    }

    inline bool isHidden(const SStore& s, std::string_view id) {
        return !id.empty() && std::ranges::any_of(s.hidden, [&](const SHidden& h) { return h.id == id; });
    }
    inline std::string groupId(std::string_view group) {
        return std::string(GROUP) + std::string(group);
    }
    inline bool groupHidden(const SStore& s, std::string_view group) {
        return !group.empty() && isHidden(s, groupId(group));
    }

    inline const SPin* pinFor(const SStore& s, std::string_view query) {
        const auto Q = normalise(query);
        for (const auto& P : s.pins)
            if (P.query == Q)
                return &P;
        return nullptr;
    }
    // Is `id` the pin of exactly this query (the menu's "Stop Suggesting First")?
    inline bool pinnedFor(const SStore& s, std::string_view query, std::string_view id) {
        const auto* P = pinFor(s, query);
        return P && P->id == id;
    }

    // One edit, as SearchPrefs.cpp queues it: applied to the live copy at
    // once, and again to the file's copy when it is written (a settings edit
    // made meanwhile is read back first and kept).
    struct SOp {
        enum class EKind : uint8_t { Pin, Unpin, Hide, Unhide, Pick, Forget } kind = EKind::Pick;
        std::string query, id, label;
        int64_t     now   = 0;
        bool        first = false; // Pick: the row was already first (Enter straight away)
    };

    inline void apply(SStore& s, const SOp& op) {
        using K = SOp::EKind;
        switch (op.kind) {
            case K::Pin: {
                const auto Q = normalise(op.query);
                if (Q.empty() || Q.size() > MAX_QUERY || op.id.empty() || isHidden(s, op.id))
                    return;
                std::erase_if(s.pins, [&](const SPin& p) { return p.query == Q; });
                s.pins.push_back({Q, op.id, op.label, op.now});
                if (s.pins.size() > MAX_PINS)
                    s.pins.erase(s.pins.begin(), s.pins.begin() + static_cast<std::ptrdiff_t>(s.pins.size() - MAX_PINS));
                return;
            }
            case K::Unpin: {
                // "Stop Suggesting First" on a pinned row: every pin of THAT
                // result the typed query reaches (the rule above), so the mark
                // goes from the row whichever pin put it there. The settings'
                // remove button names the pin's own query, which reaches it.
                const auto Q = normalise(op.query);
                std::erase_if(s.pins, [&](const SPin& p) { return (Q.empty() || p.query == Q || match(p.query, Q).applies) && (op.id.empty() || p.id == op.id); });
                return;
            }
            case K::Hide: {
                if (op.id.empty() || isHidden(s, op.id))
                    return;
                s.hidden.push_back({op.id, op.label, op.now});
                // Never shown, it is never pinned or learned either.
                std::erase_if(s.pins, [&](const SPin& p) { return p.id == op.id; });
                std::erase_if(s.learned, [&](const SLearned& l) { return l.id == op.id; });
                if (s.hidden.size() > MAX_HIDDEN)
                    s.hidden.erase(s.hidden.begin(), s.hidden.begin() + static_cast<std::ptrdiff_t>(s.hidden.size() - MAX_HIDDEN));
                return;
            }
            case K::Unhide: std::erase_if(s.hidden, [&](const SHidden& h) { return h.id == op.id; }); return;
            case K::Pick: {
                const auto Q = normalise(op.query);
                if (Q.empty() || Q.size() > MAX_QUERY || op.id.empty() || isHidden(s, op.id))
                    return;
                bool found = false;
                for (auto& L : s.learned) {
                    if (L.query != Q)
                        continue;
                    if (L.id == op.id) {
                        L.count = std::min(L.count + 1, LEARN_COUNT_CAP);
                        L.last  = op.now;
                        found   = true;
                    } else
                        --L.count;
                }
                // The row that was first anyway is only worth keeping if it
                // was learned: a query typed and run as it came is not a
                // lesson, and every one of them would take a line.
                if (!found && !op.first)
                    s.learned.push_back({Q, op.id, 1, op.now});
                prune(s, op.now);
                return;
            }
            case K::Forget: s.learned.clear(); return;
        }
    }

    // ------------------------------------------------------------- ranking

    // A result as the ranking sees it: its id and its group.
    struct SCandidate {
        std::string id;
        std::string group;
    };
    enum class EBoost : uint8_t { None, Learned, Pinned };
    struct SRank {
        std::vector<bool> hidden;       // per candidate
        int               boosted = -1; // the candidate ranked first (-1 none)
        EBoost            why     = EBoost::None;
    };

    inline SRank rank(const SStore& s, std::string_view typedQuery, const std::vector<SCandidate>& rows, bool learn) {
        SRank out;
        out.hidden.resize(rows.size(), false);
        for (size_t i = 0; i < rows.size(); ++i)
            out.hidden[i] = isHidden(s, rows[i].id) || groupHidden(s, rows[i].group);
        const auto T = normalise(typedQuery);
        if (T.empty())
            return out;
        const auto indexOf = [&](const std::string& id) -> int {
            if (id.empty())
                return -1;
            for (size_t i = 0; i < rows.size(); ++i)
                if (!out.hidden[i] && rows[i].id == id)
                    return static_cast<int>(i);
            return -1;
        };
        // The nearest pin among the results found.
        {
            const SPin* best = nullptr;
            SMatch      bestM;
            int         bestI = -1;
            for (const auto& P : s.pins) {
                const auto M = match(P.query, T);
                const int  I = M.applies ? indexOf(P.id) : -1;
                if (I < 0)
                    continue;
                if (!best || M < bestM || (!(bestM < M) && P.at > best->at)) {
                    best  = &P;
                    bestM = M;
                    bestI = I;
                }
            }
            if (bestI >= 0) {
                out.boosted = bestI;
                out.why     = EBoost::Pinned;
                return out;
            }
        }
        if (!learn)
            return out;
        // Else the nearest result learned often enough; a tie goes to the
        // more often picked, then the more recently.
        const SLearned* best = nullptr;
        SMatch          bestM;
        int             bestI = -1;
        for (const auto& L : s.learned) {
            if (L.count < LEARN_THRESHOLD)
                continue;
            const auto M = match(L.query, T);
            const int  I = M.applies ? indexOf(L.id) : -1;
            if (I < 0)
                continue;
            const bool BETTER = !best || M < bestM ||
                (!(bestM < M) && (L.count > best->count || (L.count == best->count && L.last > best->last)));
            if (BETTER) {
                best  = &L;
                bestM = M;
                bestI = I;
            }
        }
        if (bestI >= 0) {
            out.boosted = bestI;
            out.why     = EBoost::Learned;
        }
        return out;
    }
}
