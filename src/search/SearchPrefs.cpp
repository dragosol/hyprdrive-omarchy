// The live search preferences (SearchPrefs.hpp).
#include "SearchPrefs.hpp"

#include "Compat.hpp"
#include "Config.hpp"
#include "StoreFile.hpp"
#include "globals.hpp"

#include <hyprland/src/Compositor.hpp>

#include <chrono>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <filesystem>
#include <format>
#include <fstream>
#include <sstream>
#include <vector>

namespace Hyprdrive::SearchPrefs {
    namespace {
        constexpr auto POLL = std::chrono::milliseconds(500);
        // The largest file read (marketplace review, 2026-12-04). Every cap
        // full (100 pins, 200 hidden, 200 learned, 2000 tags) at the longest
        // a real line is comes to well under 512 KiB; a real file is a few
        // hundred bytes (362 here, 2026-12-04).
        constexpr size_t MAX_FILE_BYTES = 1 << 20;

        struct SLive {
            SStore                                store;
            bool                                  loaded = false;
            std::filesystem::file_time_type       stamp{};   // the file's mtime as last read or written
            bool                                  present = false;
            std::chrono::steady_clock::time_point checkedAt{};
            uint64_t                              generation = 1;
            std::vector<SOp>                      owed;      // edits the file does not have yet
            const char*                           refused = nullptr; // why the file was not read (logged once), or null
            wl_event_source*                      timer = nullptr;
            bool                                  shutDown = false;
        };
        SLive& live() {
            static SLive s;
            return s;
        }

        int64_t nowSeconds() {
            return std::chrono::duration_cast<std::chrono::seconds>(std::chrono::system_clock::now().time_since_epoch()).count();
        }

        std::filesystem::path filePath() {
            if (const char* STATE = std::getenv("XDG_STATE_HOME"); STATE && *STATE)
                return std::filesystem::path{STATE} / Hyprdrive::Compat::NAME / "search";
            if (const char* HOME = std::getenv("HOME"); HOME && *HOME)
                return std::filesystem::path{HOME} / ".local" / "state" / Hyprdrive::Compat::NAME / "search";
            return {};
        }

        // The file as it is on disk now (empty when there is none). Read on
        // the compositor thread, so only a regular file of at most
        // MAX_FILE_BYTES, never waiting to open it (StoreFile::readBounded).
        // Anything else -- a FIFO, a device, an oversized file -- is not
        // read: the defaults (nothing pinned, hidden, learned or tagged) are
        // used, marked `foreign` so that nothing is ever written over it, and
        // the log says so once until it reads again.
        SStore readFile(const std::filesystem::path& p, bool& present, std::filesystem::file_time_type& stamp) {
            std::error_code ec;
            present = !p.empty() && std::filesystem::exists(p, ec);
            if (!present)
                return {};
            stamp = std::filesystem::last_write_time(p, ec);
            std::string text;
            int         err = 0;
            const auto  R   = Hyprdrive::StoreFile::readBounded(p.string(), MAX_FILE_BYTES, text, &err);
            auto&       s   = live();
            if (R == Hyprdrive::StoreFile::ERead::Missing) {
                present = false;
                return {};
            }
            if (R != Hyprdrive::StoreFile::ERead::Ok) {
                if (!s.refused)
                    std::fprintf(stderr, "[hyprdrive] search prefs: %s not read (%s%s%s); search uses the defaults and leaves the file alone\n", p.c_str(),
                                 Hyprdrive::StoreFile::readName(R), err ? ": " : "", err ? std::strerror(err) : "");
                s.refused = Hyprdrive::StoreFile::readName(R);
                SStore none;
                none.foreign = true;
                return none;
            }
            s.refused = nullptr;
            return parse(text);
        }

        void refresh(bool force = false) {
            auto&      s   = live();
            const auto NOW = std::chrono::steady_clock::now();
            if (!force && s.loaded && NOW - s.checkedAt < POLL)
                return;
            s.checkedAt = NOW;
            const auto      P = filePath();
            std::error_code ec;
            const bool      EXISTS = !P.empty() && std::filesystem::exists(P, ec);
            if (s.loaded && EXISTS == s.present && (!EXISTS || std::filesystem::last_write_time(P, ec) == s.stamp))
                return;
            bool                            present = false;
            std::filesystem::file_time_type stamp{};
            auto                            fresh = readFile(P, present, stamp);
            // This session's edits not written yet stay applied over it.
            for (const auto& OP : s.owed)
                apply(fresh, OP);
            s.store   = std::move(fresh);
            s.present = present;
            s.stamp   = stamp;
            s.loaded  = true;
            ++s.generation;
        }

