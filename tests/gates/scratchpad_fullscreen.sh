#!/usr/bin/env bash
# scratchpad_fullscreen -- a fullscreen window and a scratchpad that holds others: windowed there once, never flapping; made fullscreen there, a desktop of its own.
# Protects (owner, 2026-11-28: "when I have a fullscreen window on a desktop,
# like WoW, and I accidentally super+alt+s it into scratchpad, and theres
# something in scratchpad, that window gets stuck in a loop of going between
# fullscreen and out of it repeatedly and I can't even go to overview while it
# does that. ... stop that looping while in scratchpad, force it to windowed
# and if I fullscreen it in scratchpad and there's something else, it goes
# back into the nearest empty desktop, or it makes one next to the desktop the
# user is in, outside of scratchpad").
# Super+Alt+S is bound as Omarchy binds it (hl.dsp.window.move special:scratchpad,
# follow = false) and pressed on the rig's keyboard. Fixtures: kitty, and
# wine_state (an X11 client that asks for fullscreen again every time it loses
# it, as a Wine game does). Every fullscreen state is sampled every ~50 ms from
# the press on; "flips" counts its changes.
# Asserts:
#   A. a, fullscreen alone on its desktop, Super+Alt+S into a scratchpad holding
#      s: in the scratchpad, windowed, at most one flip, still windowed 3 s
#      later; the overview opens and closes
#   B. a trip's window (fullscreen from 2, where c is, to 3) Super+Alt+S while
#      its desktop is shown: windowed in the scratchpad, and the view goes to its
#      home, 2 (not desktop 1: the scratchpad's id -98 read as "98 back")
#   C. the game (wine_state fs) the same: windowed, and STILL windowed 3 s later
#      (its own requests held out while it shares the scratchpad), at most one flip
#   D. a fullscreen alone in an EMPTY scratchpad stays fullscreen (as before);
#      then s moved in beside it: a windowed, at most one flip
#   E. the scratchpad shown: a fullscreen moved in by the dispatcher: windowed
#   F. general:scratchpad_fullscreen_desktop on (default): k fullscreen in the
#      scratchpad (with s) while the user is on 1 and 2 is an empty desktop
#      (1 and 3 hold windows): k on 2, fullscreen, the scratchpad down, the view
#      on 2, s still in the scratchpad, no flapping; out of fullscreen: k back to
#      1 (the trip's home), windowed
#   G. no empty desktop (1, 2 populated, on 1): k gets a new desktop 2, the one
#      that was 2 is 3; out of fullscreen: k home to 1, the desktops back to 1 2
#   H. the user's desktop empty (on 2, 1 populated): k goes fullscreen on 2
#   I. the setting off: k fullscreen in the scratchpad stays there, no desktop
#      made, no flapping
#   J. a window alone in the scratchpad made fullscreen stays fullscreen there
# Control (--control --control-so <the rel/1.9.70 build before this fix,
# 3cca8a0>): A, B, C, D, E, F, G, H fail (it stays fullscreen in the scratchpad
# beside s; B's view goes to 1; F..H the window stays in the scratchpad).
source "$(dirname "$0")/lib.sh"
gate_begin spf
control_build "the rel/1.9.70 build before the scratchpad fix (3cca8a0)"

fsw() { win "$1" '"\(.workspace.name) \(.fullscreen)"' | tr -d '"'; }
sp_bind() { ev 'hl.bind("SUPER + ALT + S", hl.dsp.window.move({ workspace = "special:scratchpad", follow = false }))'; }
sp() { ev "hl.dispatch(hl.dsp.window.move({ window = [[address:$1]], workspace = \"special:scratchpad\", follow = false }))"; }
toggle_sp() { ev 'hl.dispatch(hl.dsp.workspace.toggle_special("scratchpad"))'; }
special_shown() { J monitors | jq -r '.[0].specialWorkspace.name'; }
# sample CLASS: every fullscreen state of CLASS into $GOUT/CLASS.samp; flips CLASS: how often it changed
sample() { sampler_start "$1" "echo \$(win $1 .fullscreen)"; }
flips() { sampler_stop "$1" >/dev/null; grep -v '^$' "$GOUT/$1.samp" | uniq | wc -l | awk '{print $1 - 1}'; }
overview_ok() {
    hq dispatch 'hl.plugin.hyprdrive.overview("toggle all")' >/dev/null 2>&1; sleep 1.2
    local o; o=$(dbg gesture state | grep -o '[0-9] overview(s) open')
    hq dispatch 'hl.plugin.hyprdrive.overview("toggle all")' >/dev/null 2>&1; sleep 1.2
    local c; c=$(dbg gesture state | grep -o '[0-9] overview(s) open')
    [ "$o" = "1 overview(s) open" ] && [ "$c" = "0 overview(s) open" ] && echo 1 || echo "open:$o close:$c"
}

