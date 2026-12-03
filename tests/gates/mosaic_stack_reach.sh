#!/usr/bin/env bash
# mosaic_stack_reach -- a stack taller than the screen on the canvas: focus moved to a member off screen brings it into view, the edge push pans up and down to it, zoomed out it fits whole; a window dragged out of its column (zoomed in and out) or "Remove from Stack" leaves it.
# Protects: the owner, 2026-12-03, on mosaic:stack_columns: "it doesn't move
#   focus to a stack item off the screen nor does the 'push with cursor through
#   edge' move my view toward that app in the stack", "not even zoom out shows
#   the stack fully", "I also can't remove items from the stack easily".
#   Cause of the first three: packCanvas cut every ITEM to the screen, a
#   stack's column included, so the canvas came out a screen tall and the
#   column ran off it -- the view's pan range never reached the rest and the
#   zoomed-out fit was of the cut canvas (MosaicCanvas.hpp packCanvas
#   `clamped`, MosaicParts.hpp arrangeCanvas). Unstacking: zoomed out, a drag
#   out kept the window in its stack and the column moved where it was let go
#   (zoomRelease, leaveStack).
#
# Steps (one rig, infinite canvas, all directions, four 900x400 windows
# Super+dragged into ONE column -- 1630 px, taller than the 1080 screen):
#   1. focus moved down the column by the plugin's focus dispatcher (and up
#      again): each window focused lies wholly on screen
#   2. focus given to the top window by address (as a dock click or a switch):
#      it lies on screen
#   3. the edge push: from the top window, the pointer pushed through the
#      bottom edge -- the bottom window comes on screen; through the top edge
#      -- the top one again (the same push, the same settings, as sideways)
#   4. zoomed out (Super held): every window's drawn box lies inside the screen
#      (frame: zoom-whole-stack.png)
#   5. canvas_directions = horizontal: focus down the column still brings each
#      window on screen
#   6. zoomed out, tkc dragged out of the column to the left and let go: it is
#      no longer in a stack (mosaicstack group), its x is off the column's,
#      the other three still one column with no gap
#   7. zoomed in, Super+drag of tkb out to the left: out of its stack too
#   8. the overview tile menu: "Remove from Stack" offered on a stacked window,
#      not on tkc (no stack); chosen on tka: tka beside the column (to its
#      right, at no overlap), the column left is tkd alone -- no stack (a
#      stack of one dissolves)
# Control: the build before the fix (run.sh --control --control-so <9d4be68^ build>):
# 1, 3, 4 and 6 fail there.
source "$(dirname "$0")/lib.sh"
gate_begin stkr
control_build "the build before the stack-reach fix (git 9d4be68^)"
rig_start
trace_on
cfg '{general={layout="mosaic"}, plugin={hyprdrive={mosaic={spawn_at_cursor=false, infinite_canvas=true, canvas_directions="all", stack_columns=true, stack_warmup=false, stack_hold_ms=1000}}}}'
ev 'hl.bind("SUPER + mouse:272", hl.dsp.window.drag(), { mouse = true })'
go 1
F=$GOUT/frames; mkdir -p "$F"; chmod 755 "$F"
source "$(dirname "$0")/search.lib"; SN=

tb() { win "$1" '"\(.at[0]) \(.at[1]) \(.size[0]) \(.size[1])"' | tr -d '"'; }
inview() { local x y w h; read -r x y w h <<< "$(tb "$1")"; [ -n "$h" ] && [ "$x" -ge 0 ] && [ "$y" -ge 0 ] && [ $((x + w)) -le 1920 ] && [ $((y + h)) -le 1080 ] && echo 1 || echo 0; }
active() { J activewindow | jq -r .class; }
fdir() { hq eval "hl.dispatch(hl.plugin.hyprdrive.focus(\"$1\"))" >/dev/null; sleep 1; }
hold() { # hold WHO X Y MS -- Super+drag WHO's middle to X Y, wait MS there, let go
    local bx by bw bh; read -r bx by bw bh <<< "$(tb "$1")"
    $R ptr move $((bx + bw / 2)) $((by + bh / 2)) >/dev/null; sleep 0.2
    $R down Super >/dev/null
    $R ptr seq "down" "move $2 $3 6" "wait $4" "up" >/dev/null 2>&1
    $R up Super >/dev/null; settle 4 geom
}
under() { local x y w h; read -r x y w h <<< "$(tb "$2")"; hold "$1" $((x + w / 2)) $((y + h - 30)) 1700; }
drawn() { dbg windows | awk -v C="$1" '$1==C {for(i=1;i<=NF;i++){if($i=="pos")p=$(i+1); if($i=="size")s=$(i+1)}; split(p,a,"/"); split(s,b,"/"); split(a[1],xy,","); split(b[1],wh,"x"); print xy[1], xy[2], wh[1], wh[2]; exit}'; }
zoom_out() { $R ptr move 960 540 >/dev/null; sleep 0.3; $R down Super >/dev/null; $R ptr move 990 560 >/dev/null; sleep 0.1; $R ptr move 1020 580 >/dev/null; sleep 1.6; }

