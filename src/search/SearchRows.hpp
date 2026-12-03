#pragma once

// The search's rows: the result caps, SSearchRow, the ONE row memo
// (overviewSearchRows), the tool rows, the sections, and the app -> window match.
// Cut from OverviewInternal.hpp by pure code motion. Not standalone: that header
// includes this one at the point the block stood, after everything it reads.

namespace OvInternal {

// OVERVIEW_CPP_SPEC §13.4 G5. TWO LAYOUTS, TWO CAPS, and the caps are PER
// PROVIDER. Apps are a grid and cap at 6; every other provider is a list and
// caps at 5 ROWS EACH, not 5 shared. A shared cap is what made X49's section
// cards invisible: a query matching 5 apps starved every provider, so there was
// only ever one card to categorise.
// The tool pane's metrics (logical px): a header with the headword and its
// source, then one entry per sense -- two lines, the text and an example.
inline constexpr float OVERVIEW_TOOL_PADL = 16.F, OVERVIEW_TOOL_HEADL = 52.F, OVERVIEW_TOOL_ROWHL = 48.F, OVERVIEW_TOOL_GAPL = 4.F;

inline constexpr size_t OVERVIEW_RESULT_ROWS_CROWDED = 6, OVERVIEW_RESULT_ROWS_NORMAL = 8, OVERVIEW_RESULT_ROWS_ALONE = 20;
inline constexpr size_t OVERVIEW_RESULT_TILES_CROWDED = 4;
inline constexpr float  OVERVIEW_RESULT_ROWHL_FULL = 36.F, OVERVIEW_RESULT_CARD_CHROMEL = 56.F;

inline constexpr size_t OVERVIEW_APP_RESULT_LIMIT      = 6;

// X19: the panel shows ONE ordered list. Local app entries first -- they are an
// in-memory scan and always instant -- then whatever the SearchProvider2
// providers have answered with so far. Providers arrive asynchronously, so this
// is deliberately a snapshot: the list grows across frames as replies land, and
// a provider that never answers simply never appears.
// An Action whose actionCommand starts with this is not run: the rest becomes
// the query (the AI & Tools "Define" / "Translate" rows).
inline constexpr std::string_view OVERVIEW_QUERY_REWRITE = "hyprdrive:query:";

struct SSearchRow {
    std::string                  name;
    std::string                  description;
    std::string                  icon;
    std::string                  iconFont;
    const AppSearch::SEntry*     app = nullptr;
    SearchProviders::SResult     provider;
    std::optional<SearchBackend::SSearchItem> omarchy;
    int                          column = 0; // 0 = Left (Apps, Actions, Calc, Agents), 1 = Right (Files, Settings)

    // THE TOOL PANE (ToolSearch.hpp). Non-zero on every row of a `define` /
    // `tr` query, which then owns the whole results container: 1 = dictionary,
    // 2 = translator. name = the sense or translation, description = its tag.
    uint8_t                      tool = 0;
    std::string                  toolExample;  // a usage example, dimmer, under the text
    std::string                  toolTitle;    // row 0 only: the headword / source text
    std::string                  toolSubtitle; // row 0 only: "Wiktionary" / "en → es · MyMemory"
    bool                         toolStatus = false; // a "Looking up…" / "Nothing found" row, not a result

