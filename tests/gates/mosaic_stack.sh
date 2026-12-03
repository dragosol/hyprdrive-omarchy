#!/usr/bin/env bash
# mosaic_stack -- Mosaic's stacks in columns: a Super+drag held under a window for 1.5 s lights the group and the drop stacks them in one column; shorter holds, moving away and dragging one out stay plain Mosaic.
# Protects (owner, 2026-11-26): "a toggle to enable stacking items in columns --
#   mosaic clusters stuff normally ... but if a user begins dragging and holding
#   windows under/above other windows for more than 2 seconds, those windows
#   would be highlighted in a group and they can create a vertical stack. they
#   can obviously cancel by moving away from the group or by re-arranging the
#   windows in mosaic." (mosaic:stack_columns, off by default; MosaicStackModel.hpp;
#   mosaic:stack_hold_ms 1500 since 2026-12-03: "column timer should be 1.5s instead of 2")
# Asserts (layout mosaic, 1920x1080; kitty windows a 600x300, b 600x300, c 500x250
# -- classes sta/stb/stc, so no other gate's remembered sizes reach them -- opened in
# that order, a column of all three fits the screen; every case starts from that same
# fresh desktop; R = the same drag with mosaic:stack_columns OFF, plain Mosaic):
#   1. c held 1.3 s in b's bottom zone and let go: nothing lit, the frame 1.1 s after
#      the drag starts pixel-identical to R's, and the result exactly R's (every box)
#   2. held 4 s: 1.1 s in, still nothing lit and the frame still R's; then the group
#      lights (the light's level climbs through ~0.5 to 1); let go: b and c share one
#      column (x ranges overlap), c directly under b (one gap), sizes kept
#   3. a then held 4 s in b's top zone (b and c already a stack): the group lit is
#      the stack (2 windows); let go: a, b, c one column, top to bottom
#   4. lit (4 s), then moved onto the middle of a and held 1.5 s: the light is out
#      (level 0); let go there: exactly R's result for the same path
#   5. from the stack of 2, c dragged out to an empty spot and let go after 0.6 s:
#      exactly R's result for that drop (plain Mosaic clustering again)
#   6. spam: lit, then in and out of the zone eight times (60 ms each): ending in the
#      zone it stacks (step 2's result), ending on a it is R's plain drop (step 4's)
#   7. on the infinite canvas (six 800x400 windows, all directions): one window held
#      under another and let go: one column there too
# FRAMES=dir: the before-hold, ~50%, 100%, after-drop and after-pull-out frames go there
# (BORDER_SPEED=20 slows the light to 2 s, to catch it half way).
# Control (--control): mosaic:stack_columns off for the "on" runs -- 2, 3, 6 (the stacked one) and 7 fail.
source "$(dirname "$0")/lib.sh"
gate_begin stk
rig_start
# spawn_at_cursor off: every fresh desktop is the same arrangement, wherever the
# last drag left the pointer
cfg '{general={layout="mosaic"}, plugin={hyprdrive={mosaic={spawn_at_cursor=false}}}}'
ev 'hl.bind("SUPER + mouse:272", hl.dsp.window.drag(), { mouse = true })'
# The light rides the compositor's `border` animation: Omarchy's and fedora's 5.39
# (539 ms), so the frames between can be caught.
ev "hl.animation({ leaf = \"border\", enabled = true, speed = ${BORDER_SPEED:-5.39}, bezier = \"default\" })"
go 1
ON=true; [ "$CONTROL" = 1 ] && ON=false
# The warm-up off (mosaic:stack_warmup): this gate holds the old contract, nothing
# shown before the hold completes (1, 2); mosaic_stack_warm has the warm-up.
stacks() { cfg "{plugin={hyprdrive={mosaic={stack_columns=$1, stack_warmup=false}}}}"; sleep 0.4; }
box() { win "st$1" '"\(.at[0]) \(.at[1]) \(.size[0]) \(.size[1])"' | tr -d '"'; }
lay() { J clients | jq -r '[.[] | select(.workspace.id == 1) | "\(.class|ltrimstr("st"))=\(.at[0]),\(.at[1]),\(.size[0])x\(.size[1])"] | sort | join(" ")'; }
st() { dbg mosaicstack | sed -n 's/.*\(stack: .*\)/\1/p' | head -1; }
field() { st | tr ' ' '\n' | sed -n "s/^$1=//p"; }
fresh() {
    local a
    for a in $(J clients | jq -r '.[] | .address'); do close_win "$a"; done
    wait_for 5 '[ "$(nclients)" = 0 ]'; sleep 0.4
    kexec sta 600 300; kexec stb 600 300; kexec stc 500 250; settle 4 geom
    $R ptr move 960 1000 >/dev/null
}
# drag WHO X Y HOLD_MS [X2 Y2 HOLD2_MS] -- Super+drag WHO by its centre to X Y, rest
# HOLD_MS there (then to X2 Y2 for HOLD2_MS), let go. In the background: $DRAG_PID.
drag() {
    local who=$1 x=$2 y=$3 h=$4 bx by bw bh more=()
    read -r bx by bw bh <<< "$(box "$who")"
    [ $# -ge 7 ] && more=("move $5 $6 6" "wait $7")
    # The pointer onto the window first, then Super: Super held while the pointer
    # moves zooms an infinite canvas out (its own drag, step 6 is the plain one).
    $R ptr move $((bx + bw / 2)) $((by + bh / 2)) >/dev/null; sleep 0.2
    $R down Super >/dev/null
    $R ptr seq "down" "move $x $y 6" "wait $h" "${more[@]}" "up" >/dev/null 2>&1 &
    DRAG_PID=$!; _bg_pids="${_bg_pids:-} $DRAG_PID"; DRAG_T0=$(date +%s%N)
}
drag_end() { wait "$DRAG_PID" 2>/dev/null; $R up Super >/dev/null; settle 4 geom; }
# at MS -- sleep until MS after the drag started (ARRIVE: when its pointer is at the
# target, ~0.6 s: the device, the press and a 6-step glide)
ARRIVE=${ARRIVE:-700}; LONG=4000; SHORT=1300
at() { local t=$(( DRAG_T0 + ${1} * 1000000 )) n; n=$(date +%s%N); [ "$n" -lt "$t" ] && sleep "$(awk "BEGIN{print ($t-$n)/1e9}")"; return 0; }
pic() { SHOT_SETTLE=0 shot "$1"; }
F=${FRAMES:-$GOUT}

# The bottom zone of b and the top zone of b, read off a fresh desktop
fresh
read -r BX BY BW BH <<< "$(box b)"; read -r AX AY AW AH <<< "$(box a)"
UNDERB_X=$((BX + BW / 2)); UNDERB_Y=$((BY + BH - 40)); OVERB_Y=$((BY + 30))
MIDA_X=$((AX + AW / 2)); MIDA_Y=$((AY + AH / 2))
echo "fresh: $(lay)"

# ---- R: the plain Mosaic results (stacks off)
stacks false
drag c $UNDERB_X $UNDERB_Y $LONG; at 1100; pic "$GOUT/r-1000.png"; drag_end; R_UNDER=$(lay)
fresh; drag c $UNDERB_X $UNDERB_Y $LONG $MIDA_X $MIDA_Y 1500; drag_end; R_AWAY=$(lay)
fresh; drag c 200 150 600; drag_end; R_OUT=$(lay)
echo "R under: $R_UNDER"; echo "R away:  $R_AWAY"; echo "R out:   $R_OUT"

stacks $ON
# ---- 1. a short hold is a plain drop
fresh; drag c $UNDERB_X $UNDERB_Y $SHORT; at 1100; pic "$GOUT/s1-1000.png"; L1=$(field lit); drag_end
check "1: held 1.3 s: nothing lit" "$(is "$L1" 0)" "lit=$L1"
D1=$(pixdiff "$GOUT/r-1000.png" "$GOUT/s1-1000.png")
check "1: the frame 1.1 s into the drag is the plain drag's, pixel for pixel" "$(is "${D1%% *}" 0)" "differing px, largest blob: $D1"
check "1: the drop is exactly the plain Mosaic drop" "$(is "$(lay)" "$R_UNDER")" "$(lay)"

# ---- 2. held 2.6 s under b: lit, then a column
fresh; drag c $UNDERB_X $UNDERB_Y $LONG; at 1100; pic "$F/stack-1-before-hold.png"; L2a=$(field lit)
D2=$(pixdiff "$GOUT/r-1000.png" "$F/stack-1-before-hold.png")
check "2: 1.1 s into a long hold: nothing lit yet" "$(is "$L2a" 0)" "lit=$L2a"
check "2: ... and the frame still the plain drag's" "$(is "${D2%% *}" 0)" "differing px, largest blob: $D2"
mid=; full=; lv=0
for _ in $(seq 60); do
    lv=$(field level); [ -n "$lv" ] || lv=0
    if [ -z "$mid" ] && awk "BEGIN{exit !($lv >= 0.25)}"; then pic "$F/stack-2-light-50.png"; mid="$lv -> $(field level)"; fi
    if awk "BEGIN{exit !($lv >= 0.999)}"; then pic "$F/stack-3-light-100.png"; full=$lv; break; fi
    sleep 0.03
done
GROUP=$(field group)
check "2: past 1.5 s the group lights, through the middle (level $mid) to full" "$([ -n "$mid" ] && [ -n "$full" ] && echo 1)" "mid=$mid full=$full"
check "2: the group is b (one window, not yet a stack)" "$(is "$GROUP" 1)" "group=$GROUP"
drag_end; sleep 0.6; pic "$F/stack-4-after-drop.png"
read -r bx by bw bh <<< "$(box b)"; read -r cx cy cw ch <<< "$(box c)"
check "2: b and c share one column (x ranges overlap)" "$([ "$cx" -lt $((bx + bw)) ] && [ "$bx" -lt $((cx + cw)) ] && echo 1)" "b $bx..$((bx + bw)) c $cx..$((cx + cw))"
check "2: c directly under b, one gap (14 px between the windows)" "$(is $((cy - by - bh)) 14)" "b bottom $((by + bh)) c top $cy"
check "2: both keep their sizes" "$(is "${bw}x$bh ${cw}x$ch" "596x296 496x246")" "b ${bw}x$bh c ${cw}x$ch"
DC=$(( (bx + bw / 2) - (cx + cw / 2) )); DC=${DC#-}
check "2: and centred on each other" "$(le "$DC" 1)" "b centre $((bx + bw / 2)) c centre $((cx + cw / 2))"
STACKED=$(lay)

# ---- 3. a joins the stack above b: the stack is the group
read -r BX2 BY2 BW2 BH2 <<< "$(box b)"
drag a $((BX2 + BW2 / 2)) $((BY2 + 30)) $LONG; at $((ARRIVE + 2600)); G3=$(field group); L3=$(field lit); drag_end
read -r ax ay aw ah <<< "$(box a)"; read -r bx by bw bh <<< "$(box b)"; read -r cx cy cw ch <<< "$(box c)"
check "3: held over the stack's top window: the whole stack lights (2)" "$(is "$L3 $G3" "1 2")" "lit=$L3 group=$G3"
check "3: a, b, c one column, top to bottom" "$([ "$ax" -lt $((bx + bw)) ] && [ "$bx" -lt $((ax + aw)) ] && [ $((ay + ah + 14)) = "$by" ] && [ $((by + bh + 14)) = "$cy" ] && echo 1)" "a $ax,$ay ${aw}x$ah b $bx,$by c $cx,$cy"

# ---- 4. lit, then moved away: out, and a plain drop
fresh; drag c $UNDERB_X $UNDERB_Y $LONG $MIDA_X $MIDA_Y 1500; at $((ARRIVE + 2600)); L4a=$(field lit); at $((ARRIVE + LONG + 1300)); L4b=$(field lit); V4=$(field level); drag_end
check "4: lit after the hold" "$(is "$L4a" "$([ "$ON" = true ] && echo 1 || echo 0)")" "lit=$L4a"
check "4: moved onto the middle of a: the light is out (level 0)" "$(is "$L4b $V4" "0 0.000")" "lit=$L4b level=$V4"
check "4: let go there: exactly the plain Mosaic drop" "$(is "$(lay)" "$R_AWAY")" "$(lay)"

# ---- 5. dragged out of a stack: plain clustering again
fresh; drag c $UNDERB_X $UNDERB_Y $LONG; drag_end
check "5: (set-up) c stacked under b again" "$(is "$(lay)" "$STACKED")" "$(lay)"
drag c 200 150 600; drag_end; sleep 0.6; pic "$F/stack-5-pulled-out.png"
check "5: c dragged out to an empty spot: exactly the plain Mosaic drop" "$(is "$(lay)" "$R_OUT")" "$(lay)"
check "5: no stack left (the one window left alone is no group)" "$(is "$(field group)" 0)" "$(st)"

# ---- 6. spam: lit, then in and out of the zone eight times fast
spam() {  # spam END_X END_Y -- the long hold, eight round trips, then rest at END for 0.6 s and let go
    local bx by bw bh seq=()
    read -r bx by bw bh <<< "$(box c)"
    for _ in 1 2 3 4 5 6 7 8; do seq+=("move $MIDA_X $MIDA_Y 3" "wait 60" "move $UNDERB_X $UNDERB_Y 3" "wait 60"); done
    $R ptr move $((bx + bw / 2)) $((by + bh / 2)) >/dev/null; sleep 0.2; $R down Super >/dev/null
    $R ptr seq "down" "move $UNDERB_X $UNDERB_Y 6" "wait $LONG" "${seq[@]}" "move $1 $2 3" "wait 600" "up" >/dev/null 2>&1
    $R up Super >/dev/null; settle 4 geom
}
fresh; spam $UNDERB_X $UNDERB_Y
check "6: in and out eight times, back in the zone: still stacks (the light reverses, never re-waits)" "$(is "$(lay)" "$STACKED")" "$(lay)"
fresh; spam $MIDA_X $MIDA_Y
check "6: ... ending on the middle of a: the plain drop" "$(is "$(lay)" "$R_AWAY")" "$(lay)"

# ---- 7. the infinite canvas (all directions): a stack there too
for a in $(J clients | jq -r '.[] | .address'); do close_win "$a"; done
wait_for 5 '[ "$(nclients)" = 0 ]'; sleep 0.4
cfg '{plugin={hyprdrive={mosaic={infinite_canvas=true}}}}'
for i in 1 2 3 4 5 6; do kexec stv$i 800 400; done; settle 4 geom
vbox() { win "stv$1" '"\(.at[0]) \(.at[1]) \(.size[0]) \(.size[1])"' | tr -d '"'; }
# the target: the first window wholly on the screen; the dragged one: another
T=; D=
for i in 1 2 3 4 5 6; do read -r x y w h <<< "$(vbox $i)"; [ "$x" -ge 0 ] && [ "$y" -ge 0 ] && [ $((x + w)) -le 1920 ] && [ $((y + h)) -le 1080 ] && { [ -z "$T" ] && T=$i || { [ -z "$D" ] && D=$i; }; }; done
if [ -z "$T" ] || [ -z "$D" ]; then check "7: (set-up) two canvas windows on the screen" 0 "$(geom)"; else
    read -r tx ty tw th <<< "$(vbox $T)"; read -r dx dy dw dh <<< "$(vbox $D)"
    $R ptr move $((dx + dw / 2)) $((dy + dh / 2)) >/dev/null; sleep 0.2; $R down Super >/dev/null
    $R ptr seq "down" "move $((tx + tw / 2)) $((ty + th - 40)) 6" "wait $LONG" "up" >/dev/null 2>&1; $R up Super >/dev/null; settle 4 geom
    read -r tx ty tw th <<< "$(vbox $T)"; read -r dx dy dw dh <<< "$(vbox $D)"
    check "7: on the canvas: stv$D stacks under stv$T, one column" "$([ "$dx" -lt $((tx + tw)) ] && [ "$tx" -lt $((dx + dw)) ] && [ $((ty + th + 14)) = "$dy" ] && echo 1)" "stv$T $tx,$ty ${tw}x$th stv$D $dx,$dy"
fi

check "no BUG line in the log" "$(hlog 4000 | grep -c 'hyprdrive\] BUG' | grep -qx 0 && echo 1)" "$(hlog 4000 | grep -m1 'hyprdrive\] BUG')"
gate_end
