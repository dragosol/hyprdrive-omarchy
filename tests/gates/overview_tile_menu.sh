#!/usr/bin/env bash
# overview_tile_menu -- a window tile's context menu in the overview (overview:tile_menu).
# Protects: the owner's request 2026-12-01 ("add context menus with useful
# options to the window tiles below the workspace strip in overview").
# Asserts (kitty fixtures ta, tb and kitty on desktop 1, tc on desktop 2; the
# gate's own XDG_STATE_HOME, so Get Info's checks never touch the rig user's):
#    1. a right click (press, release, no move) on ta's tile opens an overlay
#       menu (debug dockmenu: "menu overlay"): Go to Window, Move to Desktop,
#       Move to Scratchpad, Fullscreen, Float, Minimize, Close Window; the
#       overview stays open; ta's tile is the hovered one and the menu's
#    2. the pointer over tb's tile: ta keeps the hover while the menu is up
#    3. Escape closes the menu and leaves the overview up
#    4. a right DRAG on a tile still resizes it (its size changes) and opens
#       no menu -- the right-drag resize is kept
#    5. Float: ta floats, the overview stays; its menu now says Tile, and
#       Tile puts it back
#    6. Move to Desktop > Desktop 2: ta on 2; Move to Desktop > New Desktop:
#       tb on an empty desktop of its own
#    7. Minimize: ta minimized, the overview up (a minimized window has no
#       tile in the grid, so the menu's Show is host-tested)
#    8. Move to Scratchpad: kitty on special:scratchpad
#    9. Get Info (kitty, an app with a desktop id): the dock's Get Info view
#       opens in the menu's place ("Never Move to Scratchpad" row); ticking it,
#       kitty's tile menu then shows Move to Scratchpad greyed
#   10. the Menu key on the keyboard's tile (arrows): its menu, Go to Window
#       lit; Enter on it: the overview closes, that window focused
#   11. Fullscreen: the window fullscreen (the overview closes, as the dock's
#       Fullscreen does)
#   12. the tile's window closed by its app (hyprctl) while its menu is up:
#       the menu goes, nothing else does
#   13. Close Window: the window closes, the overview stays
#   14. overview:tile_menu = false: a right click on a tile opens nothing, the
#       Menu key on a tile opens nothing
#   15. the window moved to another desktop (hyprctl) while its menu is up:
#       Float still acts on that window
#   16. two monitors: a tile on HEADLESS-2 opens its menu there (the plate on
#       HEADLESS-2), and Minimize acts on it
#   17. (owner, 2026-12-05: "move to current desktop when available on filtered
#       windows") the grid filtered by "tc": tc's tile (desktop 2) is in it, its
#       menu has Move to Current Desktop; clicking it: tc on desktop 1, the
#       overview up; tc's menu then has no Move to Current Desktop (and step 1's
#       ta, on the desktop shown, never had one)
# Control (--control): overview:tile_menu = false from the start -- 1, 5-13
#   and 17 fail (no menu). Recorded 2026-12-01 on feat/ime: control FAILS as it must.
source "$(dirname "$0")/lib.sh"
gate_begin otm
SU rm -rf "$GOUT/state" 2>/dev/null; rm -rf "$GOUT/state" 2>/dev/null   # a kept log dir of an earlier run holds its state
mkdir -p "$GOUT/state"; chmod 777 "$GOUT/state"
rig_start --env "XDG_STATE_HOME=$GOUT/state"
cfg '{plugin={hyprdrive={dock={autohide=false}}}}'
[ "$CONTROL" = 1 ] && cfg '{plugin={hyprdrive={overview={tile_menu=false}}}}'
source "$GATES_DIR/search.lib"; SN=

