#!/usr/bin/env bash
# fs_move_empty -- a fullscreen window moved onto an EMPTY desktop, by every path, lands there still fullscreen, never out of it on the way, its own desktop gone, no desktop added.
# Protects: the owner, 2026-12-03: "if I move an item that's fullscreen into an
#   empty desktop it should just move to that empty desktop and stay
#   fullscreen". (Onto a desktop WITH windows it leaves fullscreen and stays:
#   fs_move_close, unchanged.) Every path below already did, before and after
#   the stack work of that day; this gate holds it.
#   Step 7 drives `debug movehere`, which is not exactly the dock's row: it
#   hands moveToThisWorkspace a reference into the window list, which
#   activateWindow's raise rotates, so the focus after the move can land on
#   another window (with a, b, c opened in the order a b c the view then went
#   back to desktop 1). Opened b c a, as here, it holds a. Left as is:
#   with the window held, fs_move_close S fails -- b focused on a fullscreen
#   game's desktop minimizes the game (FullscreenGuard) before the game leaves
#   fullscreen -- so the dock's real row may do that; not checked here.
#
# Each step starts the same (fresh): b and c on desktop 1, a made fullscreen
# there -- it goes to a desktop of its own, 2 (general:fullscreen_desktop next).
# The path moves a to an empty desktop; a's fullscreen state is sampled every
# 0.1 s from the move on. Wanted, each: a on the target, fullscreen (2), never
# 0 in the samples, desktops = 1 (b c) and the target (a) only.
#   1. the window.move dispatcher, follow (desktop 5)
#   2. the window.move dispatcher, follow = false (desktop 5)
#   3. the overview tile menu: Move to Desktop > New Desktop
#   4. the overview tile menu: Move to Desktop > Desktop 3 (the row's empty one)
#   5. the overview: a's tile dragged onto the empty desktop 3 in the strip
#   6. the overview strip: desktop 2's thumbnail of a dragged onto desktop 3
#   7. the dock's Move to This Workspace (`debug movehere`), viewing the empty
#      desktop 3: a there, fullscreen, and the view stays on 3
#   8. a alone fullscreen on desktop 1 (no trip), moved by the dispatcher to 4:
#      fullscreen there, desktop 1 gone (the empty-desktop rule), no other added
source "$(dirname "$0")/lib.sh"
gate_begin fsme
rig_start
cfg '{general={layout="mosaic"}}'
source "$(dirname "$0")/search.lib"; SN=
F=$GOUT/frames; mkdir -p "$F"; chmod 755 "$F"