    // SEARCH PREFERENCES (SearchPrefs.hpp): ranked first by a pin or by
    // learning -- it leads its column and is the row Enter runs -- and, for
    // a pin, drawn with the pin mark.
    bool                         boosted = false;
    bool                         pinned  = false;
    // SEARCH TAGS: listed for the tag it has that the query matched, not for
    // its name ("" otherwise); its secondary text says so ("tag: work").
    std::string                  tagMatched;
};

// A row's identity for the search preferences (SearchPrefsModel.hpp), stable
// across sessions: "app:<desktop id>" (canonical, as the dock's per-app lists
// are keyed), "file:<absolute path>" (files and folders), an agent's
// "agent:<prefix>", "tool:define" / "tool:translate", "web:google", and
// "menu:<id>" for the System / Omarchy menu's entries. "" for what cannot be
// pinned or hidden: Back, a calculation, a dictionary sense, a status row.
inline std::string overviewRowPrefId(const SSearchRow& r) {
    if (r.tool != 0 || r.toolStatus)
        return {};
    if (r.app)
        return r.app->id.empty() ? std::string{} : "app:" + Hyprdrive::AppIdentity::canonical(r.app->id);
    if (!r.omarchy)
        return {};
    const auto& O = *r.omarchy;
    using K       = SearchBackend::EItemKind;
    switch (O.kind) {
        case K::File: return O.id.starts_with("file:") ? O.id : O.filePath.empty() ? std::string{} : "file:" + O.filePath;
        case K::Agent: return O.id;
        case K::Action:
            if (O.id.starts_with("tool:") || O.id.starts_with("web:"))
                return O.id;
            [[fallthrough]];
        case K::Menu: return O.id.empty() ? std::string{} : "menu:" + O.id;
        default: return {};
    }
}

// WHICH RESULT a row is, for whatever was aimed at it (a press, the keyboard's
// selection, an open menu: SearchRowRefModel.hpp): stricter than the prefs id,
// and never empty. Two rows with one key are one result to the user.
inline std::string overviewRowKey(const SSearchRow& r) {
    std::string k = std::to_string(r.tool) + (r.toolStatus ? "s|" : "|");
    if (r.app)
        k += "app|" + r.app->id;
    else if (r.omarchy) {
        const auto& O = *r.omarchy;
        k += "o" + std::to_string(sc<int>(O.kind)) + "|" + O.id + "|" + O.filePath + "|" + std::to_string(O.power) + "|" + O.actionCommand;
    } else
        k += "p|" + r.provider.providerDesktopId + "|" + r.provider.id;
    return k + "|" + r.name;
}

// The group a row's "Never Show" can hide it with: "apps", "menu", "files"
// (the columns, which the Search settings also switch), and AI & Tools' own:
// "calculator", "agents", "tools" (Define / Translate), "web".
inline std::string overviewRowPrefGroup(const SSearchRow& r) {
    if (r.app)
        return "apps";
    if (!r.omarchy || r.tool != 0)
        return {};
    const auto& O = *r.omarchy;
    using K       = SearchBackend::EItemKind;
    switch (O.kind) {
        case K::File: return "files";
        case K::Calculator: return "calculator";
        case K::Agent: return "agents";
        case K::Action:
            if (O.id.starts_with("tool:"))
                return "tools";
            if (O.id.starts_with("web:"))
                return "web";
            return "menu";
        case K::Menu: return "menu";
        default: return {};
    }
}

// What "Never Show <group>" calls a group (AI & Tools' only; the columns
// are switched in the settings' Search section).
inline std::string overviewPrefGroupLabel(const std::string& group) {
    if (group == "agents")
        return "AI Agent Results";
    if (group == "calculator")
        return "Calculator Results";
    if (group == "tools")
        return "Define and Translate";
    if (group == "web")
        return "Web Search";
    return {};
}

// Hidden rows out, and the one a pin or learning ranks first moved to the
// front, where it leads its column and is the row Enter runs.
inline void overviewApplySearchPrefs(std::vector<SSearchRow>& rows, const std::string& query) {
    const auto&                                     STORE = Hyprdrive::SearchPrefs::store();
    std::vector<Hyprdrive::SearchPrefs::SCandidate> cands;
    cands.reserve(rows.size());
    for (const auto& R : rows)
        cands.push_back({overviewRowPrefId(R), overviewRowPrefGroup(R)});
    const auto RANK = Hyprdrive::SearchPrefs::rank(STORE, query, cands, Hyprdrive::Config::getSearchLearn());
    std::vector<SSearchRow> out;
    out.reserve(rows.size());
    if (RANK.boosted >= 0) {
        auto& B   = rows[sc<size_t>(RANK.boosted)];
        B.boosted = true;
        B.pinned  = RANK.why == Hyprdrive::SearchPrefs::EBoost::Pinned;
        out.push_back(std::move(B));
    }
    for (size_t i = 0; i < rows.size(); ++i)
        if (!RANK.hidden[i] && sc<int>(i) != RANK.boosted)
            out.push_back(std::move(rows[i]));
    rows = std::move(out);
}

inline PHLWINDOW overviewWindowForApp(const AppSearch::SEntry& entry);

// SEARCH TAGS (search:tags; SearchPrefsModel.hpp has the rules): the results a
// typed query matches by a tag of theirs, added when their name did not list
// them -- apps, files and folders, the system menu's entries (the kinds whose
// pref id finds the result again; an agent's, a tool's or the web row's rows
// are the query itself). Each goes into its own group as a strong match:
// after the rows whose names start with the query, ahead of the rest (and the
// tag rows in the order tagHits ranks them). The column switches hold.
inline void overviewAddTagRows(std::vector<SSearchRow>& rows, const std::string& query, bool apps, bool menu, bool files) {
    if (!Hyprdrive::Config::getSearchTags())
        return;
    const auto HITS = Hyprdrive::SearchPrefs::tagHits(Hyprdrive::SearchPrefs::store(), query);
    if (HITS.empty())
        return;
    const auto QK      = Hyprdrive::SearchPrefs::tagKey(query);
    const auto leading = [&](const SSearchRow& r) { return !r.tagMatched.empty() || Hyprdrive::SearchPrefs::tagKey(r.name).starts_with(QK); };
    for (const auto& H : HITS) {
        if (std::ranges::any_of(rows, [&](const SSearchRow& r) { return overviewRowPrefId(r) == H.id; }))
            continue; // its name listed it already
        SSearchRow                               row;
        std::function<bool(const SSearchRow&)>   group;
        int                                      column = 0;
        if (H.id.starts_with("app:")) {
            if (!apps)
                continue;
            const auto  ID = H.id.substr(4);
            const auto* E  = AppSearch::entryForId(ID);
            if (!E)
                E = AppSearch::entryForId(ID + ".desktop");
            if (!E || overviewRowPrefId(SSearchRow{.app = E}) != H.id)
                continue;
            row   = SSearchRow{E->name, "", E->icon, "", E, {}, std::nullopt, 0};
            group = [](const SSearchRow& r) { return r.app != nullptr; };
        } else if (H.id.starts_with("file:")) {
            if (!files)
                continue;
            const auto ITEM = SearchBackend::fileItemForPath(H.id.substr(5));
            if (!ITEM)
                continue;
            row    = SSearchRow{ITEM->name, "", ITEM->icon, "", nullptr, {}, *ITEM, 1};
            group  = [](const SSearchRow& r) { return r.column == 1; };
            column = 1;
        } else if (H.id.starts_with("menu:")) {
            if (!menu)
                continue;
            const auto ITEM = SearchBackend::menuItemForId(H.id.substr(5));
            if (!ITEM)
                continue;
            row   = SSearchRow{ITEM->name, "", ITEM->icon, ITEM->iconFont, nullptr, {}, *ITEM, 0};
            if (overviewRowPrefId(row) != H.id)
                continue;
            group = [](const SSearchRow& r) { return r.column == 0 && !r.app && r.omarchy && r.omarchy->power == 0; };
        } else
            continue;
        row.description = "tag: " + H.tag;
        row.tagMatched  = H.tag;
        // Where: before the first row of its group that is not a name-prefix
        // (or tag) match; else after its group's last row; else after the
        // rows of its column and those before (an app's group leads the list).
        size_t at = rows.size(), lastOfGroup = SIZE_MAX, lastBefore = SIZE_MAX;
        for (size_t i = 0; i < rows.size(); ++i) {
            if (group(rows[i])) {
                if (!leading(rows[i])) {
                    at = i;
                    break;
                }
                lastOfGroup = i;
            }
            if (rows[i].column <= column)
                lastBefore = i;
        }
        if (at == rows.size())
            at = lastOfGroup != SIZE_MAX ? lastOfGroup + 1 : H.id.starts_with("app:") ? 0 : lastBefore != SIZE_MAX ? lastBefore + 1 : 0;
        rows.insert(rows.begin() + static_cast<std::ptrdiff_t>(at), std::move(row));
    }
}

inline std::vector<SSearchRow> overviewSearchRowsLive(Search::CSession& S);

// The row memo (overviewSearchRows) and its GENERATION: bumped every time the
// rows' keys change, whatever changed them. 0 = never built.
struct SSearchRowMemo {
    std::string query;
    std::string route;
    bool        browse  = false;
    uint64_t    inputs  = 0;
    uint64_t    members = 0;
    uint64_t    apps    = 0;
    uint64_t    power   = 0;
    uint64_t    prefs   = 0;
    bool        tags    = false;
    bool        filled  = false;