menu() { dbg dockmenu | sed 's/^.*debug: //'; }
menu_up() { menu | grep -q '^ menu overlay '; }
row_of() { menu | grep "^ row [0-9]* kind [0-9]* \"$1\"" | head -1; }
centre() { grep -o '[-0-9]*,[-0-9]* [0-9]*x[0-9]*' | head -1 | awk -F'[, x]' '{ printf "%d %d", $1 + $3 / 2, $2 + $4 / 2 }'; }
click_row() { local c; c=$(row_of "$1" | sed 's/action=.*//' | centre); [ -n "$c" ] || return 1; $R ptr move $c >/dev/null; sleep 0.2; $R ptr click left >/dev/null; sleep 0.7; }
tile_of() { dbg tile "$1" | grep -o "tile $1 [0-9 -]*" | awk '{print $3, $4, $5, $6}'; }
tile_c() { local t; t=$(tile_of "$1"); [ -n "$t" ] || return 1; set -- $t; echo "$(( $1 + $3 / 2 )) $(( $2 + $4 / 2 ))"; }
rclick() { local c; settle 3 "tile_of $1"; c=$(tile_c "$1") || return 1; $R ptr move $c >/dev/null; sleep 0.3; $R ptr click right >/dev/null; sleep 0.7; }
ovs() { snap; sk overviews; }
hov() { snap; mk HEADLESS-1 hoverTile; }
mtile() { snap; mk HEADLESS-1 menuTile; }
wsname() { J clients | jq -r ".[] | select(.class == \"$1\") | .workspace.name" | head -1; }
open_ov() { [ "$(ovs)" = 1 ] || { $R overview >/dev/null; until_s 4 '[ "$(sk overviews)" = 1 ]'; sleep 0.8; }; }

go 2; kw tc 800 500
go 1; kw ta 900 600; kw tb 700 500; kw kitty 700 450
go 1; sleep 0.6
open_ov

# 1
rclick ta
M=$(menu)
check "1: a right click on ta's tile: an overlay menu" "$(menu_up && echo 1)" "$M"
for r in "Go to Window" "Move to Desktop" "Move to Scratchpad" "Fullscreen" "Float" "Minimize" "Close Window"; do
    check "1: ... with $r" "$([ -n "$(row_of "$r")" ] && echo 1)" "$M"
done
check "1: ... and no Move to Current Desktop (ta is on the desktop shown)" "$([ -n "$M" ] && [ -z "$(row_of 'Move to Current Desktop')" ] && echo 1)" "$M"
check "1: ... the overview still open" "$(is "$(ovs)" 1)" "$(line)"
check "1: ... ta's tile hovered, the menu's" "$(is "$(hov) $(mtile)" "ta ta")" "$(mline HEADLESS-1 | grep -o 'hoverTile.*')"
shot "$GOUT/tile-menu.png"

# 2
$R ptr move $(tile_c tb) >/dev/null; sleep 0.5
check "2: the pointer over tb: ta keeps the hover" "$(is "$(hov)" ta)" "$(mline HEADLESS-1 | grep -o 'hoverTile.*')"

# 3
$R tap Escape >/dev/null; sleep 0.5
check "3: Escape: the menu goes, the overview stays" "$( ! menu_up && [ "$(ovs)" = 1 ] && echo 1)" "$(menu | sed -n 2p) overviews $(ovs)"

# 4
S0=$(win tb .size); read -r X Y <<<"$(tile_c tb)"
$R ptr drag "$X" "$Y" $(( X + 120 )) $(( Y + 80 )) 30 0 right >/dev/null; sleep 1.2
check "4: a right drag on tb still resizes it ($S0 -> $(win tb .size))" "$([ "$(win tb .size)" != "$S0" ] && echo 1)" "$(geom)"
check "4: ... and opens no menu" "$(menu_up || echo 1)" "$(menu | sed -n 2p)"
open_ov

# 5
rclick ta; click_row "Float"
check "5: Float: ta floats" "$(is "$(win ta .floating)" true)" "$(geom)"
check "5: ... the overview stays" "$(is "$(ovs)" 1)" "$(line)"
rclick ta
check "5: its menu now says Tile" "$([ -n "$(row_of Tile)" ] && echo 1)" "$(menu)"
click_row "Tile"
check "5: Tile: ta tiled again" "$(is "$(win ta .floating)" false)" "$(geom)"

# 6
rclick ta; click_row "Move to Desktop"
check "6: Move to Desktop: the desktops in place" "$([ -n "$(row_of 'Desktop 2')" ] && [ -n "$(row_of 'New Desktop')" ] && [ -n "$(row_of Back)" ] && echo 1)" "$(menu)"
check "6: ... its own desktop not offered" "$([ -z "$(row_of 'Desktop 1')" ] && echo 1)" "$(menu)"
click_row "Desktop 2"; sleep 0.5
check "6: Desktop 2: ta on 2" "$(is "$(win ta .workspace.id)" 2)" "$(geom)"
check "6: ... the overview stays" "$(is "$(ovs)" 1)" "$(line)"
B0=$(ids)
rclick tb; click_row "Move to Desktop"; click_row "New Desktop"; sleep 0.6
TBW=$(win tb .workspace.id)
check "6: New Desktop: tb alone on a desktop of its own ($B0 -> $(ids))" "$([ "$TBW" != 1 ] && [ "$(J clients | jq "[.[] | select(.workspace.id == $TBW)] | length")" = 1 ] && echo 1)" "$(geom)"
move_to "$(addr_of ta)" 1; move_to "$(addr_of tb)" 1; go 1; sleep 0.8
$R overview >/dev/null; sleep 0.8; open_ov

