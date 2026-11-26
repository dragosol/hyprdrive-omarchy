#!/usr/bin/env bash
# attention_per_app -- Get Info's "Focus When It Needs Attention" / "Never Ask for Attention" act on real attention requests.
# Protects (owner, 2026-11-26): two per-app toggles in the dock menu's Get Info,
# both off by default: focus a window of the app as soon as it asks for
# attention; or ignore its requests (no mark anywhere, never takes focus).
# Exclusive in Get Info (ticking one clears the other).
# A request is made with `hyprdrive:debug attention <address>`, which calls
# Hyprland's own CWindow::activate -- the xdg-activation path, the one that
# honours misc:focus_on_activate.
# Fixtures: kitty (class kitty: has a desktop id, so Get Info offers the checks)
# on desktop 2; appz (no desktop id: never toggled) and appz2 on desktop 1, focused.
# Asserts:
#   0. kitty's Get Info lists both checks; both stores start empty
#   1. untoggled (appz2 asks, focus_on_activate off): marked urgent, not focused -- as before
#   2. Focus ticked: kitty asks -> kitty focused, desktop 2 shown; the store holds kitty
#   3. Never ticked: the Focus store no longer holds kitty (exclusive); with
#      focus_on_activate ON, kitty asks -> urgent 0, NOT focused, desktop 1 stays
#   4. Never un-ticked: with focus_on_activate on, kitty asks -> Hyprland focuses
#      it again (the focus hold was taken back)
# Control (--control --control-so <a build of rel/1.9.69, c99784d>): 0 fails --
# no such rows, no `debug attention`.
source "$(dirname "$0")/lib.sh"
gate_begin apa
control_build "a build of rel/1.9.69 (c99784d), before the per-app attention checks"
rig_start
cfg '{plugin={hyprdrive={dock={autohide=false}}}}'
go 2; kw kitty 700 450; go 1; kw appz 700 450; kw appz2 600 400; sleep 1.5
KITTY=$(addr_of kitty); APPZ2=$(addr_of appz2)
dm() { dbg dockmenu; }
centre() { set -- $(echo "$1" | tr ',x' '  '); echo "$(( $1 + $3 / 2 )) $(( $2 + $4 / 2 ))"; }
box_of() { dm | grep -o "$1 [-0-9]*,[-0-9]* [0-9]*x[0-9]*" | head -1 | awk '{print $(NF-1), $NF}'; }
rowbox() { dm | grep "^ row .*\"$1\"" | grep -o '[-0-9]*,[-0-9]* [0-9]*x[0-9]*' | head -1; }
park() { $R ptr move $1 $2 >/dev/null; sleep 0.8; }
click_row() { local B; B=$(rowbox "$1"); [ -n "$B" ] || return 1; park $(centre "$B"); $R ptr click left >/dev/null; sleep 0.6; }
open_info() {
    local B; B=$(box_of "icon kitty"); [ -n "$B" ] || return 1
    park $(centre "$B"); $R ptr click right >/dev/null; sleep 0.8
    click_row "Get Info"
}
close_menu() { $R tap Escape >/dev/null; sleep 0.3; $R tap Escape >/dev/null; sleep 0.4; }
store() { SU sh -c "cat \"\${XDG_STATE_HOME:-\$HOME/.local/state}/hyprdrive/$1\" 2>/dev/null; cat /tmp/hl-$HL_NAME/state/hyprdrive/$1 2>/dev/null" | tr '\n' ' '; }
ask() { dbg attention "$1"; }
active() { J activewindow | jq -r .address; }

# 0.
open_info
check "0: Get Info lists Focus When It Needs Attention" "$( [ -n "$(rowbox 'Focus When It Needs Attention')" ] && echo 1)" "$(dm | grep '^ row' | tr '\n' ' ')"
check "0: Get Info lists Never Ask for Attention" "$( [ -n "$(rowbox 'Never Ask for Attention')" ] && echo 1)" ""
SHEETS=${SHEETS:-/tmp/hdg-dockmenu/sheets}; mkdir -p "$SHEETS"; $R shot "$SHEETS/get-info-attention.png" >/dev/null 2>&1
check "0: both stores start empty" "$( [ -z "$(store attention-focus-apps)$(store attention-never-apps)" ] && echo 1)" "focus [$(store attention-focus-apps)] never [$(store attention-never-apps)]"
close_menu

# 1. untoggled: as before
cfg '{misc={focus_on_activate=false}}'; focus "$(addr_of appz)"; sleep 0.4
R1=$(ask "$APPZ2"); sleep 0.6
check "1: untoggled app: marked, not focused" "$( echo "$R1" | grep -q 'urgent 1 focused 0' && [ "$(active)" != "$APPZ2" ] && echo 1)" "$R1 active $(active)"

# 2. Focus
open_info; click_row "Focus When It Needs Attention"; close_menu
check "2: the Focus store holds kitty" "$(store attention-focus-apps | grep -q kitty && echo 1)" "[$(store attention-focus-apps)]"
focus "$(addr_of appz)"; sleep 0.4
R2=$(ask "$KITTY"); sleep 1
check "2: Focus: kitty asks -> kitty focused" "$(is "$(active)" "$KITTY")" "$R2 active $(active)"
check "2: ... on its own desktop" "$(is "$(shown)" 2)" "shown $(shown)"

# 3. Never (exclusive), focus_on_activate on
go 1; focus "$(addr_of appz)"; sleep 0.4
open_info; click_row "Never Ask for Attention"; close_menu
check "3: Never clears Focus (exclusive)" "$( store attention-never-apps | grep -q kitty && ! store attention-focus-apps | grep -q kitty && echo 1)" "focus [$(store attention-focus-apps)] never [$(store attention-never-apps)]"
cfg '{misc={focus_on_activate=true}}'; focus "$(addr_of appz)"; sleep 0.4
R3=$(ask "$KITTY"); sleep 1
check "3: Never: the request leaves no mark" "$(echo "$R3" | grep -q 'urgent 0' && echo 1)" "$R3"
check "3: Never: not focused, even with focus_on_activate" "$( [ "$(active)" != "$KITTY" ] && [ "$(shown)" = 1 ] && echo 1)" "active $(active) shown $(shown)"

# 4. Never un-ticked: Hyprland's own focus_on_activate works for it again
open_info; click_row "Never Ask for Attention"; close_menu
focus "$(addr_of appz)"; sleep 0.4
R4=$(ask "$KITTY"); sleep 1
check "4: un-ticked: focus_on_activate focuses kitty again" "$(is "$(active)" "$KITTY")" "$R4 active $(active)"
cfg '{misc={focus_on_activate=false}}'
gate_end