# A. the report: a settled fullscreen window, Super+Alt+S into a populated scratchpad
rig_start; trace_on; sp_bind
go 1; kw b; kw s; sp "$(addr_of s)"; sleep 0.6
go 2; kw a; A=$(addr_of a); focus "$A"; fs "$A" set; sleep 1.2
check "A: a fullscreen alone on 2" "$(is "$(fsw a)" "2 2")" "$(fsw a)"
sample a; focus "$A"; $R tap Super+Alt+S >/dev/null; sleep 1; A1=$(fsw a); sleep 3; A2=$(fsw a); FA=$(flips a)
check "A: Super+Alt+S into the scratchpad (s there): windowed there, still so 3 s later" "$(is "$A1|$A2" "special:scratchpad 0|special:scratchpad 0")" "$A1 then $A2; $(geom)"
check "A: ... at most one fullscreen change (no flapping)" "$(le "$FA" 1)" "$FA changes: $(uniq "$GOUT/a.samp" | tr '\n' ' ')"
check "A: the overview opens and closes" "$(overview_ok)" ""
rig_stop

# B. a trip's window, its desktop shown: the view goes home (2), not to desktop 1
rig_start; trace_on; sp_bind
go 1; kw b; kw s; sp "$(addr_of s)"; sleep 0.6
go 2; kw c; kw a; A=$(addr_of a); focus "$A"; fs "$A" set; sleep 1.5
check "B: a fullscreen with c on 2: a trip to 3" "$(is "$(fsw a) $(shown)" "3 2 3")" "$(fsw a), shown $(shown), $(ids)"
sample a; focus "$A"; $R tap Super+Alt+S >/dev/null; sleep 1.5; B1=$(fsw a); FB=$(flips a)
check "B: Super+Alt+S: windowed in the scratchpad" "$(is "$B1" "special:scratchpad 0")" "$B1; $(geom)"
check "B: ... the view on its home, c's desktop 2" "$(is "$(shown) $(win c .workspace.id)" "2 2")" "shown $(shown), c on $(win c .workspace.id), $(ids)"
check "B: ... at most one fullscreen change" "$(le "$FB" 1)" "$FB changes"
rig_stop

# C. a game that asks for fullscreen again
xdisplay() { hlog 4000 | grep -o 'DISPLAY: :[0-9]*' | tail -1 | grep -o ':[0-9]*$'; }
cc -O2 -o "$GOUT/wine_state" "$ROOT/tests/rig/xstate/wine_state.c" $(pkg-config --cflags --libs xcb) 2>/dev/null && chmod 755 "$GOUT" "$GOUT/wine_state"
if [ -x "$GOUT/wine_state" ]; then
    rig_start; trace_on; sp_bind
    go 1; kw b; kw s; sp "$(addr_of s)"; sleep 0.6
    wait_for 6 '[ -n "$(xdisplay)" ]' || { $R win env DISPLAY=:99 true >/dev/null 2>&1; wait_for 6 '[ -n "$(xdisplay)" ]'; }
    go 2; $R win env DISPLAY="$(xdisplay)" "$GOUT/wine_state" fs 30 >/dev/null
    wait_for 5 "[ \"\$(win wine_state.exe .fullscreen)\" = 2 ]"; sleep 1; G=$(addr_of wine_state.exe)
    check "C: the game fullscreen alone on 2" "$(is "$(fsw wine_state.exe)" "2 2")" "$(fsw wine_state.exe)"
    sample wine_state.exe; focus "$G"; $R tap Super+Alt+S >/dev/null; sleep 1; C1=$(fsw wine_state.exe); sleep 3; C2=$(fsw wine_state.exe); FC=$(flips wine_state.exe)
    check "C: Super+Alt+S: windowed in the scratchpad and still so 3 s later (its requests held out)" "$(is "$C1|$C2" "special:scratchpad 0|special:scratchpad 0")" "$C1 then $C2"
    check "C: ... at most one fullscreen change" "$(le "$FC" 1)" "$FC changes: $(uniq "$GOUT/wine_state.exe.samp" | tr '\n' ' ')"
    check "C: the overview opens and closes" "$(overview_ok)" ""
    rig_stop