fsw() { win "$1" '"\(.workspace.id):\(.fullscreen)"' | tr -d '"'; }
menu() { dbg dockmenu | sed 's/^.*debug: //'; }
row_of() { menu | grep "^ row [0-9]* kind [0-9]* \"$1\"" | head -1; }
centre() { grep -o '[-0-9]*,[-0-9]* [0-9]*x[0-9]*' | head -1 | awk -F'[, x]' '{ printf "%d %d", $1 + $3 / 2, $2 + $4 / 2 }'; }
click_row() { local c; c=$(row_of "$1" | sed 's/action=.*//' | centre); [ -n "$c" ] || return 1; $R ptr move $c >/dev/null; sleep 0.2; $R ptr click left >/dev/null; sleep 0.7; }
tile_of() { dbg tile "$1" | grep -o "tile $1 [0-9 -]*" | awk '{print $3, $4, $5, $6}'; }
rclick() { local t; settle 3 "tile_of $1"; t=$(tile_of "$1"); [ -n "$t" ] || return 1; set -- $t; $R ptr move $(( $1 + $3 / 2 )) $(( $2 + $4 / 2 )) >/dev/null; sleep 0.3; $R ptr click right >/dev/null; sleep 0.7; }
ovs() { snap; sk overviews; }
open_ov() { [ "$(ovs)" = 1 ] || { $R overview >/dev/null; until_s 4 '[ "$(sk overviews)" = 1 ]'; sleep 0.8; }; }
close_ov() { local i; for i in 1 2; do [ "$(ovs)" = 1 ] || return 0; $R tap Escape >/dev/null; sleep 1.2; done; }
pdrag() { # pdrag X0 Y0 X1 Y1 [MOD] -- a stepped left-button drag
    [ -n "${5:-}" ] && $R down "$5" >/dev/null
    $R ptr move "$1" "$2" >/dev/null; sleep 0.3; $R ptr down left >/dev/null; sleep 0.1
    local s; for s in 1 2 3 4 5 6 7 8 9 10; do $R ptr move $(( $1 + ($3 - $1) * s / 10 )) $(( $2 + ($4 - $2) * s / 10 )) >/dev/null; sleep 0.05; done
    sleep 0.5; $R ptr up left >/dev/null
    [ -n "${5:-}" ] && $R up "$5" >/dev/null; return 0
}
fresh() {
    for a in $(J clients | jq -r '.[] | .address'); do close_win "$a"; done; wait_for 5 '[ "$(nclients)" = 0 ]'; sleep 0.5
    go 1; sleep 0.4; kw b; kw c; kw a; sleep 0.6
    A=$(addr_of a); focus "$A"; fs "$A" set; sleep 1.8
}
# run N NAME TARGET 'path' -- one step: fresh, the path with a's state sampled, the verdict
run() {
    local n=$1 name=$2 want=$3 path=$4 s=""
    fresh
    local START; START="$(fsw a) $(ids)"
    sampler_start "s$n" 'fsw a'
    eval "$path"
    sleep 1; close_ov; sleep 0.8
    sampler_stop "s$n" >/dev/null
    s=$(sort -u "$GOUT/s$n.samp" | tr '\n' ' ')
    $R shot "$F/$n-$name.png" >/dev/null 2>&1
    check "$n: $name: a on $want, fullscreen" "$(is "$(fsw a)" "$want:2")" "start $START, now $(fsw a) $(ids)"
    check "$n: ... never out of fullscreen on the way" "$(echo "$s" | grep -qE ':0|:1' && echo 0 || echo 1)" "samples: $s"
    check "$n: ... desktops: 1 (b c) and $want (a), no other" "$(is "$(pop) $(win b .workspace.id)$(win c .workspace.id)" "$(echo 1 "$want" | tr ' ' '\n' | sort -n | tr '\n' ' ' | sed 's/ $//') 11")" "$(ids)"
}

run 1 dispatcher 5 'move_to "$A" 5'
run 2 dispatcher-silent 5 'ev "hl.dispatch(hl.dsp.window.move({ window = [[address:$A]], workspace = \"5\", follow = false }))"'
run 3 menu-new-desktop 3 'open_ov; rclick a; click_row "Move to Desktop"; click_row "New Desktop"'
run 4 menu-desktop-3 3 'open_ov; rclick a; click_row "Move to Desktop"; click_row "Desktop 3"'
run 5 tile-drag 3 'open_ov; t=$(tile_of a); set -- $t; pdrag $(( $1 + $3 / 2 )) $(( $2 + $4 / 2 )) 1073 213'
run 6 strip-thumbnail-drag 3 'open_ov; pdrag 960 213 1073 213'
run 7 dock-move-here 3 'go 3; sleep 1.2; dbg movehere a >/dev/null'
check "7: ... the view stays on 3" "$(is "$(shown)" 3)" "shown $(shown) $(ids)"

# 8. alone on its desktop (no trip)
for a in $(J clients | jq -r '.[] | .address'); do close_win "$a"; done; wait_for 5 '[ "$(nclients)" = 0 ]'; sleep 0.5
go 1; sleep 0.4; kw a; sleep 0.6; A=$(addr_of a); focus "$A"; fs "$A" set; sleep 1.8
S8="$(fsw a) $(ids)"
sampler_start s8 'fsw a'; move_to "$A" 4; sleep 1.5; sampler_stop s8 >/dev/null
s=$(sort -u "$GOUT/s8.samp" | tr '\n' ' ')
check "8: alone, moved to 4: fullscreen there" "$(is "$(fsw a)" 4:2)" "start $S8, now $(fsw a) $(ids)"
check "8: ... never out of fullscreen" "$(echo "$s" | grep -qE ':0|:1' && echo 0 || echo 1)" "samples: $s"
check "8: ... desktops: 4 only" "$(is "$(pop)" 4)" "$(ids)"

gate_end
