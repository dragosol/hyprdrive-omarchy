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
//   WHAT LEARNING KEEPS (marketplace review, 2026-12-04): text typed for an
//   agent is never stored. `/claude <prompt>` is a prompt outright, and
//   whatever else is typed is offered to the logged-in agents as one too
//   ("Ask Claude" with the text) -- so a pick of ANY result for it would
//   have kept that text in this file long after the agent's own 0600 prompt
//   file was deleted. Learning keeps a query only while it reads as a search
//   (learnableQuery): at most LEARN_MAX_WORDS (3) words and LEARN_MAX_QUERY
//   (32) bytes, normalised, and not starting with '/'. And a pick of an agent
//   row ("agent:<prefix>": the text WAS its prompt) is never a lesson: it
//   only takes one from the others learned for that query, as any pick does.
//   Any other pick changes nothing; a `learn` line in the file that breaks
//   these rules (one an older build wrote) is dropped when read, so the next
//   write leaves it out.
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
//   tag    <unix time> <result id> <tag>
// A line that does not parse is skipped, so a damaged file loses only that
// line. A line of a record kind this build does not know (a lower-case word,
// then at least one tab-separated field) is kept as it is and written back (`extra`), so a newer build's
// records survive this one's edits. A file from a NEWER version is read for
// nothing and never written over (`foreign`): the build that wrote it keeps
// it. The `tag` record is version 1 too: a build from before tags skips its
// lines (pins, hidden and learned read as before) and, writing, drops them.
//
// SEARCH TAGS (owner, 2026-12-01: "add an option to add search tags to
// results so I can search by the tag too"; search:tags). A result's tags are
// words of the user's own; a query that matches one lists the result even
// when its name does not match. A tag is compared FOLDED (TextFold.hpp, the
// search's own fold: ASCII and accented Latin letters lower-cased, marks
// dropped) and normalised as a query is. It applies to a typed query T
// (at least MIN_TAG_QUERY bytes: one CJK character, two Latin letters) when
//   the tag is T                         (exact, strongest),
//   the tag starts with T                (prefix),
//   every word of T starts a word of the tag (a word of it: "work" for
//                                         "client work").
// An entry typed into Add Tag is split at commas and white space (the
// full-width comma, the ideographic comma and space too) into one tag each;
// control characters go, each tag is cut to MAX_TAG_CODEPOINTS whole
// codepoints, and one equal to a tag the result has (folded) is not added.
// At most MAX_TAGS_PER_RESULT per result, MAX_TAGS in all (the oldest go).