# 7
rclick ta; click_row "Minimize"; sleep 1.2
check "7: Minimize: ta minimized" "$(is "$(wsname ta)" special:minimized)" "$(geom)"
check "7: ... the overview stays" "$(is "$(ovs)" 1)" "$(line)"
hq dispatch 'hl.plugin.hyprdrive.minimize("restore")' >/dev/null 2>&1; sleep 1.2
$R overview >/dev/null; sleep 0.8; open_ov

# 8
rclick kitty; M8=$(mtile); click_row "Move to Scratchpad"; sleep 0.8
check "8: Move to Scratchpad: kitty on special:scratchpad" "$(is "$(wsname kitty)" special:scratchpad)" "menu on [$M8] $(geom)"
move_to "$(addr_of kitty)" 1; sleep 0.6
[ "$(J monitors | jq -r '.[0].specialWorkspace.name')" != "" ] && ev 'hl.dispatch(hl.dsp.workspace.toggle_special("scratchpad"))'
go 1; sleep 0.5; open_ov

# 9
rclick kitty; click_row "Get Info"; sleep 0.5
check "9: Get Info: the dock's Get Info in the menu's place" "$(menu | grep -q '^ menu app ' && [ -n "$(row_of 'Never Move to Scratchpad')" ] && echo 1)" "$(menu | head -12)"
click_row "Never Move to Scratchpad"; $R tap Escape >/dev/null; sleep 0.5
check "9: ... ticked, the overview still up" "$(SU cat "$GOUT/state/hyprdrive/scratchpad-never-apps" 2>/dev/null | grep -q kitty && [ "$(ovs)" = 1 ] && echo 1)" "store [$(SU cat "$GOUT/state/hyprdrive/scratchpad-never-apps" 2>/dev/null)] overviews $(ovs)"
rclick kitty
check "9: kitty's tile menu: Move to Scratchpad greyed" "$(row_of 'Move to Scratchpad' | grep -q disabled && echo 1)" "$(menu)"
click_row "Move to Scratchpad"
check "9: ... clicking it does nothing" "$(is "$(wsname kitty)" 1)" "$(geom)"
$R tap Escape >/dev/null; sleep 0.4

# 10
$R tap Right >/dev/null; sleep 0.4; snap
KT=$(sk sel); Z=$(sk zone)
$R tap Menu >/dev/null; sleep 0.6
KM=$(mtile)
check "10: the Menu key on the keyboard's tile ($Z): its menu, Go to Window lit" "$(menu_up && menu | grep -q '"Go to Window".* key$' && [ "$KM" != - ] && echo 1)" "zone $Z menuTile $KM $(menu | head -4)"
$R tap Return >/dev/null; sleep 1.2
check "10: Enter: the overview closes, $KM focused" "$(is "$(ovs) $(J activewindow | jq -r .class)" "0 $KM")" "overviews $(ovs) active $(J activewindow | jq -r .class)"
open_ov

# 11
rclick tb; click_row "Fullscreen"; sleep 1.5
check "11: Fullscreen: tb fullscreen, the overview closed" "$(is "$(win tb .fullscreen) $(ovs)" "2 0")" "tb fullscreen=$(win tb .fullscreen) overviews $(ovs)"
[ "$(win tb .fullscreen)" = 0 ] || ev "hl.dispatch(hl.dsp.window.fullscreen({ window = [[address:$(addr_of tb)]], action = \"toggle\" }))"; sleep 1
go 1; sleep 1; open_ov

# 12
rclick ta
U=$(menu_up && echo 1)
close_win "$(addr_of ta)"; sleep 1
check "12: ta closed by hyprctl under its menu: the menu goes, the overview stays" "$([ "$U" = 1 ] && ! menu_up && [ "$(ovs)" = 1 ] && echo 1)" "menu was up [$U], now $(menu | sed -n 2p), overviews $(ovs)"

