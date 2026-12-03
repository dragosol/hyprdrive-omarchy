#!/usr/bin/env bash
# mosaic_stack_warm -- Mosaic's stack hold warms up while it counts (the group lights a little more every moment, the bar grows) and works on the zoomed-out canvas: held there it arms and the release stacks; a zoomed resize never arms; a cancel leaves no light.
# Protects (owner, 2026-12-03): "the column functionality doesn't work... I get
#   no indication it's working. The window drag when zoomed out should work where
#   my cursor is positioned, it should also start 'heating up the selection
#   candidates for a column'" (mosaic:stack_warmup, MosaicStackModel.hpp warm*;
#   MosaicStackHold.cpp; CMosaicAlgorithm::zoomRelease -> joinHeldStack).
#
# Asserts (layout mosaic, 1920x1080, mosaic:stack_columns on):
#   1  zoomed in, warm-up on: 0.2 s after ARRIVE, held under b, the report shows the
#      warm-up (progress and warm > 0, plate > 0) and nothing armed; the frame
#      differs from the same moment with the warm-up off by a visible blob around
#      b; a later sample is warmer (it counts up); then armed, plate 1; the drop
#      stacks c under b.
#   2  warm-up on, let go before the hold completes: no stack (the plain Mosaic
#      drop, the layout with stacks off), and the light goes out (warm, level 0).
#   3  warm-up OFF: 0.6 s into the hold, warm and plate stay 0 and the frame is
#      the plain drag's, pixel for pixel.
#   4  warming, then moved to the middle of a: the light goes out within 0.6 s.
#   5  zoomed out (infinite canvas, Super held): a window carried onto another's
#      bottom zone as drawn warms (zoomed=1, warm > 0, the light drawn around the
#      zoomed tile), arms after the hold; the release stacks the two in one
#      column (once the zoom is let go).
#   6  zoomed out, released before the hold completes: no column.
#   7  zoomed out, a CORNER resize dragged onto another's zone and held: never
#      arms, never warms (dragging=-).
#   8  zoomed out, armed, then Super let go mid-drag (zoomDragCancel): level,
#      warm and the group go to 0, nothing stacks.
# Control (--control): mosaic:stack_warmup off and stack_columns off for the
#   zoomed half -- 1, 5 fail.
source "$(dirname "$0")/lib.sh"
gate_begin stk
rig_start

cfg '{general={layout="mosaic"}, plugin={hyprdrive={mosaic={spawn_at_cursor=false}}}}'
ev 'hl.bind("SUPER + mouse:272", hl.dsp.window.drag(), { mouse = true })'
ev "hl.animation({ leaf = \"border\", enabled = true, speed = ${BORDER_SPEED:-5.39}, bezier = \"default\" })"
go 1
WARM=true; COLS=true; [ "$CONTROL" = 1 ] && { WARM=false; }
setk() { cfg "{plugin={hyprdrive={mosaic={stack_columns=$1, stack_warmup=$2}}}}"; sleep 0.4; }
box() { win "sw$1" '"\(.at[0]) \(.at[1]) \(.size[0]) \(.size[1])"' | tr -d '"'; }
lay() { J clients | jq -r '[.[] | select(.workspace.id == 1) | "\(.class|ltrimstr("sw"))=\(.at[0]),\(.at[1]),\(.size[0])x\(.size[1])"] | sort | join(" ")'; }
st() { dbg mosaicstack | sed -n 's/.*\(stack: .*\)/\1/p' | head -1; }
field() { st | tr ' ' '\n' | sed -n "s/^$1=//p"; }
gt() { awk "BEGIN{exit !($1 > $2)}" && echo 1 || echo 0; }
lt() { awk "BEGIN{exit !($1 < $2)}" && echo 1 || echo 0; }
clear_all() {
    for a in $(J clients | jq -r '.[] | .address'); do close_win "$a"; done
    wait_for 5 '[ "$(nclients)" = 0 ]'; sleep 0.4
}
fresh() {
    clear_all
    $R ptr move 960 1000 >/dev/null
    kexec swa 600 300; kexec swb 600 300; kexec swc 500 250; settle 4 geom
}
# drag WHO X Y HOLD_MS [more ptr seq steps...] -- Super+drag WHO's centre to X,Y, hold, let go
drag() {
    local who=$1 x=$2 y=$3 h=$4; shift 4
    local bx by bw bh; read -r bx by bw bh <<< "$(box "$who")"
    $R ptr move $((bx + bw / 2)) $((by + bh / 2)) >/dev/null; sleep 0.2
    $R down Super >/dev/null
    $R ptr seq "down" "move $x $y 6" "wait $h" "$@" "up" >/dev/null 2>&1 &
    DRAG_PID=$!; _bg_pids="${_bg_pids:-} $DRAG_PID"; DRAG_T0=$(date +%s%N)
}
drag_end() { wait "$DRAG_PID" 2>/dev/null; $R up Super >/dev/null; settle 4 geom; }
ARRIVE=${ARRIVE:-700}
at() { local t=$(( DRAG_T0 + ${1} * 1000000 )) n; n=$(date +%s%N); [ "$n" -lt "$t" ] && sleep "$(awk "BEGIN{print ($t-$n)/1e9}")"; return 0; }
pic() { SHOT_SETTLE=0 shot "$1"; }
F=${FRAMES:-$GOUT}

