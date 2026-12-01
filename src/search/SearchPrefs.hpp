#pragma once

// WHAT SEARCH KNOWS ABOUT YOU, live (SearchPrefsModel.hpp has the rules and
// the file format). One small private file,
// $XDG_STATE_HOME/hyprdrive/search (0600, beside the dock's per-app lists and
// Get Info's icon overrides): the pins, the hidden results and groups, and
// what was learned from picks.
//
// READ once, on first use, then again only when its mtime moves (the settings
// panel's Search section edits it: bin/hdpanel search-prefs), looked at no
// more than twice a second -- the IconOverrides pattern.
// WRITTEN debounced: an edit lands in memory at once and the file follows
// WRITE_DELAY_MS later, from a wl timer on the event loop (never inside a
// render pass), atomically (StoreFile::replace, 0600). Before writing, a file
// someone else changed meanwhile is read back and this session's edits are
// applied on top of it, so neither side's edit is lost. PLUGIN_EXIT writes
// what is still owed (shutdown).

#include "SearchPrefsModel.hpp"

#include <cstdint>
#include <string>

namespace Hyprdrive::SearchPrefs {
    inline constexpr int WRITE_DELAY_MS = 1500;

    // The live copy (refreshed from the file when it changed).
    const SStore& store();
    // Moves whenever the live copy changes -- part of the search rows' memo key.
    uint64_t generation();

    void pin(const std::string& query, const std::string& id, const std::string& label);
    void unpin(const std::string& query, const std::string& id);
    void hide(const std::string& id, const std::string& label);
    void unhide(const std::string& id);
    // A result was run for `query`; `first`: it was the row Enter would run.
    // Nothing when search:learn is off.
    void recordPick(const std::string& query, const std::string& id, bool first);
    void forgetLearned();
    // SEARCH TAGS (search:tags): Add Tag's entry on a result -- one tag per
    // comma- or space-separated word (SearchPrefsModel.hpp's rules); the
    // number added. And one tag off it, any case.
    size_t addTags(const std::string& id, const std::string& entry);
    void   removeTag(const std::string& id, const std::string& tag);

    // The file (for the debug report and the tests' environment).
    std::string path();
    // Write what is owed now and remove the timer (PLUGIN_EXIT).
    void shutdown();
    // `hyprdrive:debug searchprefs`: the counts, the path, what is owed.
    std::string report();
}
