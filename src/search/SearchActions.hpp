#pragma once

// What a result does: the pane-up test and activation.
// Cut from OverviewInternal.hpp by pure code motion. Not standalone: that header
// includes this one at the point the block stood, after everything it reads.

namespace OvInternal {

// Activating a result runs the corresponding app, Omarchy action, agent prompt,
// calculator copy, or file open. Submenu navigation returns false so the overview
// stays open while drilling down into the hierarchy. For an already-open app,
// Enter focuses that window unless newInstance is set (double-tap Shift).
// THE RESULTS PANE IS UP: something is typed, a submenu is open, or -- with
// search:browse_on_click (off by default, user 2026-11-04) -- the pill was
// clicked with nothing typed, which BROWSES: the menu's root, the folder
// shortcuts, the agent help rows. Every "are there results to walk into"
// question asks this one, so the pane and the keys cannot disagree.
inline bool overviewSearchPaneUp(Search::CSession& S) {
    return !S.query.text.empty() || (S.query.active && Hyprdrive::Config::getSearchBrowseOnClick()) || SearchBackend::canNavigateMenuBack();
}

void overviewQueryEdited(Search::CSession& S); // OverviewOpen.cpp
void armPowerAskTimer();                         // SearchInput.cpp

// A POWER OR SESSION ROW (PowerActions.hpp). Lock runs at once, and the
// overview stays up until the session locks. Log Out,
// Restart, Shut Down and Hibernate ask first: this press turns the row into
// "Press Enter again to ..." -- and the keyboard onto that row, so the next
// Enter is aimed at it and the overview stays up -- and only a second press on
// the same row, before the question times out, runs the command. Under the
// session lock nothing runs, and the log says why.
inline bool activatePowerRow(Search::CSession& S, int index, Hyprdrive::Power::EAction action) {
    const auto* DEF = Hyprdrive::Power::def(action);
    if (!DEF)
        return false;
    if (hyprdriveSessionLocked()) {
        Log::logger->log(Log::WARN, "[hyprdrive] power: {} refused, the session is locked", DEF->label);
        return false;
    }
    if (S.nav.power.press(action, index, S.query.text, std::chrono::steady_clock::now()) == Hyprdrive::Power::EStep::Arm) {
        S.nav.zone               = EOverviewNavZone::Result;
        S.nav.selection          = index;
        S.nav.explicitSelection  = true;
        S.nav.selectFirstPending = false;
        S.nav.intent             = ESearchIntent::Browsing;
        S.nav.hoverIndex         = -1;
        armPowerAskTimer();
        for (const auto& overview : scrollOverviews()) {
            if (!overview)
                continue;
            overview->damage();
            overview->requestInputFrame();
        }
        return false;
    }
    // Lock leaves the overview up: the session lock closes it (onSessionLock)
    // once the screen IS locked, so a command that started but locked
    // nothing leaves it where it was (marketplace review, 2026-12-05).
    if (action == Hyprdrive::Power::EAction::Lock) {
        if (Hyprdrive::Power::run(action))
            Log::logger->log(Log::INFO, "[hyprdrive] power: Lock started; the overview closes when the session locks");
        return false;
    }
    return Hyprdrive::Power::run(action);
}

// `row` is the result as it was aimed at (a press, Return's pick, a menu): it
// runs wherever it is in the rows now, and nothing runs when it has left them
// -- never the row that took its index (SearchRowRefModel.hpp).
inline bool activateSearchResult(Search::CSession& S, const Search::SRowRef& row, bool newInstance = false) {
    const auto RESULTS = overviewSearchRows(S);
    const int  index   = overviewResolveRow(row);
    if (index < 0 || index >= sc<int>(RESULTS.size()))
        return false;

    const auto& ROW = RESULTS[index];

    // LEARNING (SearchPrefs.hpp, search:learn): a result run for a typed
    // query -- Enter, a click, the result menu's Open -- is one pick of it
    // for that query; `first` is whether it was the row Enter would have run
    // anyway. Before the branches below: a tool row rewrites the query.
    if (!S.query.text.empty() && !S.query.windowsOnly && !ROW.toolStatus)
        Hyprdrive::SearchPrefs::recordPick(S.query.text, overviewRowPrefId(ROW), index == overviewFirstAppIndex(RESULTS));

    // A tool row that rewrites the query (AI & Tools "Define" / "Translate"):
    // the panel turns into the tool, and the overview stays up to show it.
    if (ROW.omarchy && ROW.omarchy->kind == SearchBackend::EItemKind::Action && ROW.omarchy->actionCommand.starts_with(OVERVIEW_QUERY_REWRITE)) {
        S.query.text             = ROW.omarchy->actionCommand.substr(OVERVIEW_QUERY_REWRITE.size());
        S.query.active           = true;
        S.nav.zone               = EOverviewNavZone::Search;
        S.nav.selection          = -1;
        S.nav.explicitSelection  = false;
        S.nav.selectFirstPending = false;
        S.nav.intent             = ESearchIntent::Typing;
        S.nav.hoverIndex         = -1;
        // The rewritten query owes the same trailing work as a typed one --
        // without it no provider (and no lookup) ever saw `define <word>`.
        overviewQueryEdited(S);
        return false;
    }

    // A status row ("Looking up...") is not a result.
    if (ROW.toolStatus)
        return false;

    if (ROW.omarchy && ROW.omarchy->power != 0)
        return activatePowerRow(S, index, static_cast<Hyprdrive::Power::EAction>(ROW.omarchy->power));

    if (ROW.omarchy) {
        if (ROW.omarchy->kind == SearchBackend::EItemKind::Menu || ROW.omarchy->kind == SearchBackend::EItemKind::Back) {
            const bool DRILL = ROW.omarchy->kind == SearchBackend::EItemKind::Menu;
            SearchBackend::activate(*ROW.omarchy);
            if (DRILL) {
                S.query.text.clear();
                S.query.active          = false;
                S.nav.zone              = EOverviewNavZone::Result;
                S.nav.explicitSelection = true;
                S.nav.selectFirstPending = false;
                S.nav.intent            = ESearchIntent::Browsing;
                S.nav.hoverIndex        = -1;
            }
            // Skip the ‹ Back row so a second Enter launches the first child.
            const auto NEXT = overviewSearchRows(S);
            int        sel  = 0;
            for (int i = 0; i < sc<int>(NEXT.size()); ++i) {
                if (NEXT[sc<size_t>(i)].column != 0)
                    continue;
                if (NEXT[sc<size_t>(i)].omarchy && NEXT[sc<size_t>(i)].omarchy->kind == SearchBackend::EItemKind::Back)
                    continue;
                sel = i;
                break;
            }
            S.nav.selection = sel;
            return false;
        }
        return SearchBackend::activate(*ROW.omarchy);
    } else if (ROW.app) {
        if (!newInstance) {
            if (const auto W = overviewWindowForApp(*ROW.app)) {
                S.nav.pendingFocus = W;
                return true;
            }
        }
        AppSearch::launch(*ROW.app, Hyprdrive::Config::getTerminal());
        return true;
    } else {
        SearchProviders::activate(ROW.provider, S.query.text);
        return true;
    }
}

} // namespace OvInternal