# 13
rclick tb; click_row "Close Window"; sleep 1
check "13: Close Window: tb gone, the overview stays" "$([ -z "$(win tb)" ] && [ "$(ovs)" = 1 ] && echo 1)" "$(geom) overviews $(ovs)"
shot "$GOUT/after.png"

# 14
cfg '{plugin={hyprdrive={overview={tile_menu=false}}}}'; sleep 0.4
rclick kitty
check "14: tile_menu off: a right click on a tile opens nothing" "$(menu_up || echo 1)" "$(menu | sed -n 2p)"
$R tap Escape >/dev/null 2>&1; sleep 0.2; open_ov
$R tap Right >/dev/null; sleep 0.3; $R tap Menu >/dev/null; sleep 0.5
check "14: ... nor the Menu key on a tile" "$(menu_up || echo 1)" "$(menu | sed -n 2p)"
[ "$CONTROL" = 1 ] || cfg '{plugin={hyprdrive={overview={tile_menu=true}}}}'
$R tap Escape >/dev/null; $R tap Escape >/dev/null; sleep 0.6

# 15
go 1; kw tm 700 450; open_ov
rclick tm; U=$(menu_up && echo 1)
move_to "$(addr_of tm)" 3; sleep 0.8
click_row "Float"; sleep 0.6
check "15: tm moved to 3 under its menu: Float still acts on it" "$([ "$U" = 1 ] && [ "$(win tm .floating)" = true ] && [ "$(win tm .workspace.id)" = 3 ] && echo 1)" "menu was up [$U] $(geom)"
$R tap Escape >/dev/null; sleep 0.3; $R tap Escape >/dev/null; sleep 0.6

# 17
go 1; sleep 0.6; open_ov
$R type tc >/dev/null; until_s 4 '[ "$(sq)" = tc ]'; sleep 1
check "17: filtered by tc: tc's tile (on $(wsname tc)) in the grid" "$([ "$(wsname tc)" = 2 ] && [ -n "$(tile_of tc)" ] && echo 1)" "q=$(sq) $(dbg tile tc) $(geom)"
rclick tc; M17=$(menu)
check "17: ... its menu: Move to Current Desktop" "$([ -n "$(row_of 'Move to Current Desktop')" ] && echo 1)" "$M17"
shot "$GOUT/move-here.png"
click_row "Move to Current Desktop"; sleep 0.8
check "17: Move to Current Desktop: tc on desktop 1" "$(is "$(wsname tc)" 1)" "$(geom)"
check "17: ... the overview stays" "$(is "$(ovs)" 1)" "$(line)"
rclick tc
check "17: tc's menu now: no Move to Current Desktop" "$(menu_up && [ -z "$(row_of 'Move to Current Desktop')" ] && echo 1)" "$(menu)"
$R tap Escape >/dev/null; sleep 0.3; $R tap Escape >/dev/null; sleep 0.3; $R tap Escape >/dev/null; sleep 0.6

# 16
$R mon2 >/dev/null 2>&1; sleep 2
ev 'hl.dispatch(hl.dsp.focus({ monitor = "HEADLESS-2" }))'; kw t2 700 400; sleep 0.5
$R overview >/dev/null; sleep 1.5
T2=$(dbg tile t2 | grep -o "tile t2 [0-9 -]*" | awk '{print $3, $4, $5, $6}')
if [ -n "$T2" ]; then
    set -- $T2; $R ptr move $(( 1920 + $1 + $3 / 2 )) $(( $2 + $4 / 2 )) >/dev/null; sleep 0.4; $R ptr click right >/dev/null; sleep 0.7
    MX=$(menu | grep -o '^ menu overlay [-0-9]*' | awk '{print $3}')
    check "16: two monitors: the tile on HEADLESS-2 opens its menu there (x $MX)" "$([ -n "$MX" ] && [ "$MX" -ge 1920 ] && echo 1)" "$(menu | sed -n 2p)"
    click_row "Minimize"; sleep 1.2
    check "16: ... Minimize acts on it" "$(is "$(wsname t2)" special:minimized)" "$(geom)"
else
    check "16: the tile on HEADLESS-2 is laid out" 0 "$(dbg tile t2)"
fi
$R tap Escape >/dev/null; $R tap Escape >/dev/null

gate_end
