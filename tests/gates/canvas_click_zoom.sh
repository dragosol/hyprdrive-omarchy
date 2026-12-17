#!/usr/bin/env bash
# canvas_click_zoom -- a left click on no window of a canvas wider than the screen zooms it out and it stays out with no key held (mosaic:click_zoom).
#
# Owner, fedora, 2026-12-17: "click on desktop to toggle zoomed out mode and
# leave it on by default, and while in scratchpad that's fine because i still
# have the hover to exit".
#
# Steps (one rig, infinite canvas, all directions, four 900x700 windows --
# more than the 1920x1080 screen holds; empty space: the outer gap at x=20):
#   0. desktop 1 overflows: a window lies off screen
#   1. a click on empty space, no key held: every window drawn inside the screen
#   2. still zoomed out 1 s later, no key held (it stays)
#   3. hover a window and click it: zoomed back in, that window focused
#   4. click empty, click empty again: zoomed back in (the toggle)
#   5. two clicks 40 ms apart (the second before the first zoomed frame): not
#      left zoomed out, and the next click zooms out again (no stuck state)
#   6. the same four windows in special:scratchpad, shown: a click on empty
#      space zooms it out and the scratchpad stays shown; a second one zooms in,
#      still shown
#   7. a scratchpad that fits the screen (one window): a click on empty space
#      closes it (general:scratchpad_click_out as before)
#   8. mosaic:click_zoom = false: a click on empty desktop does not zoom
# Control: the build before this change (GATE_SO=<old build>): 1 fails there.
source "$(dirname "$0")/lib.sh"
gate_begin czm
rig_start
cfg '{general={layout="mosaic"}, plugin={hyprdrive={mosaic={spawn_at_cursor=false, infinite_canvas=true, canvas_directions="all"}}}}'
go 1

sp() { J monitors | jq -r '.[0].specialWorkspace.name'; }
drawn() { dbg windows | awk -v C="$1" '$1==C {for(i=1;i<=NF;i++){if($i=="pos")p=$(i+1); if($i=="size")s=$(i+1)}; split(p,a,"/"); split(s,b,"/"); split(a[1],xy,","); split(b[1],wh,"x"); print xy[1], xy[2], wh[1], wh[2]; exit}'; }
inside() { local x y w h; read -r x y w h <<< "$1"; [ -n "$h" ] && [ "$x" -ge 0 ] && [ "$y" -ge 0 ] && [ $((x + w)) -le 1920 ] && [ $((y + h)) -le 1080 ] && echo 1 || echo 0; }
alldrawn() { Z=""; zin=1; for c in $1; do local d; d=$(drawn $c); Z="$Z $c=${d// /,}"; [ "$(inside "$d")" = 1 ] || zin=0; done; }
click() { $R ptr move "$1" "$2" >/dev/null; sleep 0.15; $R ptr seq "down" "wait 50" "up" >/dev/null 2>&1; sleep "${3:-1.2}"; }
W4="cza czb czc czd"

$R ptr move 960 540 >/dev/null
for c in $W4; do kexec $c 900 700; done; settle 4 geom
alldrawn "$W4"
check "0: the desktop overflows (a window off screen)" "$(is $zin 0)" "$Z | $(geom)"

# ---- 1-2. click empty: zoomed out, and it stays
click 20 540
alldrawn "$W4"; Z1=$Z; z1=$zin
sleep 1
alldrawn "$W4"
check "1: a click on empty space zooms out (every window drawn on screen)" "$z1" "$Z1"
check "2: still zoomed out a second later, no key held" "$zin" "$Z"

# ---- 3. click a window: in on it
read -r x y w h <<< "$(drawn czd)"
$R ptr move $((x + w / 2)) $((y + h / 2)) >/dev/null; sleep 0.4
click $((x + w / 2)) $((y + h / 2)) 1.4
alldrawn "$W4"
check "3: a click on a window zooms back in, on it" "$([ $zin = 0 ] && [ "$(J activewindow | jq -r .class)" = czd ] && echo 1)" "focus=$(J activewindow | jq -r .class) $Z"

# ---- 4. the toggle
click 20 540; alldrawn "$W4"; za=$zin
click 20 540; alldrawn "$W4"
check "4: click empty twice: out, then back in" "$([ $za = 1 ] && [ $zin = 0 ] && echo 1)" "out=$za now $Z"

# ---- 5. two quick clicks
$R ptr move 20 540 >/dev/null; sleep 0.15
$R ptr seq "down" "wait 10" "up" "wait 40" "down" "wait 10" "up" >/dev/null 2>&1; sleep 1.4
alldrawn "$W4"; zq=$zin
click 20 540; alldrawn "$W4"
check "5: two quick clicks leave it zoomed in, and the next click zooms out" "$([ $zq = 0 ] && [ $zin = 1 ] && echo 1)" "after-quick=$zq next=$Z"
click 20 540

# ---- 6. a scratchpad on the canvas
for c in $W4; do ev "hl.dispatch(hl.dsp.window.move({ window = [[address:$(addr_of $c)]], workspace = \"special:scratchpad\", follow = false }))"; done
sleep 0.6
ev 'hl.dispatch(hl.dsp.workspace.toggle_special("scratchpad"))'; settle 4 geom
click 20 540; alldrawn "$W4"; zs=$zin; s1=$(sp)
click 20 540; alldrawn "$W4"
check "6: scratchpad: a click on empty space zooms it out, still shown" "$([ $zs = 1 ] && [ "$s1" = special:scratchpad ] && echo 1)" "sp=$s1 $Z"
check "6: ... a second click zooms it back in, still shown" "$([ $zin = 0 ] && [ "$(sp)" = special:scratchpad ] && echo 1)" "sp=$(sp) $Z"

# ---- 7. a scratchpad that fits: click-out as before
for c in czb czc czd; do ev "hl.dispatch(hl.dsp.window.move({ window = [[address:$(addr_of $c)]], workspace = \"1\", follow = false }))"; done
sleep 0.8; settle 4 geom
click 20 540
check "7: a scratchpad that fits the screen: a click on empty space closes it" "$(is "$(sp)" "")" "sp=$(sp) $(geom)"

# ---- 8. the setting off
ev "hl.dispatch(hl.dsp.window.move({ window = [[address:$(addr_of cza)]], workspace = \"1\", follow = false }))"; sleep 0.8; settle 4 geom
cfg '{plugin={hyprdrive={mosaic={click_zoom=false}}}}'; sleep 0.3
click 20 540; alldrawn "$W4"
check "8: click_zoom off: a click on empty desktop does not zoom" "$(is $zin 0)" "$Z"

gate_end