fresh
read -r BX BY BW BH <<< "$(box b)"; read -r AX AY AW AH <<< "$(box a)"
UX=$((BX + BW / 2)); UY=$((BY + BH - 40)); MX=$((AX + AW / 2)); MY=$((AY + AH / 2))
echo "fresh: $(lay)"

# ---- R: the plain drop (stacks off), and the frame 0.6 s into it
setk false false
drag c $UX $UY 1000; at $((ARRIVE + 600)); pic "$GOUT/r-600.png"; drag_end; R_UNDER=$(lay)
echo "R under: $R_UNDER"

# ---- 3. warm-up off: nothing before the hold completes
setk true false
fresh; drag c $UX $UY 1000; at $((ARRIVE + 600)); pic "$GOUT/off-600.png"; S3=$(st); drag_end
W3=$(echo "$S3" | tr ' ' '\n' | sed -n 's/^warm=//p'); P3=$(echo "$S3" | tr ' ' '\n' | sed -n 's/^plate=//p')
check "3: warm-up off, 0.6 s into the hold: warm 0, plate 0" "$(is "$W3 $P3" "0.000 0.000")" "$S3"
D3=$(pixdiff "$GOUT/r-600.png" "$GOUT/off-600.png")
check "3: ... and the frame is the plain drag's, pixel for pixel" "$(is "${D3%% *}" 0)" "differing px, largest blob: $D3"
check "3: let go at 1 s: the plain drop" "$(is "$(lay)" "$R_UNDER")" "$(lay)"

# ---- 1. warm-up on: it counts up, then arms, then stacks
setk true $WARM
fresh; drag c $UX $UY 4000
# The report first, then the frame (a frame takes a while). The hold counts
# from about 0.2 s after the drag starts, well before ARRIVE: these two stay
# clear of the 1.5 s hold arming (at about ARRIVE + 1000).
at $((ARRIVE + 200)); S1a=$(st); pic "$F/warm-1-200ms.png"
at $((ARRIVE + 600)); S1b=$(st); pic "$F/warm-2-600ms.png"
at $((ARRIVE + 2700)); pic "$F/warm-3-armed.png"; S1c=$(st)
drag_end; L1=$(lay)
v() { echo "$1" | tr ' ' '\n' | sed -n "s/^$2=//p"; }
echo "1: $S1a"; echo "1: $S1b"; echo "1: $S1c"
check "1: ARRIVE + 0.2 s: warming (progress > 0.2, warm > 0.1, plate > 0.05), not armed" \
    "$([ "$(gt "$(v "$S1a" progress)" 0.2)$(gt "$(v "$S1a" warm)" 0.1)$(gt "$(v "$S1a" plate)" 0.05)$(v "$S1a" armed)$(v "$S1a" lit)" = 11100 ] && echo 1)" "$S1a"