        void write() {
            auto& s = live();
            if (s.owed.empty())
                return;
            const auto P = filePath();
            if (P.empty())
                return;
            // What is on disk now -- the settings may have edited it -- with
            // what this session owes it on top.
            bool                            present = false;
            std::filesystem::file_time_type stamp{};
            auto                            next = readFile(P, present, stamp);
            if (next.foreign) {
                // A newer build's file: left alone, and this session's edits
                // stay in memory only.
                s.owed.clear();
                return;
            }
            for (const auto& OP : s.owed)
                apply(next, OP);
            prune(next, nowSeconds());
            std::error_code ec;
            std::filesystem::create_directories(P.parent_path(), ec);
            if (const int ERR = Hyprdrive::StoreFile::replace(P.string(), serialize(next), 0600); ERR != 0) {
                std::fprintf(stderr, "[hyprdrive] search prefs: could not save %s (%s); the file on disk is unchanged\n", P.c_str(), std::strerror(ERR));
                return; // owed stays: the next edit tries again
            }
            s.owed.clear();
            s.store   = std::move(next);
            s.present = true;
            s.stamp   = std::filesystem::last_write_time(P, ec);
            s.loaded  = true;
            ++s.generation;
        }

        int onTimer(void*) {
            write();
            return 0;
        }

        void edit(SOp op) {
            auto& s = live();
            refresh(true);
            op.now = op.now ? op.now : nowSeconds();
            apply(s.store, op);
            if (s.store.foreign)
                return;
            s.owed.push_back(std::move(op));
            ++s.generation;
            if (s.shutDown || !g_pCompositor || !g_pCompositor->m_wlEventLoop) {
                write();
                return;
            }
            if (!s.timer)
                s.timer = wl_event_loop_add_timer(g_pCompositor->m_wlEventLoop, onTimer, nullptr);
            if (s.timer)
                wl_event_source_timer_update(s.timer, WRITE_DELAY_MS);
            else
                write();
        }
    }

    const SStore& store() {
        refresh();
        return live().store;
    }

    uint64_t generation() {
        refresh();
        return live().generation;
    }

    void pin(const std::string& query, const std::string& id, const std::string& label) {
        edit({.kind = SOp::EKind::Pin, .query = query, .id = id, .label = label});
    }
    void unpin(const std::string& query, const std::string& id) {
        edit({.kind = SOp::EKind::Unpin, .query = query, .id = id});
    }
    void hide(const std::string& id, const std::string& label) {
        edit({.kind = SOp::EKind::Hide, .id = id, .label = label});
    }
    void unhide(const std::string& id) {
        edit({.kind = SOp::EKind::Unhide, .id = id});
    }
    void recordPick(const std::string& query, const std::string& id, bool first) {
        if (!Hyprdrive::Config::getSearchLearn() || id.empty() || normalise(query).empty())
            return;
        edit({.kind = SOp::EKind::Pick, .query = query, .id = id, .first = first});
    }
    void forgetLearned() {
        edit({.kind = SOp::EKind::Forget});
    }
    size_t addTags(const std::string& id, const std::string& entry) {
        if (id.empty())
            return 0;
        size_t     added  = 0;
        const auto BEFORE = tagsFor(store(), id).size();
        for (const auto& T : parseTagEntry(entry))
            edit({.kind = SOp::EKind::Tag, .id = id, .label = T});
        added = tagsFor(store(), id).size() - BEFORE;
        return added;
    }
    void removeTag(const std::string& id, const std::string& tag) {
        if (!id.empty() && !tag.empty())
            edit({.kind = SOp::EKind::Untag, .id = id, .label = tag});
    }

    std::string path() {
        return filePath().string();
    }

    void shutdown() {
        auto& s    = live();
        s.shutDown = true;
        if (s.timer) {
            wl_event_source_remove(s.timer);
            s.timer = nullptr;
        }
        write();
    }

    std::string report() {
        const auto& S = store();
        return std::format("searchprefs: {} pins {} hidden {} learned {} tags {}{} owed {} gen {}{}", path(), S.pins.size(), S.hidden.size(), S.learned.size(), S.tags.size(),
                           S.skipped ? std::format(" ({} lines skipped)", S.skipped) : std::string{}, live().owed.size(), live().generation,
                           live().refused ? std::format(" (not read: {}; read-only)", live().refused) : S.foreign ? std::string{" (newer version: read-only)"} : std::string{});
    }
}