#include "TextFold.hpp"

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
    inline constexpr size_t  LEARN_MAX_QUERY   = 32;  // bytes of a query learning keeps (normalised)
    inline constexpr size_t  LEARN_MAX_WORDS   = 3;   // words of a query learning keeps
    inline constexpr std::string_view AGENT_ID = "agent:"; // an agent row's id (overviewRowPrefId)
    inline constexpr size_t  MAX_FIELD         = 4096;
    inline constexpr size_t  MIN_PREFIX        = 2;
    inline constexpr std::string_view HEADER   = "hyprdrive-search";
    inline constexpr std::string_view GROUP    = "group:";
    inline constexpr size_t  MAX_TAG_CODEPOINTS  = 32;
    inline constexpr size_t  MAX_TAGS_PER_RESULT = 16;
    inline constexpr size_t  MAX_TAGS            = 2000;
    inline constexpr size_t  MIN_TAG_QUERY       = 2; // bytes of the folded query
    inline constexpr size_t  MAX_EXTRA           = 1000; // unknown lines kept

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
    struct STag {
        std::string id, tag; // tag: as typed (cleaned), shown as it is
        int64_t     at = 0;
        bool operator==(const STag&) const = default;
    };
    struct SStore {
        std::vector<SPin>     pins;
        std::vector<SHidden>  hidden;
        std::vector<SLearned> learned;
        std::vector<STag>     tags;
        std::vector<std::string> extra; // lines of record kinds this build does not know, kept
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

    // WHAT LEARNING KEEPS (the rules above): a query, as normalise() makes
    // it, that reads as a search and not as a prompt.
    inline bool learnableQuery(std::string_view q) {
        if (q.empty() || q.size() > LEARN_MAX_QUERY || q.front() == '/')
            return false;
        return static_cast<size_t>(std::ranges::count(q, ' ')) < LEARN_MAX_WORDS;
    }
    // A result a pick can teach: never an agent row (its text was a prompt).
    inline bool learnableResult(std::string_view id) {
        return !id.empty() && !id.starts_with(AGENT_ID);
    }

    // ---------------------------------------------------------------- tags

    // What a tag (or a query, against tags) is compared as.
    inline std::string tagKey(std::string_view t) {
        return normalise(TextFold::fold(std::string(t)));
    }

    // One codepoint at `i` (advanced past it): its value, or -1 for a byte
    // that starts no valid sequence (skipped by one).
    inline long utf8Next(std::string_view s, size_t& i) {
        const auto U = static_cast<unsigned char>(s[i]);
        const size_t N = U < 0x80 ? 1 : (U & 0xE0) == 0xC0 ? 2 : (U & 0xF0) == 0xE0 ? 3 : (U & 0xF8) == 0xF0 ? 4 : 0;
        if (N == 0 || i + N > s.size()) {
            ++i;
            return -1;
        }
        long cp = N == 1 ? U : N == 2 ? (U & 0x1F) : N == 3 ? (U & 0x0F) : (U & 0x07);
        for (size_t k = 1; k < N; ++k) {
            const auto C = static_cast<unsigned char>(s[i + k]);
            if ((C & 0xC0) != 0x80) {
                ++i;
                return -1;
            }
            cp = (cp << 6) | (C & 0x3F);
        }
        // Overlong forms, surrogates and past U+10FFFF are not text.
        if ((N == 2 && cp < 0x80) || (N == 3 && cp < 0x800) || (N == 4 && (cp < 0x10000 || cp > 0x10FFFF)) || (cp >= 0xD800 && cp <= 0xDFFF)) {
            ++i;
            return -1;
        }
        i += N;
        return cp;
    }

    // What Add Tag's entry adds: one tag per comma- or space-separated word,
    // cleaned and cut (the rules above); duplicates within it dropped.
    inline std::vector<std::string> parseTagEntry(std::string_view entry) {
        std::vector<std::string> out, keys;
        std::string              cur;
        size_t                   cps = 0;
        const auto flush = [&] {
            if (!cur.empty()) {
                const auto K = tagKey(cur);
                if (!K.empty() && std::ranges::find(keys, K) == keys.end()) {
                    keys.push_back(K);
                    out.push_back(cur);
                }
            }
            cur.clear();
            cps = 0;
        };
        for (size_t i = 0; i < entry.size();) {
            const size_t AT = i;
            const long   CP = utf8Next(entry, i);
            if (CP < 0)
                continue;
            const bool SEP = CP == ',' || CP == ' ' || CP == '\t' || CP == '\n' || CP == '\r' || CP == '\f' || CP == '\v' || CP == 0xFF0C || CP == 0x3001 || CP == 0x3000 ||
                CP == 0x00A0;
            if (SEP) {
                flush();
                continue;
            }
            if (CP < 0x20 || CP == 0x7F || (CP >= 0x80 && CP < 0xA0))
                continue; // control characters are no part of a tag
            if (cps >= MAX_TAG_CODEPOINTS)
                continue; // cut, at a whole codepoint
            cur.append(entry.substr(AT, i - AT));
            ++cps;
        }
        flush();
        return out;
    }

    // How a tag answers a typed query (both as tagKey makes them): 0 not at
    // all, 1 a word of it, 2 its start, 3 the whole tag.
    inline int tagMatch(std::string_view query, std::string_view tag) {
        if (query.size() < MIN_TAG_QUERY || tag.empty())
            return 0;
        if (tag == query)
            return 3;
        if (tag.starts_with(query))
            return 2;
        // Every word of the query starts a word of the tag.
        const auto words = [](std::string_view t) {
            std::vector<std::string_view> w;
            size_t                        at = 0;
            while (at < t.size()) {
                const size_t SP = t.find(' ', at);
                const auto   W  = t.substr(at, SP == std::string_view::npos ? std::string_view::npos : SP - at);
                if (!W.empty())
                    w.push_back(W);
                if (SP == std::string_view::npos)
                    break;
                at = SP + 1;
            }
            return w;
        };
        const auto TW = words(tag), QW = words(query);
        if (QW.empty() || TW.size() < 2)
            return 0;
        for (const auto Q : QW)
            if (std::ranges::none_of(TW, [&](std::string_view T) { return T.starts_with(Q); }))
                return 0;
        return 1;
    }

    inline std::vector<std::string> tagsFor(const SStore& s, std::string_view id) {
        std::vector<std::string> out;
        for (const auto& T : s.tags)
            if (T.id == id)
                out.push_back(T.tag);
        return out;
    }

    // The results a typed query finds by their tags: the best tag of each,
    // strongest first (then the most recently tagged).
    struct STagHit {
        std::string id, tag;
        int         strength = 0;
        int64_t     at       = 0;
    };
    inline std::vector<STagHit> tagHits(const SStore& s, std::string_view typedQuery) {
        std::vector<STagHit> out;
        const auto           Q = tagKey(typedQuery);
        if (Q.size() < MIN_TAG_QUERY)
            return out;
        for (const auto& T : s.tags) {
            const int M = tagMatch(Q, tagKey(T.tag));
            if (M == 0)
                continue;
            auto it = std::ranges::find_if(out, [&](const STagHit& h) { return h.id == T.id; });
            if (it == out.end())
                out.push_back({T.id, T.tag, M, T.at});
            else if (M > it->strength || (M == it->strength && T.at > it->at))
                *it = {T.id, T.tag, M, T.at};
        }
        std::stable_sort(out.begin(), out.end(), [](const STagHit& a, const STagHit& b) { return a.strength != b.strength ? a.strength > b.strength : a.at > b.at; });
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
            } else if (F[0] == "tag" && F.size() == 4) {
                const auto AT = parseInt(F[1]);
                auto       ID = field(2), T = field(3);
                if (AT && ID && T && !ID->empty()) {
                    // As Add Tag would have made it: one clean tag, or nothing.
                    const auto CLEAN = parseTagEntry(*T);
                    if (CLEAN.size() == 1 && CLEAN.front() == *T) {
                        out.tags.push_back({std::move(*ID), std::move(*T), *AT});
                        ok = true;
                    }
                }
            } else if (F[0] == "learn" && F.size() == 5) {
                const auto LAST = parseInt(F[1]), N = parseInt(F[2]);
                auto       Q = field(3), ID = field(4);
                if (LAST && N && *N > 0 && Q && ID && !Q->empty() && !ID->empty()) {
                    // One learning would not keep now (an older build's): read
                    // as nothing, so the next write leaves it out.
                    if (auto NQ = normalise(*Q); learnableQuery(NQ) && learnableResult(*ID))
                        out.learned.push_back({std::move(NQ), std::move(*ID), static_cast<int>(std::min<int64_t>(*N, LEARN_COUNT_CAP)), *LAST});
                    ok = true;
                }
            }
            if (!ok && F.size() >= 2 && F[0] != "pin" && F[0] != "hide" && F[0] != "learn" && F[0] != "tag" && !F[0].empty() &&
                std::ranges::all_of(F[0], [](char C) { return (C >= 'a' && C <= 'z') || C == '_' || C == '-'; })) {
                // A record a newer build writes: kept for it.
                if (out.extra.size() < MAX_EXTRA)
                    out.extra.emplace_back(line);
                ok = true;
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
        dedupe(out.tags, [](const STag& t) { return t.id + '\t' + tagKey(t.tag); });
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
        for (const auto& T : s.tags)
            out += "tag\t" + std::to_string(T.at) + "\t" + escapeField(T.id) + "\t" + escapeField(T.tag) + "\n";
        for (const auto& E : s.extra)
            out += E + "\n";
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
        enum class EKind : uint8_t { Pin, Unpin, Hide, Unhide, Pick, Forget, Tag, Untag } kind = EKind::Pick;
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
                if (!learnableQuery(Q) || op.id.empty() || isHidden(s, op.id))
                    return;
                // An agent row: the others lose one, nothing is kept for it.
                const bool TEACHES = learnableResult(op.id);
                bool       found   = !TEACHES;
                for (auto& L : s.learned) {
                    if (L.query != Q)
                        continue;
                    if (TEACHES && L.id == op.id) {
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
            // "Forget what search has learned" is the lessons only: pins,
            // hidden results and tags stay.
            case K::Forget: s.learned.clear(); return;
            // One tag (op.label, one parseTagEntry gives) on op.id.
            case K::Tag: {
                if (op.id.empty())
                    return;
                const auto CLEAN = parseTagEntry(op.label);
                if (CLEAN.size() != 1)
                    return;
                const auto KEY = tagKey(CLEAN.front());
                size_t     n   = 0;
                for (const auto& T : s.tags)
                    if (T.id == op.id) {
                        if (tagKey(T.tag) == KEY)
                            return; // it has it (any case)
                        ++n;
                    }
                if (n >= MAX_TAGS_PER_RESULT)
                    return;
                s.tags.push_back({op.id, CLEAN.front(), op.now});
                if (s.tags.size() > MAX_TAGS)
                    s.tags.erase(s.tags.begin(), s.tags.begin() + static_cast<std::ptrdiff_t>(s.tags.size() - MAX_TAGS));
                return;
            }
            // op.label's tag off op.id (any case); no label: every tag of it.
            case K::Untag: {
                const auto KEY = tagKey(op.label);
                std::erase_if(s.tags, [&](const STag& t) { return t.id == op.id && (op.label.empty() || tagKey(t.tag) == KEY); });
                return;
            }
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
            if (L.count < LEARN_THRESHOLD || !learnableQuery(L.query) || !learnableResult(L.id))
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
