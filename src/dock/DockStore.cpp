// The dock's persistence: the favourites store (polled) and the
// "Always Open in" app lists.
#include "StoreIds.hpp"
#include "IdentityLive.hpp"
#include "DockParts.hpp"

namespace Hyprdrive::Dock {
using namespace DockDetail;
namespace DockDetail {

// -------------------------------------------------------------- X32 pins --

// Favourites are a LIST OF DESKTOP IDS, the same unit GNOME's `favorite-apps`
// key uses. A plain file, because a plugin cannot write a Hyprland config key
// back out and this is user data rather than a tunable.
std::filesystem::path favoritesPath() {
    if (const char* STATE = std::getenv("XDG_STATE_HOME"); STATE && *STATE)
        return std::filesystem::path{STATE} / Hyprdrive::Compat::NAME / "favorites";

    if (const char* HOME = std::getenv("HOME"); HOME && *HOME)
        return std::filesystem::path{HOME} / ".local" / "state" / Hyprdrive::Compat::NAME / "favorites";

    return {};
}

SFavoritesStore& favoritesStore() {
    static SFavoritesStore store;
    return store;
}

// The store is the source of truth and the plugin is NOT its only writer: a
// profile revert (hdprof), an editor, or a second session all change the file
// under a running dock. Reading it ONCE at first use made every such write
// silently invisible until the next compositor start -- which is how X34's
// slot 1 stopped being the app the store's first line names, with the hotkey
// itself working perfectly (measured 2026-08-13, zrig/danglingC/x34-*).
std::vector<std::string>& favorites() {
    auto& STORE = favoritesStore();

    const auto NOW = Time::steadyNow();
    if (STORE.loaded && std::chrono::duration<float, std::milli>(NOW - STORE.checkedAt).count() < FAVORITES_POLL_MS)
        return STORE.ids;

    STORE.checkedAt = NOW;

    // A MISSING file seeds; an EMPTY one does not. Unpinning the last
    // favourite is a thing the user did on purpose, and re-seeding it on the
    // next start would undo them silently. A store that is DELETED while the
    // dock runs keeps what it had rather than re-seeding underneath the user.
    std::error_code ec;
    const auto      PATH = favoritesPath();
    if (PATH.empty() || !std::filesystem::exists(PATH, ec)) {
        if (!STORE.loaded) {
            STORE.loaded = true;
            STORE.ids.assign(DEFAULT_FAVORITES.begin(), DEFAULT_FAVORITES.end());
            ++STORE.generation;
        }
        return STORE.ids;
    }

    // A file that has not moved since the last read is not re-read: the vector
    // this returns is MUTATED in place by pinAt/unpin/toggleFavorite before
    // writeFavorites() puts it back, and a reload underneath one of those would
    // drop the edit on the floor.
    const auto WRITTEN = std::filesystem::last_write_time(PATH, ec);
    if (ec || (STORE.loaded && WRITTEN == STORE.stamp))
        return STORE.ids;

    STORE.loaded = true;
    STORE.stamp  = WRITTEN;
    STORE.ids.clear();
    ++STORE.generation;

    std::ifstream file(PATH);
    std::string   line;
    while (std::getline(file, line)) {
        while (!line.empty() && (line.back() == '\r' || line.back() == ' ' || line.back() == '\t'))
            line.pop_back();
        if (!line.empty())
            STORE.ids.emplace_back(line);
    }

    return STORE.ids;
}

void writeFavorites() {
    // FIRST, and before the early return: the caller has already edited the
    // vector in place, so the list this process serves has changed whether or
    // not the file can be written. dockItems() is memoized on this number.
    ++favoritesStore().generation;

    const auto PATH = favoritesPath();
    if (PATH.empty())
        return;

    std::error_code ec;
    std::filesystem::create_directories(PATH.parent_path(), ec);

    {
        std::ofstream out(PATH, std::ios::trunc);
        for (const auto& F : favorites())
            out << F << "\n";
    }

    // Adopt the mtime of what we just wrote, or the next poll reads our own
    // output back in -- harmless in content, but it would clear and refill the
    // cache on every pin.
    auto& STORE = favoritesStore();
    STORE.stamp = std::filesystem::last_write_time(PATH, ec);
}

// ALWAYS OPEN IN AN EMPTY WORKSPACE (user, 2026-10-29: "Add an option in dock
// context menu to always spawn certain apps in an empty desktop") and ALWAYS
// OPEN IN FULLSCREEN (user, 2026-11-11). The apps, by desktop id, one per line,
// beside the favourites (`empty-desktop-apps`, `fullscreen-apps`); each read
// again only when its file moved. A missing file is an empty list.
static std::filesystem::path idListPath(const char* name) {
    const auto FAV = favoritesPath();
    return FAV.empty() ? FAV : FAV.parent_path() / name;
}

// Stored ids are compared as AppIdentity keys on both sides (StoreIds.hpp).
static std::string canonId(std::string_view id) {
    return Hyprdrive::AppIdentity::canonical(id);
}

static const std::vector<std::string>& idList(SEmptyDesktopStore& STORE, const char* name) {
    std::error_code ec;
    const auto      PATH = idListPath(name);
    if (PATH.empty() || !std::filesystem::exists(PATH, ec)) {
        STORE.ids.clear();
        STORE.present = false;
        return STORE.ids;
    }
    const auto WRITTEN = std::filesystem::last_write_time(PATH, ec);
    if (ec || (STORE.present && WRITTEN == STORE.stamp))
        return STORE.ids;
    STORE.present = true;
    STORE.stamp   = WRITTEN;
    std::ifstream file(PATH);
    STORE.ids = MenuModel::parseIdLines(file);
    return STORE.ids;
}

static void toggleIdList(SEmptyDesktopStore& STORE, const char* name, const std::string& id) {
    if (id.empty())
        return;
    const auto IDS  = Hyprdrive::AppIdentity::StoreIds::toggled(idList(STORE, name), id, canonId);
    const auto PATH = idListPath(name);
    if (PATH.empty())
        return;
    std::error_code ec;
    std::filesystem::create_directories(PATH.parent_path(), ec);
    {
        std::ofstream out(PATH, std::ios::trunc);
        out << MenuModel::serializeIds(IDS);
    }
    STORE.ids     = IDS;
    STORE.present = true;
    STORE.stamp   = std::filesystem::last_write_time(PATH, ec);
}

static SEmptyDesktopStore g_emptyDesktopStore, g_fullscreenStore, g_hideDockFsStore, g_scratchpadAppsStore;

bool opensInEmptyDesktop(const std::string& id) {
    return !id.empty() && Hyprdrive::AppIdentity::StoreIds::contains(idList(g_emptyDesktopStore, "empty-desktop-apps"), id, canonId);
}

void toggleEmptyDesktop(const std::string& id) {
    const bool ON = !opensInEmptyDesktop(id);
    toggleIdList(g_emptyDesktopStore, "empty-desktop-apps", id);
    if (ON && opensInScratchpad(id))
        toggleOpenScratchpad(id); // one place to open in, not two
}

// ALWAYS OPEN IN SCRATCHPAD (owner, fedora, 2026-12-18: "dock context menu
// feature needed: open in -> scratchpad"; the third "Always Open in" chip).
// `scratchpad-apps`, beside the others. Exclusive with Empty Workspace (two
// places to open in) and with Get Info's Never Move to Scratchpad: ticking
// one takes the app off the other.
bool opensInScratchpad(const std::string& id) {
    return !id.empty() && Hyprdrive::AppIdentity::StoreIds::contains(idList(g_scratchpadAppsStore, "scratchpad-apps"), id, canonId);
}

void toggleOpenScratchpad(const std::string& id) {
    const bool ON = !opensInScratchpad(id);
    toggleIdList(g_scratchpadAppsStore, "scratchpad-apps", id);
    if (!ON)
        return;
    if (opensInEmptyDesktop(id))
        toggleEmptyDesktop(id);
    if (neverMovesToScratchpad(id))
        toggleNeverScratchpad(id);
}

bool opensInFullscreen(const std::string& id) {
    return !id.empty() && Hyprdrive::AppIdentity::StoreIds::contains(idList(g_fullscreenStore, "fullscreen-apps"), id, canonId);
}

void toggleOpenFullscreen(const std::string& id) {
    toggleIdList(g_fullscreenStore, "fullscreen-apps", id);
}

bool hidesDockInFullscreen(const std::string& id) {
    return !id.empty() && Hyprdrive::AppIdentity::StoreIds::contains(idList(g_hideDockFsStore, "hide-dock-fullscreen-apps"), id, canonId);
}

void toggleHideDockInFullscreen(const std::string& id) {
    toggleIdList(g_hideDockFsStore, "hide-dock-fullscreen-apps", id);
    noteFullscreenCover(); // a fullscreen window of this app may be up right now
}

// ATTENTION, per app (owner, 2026-11-26), from Get Info: two more id lists
// beside the others, `attention-focus-apps` ("Focus When It Needs
// Attention") and `attention-never-apps` ("Never Ask for Attention"), one
// desktop id per line, matched by the same identity rules. Exclusive: ticking
// one takes the app off the other (AttentionModel::toggled), so both are never
// shown ticked; a hand-edited pair reads as Never (AttentionModel::decide).
static SEmptyDesktopStore g_attnFocusStore, g_attnNeverStore;

bool focusesOnAttention(const std::string& id) {
    return !id.empty() && Hyprdrive::AppIdentity::StoreIds::contains(idList(g_attnFocusStore, "attention-focus-apps"), id, canonId);
}

bool neverAsksAttention(const std::string& id) {
    return !id.empty() && Hyprdrive::AppIdentity::StoreIds::contains(idList(g_attnNeverStore, "attention-never-apps"), id, canonId);
}

void toggleAttention(const std::string& id, bool never) {
    if (id.empty())
        return;
    const Attention::SAppFlags WAS{.focus = focusesOnAttention(id), .never = neverAsksAttention(id)};
    const auto                 NOW = Attention::toggled(WAS, never);
    if (NOW.focus != WAS.focus)
        toggleIdList(g_attnFocusStore, "attention-focus-apps", id);
    if (NOW.never != WAS.never)
        toggleIdList(g_attnNeverStore, "attention-never-apps", id);
    if (WAS.never && !NOW.never)
        attentionNeverCleared(id); // its windows may take focus on a request again
}

// NEVER MOVE TO SCRATCHPAD, per app (owner, 2026-11-28: "add a toggle in 'get
// info' to never allow the window to go into scratchpad"): one more id list,
// `scratchpad-never-apps`, beside the others and matched the same way. Ticked,
// a move of the app's windows onto a scratchpad is refused (DockScratchpad.cpp).
// Private to the user (0600), like the stores that are.
static SEmptyDesktopStore g_scratchpadNeverStore;

bool neverMovesToScratchpad(const std::string& id) {
    return !id.empty() && Hyprdrive::AppIdentity::StoreIds::contains(idList(g_scratchpadNeverStore, "scratchpad-never-apps"), id, canonId);
}

void toggleNeverScratchpad(const std::string& id) {
    const bool ON = !neverMovesToScratchpad(id);
    toggleIdList(g_scratchpadNeverStore, "scratchpad-never-apps", id);
    if (ON && opensInScratchpad(id))
        toggleOpenScratchpad(id); // never in it, so not always into it either
    std::error_code ec;
    if (const auto PATH = idListPath("scratchpad-never-apps"); !PATH.empty() && std::filesystem::exists(PATH, ec))
        std::filesystem::permissions(PATH, std::filesystem::perms::owner_read | std::filesystem::perms::owner_write, ec);
}

// HIDDEN FROM THE DOCK, per app (owner, 2026-12-18: "an app blacklist in dock
// settings and dock right click context menu where it completely hides the
// app (not just in a different desktop but just never shows it)"). One more
// id list, `dock-hidden-apps`: a listed app has no icon, pinned or running,
// and its windows are no dock items (no previews, no badge, no urgent hop).
// Ticked in Get Info; shown again from the settings panel's Dock list, which
// edits the same file (the favourites' directory watch picks that up).
// Private to the user (0600), like the stores that are.
static SEmptyDesktopStore g_dockHiddenStore;

bool hiddenFromDock(const std::string& id) {
    return !id.empty() && Hyprdrive::AppIdentity::StoreIds::contains(idList(g_dockHiddenStore, "dock-hidden-apps"), id, canonId);
}

uint64_t hiddenFromDockDigest() {
    uint64_t h = 1469598103934665603ULL;
    for (const auto& I : idList(g_dockHiddenStore, "dock-hidden-apps"))
        h = (h ^ std::hash<std::string>{}(I)) * 1099511628211ULL;
    return h;
}

void toggleHiddenFromDock(const std::string& id) {
    toggleIdList(g_dockHiddenStore, "dock-hidden-apps", id);
    std::error_code ec;
    if (const auto PATH = idListPath("dock-hidden-apps"); !PATH.empty() && std::filesystem::exists(PATH, ec))
        std::filesystem::permissions(PATH, std::filesystem::perms::owner_read | std::filesystem::perms::owner_write, ec);
    for (const auto& MON : State::monitorState()->monitors())
        if (MON)
            g_pHyprRenderer->damageMonitor(MON);
}

void toggleFavorite(const std::string& id) {
    if (id.empty())
        return;

    auto& FAV = favorites();
    FAV       = Hyprdrive::AppIdentity::StoreIds::toggled(FAV, id, canonId);

    writeFavorites();
}
}

bool isFavorite(const std::string& desktopId) {
    return !desktopId.empty() && Hyprdrive::AppIdentity::StoreIds::contains(favorites(), desktopId, canonId);
}

void setFavorite(const std::string& desktopId, bool on) {
    if (!desktopId.empty() && isFavorite(desktopId) != on)
        toggleFavorite(desktopId);
}
}
