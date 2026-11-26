// Host test for SearchPrefsModel.hpp (the ranking, the edits, the file) and
// StoreFile.hpp's private mode, as SearchPrefs.cpp writes the store: pin >
// learned > default; Never Show (one result, a group) beats both; the prefix
// rule both ways; the learning threshold, its decrement and reinforcement;
// expiry after 60 days; the caps; the file round trip, escapes, a damaged
// file (lines skipped, no crash), a newer version left alone, and 0600.
#include "SearchPrefsModel.hpp"
#include "StoreFile.hpp"

#include <cstdio>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <random>
#include <sstream>
#include <sys/stat.h>
#include <unistd.h>

using namespace Hyprdrive::SearchPrefs;

static int g_checks = 0, g_failed = 0;
#define CHECK(c)                                                                                                                                                                   \
    do {                                                                                                                                                                           \
        ++g_checks;                                                                                                                                                                \
        if (!(c)) {                                                                                                                                                                \
            ++g_failed;                                                                                                                                                            \
            std::printf("FAIL %s:%d %s\n", __FILE__, __LINE__, #c);                                                                                                               \
        }                                                                                                                                                                          \
    } while (0)

static const int64_t DAY = 86400, T0 = 1'800'000'000;

static std::vector<SCandidate> rows(std::initializer_list<std::pair<const char*, const char*>> r) {
    std::vector<SCandidate> out;
    for (const auto& [ID, G] : r)
        out.push_back({ID, G});
    return out;
}
static SOp pick(const char* q, const char* id, int64_t now, bool first = false) {
    return SOp{.kind = SOp::EKind::Pick, .query = q, .id = id, .now = now, .first = first};
}
static SOp pinOp(const char* q, const char* id, int64_t now = T0) {
    return SOp{.kind = SOp::EKind::Pin, .query = q, .id = id, .label = id, .now = now};
}
static SOp hideOp(const char* id, int64_t now = T0) {
    return SOp{.kind = SOp::EKind::Hide, .id = id, .label = id, .now = now};
}

int main() {
    // Normalising: case, ends, inner runs of white space; other bytes kept.
    {
        CHECK(normalise("  Fire  Fox\t ") == "fire fox");
        CHECK(normalise("FIREFOX") == "firefox");
        CHECK(normalise("") == "");
        CHECK(normalise(" \t\n ") == "");
        CHECK(normalise("Ünïcode Ä") == "Ünïcode Ä"); // non-ASCII untouched, never mangled mid-codepoint
    }

    // The prefix rule: exact; typed past the stored query; not all typed yet;
    // never on one letter; never across a mismatch.
    {
        CHECK(match("firefox", "firefox").applies && match("firefox", "firefox").exact == 0);
        CHECK(match("fire", "firefox").applies);  // typed on past it
        CHECK(match("firefox", "fi").applies);    // not typed all of it yet
        CHECK(!match("firefox", "f").applies);    // one letter is never enough
        CHECK(!match("f", "firefox").applies);    // ...nor a one-letter stored query
        CHECK(!match("firefox", "fx").applies);
        CHECK(!match("code", "vscode").applies);
        CHECK(match("fire", "fire") < match("fire", "firef"));
        CHECK(match("fire", "firef") < match("fire", "firefox")); // nearer wins
        CHECK(match("fir", "fire") < match("firefox", "fire"));  // 1 apart beats 3 apart
        CHECK(match("fire", "fired") < match("fired", "fire")); // a tie: the one typed in full
    }

    const auto R = rows({{"app:org.mozilla.firefox", "apps"}, {"app:org.gnome.Nautilus", "files"}, {"file:/home/u/fire.txt", "files"}, {"agent:claude", "agents"}});

    // Nothing stored: nothing moves, nothing hidden.
    {
        SStore     s;
        const auto RK = rank(s, "fire", R, true);
        CHECK(RK.boosted == -1 && RK.why == EBoost::None);
        CHECK(RK.hidden.size() == 4 && std::ranges::none_of(RK.hidden, [](bool b) { return b; }));
    }

    // Learning: one pick of a non-first row is not enough; two are. A pick
    // takes one away from the others for the same query.
    {
        SStore s;
        apply(s, pick("fire", "file:/home/u/fire.txt", T0));
        CHECK(rank(s, "fire", R, true).boosted == -1); // count 1 < threshold 2
        apply(s, pick("Fire ", "file:/home/u/fire.txt", T0 + 10)); // the same query typed differently
        auto RK = rank(s, "fire", R, true);
        CHECK(RK.boosted == 2 && RK.why == EBoost::Learned);
        CHECK(s.learned.size() == 1 && s.learned[0].count == 2);
        // Its prefixes typed the same way, and typing on past it.
        CHECK(rank(s, "fi", R, true).boosted == 2);
        CHECK(rank(s, "fire.t", R, true).boosted == 2);
        CHECK(rank(s, "f", R, true).boosted == -1);
        CHECK(rank(s, "nau", R, true).boosted == -1);
        // Learning off: ignored, but kept.
        CHECK(rank(s, "fire", R, false).boosted == -1);
        // Changing your mind: the other row picked twice wins back.
        apply(s, pick("fire", "app:org.mozilla.firefox", T0 + 20));
        CHECK(s.learned.size() == 2);
        CHECK(rank(s, "fire", R, true).boosted == -1); // 1 vs 1: neither has 2
        apply(s, pick("fire", "app:org.mozilla.firefox", T0 + 30));
        CHECK(rank(s, "fire", R, true).boosted == 0);
        // The loser went at zero.
        CHECK(s.learned.size() == 1 && s.learned[0].id == "app:org.mozilla.firefox");
    }

    // Picking the row that was first anyway: reinforces what was learned,
    // never makes a new entry.
    {
        SStore s;
        apply(s, pick("term", "app:kitty", T0, true));
        CHECK(s.learned.empty());
        apply(s, pick("term", "app:foot", T0));
        apply(s, pick("term", "app:foot", T0 + 1));
        CHECK(s.learned.size() == 1 && s.learned[0].count == 2);
        apply(s, pick("term", "app:foot", T0 + 2, true));
        CHECK(s.learned[0].count == 3 && s.learned[0].last == T0 + 2);
        // The default row (Enter at once) wearing a learned one down.
        apply(s, pick("term", "app:kitty", T0 + 3, true));
        CHECK(s.learned.size() == 1 && s.learned[0].count == 2);
        // The count is capped.
        for (int i = 0; i < 200; ++i)
            apply(s, pick("term", "app:foot", T0 + 10 + i));
        CHECK(s.learned[0].count == LEARN_COUNT_CAP);
    }

    // A pin beats learning; one pin per query; nearest pin wins.
    {
        SStore s;
        apply(s, pick("fire", "file:/home/u/fire.txt", T0));
        apply(s, pick("fire", "file:/home/u/fire.txt", T0));
        apply(s, pinOp("fire", "agent:claude"));
        auto RK = rank(s, "fire", R, true);
        CHECK(RK.boosted == 3 && RK.why == EBoost::Pinned);
        CHECK(rank(s, "fir", R, true).boosted == 3);     // a prefix of the pinned query
        CHECK(rank(s, "firefo", R, true).boosted == 3);  // typed on past it
        apply(s, pinOp("FIRE", "app:org.mozilla.firefox", T0 + 5));
        CHECK(s.pins.size() == 1 && s.pins[0].id == "app:org.mozilla.firefox"); // replaced
        apply(s, pinOp("firefox", "app:org.gnome.Nautilus", T0 + 6));
        CHECK(rank(s, "firefox", R, true).boosted == 1); // exact beats "fire" extended
        CHECK(rank(s, "fire", R, true).boosted == 0);    // exact beats "firefox" not yet typed
        CHECK(rank(s, "firef", R, true).boosted == 0);   // 1 apart from "fire", 2 from "firefox"
        CHECK(pinnedFor(s, "Fire", "app:org.mozilla.firefox"));
        CHECK(!pinnedFor(s, "fir", "app:org.mozilla.firefox"));
        // A pinned result that is not among those found pulls nothing up.
        const auto ONLY = rows({{"agent:claude", "agents"}, {"file:/home/u/fire.txt", "files"}});
        RK              = rank(s, "fire", ONLY, true);
        CHECK(RK.boosted == 1 && RK.why == EBoost::Learned); // so learning has its say
        // Stop Suggesting First: every pin of that result the query reaches.
        apply(s, SOp{.kind = SOp::EKind::Unpin, .query = "fire", .id = "app:org.mozilla.firefox"});
        CHECK(s.pins.size() == 1 && s.pins[0].query == "firefox");
        apply(s, SOp{.kind = SOp::EKind::Unpin, .query = "fir", .id = "app:org.gnome.Nautilus"});
        CHECK(s.pins.empty());
    }

    // Never Show: a result, a group; beats a pin and learning; hiding drops
    // its pins and what was learned about it.
    {
        SStore s;
        apply(s, pinOp("fire", "agent:claude"));
        apply(s, pick("fire", "app:org.mozilla.firefox", T0));
        apply(s, pick("fire", "app:org.mozilla.firefox", T0));
        apply(s, hideOp("agent:claude"));
        CHECK(s.pins.empty());
        auto RK = rank(s, "fire", R, true);
        CHECK(RK.hidden[3] && !RK.hidden[0]);
        CHECK(RK.boosted == 0 && RK.why == EBoost::Learned);
        apply(s, hideOp("app:org.mozilla.firefox"));
        CHECK(s.learned.empty());
        RK = rank(s, "fire", R, true);
        CHECK(RK.hidden[0] && RK.boosted == -1);
        // A hidden result cannot be pinned or learned.
        apply(s, pinOp("fire", "app:org.mozilla.firefox"));
        apply(s, pick("fire", "app:org.mozilla.firefox", T0));
        CHECK(s.pins.empty() && s.learned.empty());
        // A group: every result of it, even with nothing typed (browsing).
        apply(s, hideOp(groupId("files").c_str()));
        RK = rank(s, "", R, true);
        CHECK(RK.hidden[1] && RK.hidden[2] && RK.hidden[3]); // claude is still hidden on its own
        CHECK(groupHidden(s, "files") && !groupHidden(s, "apps"));
        apply(s, SOp{.kind = SOp::EKind::Unhide, .id = groupId("files")});
        apply(s, SOp{.kind = SOp::EKind::Unhide, .id = "agent:claude"});
        RK = rank(s, "", R, true);
        CHECK(!RK.hidden[1] && !RK.hidden[2] && !RK.hidden[3] && RK.hidden[0]);
        apply(s, hideOp("agent:claude"));
        apply(s, hideOp("agent:claude"));
        CHECK(std::ranges::count_if(s.hidden, [](const SHidden& h) { return h.id == "agent:claude"; }) == 1);
    }

    // Decay: unused for 60 days, forgotten; used, kept. Forget clears it all.
    {
        SStore s;
        apply(s, pick("old", "app:a", T0));
        apply(s, pick("old", "app:a", T0));
        apply(s, pick("new", "app:b", T0 + 50 * DAY));
        apply(s, pick("new", "app:b", T0 + 50 * DAY));
        CHECK(s.learned.size() == 2);
        prune(s, T0 + 60 * DAY);
        CHECK(s.learned.size() == 2); // exactly 60 days: still kept
        prune(s, T0 + 61 * DAY);
        CHECK(s.learned.size() == 1 && s.learned[0].id == "app:b");
        apply(s, SOp{.kind = SOp::EKind::Forget});
        CHECK(s.learned.empty());
    }

    // The caps: learned keeps the most recently used; pins and hidden the newest.
    {
        SStore s;
        for (size_t i = 0; i < MAX_LEARNED + 50; ++i)
            apply(s, pick(("q" + std::to_string(i)).c_str(), "app:x", T0 + static_cast<int64_t>(i)));
        CHECK(s.learned.size() == MAX_LEARNED);
        CHECK(std::ranges::none_of(s.learned, [](const SLearned& l) { return l.query == "q0"; }));
        CHECK(std::ranges::any_of(s.learned, [](const SLearned& l) { return l.query == "q" + std::to_string(MAX_LEARNED + 49); }));
        for (size_t i = 0; i < MAX_PINS + 7; ++i)
            apply(s, pinOp(("p" + std::to_string(i)).c_str(), "app:y"));
        CHECK(s.pins.size() == MAX_PINS && s.pins.front().query == "p7");
        for (size_t i = 0; i < MAX_HIDDEN + 3; ++i)
            apply(s, hideOp(("app:h" + std::to_string(i)).c_str()));
        CHECK(s.hidden.size() == MAX_HIDDEN && s.hidden.front().id == "app:h3");
        // A query longer than MAX_QUERY is not stored.
        SStore big;
        apply(big, pick(std::string(MAX_QUERY + 1, 'a').c_str(), "app:x", T0));
        apply(big, pinOp(std::string(MAX_QUERY + 1, 'a').c_str(), "app:x"));
        CHECK(big.learned.empty() && big.pins.empty());
        // And the file stays small.
        CHECK(serialize(s).size() < 64 * 1024);
    }

    // The file: round trip with every escape; a damaged file loses only its
    // damaged lines; a newer version is read for nothing.
    {
        SStore s;
        apply(s, pinOp("tab\there", "file:/home/u/a\tb\nc\\d.txt"));
        apply(s, hideOp(groupId("agents").c_str()));
        s.hidden.back().label = "AI Agent Results";
        apply(s, pick("fire", "app:org.mozilla.firefox", T0));
        apply(s, pick("fire", "app:org.mozilla.firefox", T0 + 1));
        const auto TEXT = serialize(s);
        CHECK(TEXT.starts_with("hyprdrive-search 1\n"));
        CHECK(std::ranges::count(TEXT, '\n') == 4); // header + three records: no raw newline from a field
        auto back = parse(TEXT);
        CHECK(back == s);
        CHECK(back.pins[0].id == "file:/home/u/a\tb\nc\\d.txt");
        CHECK(serialize(back) == TEXT);

        const std::string DAMAGED = "hyprdrive-search 1\r\n"
                                    "pin\t12\tfire\tapp:firefox\tFirefox\r\n"
                                    "pin\tnot-a-number\tx\tapp:y\tY\n"
                                    "learn\t5\t-3\tq\tapp:z\n"
                                    "garbage line with no tabs\n"
                                    "hide\t1\tapp:bad\\escape\tX\n"
                                    "\n"
                                    "learn\t5\t2\tterm\tapp:foot\n"
                                    "hide\t1\tapp:ok\tOK"; // no final newline
        const auto P = parse(DAMAGED);
        CHECK(P.pins.size() == 1 && P.pins[0].id == "app:firefox" && P.pins[0].at == 12);
        CHECK(P.learned.size() == 1 && P.learned[0].id == "app:foot");
        CHECK(P.hidden.size() == 1 && P.hidden[0].id == "app:ok");
        CHECK(P.skipped == 4);
        CHECK(!P.foreign);

        const auto NEWER = parse("hyprdrive-search 9\npin\t1\tq\tapp:x\tX\n");
        CHECK(NEWER.foreign && NEWER.pins.empty());
        const auto HEADLESS = parse("pin\t1\tq\tapp:x\tX\n");
        CHECK(!HEADLESS.foreign && HEADLESS.pins.size() == 1);
        const auto BADHEAD = parse("hyprdrive-search one\nhide\t1\tapp:x\tX\n");
        CHECK(!BADHEAD.foreign && BADHEAD.hidden.size() == 1 && BADHEAD.skipped == 1);
        // Duplicates (a hand edit): the last wins.
        const auto DUP = parse("hyprdrive-search 1\npin\t1\tq\tapp:a\tA\npin\t2\tq\tapp:b\tB\n");
        CHECK(DUP.pins.size() == 1 && DUP.pins[0].id == "app:b");

        // Random bytes never crash the parser, and what it keeps re-serializes.
        std::mt19937 rng(7);
        for (int k = 0; k < 3000; ++k) {
            std::string junk = k % 2 ? TEXT : std::string{};
            const int   N    = static_cast<int>(rng() % 200);
            for (int i = 0; i < N; ++i) {
                const char POOL[] = "pinhidelearn\t\t\t\n\\tnr0123456789-:/ ";
                junk.insert(junk.empty() ? 0 : rng() % junk.size(), 1, POOL[rng() % (sizeof(POOL) - 1)]);
            }
            const auto J = parse(junk);
            const auto AGAIN = parse(serialize(J));
            if (!(AGAIN.pins == J.pins && AGAIN.hidden == J.hidden && AGAIN.learned == J.learned)) {
                ++g_failed;
                std::printf("FAIL fuzz %d does not round-trip\n", k);
                break;
            }
        }
        ++g_checks;
    }

    // The ops replayed on a file someone else changed meanwhile (the
    // settings removed a pin while this session learned): both edits kept.
    {
        SStore disk;
        apply(disk, pinOp("fire", "app:org.mozilla.firefox"));
        apply(disk, pinOp("term", "app:kitty"));
        std::vector<SOp> owed{pick("code", "app:code", T0), pick("code", "app:code", T0 + 1)};
        SStore           edited = parse(serialize(disk));
        apply(edited, SOp{.kind = SOp::EKind::Unpin, .query = "term", .id = "app:kitty"}); // the settings' edit
        for (const auto& OP : owed)
            apply(edited, OP);
        CHECK(edited.pins.size() == 1 && edited.pins[0].query == "fire");
        CHECK(edited.learned.size() == 1 && edited.learned[0].count == 2);
    }

    // The store on disk: StoreFile::replace with 0600, whatever the umask,
    // and over a stale world-readable temp file.
    {
        char       tmpl[] = "/tmp/search_prefs_test.XXXXXX";
        const auto DIR    = std::string(mkdtemp(tmpl));
        const auto PATH   = DIR + "/search";
        const auto OLD    = umask(0022);
        {
            std::ofstream stale(PATH + ".tmp");
            stale << "stale";
        }
        ::chmod((PATH + ".tmp").c_str(), 0644);
        SStore s;
        apply(s, pinOp("fire", "app:org.mozilla.firefox"));
        CHECK(Hyprdrive::StoreFile::replace(PATH, serialize(s), 0600) == 0);
        struct stat st{};
        CHECK(::stat(PATH.c_str(), &st) == 0 && (st.st_mode & 0777) == 0600);
        CHECK(!std::filesystem::exists(PATH + ".tmp"));
        std::ifstream     in(PATH);
        std::stringstream buf;
        buf << in.rdbuf();
        CHECK(parse(buf.str()) == s);
        // A second write keeps 0600; the default mode is unchanged for the other stores.
        CHECK(Hyprdrive::StoreFile::replace(PATH, serialize(s), 0600) == 0);
        CHECK(::stat(PATH.c_str(), &st) == 0 && (st.st_mode & 0777) == 0600);
        const auto OTHER = DIR + "/other";
        CHECK(Hyprdrive::StoreFile::replace(OTHER, "x", 0666) == 0);
        CHECK(::stat(OTHER.c_str(), &st) == 0 && (st.st_mode & 0777) == 0644);
        // A symlink planted as the temp file is not followed.
        ::symlink((DIR + "/elsewhere").c_str(), (PATH + ".tmp").c_str());
        CHECK(Hyprdrive::StoreFile::replace(PATH, "y", 0600) != 0);
        CHECK(!std::filesystem::exists(DIR + "/elsewhere"));
        umask(OLD);
        std::filesystem::remove_all(DIR);
    }

    std::printf("search_prefs_test: %d checks, %d failed\n", g_checks, g_failed);
    return g_failed ? 1 : 0;
}