else
    subskip "C: the game" "cannot build wine_state (xcb headers?)"
fi

# D. alone in an empty scratchpad it stays fullscreen; a window moved in beside it takes it out
rig_start; trace_on
go 1; kw b; kw s; go 2; kw a; A=$(addr_of a); focus "$A"; fs "$A" set; sleep 1.2
sp "$A"; sleep 1.5
check "D: a fullscreen moved into an EMPTY scratchpad: still fullscreen there (alone)" "$(is "$(fsw a)" "special:scratchpad 2")" "$(fsw a)"
sample a; sp "$(addr_of s)"; sleep 1; D1=$(fsw a); sleep 2; D2=$(fsw a); FD=$(flips a)
check "D: s moved in beside it: a windowed, still so 2 s later" "$(is "$D1|$D2" "special:scratchpad 0|special:scratchpad 0")" "$D1 then $D2; s $(fsw s)"
check "D: ... at most one fullscreen change" "$(le "$FD" 1)" "$FD changes"
rig_stop

# E. the scratchpad shown while the fullscreen window is moved in
rig_start; trace_on
go 1; kw b; kw s; sp "$(addr_of s)"; sleep 0.6
go 2; kw a; A=$(addr_of a); focus "$A"; fs "$A" set; sleep 1.2
toggle_sp; sleep 0.8
sample a; sp "$A"; sleep 1; E1=$(fsw a); sleep 2; E2=$(fsw a); FE=$(flips a)
check "E: the scratchpad shown, a moved in by the dispatcher: windowed, still so 2 s later" "$(is "$E1|$E2" "special:scratchpad 0|special:scratchpad 0")" "$E1 then $E2 (shown $(special_shown))"
check "E: ... at most one fullscreen change" "$(le "$FE" 1)" "$FE changes"
rig_stop

# F. made fullscreen in the scratchpad with others, an empty desktop (2) between 1 and 3
rig_start; trace_on
go 1; kw b; kw s; kw k; sp "$(addr_of s)"; sp "$(addr_of k)"; sleep 0.6
go 3; kw c; go 1; sleep 0.8
check "F: setup 1:{b} 3:{c}, scratchpad {s,k}, on 1" "$(is "$(ids) $(shown)" "1:1 3:1 1")" "$(ids) shown $(shown)"
K=$(addr_of k); toggle_sp; sleep 0.8; focus "$K"; sleep 0.3
sample k; fs "$K" set; sleep 1.5; F1=$(fsw k); sleep 1.5; F2=$(fsw k); FF=$(flips k)
check "F: k fullscreen in the scratchpad: on the empty desktop 2, fullscreen, still so 1.5 s later" "$(is "$F1|$F2" "2 2|2 2")" "$F1 then $F2; $(ids)"
check "F: ... the scratchpad down, the view on 2, s still in the scratchpad, 3 untouched" "$(is "$(special_shown) $(shown) $(fsw s) $(win c .workspace.id)" " 2 special:scratchpad 0 3")" "special '$(special_shown)' shown $(shown) s $(fsw s) c on $(win c .workspace.id)"
check "F: ... one fullscreen change" "$(le "$FF" 1)" "$FF changes"
fs "$K" unset; sleep 1.5; settle 3 ids
check "F: out of fullscreen: k home to 1 (the desktop the user was on), windowed" "$(is "$(fsw k)" "1 0")" "$(fsw k); $(ids)"
rig_stop

