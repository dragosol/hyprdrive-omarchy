#!/usr/bin/env bash
# zoom_dock_room -- with the dock out over a zoomed-out canvas (dock:show_while_zoomed), the zoomed-out windows are fitted above the dock, not under it.
#
# Owner, fedora, 2026-12-17: "when zooming out and dock is revealed on
# zoomout, carve out a reserved region for the dock so it doesn't occlude
# zoomed out windows".
#
# Fixture: infinite canvas, four 900x700 windows (more than the 1920x1080
# screen). The rig's dock pill rests at y ~990..1070; its top is read from a
# frame (the first row from the bottom whose middle is not the wallpaper is
# too fragile), so the gate asserts against a fixed line under it: 985.
#   1. zoomed out by a click: every window drawn, and the lowest drawn bottom
#      above 985 (the dock's band left free)
#   2. dock:show_while_zoomed = false: zoomed out again, the canvas uses the
#      full height (the lowest bottom below 985) -- the carve is the setting's
source "$(dirname "$0")/lib.sh"
gate_begin zdr
rig_start
cfg '{general={layout="mosaic"}, plugin={hyprdrive={mosaic={spawn_at_cursor=false, infinite_canvas=true, canvas_directions="all"}}}}'
go 1

drawn() { dbg windows | awk -v C="$1" '$1==C {for(i=1;i<=NF;i++){if($i=="pos")p=$(i+1); if($i=="size")s=$(i+1)}; split(p,a,"/"); split(s,b,"/"); split(a[1],xy,","); split(b[1],wh,"x"); print xy[1], xy[2], wh[1], wh[2]; exit}'; }
lowest() { local m=0 x y w h; for c in $W4; do read -r x y w h <<< "$(drawn $c)"; [ -n "$h" ] && [ $((y + h)) -gt $m ] && m=$((y + h)); done; echo $m; }
click() { $R ptr move "$1" "$2" >/dev/null; sleep 0.15; $R ptr seq "down" "wait 50" "up" >/dev/null 2>&1; sleep "${3:-1.4}"; }
W4="zra zrb zrc zrd"

$R ptr move 960 540 >/dev/null
for c in $W4; do kexec $c 900 700; done; settle 4 geom

click 20 540; L1=$(lowest)
shot "$GOUT/zoomed.png"
check "1: zoomed out with the dock shown: the lowest window ends above the dock (< 985)" "$([ "$L1" -gt 0 ] && [ "$L1" -lt 985 ] && echo 1)" "lowest bottom $L1"
click 20 540

cfg '{plugin={hyprdrive={dock={show_while_zoomed=false}}}}'; sleep 0.3
click 20 540; L2=$(lowest)
check "2: show_while_zoomed off: the canvas uses the full height (lowest bottom >= 985)" "$(ge "$L2" 985)" "lowest bottom $L2"
click 20 540

gate_end
