#!/usr/bin/env bash
# scratchpad_never -- Get Info's "Never Move to Scratchpad": a ticked app's windows are never moved onto a scratchpad.
# Protects (owner, 2026-11-28: "add a toggle in 'get info' to never allow the
# window to go into scratchpad"): a per-app check in the dock menu's Get Info,
# off by default, stored as the other Get Info lists are
# ($XDG_STATE_HOME/hyprdrive/scratchpad-never-apps, here 0600). Ticked, a move
# of the app's windows onto a scratchpad is refused and the window stays where
# it is; the minimize stash (also a special workspace) is not a scratchpad.
# Fixtures: kitty (class kitty: has a desktop id, so Get Info offers the row)
# and appz on desktop 1, s already in the scratchpad. Super+Alt+S is bound as
# Omarchy binds it.
# Asserts:
#   0. kitty's Get Info lists "Never Move to Scratchpad", unticked; the store
#      starts empty
#   1. unticked: Super+Alt+S moves kitty into the scratchpad (as before)
#   2. ticked: the store holds kitty, mode 600
#   3. ticked: Super+Alt+S on kitty -> kitty stays on 1, still focused, the
#      scratchpad not shown; the dispatcher by address (silent) and a following
#      move (follow = true) -> refused too, the scratchpad not shown and the view
#      on 1; the overview's Scratchpad drop path (Scratchpad::moveWindowTo, via
#      `debug scratchpad` is not one -- not driven); appz (not ticked) still
#      moves; kitty minimized and restored (the stash) still works
#   4. un-ticked: Super+Alt+S moves kitty again
# Control (--control --control-so <the rel/1.9.70 build before this, 3cca8a0>):
# 0 fails -- no such row.
source "$(dirname "$0")/lib.sh"
gate_begin spn
control_build "the rel/1.9.70 build before Never Move to Scratchpad (3cca8a0)"
rig_start
cfg '{plugin={hyprdrive={dock={autohide=false}}}}'
ev 'hl.bind("SUPER + ALT + S", hl.dsp.window.move({ workspace = "special:scratchpad", follow = false }))'
sp() { ev "hl.dispatch(hl.dsp.window.move({ window = [[address:$1]], workspace = \"special:scratchpad\", follow = ${2:-false} }))"; }
go 1; kw kitty 700 450; kw appz 600 400; kw s 600 400; sp "$(addr_of s)"; sleep 1.2
KITTY=$(addr_of kitty); APPZ=$(addr_of appz)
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
store_mode() { SU sh -c "stat -c %a \"\${XDG_STATE_HOME:-\$HOME/.local/state}/hyprdrive/$1\" 2>/dev/null || stat -c %a /tmp/hl-$HL_NAME/state/hyprdrive/$1 2>/dev/null"; }
wsof() { J clients | jq -r ".[] | select(.address == \"$1\") | .workspace.name"; }
special_shown() { J monitors | jq -r '.[0].specialWorkspace.name'; }
active() { J activewindow | jq -r .address; }
back_to_1() { ev "hl.dispatch(hl.dsp.window.move({ window = [[address:$1]], workspace = \"1\", follow = false }))"; sleep 0.6; [ -n "$(special_shown)" ] && ev 'hl.dispatch(hl.dsp.workspace.toggle_special("scratchpad"))'; go 1; sleep 0.4; }

# 0.
open_info
check "0: Get Info lists Never Move to Scratchpad" "$( [ -n "$(rowbox 'Never Move to Scratchpad')" ] && echo 1)" "$(dm | grep '^ row' | tr '\n' ' ')"
SHEETS=${SHEETS:-/tmp/hdg-dockmenu/sheets}; mkdir -p "$SHEETS" 2>/dev/null; $R shot "$SHEETS/get-info-scratchpad.png" >/dev/null 2>&1
check "0: ... the store starts empty (unticked)" "$( [ -z "$(store scratchpad-never-apps)" ] && echo 1)" "store [$(store scratchpad-never-apps)]"
close_menu

# 1. unticked: as before
focus "$KITTY"; sleep 0.3; $R tap Super+Alt+S >/dev/null; sleep 1
check "1: unticked: Super+Alt+S moves kitty into the scratchpad" "$(is "$(wsof "$KITTY")" "special:scratchpad")" "kitty on $(wsof "$KITTY")"
back_to_1 "$KITTY"

# 2. tick
open_info; click_row "Never Move to Scratchpad"; close_menu
check "2: ticked: the store holds kitty" "$(store scratchpad-never-apps | grep -q kitty && echo 1)" "[$(store scratchpad-never-apps)]"
check "2: ... mode 600" "$(is "$(store_mode scratchpad-never-apps)" 600)" "mode $(store_mode scratchpad-never-apps)"

# 3. refused, every way
focus "$KITTY"; sleep 0.3; $R tap Super+Alt+S >/dev/null; sleep 1
check "3: ticked: Super+Alt+S -> kitty stays on 1, focused, the scratchpad not shown" "$(is "$(wsof "$KITTY") $(active) [$(special_shown)]" "1 $KITTY []")" "kitty on $(wsof "$KITTY"), active $(active), special [$(special_shown)]"
sp "$KITTY"; sleep 0.8
check "3: ... the dispatcher by address: refused" "$(is "$(wsof "$KITTY")" 1)" "kitty on $(wsof "$KITTY")"
sp "$KITTY" true; sleep 0.8
check "3: ... a following move: refused, the scratchpad not shown, the view on 1" "$(is "$(wsof "$KITTY") [$(special_shown)] $(shown)" "1 [] 1")" "kitty on $(wsof "$KITTY"), special [$(special_shown)], shown $(shown)"
focus "$APPZ"; sleep 0.3; $R tap Super+Alt+S >/dev/null; sleep 1
check "3: appz (not ticked) still moves into the scratchpad" "$(is "$(wsof "$APPZ")" "special:scratchpad")" "appz on $(wsof "$APPZ")"
back_to_1 "$APPZ"
focus "$KITTY"; sleep 0.3; hq dispatch 'hl.plugin.hyprdrive.minimize()' >/dev/null 2>&1; sleep 1
M1=$(wsof "$KITTY")
hq dispatch 'hl.plugin.hyprdrive.minimize("restore")' >/dev/null 2>&1; sleep 1.2
check "3: kitty minimized (the stash is no scratchpad) and restored" "$(is "$M1 $(wsof "$KITTY")" "special:minimized 1")" "minimized on $M1, back on $(wsof "$KITTY")"

# 4. un-tick: moves again
open_info; click_row "Never Move to Scratchpad"; close_menu
check "4: un-ticked: the store no longer holds kitty" "$( ! store scratchpad-never-apps | grep -q kitty && echo 1)" "[$(store scratchpad-never-apps)]"
focus "$KITTY"; sleep 0.3; $R tap Super+Alt+S >/dev/null; sleep 1
check "4: ... Super+Alt+S moves kitty into the scratchpad again" "$(is "$(wsof "$KITTY")" "special:scratchpad")" "kitty on $(wsof "$KITTY")"
gate_end
