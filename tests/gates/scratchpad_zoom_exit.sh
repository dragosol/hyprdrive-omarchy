#!/usr/bin/env bash
# scratchpad_zoom_exit -- a zoomed-out scratchpad still exits by the bar's hover, and a scratchpad shown over the overview closes it (general:scratchpad_closes_overview).
#
# Owner, fedora, 2026-12-17: "hover to exit scratchpad doesnt work when apps
# are zoomed out in scratchpad"; "when in overview, opening scratchpad should
# close overview".
#
# Steps (one rig, infinite canvas, a bar (Quickshell layer, top, 40 px), four
# 900x700 windows in special:scratchpad -- more than the screen holds):
#   1. the scratchpad shown, a click on empty space zooms it out (as
#      canvas_click_zoom)
#   2. zoomed out, the pointer rests on the bar: the scratchpad hides
#   3. shown again: not zoomed out any more (the zoom ended with it)
#   4. the overview open, the scratchpad toggled by its bind: the overview
#      closes and the scratchpad is shown
#   5. general:scratchpad_closes_overview = false: the overview stays open
# Control: the build before this change (GATE_SO=<old build>): 2 and 4 fail there.
source "$(dirname "$0")/lib.sh"
gate_begin spzx
rig_start
cfg '{general={layout="mosaic"}, plugin={hyprdrive={mosaic={spawn_at_cursor=false, infinite_canvas=true, canvas_directions="all"}}}}'
go 1

cat > "$GOUT/bar.qml" <<'EOF'
import Quickshell
import Quickshell.Wayland
import QtQuick
ShellRoot {
  PanelWindow {
    WlrLayershell.namespace: "gatebar"
    WlrLayershell.layer: WlrLayer.Top
    anchors { top: true; left: true; right: true }
    margins { top: 4; left: 4; right: 4 }
    implicitHeight: 40
    color: "#203040"
  }
}
EOF
chmod 644 "$GOUT/bar.qml"
$R win qs -n -p "$GOUT/bar.qml" >/dev/null 2>&1; sleep 1.5

sp() { J monitors | jq -r '.[0].specialWorkspace.name'; }
ov() { hq dispatch "hl.plugin.hyprdrive.overview(\"$1\")" >/dev/null 2>&1; }
nov() { dbg gesture state | grep -o '[0-9] overview(s) open' | cut -c1; }
toggle() { ev 'hl.dispatch(hl.dsp.workspace.toggle_special("scratchpad"))'; }
drawn() { dbg windows | awk -v C="$1" '$1==C {for(i=1;i<=NF;i++){if($i=="pos")p=$(i+1); if($i=="size")s=$(i+1)}; split(p,a,"/"); split(s,b,"/"); split(a[1],xy,","); split(b[1],wh,"x"); print xy[1], xy[2], wh[1], wh[2]; exit}'; }
inside() { local x y w h; read -r x y w h <<< "$1"; [ -n "$h" ] && [ "$x" -ge 0 ] && [ "$y" -ge 0 ] && [ $((x + w)) -le 1920 ] && [ $((y + h)) -le 1080 ] && echo 1 || echo 0; }
alldrawn() { Z=""; zin=1; for c in $W4; do local d; d=$(drawn $c); Z="$Z $c=${d// /,}"; [ "$(inside "$d")" = 1 ] || zin=0; done; }
click() { $R ptr move "$1" "$2" >/dev/null; sleep 0.15; $R ptr seq "down" "wait 50" "up" >/dev/null 2>&1; sleep "${3:-1.2}"; }
W4="sxa sxb sxc sxd"

$R ptr move 960 540 >/dev/null
for c in $W4; do kexec $c 900 700; done; settle 4 geom
for c in $W4; do ev "hl.dispatch(hl.dsp.window.move({ window = [[address:$(addr_of $c)]], workspace = \"special:scratchpad\", follow = false }))"; done
sleep 0.6; toggle; settle 4 geom

# ---- 1. zoomed out by a click
click 20 540; alldrawn
check "1: scratchpad shown and zoomed out by a click" "$([ "$(sp)" = special:scratchpad ] && [ $zin = 1 ] && echo 1)" "sp=$(sp) $Z"

# ---- 2. rest on the bar
$R ptr move 960 300 >/dev/null; sleep 0.2; $R ptr move 960 24 >/dev/null; sleep 1.4
check "2: zoomed out, resting on the bar hides the scratchpad" "$(is "$(sp)" "")" "sp=$(sp)"

# ---- 3. shown again: zoomed in
$R ptr move 960 540 >/dev/null; sleep 0.3; toggle; settle 4 geom; sleep 0.5; alldrawn
check "3: shown again, not zoomed out (the zoom ended with it)" "$([ "$(sp)" = special:scratchpad ] && [ $zin = 0 ] && echo 1)" "sp=$(sp) $Z"
toggle; sleep 0.8

# ---- 4. the overview, then the scratchpad
ov toggle; sleep 1.2; o1=$(nov)
toggle; sleep 1.4
check "4: overview open, the scratchpad's bind closes it and shows the scratchpad" "$([ "$o1" = 1 ] && [ "$(nov)" = 0 ] && [ "$(sp)" = special:scratchpad ] && echo 1)" "before=$o1 after=$(nov) sp=$(sp)"
toggle; sleep 0.8

# ---- 5. the setting off
cfg '{plugin={hyprdrive={general={scratchpad_closes_overview=false}}}}'; sleep 0.3
ov toggle; sleep 1.2; toggle; sleep 1.4
check "5: scratchpad_closes_overview off: the overview stays open" "$(is "$(nov)" 1)" "open=$(nov) sp=$(sp)"
ov toggle; sleep 1

gate_end