    std::chrono::steady_clock::time_point builtAt{};
    std::vector<SSearchRow>               rows;
    std::vector<std::string>              keys;
    uint64_t                              gen = 0;
};

inline SSearchRowMemo& overviewSearchRowMemo() {
    static SSearchRowMemo MEMO;
    return MEMO;
}

// The generation of the rows overviewSearchRows last returned.
inline uint64_t overviewSearchRowsGen() {
    return overviewSearchRowMemo().gen;
}

// THE ROWS CHANGED: everything that points at a row by its index is re-aimed
// at that row's new place (SearchRowRefModel.hpp). Every monitor's drawn hits
// always, so a press or a key that lands before the next frame still means the
// result that was drawn (a hit whose result is gone is dropped: no row). On a
// REFRESH -- the rows changed under the same query: a provider answered, the
// files came in, an app was installed, a pin landed -- also the keyboard
// selection and the pointer's hover (an edit or a menu step sets those
// itself). A selection whose row is gone keeps its index (as before) and is
// marked, so Return does not run a row no frame has shown highlighted
// (overviewLiveSelection). The hover of a gone row ends.
inline void overviewFollowRows(Search::CSession& S, const std::vector<std::string>& was, const std::vector<std::string>& now, uint64_t gen, bool refresh) {
    const auto OLD = [&](size_t i) -> const std::string& { return was[i]; };
    const auto NEW = [&](size_t i) -> const std::string& { return now[i]; };
    for (auto& [_, L] : S.layouts)
        Search::followHits(L.hits, gen, now.size(), NEW);
    if (!refresh)
        return;
    if (S.nav.selection >= 0) {
        const auto F    = Search::followRow(S.nav.selection, was.size(), OLD, now.size(), NEW);
        S.nav.selection = F.index;
        if (F.lost)
            S.nav.selectionLostGen = gen;
    }
    if (S.nav.hoverIndex >= 0) {
        const auto F = Search::followRow(S.nav.hoverIndex, was.size(), OLD, now.size(), NEW);
        if (F.lost) {
            S.nav.hoverIndex = -1;
            if (S.nav.intent == ESearchIntent::Hovering)
                S.nav.intent = S.nav.explicitSelection ? ESearchIntent::Browsing : ESearchIntent::Typing;
        } else
            S.nav.hoverIndex = F.index;
    }
}

// Row `index` of the rows overviewSearchRows last returned, as a reference
// that survives a rebuild (SearchRowRefModel.hpp); {} when out of range.
inline Search::SRowRef overviewRowRefAt(int index) {
    const auto& M = overviewSearchRowMemo();
    if (index < 0 || index >= sc<int>(M.keys.size()))
        return {};
    return Search::SRowRef{.gen = M.gen, .index = index, .key = M.keys[sc<size_t>(index)]};
}

// `ref`'s index in the rows overviewSearchRows last returned, or -1 (gone).
inline int overviewResolveRow(const Search::SRowRef& ref) {
    const auto& M = overviewSearchRowMemo();
    return Search::resolveRowRef(ref, M.gen, M.keys.size(), [&](size_t i) -> const std::string& { return M.keys[i]; });
}

// The keyboard selection as something to RUN: -1 while it sits on an index
// whose row left the list and no frame has drawn the list since
// (SearchRowRefModel.hpp's selectionUnseen) -- what is highlighted on screen
// is gone, and the row now at that index was never shown highlighted.
inline int overviewLiveSelection(const Search::CSession& S) {
    return Search::selectionUnseen(S.nav.selectionLostGen, S.nav.shownRowsGen) ? -1 : S.nav.selection;
}

// MEMOISED GLOBALLY, not per overview: both outputs show the SAME query, so a
// two-monitor session was building this twice per frame -- and once is already
// a scored sort of the whole app inventory, a walk of every window per app hit,
// two stat()s for the menu, a stat() plus two fs::exists per agent, and a copy
// of the file results out from under a mutex.
//
// Nothing about the SELECTION is in here. The rows are what the query and the
// system are; which one is highlighted is navigation state and lives in
// the session's nav, which is exactly why it can be left out of the key.
//
// The empty-query browse (the pill focused with nothing typed, with
// search:browse_on_click) is on the per-frame path, and it is the only caller
// of recentFiles(), which stats the user's folder shortcuts and has no
// generation of its own to key on. So that one answer is memoised too, but for
// a second at most: a folder made or removed while the browse is up shows
// within that, and the stats are paid once a second instead of once per frame.
inline std::vector<SSearchRow> overviewSearchRows(Search::CSession& S) {
    if (S.query.windowsOnly)
        return {};

    const std::string& Q           = S.query.text;
    const bool         MENU_BROWSE = SearchBackend::canNavigateMenuBack();
    const bool         ROOT_BROWSE = Q.empty() && !MENU_BROWSE;

    auto& MEMO = overviewSearchRowMemo();

    const auto NOW   = std::chrono::steady_clock::now();
    const bool FRESH = !ROOT_BROWSE || NOW - MEMO.builtAt < std::chrono::seconds(1);

    const auto     ROUTE   = SearchBackend::menuCurrentRoute();
    const uint64_t INPUTS  = SearchBackend::searchInputsGeneration();
    const uint64_t MEMBERS = Membership::generation();
    const uint64_t APPS    = AppSearch::inventoryGeneration();
    const uint64_t POWER   = Hyprdrive::Power::generation();
    // A pin or a Never Show from the result's menu shows at once.
    const uint64_t PREFS   = Hyprdrive::SearchPrefs::generation();
    const bool     TAGS    = Hyprdrive::Config::getSearchTags();

    if (MEMO.filled && FRESH && MEMO.query == Q && MEMO.browse == MENU_BROWSE && MEMO.route == ROUTE && MEMO.inputs == INPUTS && MEMO.members == MEMBERS && MEMO.apps == APPS &&
        MEMO.power == POWER && MEMO.prefs == PREFS && MEMO.tags == TAGS)
        return MEMO.rows;

    // The same query, menu route and browse: a refresh, which the things
    // aimed at a row follow. Anything else is a new list (an edit resets the
    // selection itself).
    const bool REFRESH = MEMO.filled && MEMO.query == Q && MEMO.browse == MENU_BROWSE && MEMO.route == ROUTE;
    MEMO.query   = Q;
    MEMO.route   = ROUTE;
    MEMO.browse  = MENU_BROWSE;
    MEMO.inputs  = INPUTS;
    MEMO.members = MEMBERS;
    MEMO.apps    = APPS;
    MEMO.power   = POWER;
    MEMO.prefs   = PREFS;
    MEMO.tags    = TAGS;
    MEMO.rows    = overviewSearchRowsLive(S);
    MEMO.builtAt = NOW;
    MEMO.filled  = true;

    std::vector<std::string> keys;
    keys.reserve(MEMO.rows.size());
    for (const auto& ROW : MEMO.rows)
        keys.push_back(overviewRowKey(ROW));
    if (MEMO.gen == 0 || keys != MEMO.keys) {
        ++MEMO.gen;
        overviewFollowRows(S, MEMO.keys, keys, MEMO.gen, REFRESH);
        MEMO.keys = std::move(keys);
    }

    return MEMO.rows;
}

// A `define` / `tr` query's rows: the senses (or the translation and its
// alternatives), each copyable with Enter -- or one status row while the lookup
// is in flight, empty or unreachable.
inline std::vector<SSearchRow> overviewToolRows(const ToolSearch::SQuery& TQ) {
    std::vector<SSearchRow> rows;
    const uint8_t           KIND = TQ.kind == ToolSearch::EKind::Define ? 1 : 2;

    const auto statusRow = [&](const std::string& text, const std::string& title, const std::string& subtitle) {
        SSearchRow r;
        r.name         = text;
        r.column       = 0;
        r.tool         = KIND;
        r.toolStatus   = true;
        r.toolTitle    = title;
        r.toolSubtitle = subtitle;
        rows.push_back(std::move(r));
    };

    if (TQ.term.empty()) {
        statusRow(KIND == 1 ? "Type a word to look up" : "Type something to translate  ·  tr es hello  ·  tr en:fr good morning", KIND == 1 ? "Dictionary" : "Translate", "");
        return rows;
    }

    const auto RES = ToolSearch::lookup(TQ);
    using EState   = ToolSearch::SResult::EState;
    switch (RES.state) {
        case EState::Loading: statusRow(KIND == 1 ? "Looking up…" : "Translating…", RES.title, RES.subtitle); return rows;
        case EState::Empty: statusRow(KIND == 1 ? "No definitions found" : "No translation came back", RES.title, RES.subtitle); return rows;
        case EState::Error:
            statusRow(!RES.message.empty() ? RES.message : (KIND == 1 ? "Could not reach Wiktionary -- check the connection" : "Could not reach the translation service"),
                      RES.title, RES.subtitle);
            return rows;
        case EState::Ready: break;
    }

    for (size_t i = 0; i < RES.senses.size(); ++i) {
        const auto& S = RES.senses[i];
        SSearchRow  r;
        r.name        = S.text;
        r.description = S.tag;
        r.column      = 0;
        r.tool        = KIND;
        r.toolExample = S.example;
        if (i == 0) {
            r.toolTitle    = RES.title;
            r.toolSubtitle = RES.subtitle;
        }

        // Enter copies it: the Calculator row's activation, which is wl-copy of
        // actionCommand with no shell in between.
        SearchBackend::SSearchItem item;
        item.kind          = SearchBackend::EItemKind::Calculator;
        item.id            = "tool:" + std::to_string(i);
        item.name          = S.text;
        item.description   = S.tag;
        item.actionCommand = S.text;
        item.category      = KIND == 1 ? "Dictionary" : "Translate";
        r.omarchy          = item;
        rows.push_back(std::move(r));
    }
    return rows;
}

inline std::vector<SSearchRow> overviewSearchRowsLive(Search::CSession& S) {
    std::vector<SSearchRow> rows;
    Prof::Timer PROF{Prof::rowsNs, Prof::rowsCalls};

    const std::string& Q           = S.query.text;
    const bool         MENU_BROWSE = SearchBackend::canNavigateMenuBack();

    // A `define` / `tr` query owns the whole panel (user, 2026-09-22: "turns the
    // results box into dictionary definitions").
    if (!MENU_BROWSE) {
        if (const auto TQ = ToolSearch::parse(Q); TQ.kind != ToolSearch::EKind::None && ToolSearch::enabled(TQ.kind))
            return overviewToolRows(TQ);
    }

    // ------------------------------------------------------------------------
    // COLUMN 0: OMARCHY MENU & APPS (Super+Space launcher)
    // APPS ALWAYS LEAD. Running ones first, so Enter switches to an open window
    // even when an Omarchy menu row also matches; then apps that are not open
    // yet; then the menu.
    //
    // User: typing "zen" with Zen closed used to put "Zen setup -> Defaults ->
    // Browser" on top, because menu rows were spliced BETWEEN running and
    // unopened apps. Searching an app's name is a request for the app, not for
    // a setting that mentions it -- the setting is still there, one row down.
    // ------------------------------------------------------------------------
    std::vector<SSearchRow> runningApps, menuRows, otherApps;

    // The Search settings' columns (search:show_apps / show_menu /
    // show_files / show_tools).
    const bool SHOW_APPS = Hyprdrive::Config::getSearchShows("apps"), SHOW_MENU = Hyprdrive::Config::getSearchShows("menu"),
               SHOW_FILES = Hyprdrive::Config::getSearchShows("files"), SHOW_TOOLS = Hyprdrive::Config::getSearchShows("tools");

    if (SHOW_APPS && !Q.empty() && !MENU_BROWSE) {
        for (const auto* E : AppSearch::search(Q, 6)) {
            SSearchRow row{E->name, "", E->icon, "", E, {}, std::nullopt, 0};
            if (overviewWindowForApp(*E))
                runningApps.push_back(std::move(row));
            else
                otherApps.push_back(std::move(row));
        }
    }

    // The BUILDER's cap is deliberately generous: overviewTrimSectionsToFit is
    // the single place that decides how many rows survive, and it sizes that
    // against the room the panel actually has. A second, smaller cap here just
    // made the trim's ceiling unreachable -- the flat 8 below was why a panel
    // with space for fourteen rows still never showed more than eight
    // (user, 2026-09-23).
    const size_t MENU_LIMIT = (Q.empty() || MENU_BROWSE) ? 24 : OVERVIEW_RESULT_ROWS_ALONE;
    if (SHOW_MENU) {
        for (const auto& item : SearchBackend::searchMenu(Q, MENU_LIMIT))
            menuRows.push_back({item.name, item.description, item.icon, item.iconFont, nullptr, {}, item, 0});
    }


    // POWER AND SESSION ACTIONS (PowerActions.hpp, search:power_actions): for
    // a typed query only, never in a browse of the menu. Each takes the place
    // of the menu's own row for the same thing (Omarchy's Lock / Logout /
    // Reboot / Shutdown / Hibernate, the System column's Restart / Shut Down),
    // so one query never offers two Shut Downs, one of them without asking.
    std::vector<SSearchRow> powerRows;
    if (!Q.empty() && !MENU_BROWSE) {
        std::vector<std::string_view> replaced;
        for (auto item : Hyprdrive::Power::rows(Q)) {
            const auto* DEF = Hyprdrive::Power::def(static_cast<Hyprdrive::Power::EAction>(item.power));
            if (!DEF)
                continue;
            // The first of the action's icons the theme has (Hibernate:
            // system-hibernate, then system-suspend-hibernate, then
            // system-shutdown); the first name while the index is not ready.
            for (const auto ICON : DEF->icons) {
                if (!ICON.empty() && AppSearch::iconExists(std::string{ICON})) {
                    item.icon = std::string{ICON};
                    break;
                }
            }
            replaced.insert(replaced.end(), DEF->menuIds.begin(), DEF->menuIds.end());
            powerRows.push_back({item.name, item.description, item.icon, "", nullptr, {}, item, 0});
        }
        std::erase_if(menuRows, [&](const SSearchRow& r) { return r.omarchy && std::ranges::find(replaced, std::string_view{r.omarchy->id}) != replaced.end(); });
    }

    // A query that NAMES a power action ("lock", "rebo") is a request for
    // it, not for an app that merely contains it ("Clocks") or lists it as a
    // keyword: the power row goes ahead of every app whose name does not START
    // with the query, so Enter on "lock" locks (gate search_power, 11-26). An
    // app whose name starts with the query still leads, running ones first.
    if (!powerRows.empty()) {
        std::string lq;
        for (const char C : Q)
            lq += sc<char>(std::tolower(sc<unsigned char>(C)));
        const auto NAMED = [&](const SSearchRow& r) {
            std::string ln;
            for (const char C : r.name)
                ln += sc<char>(std::tolower(sc<unsigned char>(C)));
            return ln.starts_with(lq);
        };
        std::vector<SSearchRow> after;
        for (auto* list : {&runningApps, &otherApps}) {
            const auto TAIL = std::stable_partition(list->begin(), list->end(), NAMED);
            after.insert(after.end(), std::make_move_iterator(TAIL), std::make_move_iterator(list->end()));
            list->erase(TAIL, list->end());
        }
        powerRows.insert(powerRows.end(), std::make_move_iterator(after.begin()), std::make_move_iterator(after.end()));
    }

    rows.insert(rows.end(), std::make_move_iterator(runningApps.begin()), std::make_move_iterator(runningApps.end()));
    rows.insert(rows.end(), std::make_move_iterator(otherApps.begin()), std::make_move_iterator(otherApps.end()));
    rows.insert(rows.end(), std::make_move_iterator(powerRows.begin()), std::make_move_iterator(powerRows.end()));
    rows.insert(rows.end(), std::make_move_iterator(menuRows.begin()), std::make_move_iterator(menuRows.end()));

    // ------------------------------------------------------------------------
    // COLUMN 1: FILES & FOLDERS (Omarchy Find Index)
    // ------------------------------------------------------------------------
    if (SHOW_FILES && !MENU_BROWSE) {
        if (Q.empty()) {
            for (const auto& f : SearchBackend::recentFiles()) {
                rows.push_back({f.name, f.description, f.icon, "", nullptr, {}, f, 1});
            }
        } else {
            for (const auto& f : SearchBackend::fileResults()) {
                rows.push_back({f.name, f.description, f.icon, "", nullptr, {}, f, 1});
            }
        }
    }

    // The results a tag of theirs found (search:tags), each in its group --
    // not for an agent command (`/claude <prompt>`): its text is a prompt.
    if (!Q.empty() && !MENU_BROWSE && !SearchBackend::isAgentQuery(Q))
        overviewAddTagRows(rows, Q, SHOW_APPS, SHOW_MENU, SHOW_FILES);

    // ------------------------------------------------------------------------
    // COLUMN 2: AI AGENTS & TOOLS
    // ------------------------------------------------------------------------
    if (!SHOW_TOOLS) {
        overviewApplySearchPrefs(rows, Q);
        return rows;
    }
    if (!Q.empty()) {
        if (const auto calc = SearchBackend::evaluateCalculator(Q); calc) {
            rows.push_back({calc->name, calc->description, calc->icon, "", nullptr, {}, *calc, 2});
        }
    }

    if (SearchBackend::isAgentQuery(Q)) {
        for (const auto& item : SearchBackend::searchAgents(Q))
            rows.push_back({item.name, item.description, item.icon, item.iconFont, nullptr, {}, item, 2});
    } else if (!Q.empty() && !MENU_BROWSE) {
        for (const auto& item : SearchBackend::promptAllAgents(Q))
            rows.push_back({item.name, item.description, item.icon, item.iconFont, nullptr, {}, item, 2});

        // The tools, offered for whatever is typed. Activating one rewrites the
        // query into the tool's own syntax, so the panel turns into it.
        const auto toolRow = [&](const std::string& id, const std::string& name, const std::string& icon, const std::string& rewrite) {
            SearchBackend::SSearchItem t;
            t.kind          = SearchBackend::EItemKind::Action;
            t.id            = id;
            t.name          = name;
            t.description   = Q;
            t.icon          = icon;
            t.category      = "Tools";
            t.actionCommand = std::string(OVERVIEW_QUERY_REWRITE) + rewrite;
            rows.push_back({t.name, t.description, t.icon, "", nullptr, {}, t, 2});
        };
        if (ToolSearch::enabled(ToolSearch::EKind::Define) && std::ranges::count(Q, ' ') <= 3)
            toolRow("tool:define", "Define", "accessories-dictionary", "define " + Q);
        if (ToolSearch::enabled(ToolSearch::EKind::Translate))
            toolRow("tool:translate", "Translate", "preferences-desktop-locale", "translate " + Q);

        SearchBackend::SSearchItem webItem;
        webItem.kind          = SearchBackend::EItemKind::Action;
        webItem.id            = "web:google";
        webItem.name          = "Search Google";
        webItem.description   = Q;
        webItem.icon          = "web-browser";
        webItem.category      = "Web";
        std::string qenc;
        for (unsigned char c : Q) {
            if (std::isalnum(c) || c == '-' || c == '_' || c == '.' || c == '~')
                qenc += static_cast<char>(c);
            else if (c == ' ')
                qenc += '+';
            else {
                char buf[8];
                std::snprintf(buf, sizeof(buf), "%%%02X", c);
                qenc += buf;
            }
        }
        webItem.actionCommand = "xdg-open 'https://www.google.com/search?q=" + qenc + "'";
        rows.push_back({webItem.name, webItem.description, webItem.icon, "", nullptr, {}, webItem, 2});
    } else if (!MENU_BROWSE) {
        for (const auto& item : SearchBackend::agentHelpItems())
            rows.push_back({item.name, item.description, item.icon, item.iconFont, nullptr, {}, item, 2});
    }

    overviewApplySearchPrefs(rows, Q);
    return rows;
}

// X49. One card per column: Omarchy Menu (0), Files & Folders (1), AI & Tools (2).
struct SSearchSection {
    std::string         title;
    std::string         icon;
    std::vector<size_t> rows;  // indices into the overviewSearchRows() vector
    size_t              total = 0;
    bool                grid = false;
    int                 column = 0; // 0, 1, or 2
};

inline std::vector<SSearchSection> overviewSearchSections(const std::vector<SSearchRow>& rows) {
    std::vector<SSearchSection> out;
    std::string menuTitle = SearchBackend::menuCurrentRouteTitle();
    out.push_back({menuTitle.empty() ? "Omarchy Menu" : menuTitle, "system-run", {}, 0, false, 0});
    out.push_back({"Files & Folders", "folder", {}, 0, false, 1});
    out.push_back({"AI & Tools", "utilities-terminal", {}, 0, false, 2});

    for (size_t i = 0; i < rows.size(); ++i) {
        int col = std::clamp(rows[i].column, 0, 2);
        out[sc<size_t>(col)].rows.push_back(i);
    }

    for (auto& sec : out) {
        sec.total = sec.rows.size();
    }

    return out;
}

// Mapped window of this desktop entry, if any. Prefer urgent, then a
// non-minimized instance, so Enter switches instead of spawning a duplicate.
inline PHLWINDOW overviewWindowForApp(const AppSearch::SEntry& entry) {
    PHLWINDOW best;
    for (const auto& WINDOW : Desktop::windowState()->windows()) {
        if (!WINDOW || !WINDOW->mapped())
            continue;
        if (WINDOW->isHidden())
            continue;
        if (SearchBackend::isOverviewSushiWindow(WINDOW->metadata().appID(), WINDOW->backend().pid()))
            continue;

        const auto CLASS = Hyprdrive::AppIdentity::groupKey(WINDOW);

        bool match = false;
        if (!entry.wmClass.empty() && CLASS == entry.wmClass)
            match = true;
        else if (AppSearch::idForClass(CLASS) == entry.id)
            match = true;
        else if (CLASS == entry.id)
            match = true;
        if (!match)
            continue;

        if (Hyprdrive::Compat::urgent(WINDOW))
            return WINDOW;
        if (!best)
            best = WINDOW;
        else if (Hyprdrive::Minimize::isMinimized(best) && !Hyprdrive::Minimize::isMinimized(WINDOW))
            best = WINDOW;
    }
    return best;
}
inline int overviewFirstAppIndex(const std::vector<SSearchRow>& rows) {
    // A pin or what search learned (overviewApplySearchPrefs) decides first.
    for (size_t i = 0; i < rows.size(); ++i)
        if (rows[i].boosted)
            return sc<int>(i);
    int firstCol0 = -1;
    for (size_t i = 0; i < rows.size(); ++i) {
        if (rows[i].column != 0)
            continue;
        if (firstCol0 < 0)
            firstCol0 = sc<int>(i);
        if (rows[i].app && overviewWindowForApp(*rows[i].app))
            return sc<int>(i);
    }
    if (firstCol0 >= 0)
        return firstCol0;
    return rows.empty() ? -1 : 0;
}

} // namespace OvInternal