$R ptr move 960 1000 >/dev/null
for c in tka tkb tkc tkd; do kexec $c 900 400; done; settle 4 geom
under tkb tka; under tkc tkb; under tkd tkc
echo "column: $(geom)"
read -r ax ay aw ah <<< "$(tb tka)"; read -r dx dy dw dh <<< "$(tb tkd)"
check "0: one column of four, taller than the screen" "$([ "$ax" = "$dx" ] && [ $((dy + dh - ay)) -gt 1080 ] && echo 1)" "$(geom)"

# ---- 1. focus down and up the column
focus "$(addr_of tka)"; sleep 1.2
R1=""; for d in d d d u u u; do fdir $d; R1="$R1 $d:$(active):$(inview "$(active)")"; done
check "1: focus down and up the column: every window focused lies on screen" "$(echo "$R1" | grep -q ':0' && echo 0 || echo 1)" "$R1"
check "1: ... it walked the column (tkd reached)" "$(echo "$R1" | grep -q 'tkd' && echo 1)" "$R1"

# ---- 2. focus by address (a dock click, a switch)
fdir d; fdir d; fdir d; focus "$(addr_of tka)"; sleep 1.2
check "2: tka focused by address from the bottom: on screen" "$(inview tka)" "$(tb tka)"
focus "$(addr_of tkd)"; sleep 1.2
check "2: tkd focused by address from the top: on screen" "$(inview tkd)" "$(tb tkd)"

# ---- 3. the edge push
focus "$(addr_of tka)"; sleep 1.2
$R ptr move 960 1077 >/dev/null; sleep 0.4; $R ptr rel 0 40 60 16 >/dev/null; sleep 1.2
shot "$F/push-down.png"
check "3: pushed through the bottom edge: tkd on screen" "$(inview tkd)" "$(tb tkd) focus $(active)"
$R ptr move 960 2 >/dev/null; sleep 0.4; $R ptr rel 0 -40 60 16 >/dev/null; sleep 1.2
check "3: pushed through the top edge: tka on screen" "$(inview tka)" "$(tb tka) focus $(active)"

# ---- 4. zoomed out
zoom_out
Z=""; zin=1; for c in tka tkb tkc tkd; do read -r x y w h <<< "$(drawn $c)"; Z="$Z $c=$x,$y,${w}x$h"; { [ -n "$h" ] && [ "$x" -ge 0 ] && [ "$y" -ge 0 ] && [ $((x + w)) -le 1920 ] && [ $((y + h)) -le 1080 ]; } || zin=0; done
shot "$F/zoom-whole-stack.png"
check "4: zoomed out: every window of the column drawn inside the screen" "$zin" "$Z"

# ---- 6. zoomed out, tkc dragged out of the column
read -r x y w h <<< "$(drawn tkc)"
$R ptr move $((x + w / 2)) $((y + h / 2)) >/dev/null; sleep 0.3
$R ptr seq "down" "move 150 $((y + h / 2)) 8" "wait 400" "up" >/dev/null 2>&1; sleep 0.8
shot "$F/zoom-dragged-out.png"
$R up Super >/dev/null; settle 4 geom
echo "after zoomed drag-out: $(geom)"
read -r cx cy cw ch <<< "$(tb tkc)"; read -r ax ay aw ah <<< "$(tb tka)"; read -r bx by bw bh <<< "$(tb tkb)"; read -r dx dy dw dh <<< "$(tb tkd)"
check "6: zoomed out, dragged out: tkc out of the column (its x off the column's)" "$([ $((cx + cw / 2)) != $((ax + aw / 2)) ] && echo 1)" "$(geom)"
check "6: ... the rest one column, no gap (tka, tkb, tkd)" "$([ "$ax" = "$bx" ] && [ "$bx" = "$dx" ] && [ $((by - ay - ah)) -le 20 ] && [ $((dy - by - bh)) -le 20 ] && echo 1)" "$(geom)"

# ---- 7. zoomed in, Super+drag of tkb out
focus "$(addr_of tkb)"; sleep 1.2
read -r bx by bw bh <<< "$(tb tkb)"
hold tkb 120 $((by + bh / 2 < 60 ? 60 : by + bh / 2 > 1000 ? 1000 : by + bh / 2)) 400
read -r ax ay aw ah <<< "$(tb tka)"; read -r bx by bw bh <<< "$(tb tkb)"; read -r dx dy dw dh <<< "$(tb tkd)"
check "7: zoomed in, Super+drag out: tkb out of the column" "$([ $((bx + bw / 2)) != $((ax + aw / 2)) ] && echo 1)" "$(geom)"
check "7: ... tka and tkd one column, no gap" "$([ "$ax" = "$dx" ] && [ $((dy - ay - ah)) -le 20 ] && echo 1)" "$(geom)"