check "1: ... the group is b alone, the candidate b below" "$(is "$(v "$S1a" over) $(v "$S1a" zone) $(v "$S1a" group)" "swb below 1")" "$S1a"
check "1: ARRIVE + 0.6 s: warmer (it counts up), still not armed" "$([ "$(gt "$(v "$S1b" warm)" "$(v "$S1a" warm)")$(v "$S1b" armed)" = 10 ] && echo 1)" "$S1a -> $S1b"
check "1: past the hold: armed, the full light" "$([ "$(v "$S1c" armed)$(v "$S1c" lit)" = 11 ] && [ "$(gt "$(v "$S1c" plate)" 0.99)" = 1 ] && echo 1)" "$S1c"
D1=$(pixdiff "$GOUT/off-600.png" "$F/warm-1-200ms.png")
check "1: the warm frame differs from the warm-up-off frame by a visible blob (> 2000 px)" "$([ "${D1##* }" -gt 2000 ] 2>/dev/null && echo 1)" "differing px, largest blob: $D1"
read -r ax ay aw ah <<< "$(box b)"; read -r cx cy cw ch <<< "$(box c)"
check "1: the drop stacks c under b, one column" "$([ "$cx" -lt $((ax + aw)) ] && [ "$ax" -lt $((cx + cw)) ] && [ $((ay + ah + 14)) = "$cy" ] && echo 1)" "b $ax,$ay ${aw}x$ah c $cx,$cy"

# ---- 2. warm-up on, let go before the hold completes: no stack, the light out
setk true true
fresh; drag c $UX $UY 1000; at $((ARRIVE + 600)); W2=$(field warm); drag_end
sleep 0.5; S2=$(st)
check "2: (set-up) it was warming" "$(gt "$W2" 0.05)" "warm=$W2"
check "2: let go at 1 s: the plain drop, no stack" "$(is "$(lay)" "$R_UNDER")" "$(lay)"
check "2: ... and the light is out" "$(is "$(v "$S2" warm) $(v "$S2" level) $(v "$S2" lit)" "0.000 0.000 0")" "$S2"

# ---- 4. warming, then moved away: out within 0.6 s
# (the pointer arrives about 0.2 s into the drag; it leaves 1 s after that)
fresh; drag c $UX $UY 1000 "move $MX $MY 3" "wait 1200"; at $((ARRIVE + 600)); W4a=$(field warm)
at 1320; pic "$F/warm-4-fading.png"; W4b=$(field warm); at $((ARRIVE + 1000 + 700)); S4=$(st); drag_end
echo "4: warm $W4a, just after leaving $W4b"
check "4: (set-up) warming under b" "$(gt "$W4a" 0.05)" "warm=$W4a"
check "4: moved to the middle of a: the light out within 0.6 s, nothing armed" "$(is "$(v "$S4" warm) $(v "$S4" armed) $(v "$S4" lit)" "0.000 0 0")" "$S4"

# ---- the zoomed-out canvas
clear_all
cfg '{plugin={hyprdrive={mosaic={infinite_canvas=true}}}}'
setk $COLS $WARM
[ "$CONTROL" = 1 ] && setk false false
# drawn CLASS -> "x y w h" where the window is drawn now (the zoom draws off the layout)
drawn() { dbg windows | awk -v C="$1" '$1==C {for(i=1;i<=NF;i++){if($i=="pos")p=$(i+1); if($i=="size")s=$(i+1)}; split(p,a,"/"); split(s,b,"/"); split(a[1],xy,","); split(b[1],wh,"x"); print xy[1], xy[2], wh[1], wh[2]; exit}'; }
canvas() {
    clear_all
    for i in 1 2 3 4 5 6 7 8 9 10; do kexec swz$i 900 450; done; settle 4 geom
}
zoom_out() {  # Super down, the pointer past the slop: the canvas zooms out
    $R ptr move 960 540 >/dev/null; sleep 0.3; $R down Super >/dev/null
    $R ptr move 990 560 >/dev/null; sleep 0.1; $R ptr move 1020 580 >/dev/null; sleep 1.6
}
# pick T (the target) and D (the dragged): two zoomed tiles, T with nothing over its bottom zone
pick() {
    T=; D=
    for i in 1 2 3 4 5 6 7 8 9 10; do
        read -r x y w h <<< "$(drawn swz$i)"; [ -n "$h" ] || continue
        [ "$x" -ge 0 ] && [ "$y" -ge 0 ] && [ $((x + w)) -le 1920 ] && [ $((y + h)) -le 1080 ] && { [ -z "$T" ] && T=$i || { [ -z "$D" ] && D=$i; }; }
    done
    read -r TX TY TW TH <<< "$(drawn swz$T)"; read -r DX DY DW DH <<< "$(drawn swz$D)"
    ZX=$((TX + TW / 2)); ZY=$((TY + TH - TH / 8))
    echo "zoomed: T=swz$T $TX,$TY ${TW}x$TH D=swz$D $DX,$DY ${DW}x$DH"
}
zdrag() {  # zdrag HOLD_MS [steps] -- press on D's drawn centre, carry it to T's bottom zone, hold, let go
    local h=$1; shift
    $R ptr move $((DX + DW / 2)) $((DY + DH / 2)) >/dev/null; sleep 0.3
    $R ptr seq "down" "move $ZX $ZY 6" "wait $h" "$@" "up" >/dev/null 2>&1 &
    DRAG_PID=$!; _bg_pids="${_bg_pids:-} $DRAG_PID"; DRAG_T0=$(date +%s%N)
}
column() {  # 1 when swz$D sits right under swz$T in one column (the zoom let go)
    local tx ty tw th dx dy dw dh
    read -r tx ty tw th <<< "$(win swz$T '"\(.at[0]) \(.at[1]) \(.size[0]) \(.size[1])"' | tr -d '"')"
    read -r dx dy dw dh <<< "$(win swz$D '"\(.at[0]) \(.at[1]) \(.size[0]) \(.size[1])"' | tr -d '"')"
    # (within 1 px: a narrow window with an odd height centres on a half pixel)
    local e=$((dy - ty - th - 14))
    [ "$dx" -lt $((tx + tw)) ] && [ "$tx" -lt $((dx + dw)) ] && [ "${e#-}" -le 1 ] && echo 1 || echo 0
}

# ---- 5. zoomed out: warms, arms, the release stacks
canvas; zoom_out; pick; pic "$F/zoom-0-out.png"
zdrag 4000
at $((ARRIVE + 700)); pic "$F/zoom-1-warm.png"; S5a=$(st)
at $((ARRIVE + 2700)); pic "$F/zoom-2-armed.png"; S5b=$(st)
wait "$DRAG_PID" 2>/dev/null; sleep 0.3; S5c=$(st); pic "$F/zoom-3-dropped.png"
$R up Super >/dev/null; settle 5 geom
echo "5: $S5a"; echo "5: $S5b"
check "5: zoomed out, 0.7 s on T's bottom zone as drawn: warming (zoomed=1, warm > 0.1), the candidate T" \
    "$([ "$(v "$S5a" zoomed) $(v "$S5a" over) $(v "$S5a" zone) $(gt "$(v "$S5a" warm)" 0.1)" = "1 swz$T below 1" ] && echo 1)" "$S5a"
check "5: ... drawn at the zoom's scale (< 0.9)" "$(lt "$(v "$S5a" scale)" 0.9)" "$S5a"
check "5: past the hold: armed and lit" "$(is "$(v "$S5b" armed)$(v "$S5b" lit)" 11)" "$S5b"
D5=$(pixdiff "$F/zoom-0-out.png" "$F/zoom-2-armed.png")
check "5: the armed light is drawn (a frame unlike the zoomed view before)" "$([ "${D5##* }" -gt 2000 ] 2>/dev/null && echo 1)" "$D5"
check "5: the release stacks D under T in one column" "$(column)" "$(geom)"

# ---- 6. zoomed out, released before the hold completes: no column
canvas; zoom_out; pick
zdrag 1000; wait "$DRAG_PID" 2>/dev/null; sleep 0.4; $R up Super >/dev/null; settle 5 geom
check "6: zoomed out, let go after 1 s: no column" "$(is "$(column)" 0)" "$(geom)"

# ---- 7. zoomed out, a corner resize held on a zone: never arms
canvas; zoom_out; pick
# the bottom-right corner of D as drawn (zoomCornerAt: within 8 px of two edges)
$R ptr move $((DX + DW - 3)) $((DY + DH - 3)) >/dev/null; sleep 0.3
$R ptr seq "down" "move $ZX $ZY 6" "wait 2800" "up" >/dev/null 2>&1 &
DRAG_PID=$!; _bg_pids="${_bg_pids:-} $DRAG_PID"; DRAG_T0=$(date +%s%N)
at $((ARRIVE + 600)); S7a=$(st); at $((ARRIVE + 2600)); S7b=$(st)
wait "$DRAG_PID" 2>/dev/null; $R up Super >/dev/null; settle 5 geom
check "7: a zoomed corner resize on T's zone: no hold (dragging=-, warm 0, armed 0)" \
    "$(is "$(v "$S7a" dragging) $(v "$S7a" warm) $(v "$S7b" dragging) $(v "$S7b" armed) $(v "$S7b" plate)" "- 0.000 - 0 0.000")" "$S7a | $S7b"

# ---- 8. zoomed out, armed, then Super let go mid-drag: no light, nothing stacked
canvas; zoom_out; pick
zdrag 4500
at $((ARRIVE + 2700)); S8a=$(st); $R up Super >/dev/null
sleep 1.0; S8b=$(st)
wait "$DRAG_PID" 2>/dev/null; settle 5 geom; S8c=$(st)
check "8: (set-up) armed zoomed out" "$(is "$(v "$S8a" armed)$(v "$S8a" zoomed)" 11)" "$S8a"
check "8: Super let go mid-drag: the light out, the group gone" "$(is "$(v "$S8b" dragging) $(v "$S8b" level) $(v "$S8b" warm) $(v "$S8b" group)" "- 0.000 0.000 0")" "$S8b"
check "8: ... and nothing stacked" "$(is "$(column)" 0)" "$(geom)"
check "8: ... still out after the button is let go" "$(is "$(v "$S8c" level) $(v "$S8c" warm) $(v "$S8c" group)" "0.000 0.000 0")" "$S8c"

check "no BUG line in the log" "$(hlog 4000 | grep -c 'hyprdrive\] BUG' | grep -qx 0 && echo 1)" "$(hlog 4000 | grep -m1 'hyprdrive\] BUG')"
gate_end
