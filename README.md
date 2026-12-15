# Hyprdrive for Omarchy

A mission-control overview, a full dock with stacks, and Mosaic, a hybrid
layout, for [Hyprland](https://hyprland.org) on [Omarchy](https://omarchy.org/).
Everything is set from a settings panel in Omarchy's own bar, and it follows
your Omarchy theme instead of shipping one of its own.

![Tap Super: every window on every desktop, in one overview](https://hyprdrive.shastasia.com/readme/overview.gif)

[Website](https://hyprdrive.shastasia.com) ·
[Demo film on YouTube](https://www.youtube.com/watch?v=RRkIViQvAOY) ·
[Releases](https://github.com/dragosol/hyprdrive-omarchy/releases)

> Built against Hyprland **0.57.2**. This branch (`hyprland-0.57`) is the port
> to Hyprland 0.57; so far it has been tested only in a headless test rig (the
> behaviour gates), not yet in a real session on real hardware. For Hyprland
> 0.56 (Omarchy 4) use the `new-release` branch.

## What it does

**Overview** (tap Super):

- Mission-control grid of real compositor-rendered windows.
- Type-to-search: installed apps, open windows, and GNOME search providers.

  ![Just start typing: apps, windows and files in one search](https://hyprdrive.shastasia.com/readme/search.gif)

- **Input methods** (`general:input_method`, on by default): with fcitx5, ibus
  or another input method running, the search field, a dock menu's filter and
  Rename and the stack pane type through it as any app's field does: the
  composition shows underlined in the field, the candidate window sits under
  the caret, and Enter, Escape and the arrows do what they always do once
  nothing is being composed. With no input method running nothing changes.
  Needs the `hyprdrive-ime` helper that `make install` puts beside the plugin.

- **Power and session actions** (`search:power_actions`, on by default): type
  lock, log out, restart, shut down or hibernate and that action comes up, run
  with Omarchy's own command (`omarchy-system-lock`, `omarchy-system logout`,
  `reboot`, `shutdown`) or systemctl / loginctl where there is none. All but
  Lock ask for a second Enter first. Lock comes up only where something can
  lock this session: Omarchy's command, hyprlock, or `loginctl lock-session`
  while an idle daemon of yours (hypridle, swayidle) is there to answer it.

- Workspace strip. Drag a tile onto a strip cell and the window teleports there,
  including an empty desktop, to give it one of its own.

  ![Drag a window to a new desktop](https://hyprdrive.shastasia.com/readme/new-desktop.gif)

  Hold Super over the strip and, when there are empty desktops between the
  others, a **Clean Up Empty Desktops** button appears under it, by the
  pointer. Click it and the desktops with windows close ranks on that monitor
  (`strip_cleanup_button`, on by default).
  On an empty desktop it works too: it moves you to the nearest desktop with
  windows and removes the empty one with the rest
  (`strip_cleanup_takes_current`, on by default).

  **Right-click a desktop** in the strip for its menu (the dock's menu, opened
  there): Move Left / Move Right, New Desktop After This, Move Windows to
  another desktop (or a new empty one), its Layout (Dwindle, Scrolling, Mosaic
  while Mosaic is on), Remove This Desktop for an empty one, Clear Empty
  Desktops, and Close All Windows, which asks again first. Right-dragging a
  desktop still moves it.

- With Omarchy's bar set to no background and dark text, the bar's text and
  icons turn light while the overview's dark backdrop is behind it, fading with
  the overview (`light_bar_text`, on by default; other bars are left as they are).

- Scroll-wheel workspace stepping, trackpad follow, keyboard navigation.
- Several monitors act as one: the overview opens and closes on all of them,
  and Tab walks search -> each monitor's grid (or strip -> grid on each
  monitor when no results are up). Picking a window moves the cursor into it
  and releases a game's pointer lock.
- On a scrolling-layout desktop, the 3-finger swipe scrolls its windows first
  and carries on into the next/previous desktop past either end (4 fingers
  still jump desktops directly).
- Super/Alt/Ctrl+click a dock app that is not running (or "Open in Empty
  Workspace" in its menu) opens it on an empty desktop.
- **Window order** (`overview_tile_order`): tiles go by last used (the
  default), by the order the windows were opened, or laid out to match where
  the windows sit on the desktop. The order holds still while the overview is
  open.
- **Sized to the screen** (`ui_scale`, `1` by default; `auto` to turn it on): the search
  bar, its results and the desktop strip take the same share of a laptop screen as of a
  4K one, so the windows keep the room. Text and click targets shrink by a
  tenth at most. A number from 0.5 to 1 picks one size for every monitor; `1`,
  the default, is the full size everywhere.
- **Right-click a window in the overview** (`overview:tile_menu`, on by
  default), or press the Menu key or Shift+F10 on the selected one: Go to
  Window, Move to Desktop (any other desktop, or a new one), Move to
  Scratchpad, Fullscreen, Float or Tile, Minimize, Get Info and Close Window.
  A right drag on a window still resizes it.
- **Right-click a search result** (or press the Menu key or Shift+F10 on the
  selected one) for what it can do: Open and its other actions (New Window,
  Quick Look, Show in File Manager, Copy Path, Add to Dock, Move Window to This
  Desktop, Close Window), **Suggest First for "what you typed"** -- it comes
  first for that, and for what you type on from it, with a pin on its row --
  **Never Show This**, Never Show a whole kind of suggestion (AI agents, the
  calculator, Define and Translate, web search), and Copy Name.
- **Search tags** (`search:tags`, on by default): a result's right-click menu
  has **Add Tag…** -- type one or more words (commas or spaces between them),
  Enter -- and typing a tag later lists that result even when its name does
  not match, a little below the results whose names start with what you
  typed, with "tag: work" beside it. **Remove Tag** rows take them off again.
  Tags work for apps, files and folders, and the system menu's entries; they
  live with the pins in `~/.local/state/hyprdrive/search`. Off, the tags are
  kept but unused.
- **Search learns** (`search:learn`, off by default; turn it on in Settings > Search): run a result that was
  not first for what you typed, twice, and it comes first for that. A pin
  beats what was learned; Never Show beats both. Unused for 60 days, a lesson
  is forgotten. Only searches are learned: a `/agent` command, a pick of an
  agent row, and anything longer than three words or 32 bytes (text the AI
  agents are offered as a prompt) are never kept. The pins, hidden results and lessons live in
  `~/.local/state/hyprdrive/search` (private to you), and the settings
  panel's Search section lists them, with a way to undo each and to forget
  everything learned.
- **Search results text size** (`search:results_text_size`): small, default,
  large, larger, or custom with a slider from 80% to 150%
  (`search:results_text_scale`). It sizes the results under the search bar --
  their headings, rows and the preview -- and not the bar itself, on top of
  General's Text size. The rows grow with the text, so a larger size shows
  fewer results at once.
- **Keys act on what you point at:** Super+F, Super+T and the other window
  shortcuts act on the hovered tile, and on a hovered window preview in the
  dock.
- **Smooth frames** (Hyprdrive panel -> Textures, `smooth_frames`): lets
  Hyprland render ahead when the GPU runs late, so animations drop a refresh
  instead of halving the frame rate. hyprdrive suggests it once if the overview
  keeps dropping frames.

**Dock**:

- Dash-to-Dock behaviour counted over the desktop you are on: launch, focus,
  cycle, whole-app minimize/restore, favorites, running dots, badges, autohide.
- Minimize/restore flies into the icon, motion-blurred (`dock:minimize_motion_blur`). Hover an icon for live window previews.
- Windows the layout moves or resizes (retiles, the scrolling tape, opening, the scratchpad) are motion-blurred too (`layout_motion_blur`).
- With autohide off, tiled windows under the dock shorten to clear it (`dock:windows_make_room`).
- **Out of the way of fullscreen apps:** by default the dock keeps away from
  fullscreen games and the screensaver, and it never takes the keyboard or the
  mouse from a game. Settings > Dock > Visibility has "Hide dock over all
  fullscreen windows" (`dock:hide_over_fullscreen`, off) and "Keep it away
  from games and the screensaver" (`dock:hide_over_games`, on). For one app,
  right-click its icon > Get Info > Hide Dock in Fullscreen.
- **Attention, per app:** right-click an app > Get Info > "Focus When It Needs
  Attention" brings its window up as soon as it asks for attention; "Never Ask
  for Attention" ignores its requests (no jump, no "Needs attention", no focus).
  Ticking one clears the other; both are off by default.
- **Never Move to Scratchpad:** right-click an app > Get Info > "Never Move to
  Scratchpad" keeps its windows out of every scratchpad: a move there (Super+Alt+S,
  a dispatcher, a drop) is refused and the window stays where it is. Off by default.
- **Open maximized or fullscreen:** an app's right-click menu can open it
  maximized, fullscreen, or always in fullscreen. Window previews have their
  own right-click menu and a close button.
- **Type to filter a right-click menu:** with it open, typing narrows its
  windows and options; arrows and Return pick, Esc clears the filter, then
  closes (`dock:menu_filter`, on by default). With several windows open, each
  window row has its own Maximize and Fullscreen buttons.
- Stacks, macOS style: a pinned folder shows its 4 newest files as a pile;
  click it and they fan out, or it opens as a searchable pane when the fan
  would not fit. Space previews the hovered item (GNOME Sushi, or Omarchy's
  Folio where Sushi is not installed: `quick_look_app`); the preview grows out
  of the item and back into it and never takes the focus or the pointer, so
  hover the next one and press Space again (`quick_look_from_item`,
  `quick_look_keeps_pointer`, both on). Arrows and Enter work, and the right-click menu has recent items, sort, Display as
  Stack/Folder, View as Grid, Rename in Dock, Trash actions and Remove from
  Dock. Downloads is pinned on first run; drag stacks to reorder them. Drop
  files from any file manager onto a stack to move them in (copied across
  drives, never overwriting) or onto Trash to trash them; drag a folder onto
  the dock and it parts to make room -- let go to pin it there. Trash and
  empty stacks use hyprdrive's own artwork (`dock:builtin_icons = false` for
  the icon theme's). Files drag out of a fan into any app as a real drag;
  images, videos and PDFs show real previews; a download in progress shows a
  bar, and a stack bounces when something new arrives (a hidden dock peeks the
  pile up from the edge). The
  store is `~/.local/state/hyprdrive/stacks`; removing a stack never touches
  the folder.

  ![A Downloads stack fanning out, with a Space preview](https://hyprdrive.shastasia.com/readme/stacks.gif)

**Mosaic** (experimental): a third layout beside Dwindle and Scrolling, after
GNOME's planned Mosaic. Windows keep their own size and gather in a cluster in
the middle of the screen, every window leaning toward the centre. Opening a
window never resizes the others: only the newcomer may come in smaller. When
the windows no longer fit, the desktop tiles them dwindle-style (a new window
splits the focused one), and it goes back to the mosaic -- every window at the
size it had -- once they fit again, by closing windows or shrinking one.
Turn it on in the panel's Mosaic section, then Super+L cycles Dwindle ->
Scrolling -> Mosaic, and Super+arrows move the focus between mosaic windows.
Drag a window's corner to resize it: the others hold still while you drag,
and the window grows only as far as an arrangement can fit everyone at their
size -- push past that and the desktop darkens; let go there to tile. A window
that opens floating joins the mosaic (dialogs stay afloat), and an app closed
at a size you like reopens at that size. Best on large displays.

**Stack windows in columns** (off by default; panel -> Mosaic,
`mosaic:stack_columns`): Super+drag a window and hold it above or below another
for a second and a half (`mosaic:stack_hold_ms`). The two light up a little
more every moment of the hold (`mosaic:stack_warmup`), then as a group; let go
and they stack in one column, which the mosaic places like one window. It works
on the zoomed-out canvas too. Move away before letting go to cancel, and drag a
window out of the column to unstack it.

**Infinite canvas** (off by default; panel -> Mosaic): instead of tiling when
the windows no longer fit, they keep their sizes and spill past the screen,
still one tight mosaic cluster, onto a canvas you pan across. Turning it off
puts the desktop straight back in the mosaic (or its tiles). Focusing a window
off screen, or clicking one, pans it into view on its own curve (the house curve
by default, no bounce; panel -> Animation), centred, keeping the window you came from and a sliver of its
neighbours in view where there is room; the pointer moves with the canvas, so it
stays on the same window. All directions (the default) grows the canvas down
as well as across; Horizontal is one strip: swipe sideways
with three fingers, or Super+scroll, to pan, and past the first or last window
the same gesture switches desktops. Holding Super and moving the pointer
either zooms out to every window (the default) or pans (All directions: its
place on the screen is your place on the canvas). Zoomed out, hovering a window
focuses it and letting go of Super zooms back in on it. Zoomed out, drag a
window to move it, drag its corner or edge or right-drag anywhere on it to
resize it, and your screenshot key (Print, or a trackpad press bound to it)
shoots the zoomed-out view. With that choice,
hovering a window on the canvas also pans it into view.
Super+drag drops a window where you let go; push against the screen's edge while
dragging to pan. The overview's desktop strip shows the whole canvas zoomed out.

**Desktops and fullscreen**:

- **Fullscreen gets its own desktop:** a window that goes fullscreen from a
  desktop it shares moves to a desktop of its own beside it, and comes home
  when it leaves fullscreen or closes. Moving a window onto a desktop with a
  fullscreen app takes that app out of fullscreen. A plugin reload keeps
  fullscreen windows fullscreen.
- **Fullscreen and the scratchpad:** a fullscreen window put in a scratchpad
  that holds other windows becomes a window there. Made fullscreen in such a
  scratchpad, it leaves it for a desktop of its own: the empty desktop nearest
  yours, or a new one right after yours (`general:scratchpad_fullscreen_desktop`,
  on).
- **Super closes the scratchpad:** pressing Super with a scratchpad up hides
  it, with its close animation, as the overview opens; a scratchpad opened
  from the overview hides as Super closes the overview
  (`general:scratchpad_close_with_overview`, on).
- **No stray empty desktops:** when monitors, scale or layout change, the empty
  desktops in between are removed and the later ones move down.
- **Wine, Proton and Steam** windows show their real name and icon.

**Hot corner** (off by default; panel -> Overview): rest the pointer in a screen
corner to open the overview, and again to close it, with an optional ripple.

**Switch to the last window** (off by default; panel -> Keybinds): Alt+Tab goes
back to the window you were in before this one, on whichever desktop it is, and
a second press comes back. Off, Omarchy's Alt+Tab stays.

**Hold to swap** (panel -> Overview): in the overview, drag a window over another
and hold it there; let go and the two trade places.

**Dock icons** (settings panel -> Icons): give any app on the dock a different
icon. Pick an app, then search your icon theme, folders of your own (a
downloaded icon pack, say) or, if you switch it on, the
[selfh.st](https://selfh.st/icons) collection of about 3,000 app logos. The
picture is copied into `~/.local/share/hyprdrive/icons`, so tidying the folder
later does not take the dock's icon with it. Reset, or Restore defaults for
every app, puts the app's own icon back. The Trash has its own group with one
icon per state -- empty or full, on a dark dock or a light one -- and the dock
shows whichever matches. The choices are kept in
`~/.local/state/hyprdrive/icons`, one `desktop-id<TAB>icon` per line.

**Settings panel** (`dragos.hyprdrive`, in Omarchy's bar): every option in one
place -- one animation curve and speed for everything, per-animation motion
blur, a trackpad gesture editor, dock and overview options, Mosaic, and
performance and AC/battery profiles. "Send feedback" at the bottom opens a short
GitHub form with your version filled in. The same keys are plain Lua fragments
in `~/.config/hypr/hyprdrive/` if you would rather edit files.

**The bar button** is Hyprdrive's tray icon: click it to open and close the
settings; right-click it for Settings..., Open Overview, Check for Updates...,
About Hyprdrive (the version) and Quit Tray Icon. Quit hides the button until
you turn **Settings > General > Show tray icon** back on (on by default); with
it hidden, `omarchy shell dragos.hyprdrive open` opens the settings.

**Search tools** (opt-in, see below):

- `define <word>` turns the results panel into a dictionary (Wiktionary).
- `tr <lang> <text>` / `tr en:fr <text>` / `translate <text>` turns it into a
  translator (MyMemory, or your own LibreTranslate). Enter copies a result.

`SUPER+SPACE` stays the Omarchy menu. `SUPER+1..0` stay workspace focus. A Super
*tap* (press and release, no other key) toggles the overview.

**Omarchy's own dock and gestures** (Omarchy 4.6+): while Hyprdrive is loaded,
Omarchy's touchpad gestures are turned off, so the swipes are Hyprdrive's
alone (`gestures:omarchy_gestures`, off by default; read as Hyprland loads its
config). Omarchy's dock is turned off too (`dock:omarchy_dock`, off by
default), through `omarchy plugin disable omarchy.dock`. It comes back when
Hyprdrive is unloaded (`hyprdrive disable`) or removed (`make uninstall`). A
dock you turned off yourself stays off.

## Theming

![Change the Omarchy theme and Hyprdrive follows](https://hyprdrive.shastasia.com/readme/themes.gif)

Appearance is Hyprland's. The plugin does not ship colours, rounding, or blur of
its own. Unset plugin keys (alpha 0 / `-1`) read the compositor's live values,
and every surface goes through the accessors in `Config.hpp`:

| what you see | Hyprland key | accessor |
| --- | --- | --- |
| selection, hover, running dots | `general:col.active_border` | `highlightColor()` |
| overview cards | `decoration:rounding` | `themeRounding()` |
| dock pill and dock highlights | `plugin:hyprdrive:dock:corner_radius` (24) | `dockCornerRadius()` |
| dock / overview frost | `decoration:blur:*` | `-1` follow |
| workspace-card shadows | `decoration:shadow:*` | `-1` follow |
| dock / search / strip / results fill | Omarchy terminal background (`colors.toml`), else `misc:background_color` | `dockBackgroundColor()` |

Omarchy already writes the border colour from the theme accent and reloads
Hyprland on `omarchy theme set`. Squared windows (`decoration:rounding = 0`)
stay squared in the overview; the dock keeps its original Dash-to-Dock pill
radius of 24, including hover and selection highlights. Blur off means frost
off — that is inheritance, not a missing feature.

Do not pin `plugin:hyprdrive:col_highlight` (or dock colours) in a fragment
unless you want that value frozen across theme changes.

## Install

Install the **latest release**, not the tip of the branch: the branch can be
ahead of the last release with work that has not been released yet. Each release
is a tag ([Releases](https://github.com/dragosol/hyprdrive-omarchy/releases)),
and the commands below check out the newest one.

Each Hyprland version has its own branch and release tags, and the build stops
if the branch does not match the Hyprland you have:

| Hyprland | Branch          | Release tags  |
|----------|-----------------|---------------|
| 0.56     | `new-release`   | `vX.Y.Z`      |
| 0.57     | `hyprland-0.57` | `vX.Y.Z-hl57` |

The plugin is compiled against the Hyprland on your machine (the headers come
with the `hyprland` package), so it is built locally rather than downloaded.

**Needs:** Omarchy on Hyprland 0.56 or 0.57, and the build tools (`base-devel`, `pkgconf`;
everything else it links against ships with Omarchy). Optional: `ffmpeg` for the
search easter egg, GNOME Sushi (or Omarchy's Folio) for Space-to-preview.

### From the Omarchy plugin marketplace

The marketplace installs the settings panel; the compositor plugin is then built
from the commit that checkout has -- this is the manual step.

```bash
omarchy plugin add https://github.com/dragosol/hyprdrive-omarchy
~/.config/omarchy/plugins/dragos.hyprdrive/ui/bin/hyprdrive install
```

`ui/bin/hyprdrive install` builds exactly the commit checked out there, from a
fresh export of it (`git archive` into a new directory under
`~/.cache/hyprdrive`, removed after: the same build `hyprdrive update` makes),
never in the folder itself, so no file in it that is not part of that commit is
compiled. It asks first, installs, and offers to load the plugin (or log out and
back in).

Enable the panel with `omarchy plugin enable dragos.hyprdrive` (or answer yes when
`plugin add` asks). If the build stops because the checkout is for another
Hyprland version, check out the branch it names (on Hyprland 0.56:
`git fetch origin && git checkout new-release`) and run it again. To update:
`hyprdrive update` (below), or `omarchy plugin update dragos.hyprdrive` and then
the same `ui/bin/hyprdrive install` in that folder again.

### From source

```bash
git clone https://github.com/dragosol/hyprdrive-omarchy.git ~/Projects/hyprdrive-omarchy
cd ~/Projects/hyprdrive-omarchy
git checkout "$(git tag --list 'v*-hl57' --sort=-v:refname | head -1)"   # the latest release for Hyprland 0.57
# Hyprland 0.56: git checkout "$(git tag --list 'v*' --sort=-v:refname | grep -v -- -hl57 | head -1)"
ui/bin/hyprdrive install   # builds the commit checked out, from a fresh export; offers to load it
```

### Update to the latest release

`hyprdrive update` does all of this for you. It says which version the
marketplace approved and whether a newer one is still waiting for approval, and
asks before changing anything: `hyprdrive update --approved` installs the
approved version, `hyprdrive update --github` the newest release without
waiting. The settings panel shows **Update available!** beside the version when
there is one. Click it for the same choices; it can copy the command for the
approved version or install the newest one in your terminal. After a Hyprland
upgrade (0.56 to 0.57, or back) it installs the newest release of the matching
branch.

By hand:

```bash
cd ~/Projects/hyprdrive-omarchy
git fetch --tags
git checkout "$(git tag --list 'v*-hl57' --sort=-v:refname | head -1)"   # Hyprland 0.57
# Hyprland 0.56: git checkout "$(git tag --list 'v*' --sort=-v:refname | grep -v -- -hl57 | head -1)"
ui/bin/hyprdrive install   # builds, checks and installs; then offers to reload the plugin
```

It builds first, then reloads (keep your hands off the trackpad for that second):
the install replaces the plugin file without disturbing the copy that is
running, so nothing needs unloading or deleting beforehand, and a failed build
leaves you with the plugin you had. If Hyprland itself was updated since you
logged in, it does not reload: log out and back in instead, since no plugin
can be loaded into a Hyprland whose binary was replaced.

The Omarchy shell keeps running the settings panel it loaded when it started:
its own plugin reload does not pick up changed files
([omacom/omarchy#6981](https://github.com/omacom/omarchy/issues/6981)). So
`make install` restarts the shell when the panel changed, and `hyprdrive update`
and `ui/bin/hyprdrive install` do after reloading the plugin; the bar disappears
for a moment. None of them restarts it while the screen is locked: run
`omarchy restart shell` later, as after `omarchy plugin update`. A panel from
this release on also says itself when it is out of date, with a button for the
restart.

After a Hyprland update the plugin may refuse to load with `[he] Version mismatch`.
Rebuild it from scratch: `hyprdrive update --rebuild`.

## Removal

From the checkout you installed from (for a marketplace install,
`~/.config/omarchy/plugins/dragos.hyprdrive`):

```bash
make uninstall
omarchy plugin remove dragos.hyprdrive   # marketplace installs only
```

`make uninstall` removes the plugin (`~/.local/lib/hyprdrive`), the loader and the
`require("hypr.hyprdrive")` line it added to `~/.config/hypr/hyprland.lua` (a backup
is kept beside it), and a settings panel `make install` copied. The fragments in
`~/.config/hypr/hyprdrive/` are moved aside rather than deleted, because they hold
your own raw-snippet edits. Your saved state (`~/.local/state/hyprdrive`: favourites,
stacks, Mosaic sizes) is kept; delete it by hand to start fresh. Log out and back in
to unload the running plugin.

## The marketplace card

`preview.png` is built with the marketplace publishing skill's generator, from
the overview frame of the Hyprdrive film (`C00-v3t1` at 6.5 s, full 2880×1800) and the panel icon:

```bash
make_preview.py --shot overview.png --icon ui/hyprdrive-icon.png \
  --name Hypr --name2 drive --accent '#7aa2f7' \
  --tagline 'Mission control,|a real dock and|Mosaic for Omarchy.' \
  --features 'overview · dock|stacks · mosaic' --shot-width 980 --out preview.png
```

## Building from a checkout

For development, on whatever is checked out:

```bash
make install
```

This builds the working tree as it is, edits and untracked files included. To
install a release, use `ui/bin/hyprdrive install`, which builds the commit alone.

`make install` copies `hyprdrive.so` and `agent-run` (the helper that types an
agent prompt in, see Network use) to `~/.local/lib/hyprdrive/`, lays fragments
in `~/.config/hypr/hyprdrive/`, and adds `require("hypr.hyprdrive")` to
`~/.config/hypr/hyprland.lua` if it is not already there.

`hl.plugin.load` is parse-time only and a no-op on `hyprctl reload`, so the first
session needs the explicit `hyprctl plugin load` (or a compositor restart). After
that the fragment keeps it loaded across reboots.

Rebuilding while the plugin runs is safe: the linker and `make install` both
write a new file rather than overwriting the one the compositor has mapped, so
neither copy needs deleting first -- and deleting the installed one before a
build that then fails leaves no plugin to load at the next login.

An undefined symbol is not a link error (`-shared` never complains). `make all`
runs `scripts/symcheck.sh` for that reason. Never ship a build whose symcheck
failed.

## Network use

Apart from the settings panel's **update check** (below), Hyprdrive makes **no
network requests by default.** Three features go online, and each is off until
you turn it on. The two search tools send what you type to
a third party:

| key | sends | to |
| --- | --- | --- |
| `search:dictionary = true` | the word after `define` | `en.wiktionary.org` |
| `search:translate = true` | the text after `tr` | `api.mymemory.translated.net`, or `search:translate_endpoint` |

Set `search:translate_endpoint` to a self-hosted
[LibreTranslate](https://github.com/LibreTranslate/LibreTranslate) URL to keep
translations on your own machine. Requests run off the compositor thread via
`curl` and `jq`. Your text reaches them on standard input, never as a
command-line argument (which every local account can read in
`/proc/<pid>/cmdline`).

**Agent prompts** (`/claude fix the tests` in the search) stay off command
lines too: the prompt goes to a private file (mode 0600, in
`$XDG_RUNTIME_DIR/hyprdrive`), and `agent-run` starts the agent without it,
deletes the file, and types the prompt into the agent once its screen is up.

```lua
hl.config({ plugin = { hyprdrive = { search = { dictionary = true, translate = true } } } })
```

**selfh.st icons** (settings panel -> Icons, off by default) searches the
[selfh.st/icons](https://selfh.st/icons) collection for a dock app's new icon.
While it is on, the panel downloads the collection's index from
`cdn.jsdelivr.net` once a day and searches it on your machine, so your search
text is never sent. Previews of the matching logos load from the same CDN,
which can therefore see which logos were shown. Picking one downloads that one
SVG or PNG, refused if it is not a picture or an SVG points outside itself.
Nothing about your apps is sent. The collection is CC BY 4.0.

**The update check.** While the settings panel is open, at most once every 6
hours, `hyprdrive update --check` asks GitHub which release is newest
(`api.github.com/repos/dragosol/hyprdrive-omarchy/releases/latest`), which
version the marketplace published (its `registry.json` on
raw.githubusercontent.com: the exact commit the marketplace verified, asked
with the last ETag so an unchanged registry is not downloaded again), and
whether a newer version is under review (a search of the marketplace's open
issues, used only to show its link). The approved version comes only from the
registry, never from issue text. Installing it reads the registry again in full
first; nothing is ever installed from a cached answer. It sends
nothing about you or your machine, follows no redirects, waits at most 6
seconds and caps each answer's size. `hyprdrive update --never-check` turns it
off; `hyprdrive update --allow-check` turns it back on. Installing an update
also runs `git fetch` on your checkout.

## Configuration

All keys: **[docs/CONFIG.md](docs/CONFIG.md)** (generated from `Config.cpp`).
For example, the overview's search and strip at one size on every monitor
(`1`, the default, is full size on every screen; `"auto"` fits each screen):

```lua
hl.config({ plugin = { hyprdrive = { ui_scale = 0.8 } } })
```

Fragments in `~/.config/hypr/hyprdrive/` load in filename order. Each has a
machine-owned half and a raw-snippet block; hand edits go below `BEGIN
raw-snippet` so they survive reinstall.

```
~/.config/hypr/hyprdrive/
    00-plugin.lua     loads hyprdrive.so, defines hyprdrive_loaded()
    10-theme.lua      documents inheritance; pins nothing
    20-layout.lua     scale, layout, workspace gap; dock.hot_keys = false
    25-rules.lua      float+center the Nautilus previewer
    30-keybinds.lua   overview click submap; 3-finger swipe up; Super+scroll desktops
```

Lua's last assignment wins, so a line in the raw block overrides the generated
one above it.

### Dispatchers

| dispatcher | argument | what it does |
| --- | --- | --- |
| `overview` | `toggle`/`on`/`off`/`select` | Open, close, or commit the overview |
| `navigate` | `left`, `right`, `up`, `down` | Move the selection |
| `window` | `select`, `close`, `click` | Act on the window under the cursor |
| `minimize` | `window`, `restore` | Minimize into the dock, or restore |
| `hotkey` | `overlay`, or `1`–`10` | Dock slot (unbound here; Super+digit is workspaces, unless the panel's Keybinds section turns dock hotkeys on) |
| `desktop` | `next`, `prev` | One desktop along the focused monitor's row (`binds:scroll_desktops_stop_at_empty` / `_populated_only`; no wrap); with the overview open, its focused desktop card |
| `show_desktop` | `toggle`, `on`, `off` | Slide the desktop's windows out of view and back (Super+D) |
| `stack` | `pin`/`unpin`/`toggle`/`open` `<path>`, `view auto\|fan\|grid <path>`, `sort name\|added\|modified\|kind <path>`, `clear` | Pin and configure dock stacks |

```lua
hl.bind("SUPER + SHIFT + D", hl.plugin.hyprdrive.overview("toggle"))
hl.bind("SUPER + H", hl.plugin.hyprdrive.minimize("window"))
```

Super+scroll is `desktop` on `SUPER + mouse_down` / `mouse_up`, in place of
Omarchy's `e+1` / `e-1` (which skip empty desktops) (`binds:scroll_desktops`,
`binds:scroll_desktops_mods`). The wheel moves the row of desktops itself: one
spring carries it, so quick notches add up without a stop, scrolling back turns
it round where it is, and several desktops slide past on a fast spin, motion
blur and all. `binds:scroll_desktops_smooth`, `_ticks`, `_sticky`,
`_stop_at_empty` and `_populated_only` shape it; `animation:desktop_row_bounce`
and `animation:desktop_jump_through` are the row's two animation switches. Once
the settings panel's Keybinds section has written 40-panel.lua it owns this bind
and 30-keybinds.lua's default steps aside.

Super+D is `show_desktop`, on by default (the panel's Keybinds section turns it
off or moves it): every window on the desktop slides off the screen, each by its
nearest edge, and a second press brings them back -- at any point, even
halfway, where they turn round on the same spring. Nothing is retiled, so they
come back to the places they left; switching desktops, opening the overview or
a new window, or picking one of them in the dock brings them back too.

Super+T, Omarchy's floating toggle, tiles a window that cannot be resized -- a
Wine login, a game in a window -- at exactly its own size, centred in its tile,
and floats it again on the next press. Dwindle used to refuse such a window and
Mosaic stretched it, which a Wine program answers with a storm of resizes
(Battle.net's login flickering white). A tile smaller than the window lets it
overflow rather than squeeze it, kept on screen while its tile is. Only that
window's tile is touched: Hyprland's `misc:size_limits_tiled` would do the
overflow but also pulls every tiled window onto the screen, which piles up the
infinite canvas, so Hyprdrive leaves it off.

Tap Super is not a bind (`tap_super`, default true). Three-finger swipe up on
the trackpad is the same overview, registered as `hl.plugin.hyprdrive.gesture`
so it follows the fingers; three-finger left/right stay workspace switching.

## What this fork dropped

- Upstream's own Quickshell settings app (and its schema, slideshow, and monitor
  countdown). Settings live in the Omarchy panel above instead.
- The matugen / illogical-impulse theme-sync path unit
- Super+1..0 dock hotkeys, which collided with Omarchy workspaces

Upstream Hyprdrive remains at `dragosol/Hyprdrive`.

## License

Hyprdrive is free software under the GNU General Public License, version 3,
from version 1.9.66 on (`LICENSE`, `NOTICE.md`). Earlier versions were BSD
3-Clause and stay that way. The parts that come from Hypr Development's plugin
code, and what other people contributed before 1.9.66, keep their BSD 3-Clause notice (`LICENSE.BSD`).

You may use, study, change and share it. If you share a changed version:

- it stays under the same license, with its source;
- the settings keep the name "Hyprdrive" and the "by dragosol" signature, as
  they are;
- it says it is a modified version, and does not present your changes as mine.

If you want something this does not allow, ask: github.com/dragosol.