# ---- 8. the overview tile menu
menu() { dbg dockmenu | sed 's/^.*debug: //'; }
row_of() { menu | grep "^ row [0-9]* kind [0-9]* \"$1\"" | head -1; }
centre() { grep -o '[-0-9]*,[-0-9]* [0-9]*x[0-9]*' | head -1 | awk -F'[, x]' '{ printf "%d %d", $1 + $3 / 2, $2 + $4 / 2 }'; }
click_row() { local c; c=$(row_of "$1" | sed 's/action=.*//' | centre); [ -n "$c" ] || return 1; $R ptr move $c >/dev/null; sleep 0.2; $R ptr click left >/dev/null; sleep 0.7; }
tile_of() { dbg tile "$1" | grep -o "tile $1 [0-9 -]*" | awk '{print $3, $4, $5, $6}'; }
rclick() { local t; settle 3 "tile_of $1"; t=$(tile_of "$1"); [ -n "$t" ] || return 1; set -- $t; $R ptr move $(( $1 + $3 / 2 )) $(( $2 + $4 / 2 )) >/dev/null; sleep 0.3; $R ptr click right >/dev/null; sleep 0.7; }
ovs() { snap; sk overviews; }
$R overview >/dev/null; until_s 4 '[ "$(sk overviews)" = 1 ]'; sleep 0.8
rclick tkc; M1=$(menu | grep -c '"Remove from Stack"'); $R tap Escape >/dev/null; sleep 0.4
check "8: tkc (no stack): no Remove from Stack" "$(is "$M1" 0)" "$(menu | grep row | tr '\n' ';')"
rclick tka; M2=$(menu | grep -c '"Remove from Stack"'); shot "$F/menu-remove-from-stack.png"
check "8: tka (in a stack): Remove from Stack offered" "$(is "$M2" 1)" "$(menu | grep row | tr '\n' ';')"
read -r dx0 dy0 dw0 dh0 <<< "$(tb tkd)"
click_row "Remove from Stack"; sleep 0.6
check "8: ... chosen: the overview stays" "$(is "$(ovs)" 1)" "overviews $(ovs)"
$R tap Escape >/dev/null; sleep 1.5; settle 4 geom
echo "after Remove from Stack: $(geom)"
read -r ax ay aw ah <<< "$(tb tka)"; read -r dx dy dw dh <<< "$(tb tkd)"
check "8: tka beside its former column (to its right, no overlap)" "$([ "$ax" -ge $((dx + dw)) ] && echo 1)" "$(geom)"
check "8: ... the trace has tka leaving its stack, beside it" "$(trace | grep -c 'stack: tka leaves its stack (beside it)' | awk '{print ($1 >= 1)}')" "$(trace | grep 'stack:' | tail -3 | tr '\n' ';')"
$R overview >/dev/null; until_s 4 '[ "$(sk overviews)" = 1 ]'; sleep 0.8
rclick tkd; M3=$(menu | grep -c '"Remove from Stack"'); $R tap Escape >/dev/null; sleep 0.3; $R tap Escape >/dev/null; sleep 0.8
check "8: tkd, its stack of one dissolved: no Remove from Stack" "$(is "$M3" 0)" "$(menu | grep row | tr '\n' ';')"

# ---- 5. horizontal: a column taller than the screen still reached
for a in $(J clients | jq -r '.[] | .address'); do close_win "$a"; done; wait_for 5 '[ "$(nclients)" = 0 ]'; sleep 0.5
cfg '{plugin={hyprdrive={mosaic={canvas_directions="horizontal"}}}}'
for c in tka tkb tkc tkd; do kexec $c 900 400; done; settle 4 geom
under tkb tka; under tkc tkb; under tkd tkc
focus "$(addr_of tka)"; sleep 1.2
R5=""; for d in d d d; do fdir $d; R5="$R5 $d:$(active):$(inview "$(active)")"; done
check "5: horizontal canvas: focus down the column, every window on screen" "$([ -n "$R5" ] && ! echo "$R5" | grep -q ':0' && echo "$R5" | grep -q tkd && echo 1)" "$R5 $(geom)"
$R ptr move 960 2 >/dev/null; sleep 0.4; $R ptr rel 0 -40 60 16 >/dev/null; sleep 1.2
check "5: horizontal canvas: pushed through the top edge, tka on screen" "$(inview tka)" "$(tb tka)"

gate_end
