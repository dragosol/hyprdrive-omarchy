#!/usr/bin/env bash
# Install Hyprdrive on Omarchy: the .so, the Lua fragments, and a require()
# from ~/.config/hypr/hyprland.lua.
#
# Appearance is not installed. The plugin reads Hyprland's live theme values
# (borders, rounding, blur, shadows); Omarchy already writes those on
# `omarchy theme set` and reloads the compositor.
#
#   scripts/install-fragments.sh            live install
#   scripts/install-fragments.sh DIR        fragments only, for tests
set -eu
ROOT=$(cd "$(dirname "$0")/.." && pwd)
# The checkout this install is of. `hyprdrive update` installs from an export
# of the checkout's commit (a scratch directory, removed after) and names the
# checkout here: install.json records it as the source, and the marketplace
# test below compares it. Every file is taken from ROOT, and nothing in the
# checkout is run (marketplace review, 2026-12-04): the helpers this install
# runs, binds and links are copies installed from ROOT (see INSTALLED HELPERS).
CHECKOUT=${HYPRDRIVE_CHECKOUT:-$ROOT}
# $XDG_CONFIG_HOME, as the loader, the binds, the panel copy and uninstall
# already did (review, 2026-11-09): with it set, these landed in ~/.config,
# where nothing loaded them, and uninstall then missed them.
CONFIG=${XDG_CONFIG_HOME:-$HOME/.config}
DEST=${1:-$CONFIG/hypr/hyprdrive}
SRC=$ROOT/config/hyprdrive
LOADER_SRC=$ROOT/config/hyprdrive.lua
LOADER_DEST=$CONFIG/hypr/hyprdrive.lua
HYPRLAND_LUA=$CONFIG/hypr/hyprland.lua
LIBDIR=$HOME/.local/lib/hyprdrive

[ -d "$SRC" ] || { echo "install-fragments: no $SRC" >&2; exit 1; }
mkdir -p "$DEST"