# G. no empty desktop: one is made right after the user's, and given back
rig_start; trace_on
go 1; kw b; kw s; kw k; sp "$(addr_of s)"; sp "$(addr_of k)"; sleep 0.6
go 2; kw c; go 1; sleep 0.8
K=$(addr_of k); toggle_sp; sleep 0.8; focus "$K"; sleep 0.3
fs "$K" set; sleep 1.5; settle 3 ids
check "G: k fullscreen in the scratchpad, 1 and 2 populated: on a new 2, c's desktop now 3" "$(is "$(fsw k) $(win c .workspace.id) $(shown)" "2 2 3 2")" "$(fsw k), c on $(win c .workspace.id), shown $(shown), $(ids)"
fs "$K" unset; sleep 1.5; settle 3 ids; sleep 1
check "G: out of fullscreen: k home to 1, the made desktop given back (c on 2 again)" "$(is "$(fsw k) $(win c .workspace.id) $(ids)" "1 0 2 1:2 2:1")" "$(fsw k), c on $(win c .workspace.id), $(ids)"
check "G: desktop numbers unique" "$(uniq_ok && echo 1)" "$(ids)"
rig_stop

# H. the user's own desktop is empty: it goes fullscreen there
rig_start; trace_on
go 1; kw b; kw s; kw k; sp "$(addr_of s)"; sp "$(addr_of k)"; sleep 0.6
go 2; sleep 0.6
K=$(addr_of k); toggle_sp; sleep 0.8; focus "$K"; sleep 0.3
fs "$K" set; sleep 1.5; settle 3 ids
check "H: on the empty 2, k fullscreen in the scratchpad: fullscreen on 2" "$(is "$(fsw k) $(shown) $(special_shown)" "2 2 2 ")" "$(fsw k) shown $(shown) special '$(special_shown)' $(ids)"
rig_stop

# I. the setting off: it stays in the scratchpad. J. alone in the scratchpad: fullscreen there.
rig_start; trace_on; cfg '{plugin={hyprdrive={general={scratchpad_fullscreen_desktop=false}}}}'
check "I: the option is off" "$(is "$(hq getoption plugin:hyprdrive:general:scratchpad_fullscreen_desktop | head -1)" "bool: false")" "$(hq getoption plugin:hyprdrive:general:scratchpad_fullscreen_desktop | head -1)"
go 1; kw b; kw s; kw k; sp "$(addr_of s)"; sp "$(addr_of k)"; sleep 0.6
K=$(addr_of k); toggle_sp; sleep 0.8; focus "$K"; sleep 0.3; I0=$(ids)
sample k; fs "$K" set; sleep 1; I1=$(fsw k); sleep 2; I2=$(fsw k); FI=$(flips k)
check "I: off: k fullscreen in the scratchpad stays there, fullscreen, no desktop made" "$(is "$I1|$I2|$(ids)" "special:scratchpad 2|special:scratchpad 2|$I0")" "$I1 then $I2; $I0 -> $(ids)"
check "I: ... one fullscreen change" "$(le "$FI" 1)" "$FI changes"
rig_stop
rig_start; trace_on
go 1; kw b; kw k; sp "$(addr_of k)"; sleep 0.6
K=$(addr_of k); toggle_sp; sleep 0.8; focus "$K"; sleep 0.3
sample k; fs "$K" set; sleep 1; J1=$(fsw k); sleep 2; J2=$(fsw k); FJ=$(flips k)
check "J: alone in the scratchpad, k made fullscreen: fullscreen there, still so 2 s later" "$(is "$J1|$J2" "special:scratchpad 2|special:scratchpad 2")" "$J1 then $J2; $(ids)"
check "J: ... one fullscreen change" "$(le "$FJ" 1)" "$FJ changes"
gate_end