for f in "$SRC"/*.lua; do
    python3 "$ROOT/scripts/fragment.py" write "$DEST/$(basename "$f")" < "$f"
done

echo "fragments installed in $DEST"

if [ $# -gt 0 ]; then
    echo "loader, plugin copy, and hyprland.lua skipped (explicit DEST)"
    exit 0
fi

install -Dm644 "$LOADER_SRC" "$LOADER_DEST"
echo "loader: $LOADER_DEST"

# THE PLUGIN GOES IN FIRST, AND IN ONE STEP. The require line below makes
# Hyprland reload its config and load the plugin at once, so the file it loads
# has to be complete by then: a first install that added the line before this
# copy had Hyprland open a half-written hyprdrive.so and crash (issue #14).
# Written beside the target and renamed over it, so the path never names a
# partial file, and a loaded plugin keeps the file it mapped.
if [ -f "$ROOT/hyprdrive.so" ]; then
    mkdir -p "$LIBDIR"
    TMP_SO=$LIBDIR/.hyprdrive.so.$$
    install -m755 "$ROOT/hyprdrive.so" "$TMP_SO"
    # Same rule as the Makefile: the installed copy carries no debug information
    # unless KEEP_DEBUG is set.
    if [ -z "${KEEP_DEBUG:-}" ] && command -v strip >/dev/null 2>&1; then
        strip --strip-debug "$TMP_SO"
    fi
    mv -f "$TMP_SO" "$LIBDIR/hyprdrive.so"
    echo "plugin: $LIBDIR/hyprdrive.so"
else
    echo "install-fragments: no hyprdrive.so -- run make all first, then re-run this" >&2
fi

# THE INPUT-METHOD HELPER (src/core/Ime.hpp), beside the .so too: the plugin
# starts it while one of its text fields is up and an input method is running.
# Renamed into place, as the plugin is: a running helper keeps its old file.
if [ -f "$ROOT/.build/hyprdrive-ime" ]; then
    mkdir -p "$LIBDIR"
    TMP_IME=$LIBDIR/.hyprdrive-ime.$$
    install -m755 "$ROOT/.build/hyprdrive-ime" "$TMP_IME"
    if [ -z "${KEEP_DEBUG:-}" ] && command -v strip >/dev/null 2>&1; then
        strip --strip-debug "$TMP_IME"
    fi
    mv -f "$TMP_IME" "$LIBDIR/hyprdrive-ime"
    echo "input methods: $LIBDIR/hyprdrive-ime (Settings > General > Use your input method)"
else
    echo "install-fragments: no .build/hyprdrive-ime -- run make all first for input methods in Hyprdrive's fields" >&2
fi

if [ -f "$HYPRLAND_LUA" ]; then
    if grep -q 'require("hypr.hyprdrive")' "$HYPRLAND_LUA" || grep -q "require('hypr.hyprdrive')" "$HYPRLAND_LUA"; then
        echo "hyprland.lua already requires hypr.hyprdrive"
    else
        cat >> "$HYPRLAND_LUA" <<'LUA'

-- Hyprdrive (overview + dock). Fragments live in hypr/hyprdrive/.
require("hypr.hyprdrive")
LUA
        echo "added require(\"hypr.hyprdrive\") to $HYPRLAND_LUA"
    fi
else
    echo "install-fragments: no $HYPRLAND_LUA -- add: require(\"hypr.hyprdrive\")" >&2
fi

PLUGIN_SRC=$ROOT/ui
PLUGIN_DEST=${XDG_CONFIG_HOME:-$HOME/.config}/omarchy/plugins/dragos.hyprdrive
# INSTALLED FROM THE MARKETPLACE: `omarchy plugin add` cloned this very
# repository into $PLUGIN_DEST, and its root manifest.json points the shell at
# ui/Panel.qml. The panel is already installed -- it IS this
# checkout -- and copying ui/ over the clone's root would dirty it
# and break `omarchy plugin update`.
MARKETPLACE=0
if [ -d "$PLUGIN_DEST" ] && [ "$(cd "$PLUGIN_DEST" && pwd -P)" = "$(cd "$CHECKOUT" && pwd -P)" ]; then
    MARKETPLACE=1
fi
if [ "$MARKETPLACE" = 1 ]; then
    echo "omarchy plugin: $PLUGIN_DEST is this checkout (marketplace install) -- panel already in place"
elif [ -d "$PLUGIN_SRC" ]; then
    # The Omarchy shell watches this directory with inotify and re-initialises
    # EVERY installed plugin whenever a loadable source (manifest.json, *.qml,
    # *.js) is written. Three of the files below are loadable, and they land
    # within ~2ms of each other, well inside the shell's 150ms reload debounce
    # -- so the shell reloads against a half-copied plugin, and that reload
    # spawns ~500 processes (measured). Pause the watcher across the copy and
    # fire exactly one reload once everything is in place.
    # See omacom/omarchy#12601 and #11923.
    RELOAD_PAUSE=$(command -v omarchy-plugin-reload-pause || true)
    if [ -n "$RELOAD_PAUSE" ]; then
        "$RELOAD_PAUSE" on >/dev/null
        trap '"$RELOAD_PAUSE" off >/dev/null 2>&1 || true' EXIT INT TERM
    fi

    mkdir -p "$PLUGIN_DEST/bin"
    # ONE MANIFEST: the marketplace refuses a repository with a second
    # manifest.json near the top, so the copied panel's is generated from the
    # root one, with the entry point moved to where Panel.qml lands here.
    python3 - "$ROOT/manifest.json" "$PLUGIN_DEST/manifest.json" <<'PY'
import json, os, sys
m = json.load(open(sys.argv[1]))
m["entryPoints"] = {k: v.split("/")[-1] for k, v in m.get("entryPoints", {}).items()}
text = json.dumps(m, indent=2, ensure_ascii=False) + "\n"
# Unchanged, untouched: a rewrite is a plugin reload in the shell for nothing.
try:
    if open(sys.argv[2]).read() == text:
        sys.exit(0)
except OSError:
    pass
# Atomic (review, 2026-11-09): the shell reads this manifest whenever it likes.
tmp = sys.argv[2] + ".tmp"
with open(tmp, "w") as fh:
    fh.write(text)
os.replace(tmp, sys.argv[2])
PY
    # -C: a file whose content did not change keeps its time, so a reinstall
    # of the same panel does not read as a newer one (hdpanel shell-stale).
    install -C -Dm644 "$PLUGIN_SRC/Panel.qml" "$PLUGIN_DEST/Panel.qml"
    install -C -Dm644 "$PLUGIN_SRC/HyprdrivePanel.qml" "$PLUGIN_DEST/HyprdrivePanel.qml"
    install -C -Dm644 "$PLUGIN_SRC/Schema.js" "$PLUGIN_DEST/Schema.js"
    install -C -Dm644 "$PLUGIN_SRC/Model.js" "$PLUGIN_DEST/Model.js"
    install -C -Dm644 "$PLUGIN_SRC/README.md" "$PLUGIN_DEST/README.md"
    install -C -Dm644 "$PLUGIN_SRC/hyprdrive-icon.png" "$PLUGIN_DEST/hyprdrive-icon.png"
    install -C -Dm755 "$PLUGIN_SRC/bin/hdpanel" "$PLUGIN_DEST/bin/hdpanel"
    install -C -Dm755 "$PLUGIN_SRC/bin/hdicons" "$PLUGIN_DEST/bin/hdicons"
    install -C -Dm755 "$PLUGIN_SRC/bin/hyprdrive" "$PLUGIN_DEST/bin/hyprdrive"
    # Super+L's layout cycle while the panel's Mosaic switch is on; 40-panel.lua
    # binds it by this path (hdpanel's LAYOUT_CYCLE, beside hdpanel itself).
    install -C -Dm755 "$PLUGIN_SRC/bin/hd-layout-cycle" "$PLUGIN_DEST/bin/hd-layout-cycle"
    echo "omarchy plugin: $PLUGIN_DEST"

    if [ -n "$RELOAD_PAUSE" ]; then
        "$RELOAD_PAUSE" off >/dev/null
        trap - EXIT INT TERM
        # Everything is on disk now: one deliberate reload instead of a
        # mid-copy one. Skipped if the shell is not running.
        if pgrep -x quickshell >/dev/null 2>&1; then
            touch "$PLUGIN_DEST/manifest.json"
            echo "shell reload: 1 (watcher paused during copy)"
        fi
    fi
fi

# INSTALLED HELPERS (marketplace review, 2026-12-04: the install ran hdpanel
# from the live checkout, so a concurrent checkout could run another revision
# and rewrite the keybindings). hdpanel, hd-layout-cycle and the hyprdrive CLI
# are copied from ROOT -- an update's export of the commit it built -- into
# $LIBDIR, and what this install runs, binds and links is those copies: none
# of it is in the checkout, and none of it goes with the export. Renamed into
# place, as the plugin is: a running one keeps the file it opened.
mkdir -p "$LIBDIR"
for f in hdpanel hd-layout-cycle hyprdrive; do
    install -m755 "$ROOT/ui/bin/$f" "$LIBDIR/.$f.$$"
    mv -f "$LIBDIR/.$f.$$" "$LIBDIR/$f"
done

# `hyprdrive update` on PATH: the copy in $LIBDIR, and install.json -- the
# version, this checkout, and the Hyprland minor it is built for
# (HYPRLAND_VERSION: its release line) -- for it to read. It finds the
# checkout to update from there (its source), never by where it is.
mkdir -p "$HOME/.local/bin"
ln -sfn "$LIBDIR/hyprdrive" "$HOME/.local/bin/hyprdrive"
echo "cli: $HOME/.local/bin/hyprdrive -> $LIBDIR/hyprdrive (hyprdrive update)"
python3 - "$ROOT" "$HOME/.local" "$CHECKOUT" <<'PY'
import json, os, pathlib, sys
root, prefix, checkout = sys.argv[1:4]
state = pathlib.Path(os.environ.get("XDG_STATE_HOME") or pathlib.Path.home() / ".local/state") / "hyprdrive"
state.mkdir(parents=True, exist_ok=True)
version = json.loads((pathlib.Path(root) / "manifest.json").read_text()).get("version", "")
record = {"version": version, "source": checkout, "prefix": prefix}
try:
    record["hyprland"] = (pathlib.Path(root) / "HYPRLAND_VERSION").read_text().strip()
except OSError:
    pass
tmp = state / "install.json.tmp"
tmp.write_text(json.dumps(record) + "\n")
tmp.replace(state / "install.json")
PY

# A PANEL OLDER THAN ITS FILES (user, 2026-11-10: "the setting is not
# visible"). The Omarchy shell compiles the settings panel once and keeps it:
# its plugin reload on the copy above rebuilds from that old copy
# (omacom/omarchy#6981), so a new panel shows only after the shell restarts.
# Restart it now when it started before the panel's QML/JS last changed, with
# Omarchy's own omarchy-restart-shell (it refuses while the session is locked).
# `hyprdrive update` sets HYPRDRIVE_SHELL_RESTART=0 and restarts it after the
# plugin reload instead, so the new panel and the new plugin start together.
#
# hdpanel is the copy installed from ROOT: in $LIBDIR for a marketplace
# install, never the checkout's (above), else the copied panel's. It is told
# where the panel the shell loads is (HYPRDRIVE_UI_DIR: for shell-stale, which
# only reads its QML/JS times) and what Super+L binds (HYPRDRIVE_LAYOUT_CYCLE:
# the hd-layout-cycle installed beside it).
if [ "$MARKETPLACE" = 1 ]; then
    PANEL_CTL=$LIBDIR/hdpanel
    PANEL_UI=$CHECKOUT/ui
    PANEL_CYCLE=$LIBDIR/hd-layout-cycle
else
    PANEL_CTL=$PLUGIN_DEST/bin/hdpanel
    PANEL_UI=$PLUGIN_DEST
    PANEL_CYCLE=$PLUGIN_DEST/bin/hd-layout-cycle
fi
# Passed to hdpanel alone, never exported: omarchy-restart-shell below starts
# the shell from this environment.
panel_ctl() {
    HYPRDRIVE_UI_DIR=$PANEL_UI HYPRDRIVE_LAYOUT_CYCLE=$PANEL_CYCLE "$PANEL_CTL" "$@"
}
# This version's 40-panel.lua, from the settings already saved (hdpanel
# refresh, which changes none of them): a switch a release turns on by default
# -- Super+D's show desktop -- is bound without a visit to them.
if [ -x "$PANEL_CTL" ]; then
    if panel_ctl refresh >/dev/null 2>&1; then
        echo "keybinds: 40-panel.lua rewritten from your settings (show desktop on Super+D unless you turned it off)"
    else
        echo "keybinds: could not rewrite 40-panel.lua (hdpanel refresh failed)" >&2
    fi
fi
if [ "${HYPRDRIVE_SHELL_RESTART:-1}" != 0 ] && [ -x "$PANEL_CTL" ] &&
   command -v omarchy-restart-shell >/dev/null 2>&1 && why=$(panel_ctl shell-stale); then
    echo "shell restart: $why"
    if omarchy-restart-shell; then
        echo "shell restart: done -- the settings panel is the new one"
    else
        echo "shell restart: not done (see above); run omarchy-restart-shell to see the new settings" >&2
    fi
fi
