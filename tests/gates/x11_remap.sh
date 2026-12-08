#!/usr/bin/env bash
# x11_remap -- an X11 window withdrawn and mapped again (Wine's game window) starts clean: no stale own-size tile, no stale MAXIMIZED.
# Protects: WoW on fedora, 2026-12-08. Wine withdraws a game's window and maps
# the SAME window again. (1) OwnSizeTile kept its pseudotile across the remap
# (it let go only on a float toggle or a resize request): mapped again without
# its fixed size hints, Hyprland set its pseudo size to the last box less
# 10x10, so it shrank 10x10 a remap (1802x1127 -> 1762x1087), stale min size
# on. (2) CXWaylandSurface::m_maximized (XGeometry's tellMaximized) outlived
# the unmap: mapped again FSMODE_NONE, X was still told MAXIMIZED_VERT/HORZ.
# Fixture: tests/rig/xstate/x_remap.c (class x_remap), on general:open_tiled.
# Asserts:
#   A. mapped with min = max 600x400 hints: tiled at 600x400; then withdrawn and
#      mapped again WITHOUT hints, four times: the same size every time, and
#      bigger than 600x400 (a tile's size, not a shrinking pseudo box)
#   B. withdrawn, mapped with 500x300 hints: tiled at its new own size 500x300
#   C. maximized by a _NET_WM_STATE request (X told MAXIMIZED), then withdrawn
#      and mapped again, twice: Hyprland's client mode 0 and _NET_WM_STATE
#      without MAXIMIZED each time
#   D. after XGeometry opened its own X connection, a user maximize toggle
#      (hl.dsp.window.fullscreen maximized) tells X MAXIMIZED and takes it back
#      (connection() used to call shutdown(), which dropped the listeners)
# Control: --so 08e173c: A shrinks 590x390, 580x380, ...; C keeps MAXIMIZED
# with fullscreenClient 0; D never tells X. Recorded 2026-12-08: FAILS.
source "$(dirname "$0")/lib.sh"
gate_begin xremap
control_build "08e173c"
cc -O2 -o "$GOUT/x_remap" "$ROOT/tests/rig/xstate/x_remap.c" -lX11 || skip "cannot build x_remap (Xlib headers?)"
chmod 755 "$GOUT" "$GOUT/x_remap"
rm -f "$GOUT/cmd"; mkfifo -m 666 "$GOUT/cmd"; chmod 666 "$GOUT/cmd"
xdisplay() { hlog 4000 | grep -o 'DISPLAY: :[0-9]*' | tail -1 | grep -o ':[0-9]*$'; }
client_log() { SU sh -c "ls -t $ST/client.*.log" | head -1; }
say() { echo "$*" > "$GOUT/cmd"; sleep 0.3; }
size() { win x_remap '"\(.size[0])x\(.size[1])"' | tr -d '"'; }
mode() { win x_remap '"\(.fullscreen)/\(.fullscreenClient)"' | tr -d '"'; }
mapped() { [ -n "$(win x_remap .address)" ]; }
remap() { say unmap; wait_for 4 '! mapped'; for c in "$@"; do say "$c"; done; say map; wait_for 4 mapped; settle 4 size; }
netstate() { SU env DISPLAY="$D" xprop -id "$XID" _NET_WM_STATE 2>&1 | head -1; }

rig_start
cfg '{plugin={hyprdrive={general={open_tiled=true}}}}'; sleep 0.3
trace_on
wait_for 6 '[ -n "$(xdisplay)" ]' || { $R win env DISPLAY=:99 true >/dev/null 2>&1; wait_for 6 '[ -n "$(xdisplay)" ]'; }
D=$(xdisplay); [ -n "$D" ] || skip "XWayland never announced a display"
$R win env DISPLAY="$D" "$GOUT/x_remap" "$GOUT/cmd" >/dev/null
wait_for 4 '[ -n "$(SU head -1 "$(client_log)" 2>/dev/null | grep -oE "0x[0-9a-f]+")" ]'
XID=$(SU head -1 "$(client_log)" | grep -oE '0x[0-9a-f]+')
[ -n "$XID" ] || skip "x_remap did not start ($(SU cat "$(client_log)" 2>/dev/null | head -2))"

# A. fixed size, then remapped without hints
say "hints 600 400"; say map; wait_for 4 mapped; settle 4 size
check "A: mapped with fixed 600x400 hints: tiled at its own size" "$(is "$(size)/$(win x_remap .floating)" 600x400/false)" "$(size) floating=$(win x_remap .floating)"
sizes=; for i in 1 2 3 4; do remap nohints; sizes="$sizes $(size)"; done
first=${sizes# }; first=${first%% *}
check "A: remapped without hints 4x: the same size every time (no 10x10 shrink)" "$(is "$(echo $sizes | tr ' ' '\n' | sort -u | wc -l)" 1)" "sizes:$sizes"
check "A: ... and a tile's size, not the old pseudo box" "$(ge "${first%x*}" 601)" "sizes:$sizes"
echo "      A sizes:$sizes"

# B. fixed hints again, at another size
remap "hints 500 300"
check "B: remapped with 500x300 hints: tiled at its new own size" "$(is "$(size)/$(win x_remap .floating)" 500x300/false)" "$(size) floating=$(win x_remap .floating)"

# C. maximized, then remapped
remap nohints
say max; wait_for 3 '[ "$(mode | cut -d/ -f2)" = 1 ]'; sleep 0.5
XP=$(netstate)
check "C: maximized by its request: X told MAXIMIZED" "$(echo "$XP" | grep -q MAXIMIZED_HORZ && echo 1)" "$(mode) $XP"
seq=; for i in 1 2; do
    remap nohints; sleep 0.5
    XP=$(netstate); seq="$seq [$(mode) $(echo "$XP" | grep -o 'MAXIMIZED_[A-Z]*' | tr '\n' ',')]"
    check "C: remap $i: client mode not maximized" "$(is "$(mode | cut -d/ -f2)" 0)" "$(mode)"
    check "C: remap $i: _NET_WM_STATE without MAXIMIZED" "$(echo "$XP" | grep -q MAXIMIZED && echo 0 || echo 1)" "$XP"
done
echo "      C states:$seq"

# D. a maximize the user makes reaches X, also after XGeometry's own X
# connection came up (`xgeom` opens it; it used to drop the listeners)
dbg xgeom >/dev/null
A=$(win x_remap .address | tr -d '"')
ev "hl.dispatch(hl.dsp.window.fullscreen({ window = [[address:$A]], mode = \"maximized\", action = \"toggle\" }))"; sleep 0.6
on="$(mode) $(netstate | grep -o 'MAXIMIZED_[A-Z]*' | tr '\n' ',')"
ev "hl.dispatch(hl.dsp.window.fullscreen({ window = [[address:$A]], mode = \"maximized\", action = \"toggle\" }))"; sleep 0.6
off="$(mode) $(netstate | grep -o 'MAXIMIZED_[A-Z]*' | tr '\n' ',')"
check "D: a user maximize tells X MAXIMIZED, and un-maximize takes it back" "$(echo "$on" | grep -q '/1 .*MAXIMIZED_HORZ' && echo "$off" | grep -qv MAXIMIZED && echo 1)" "on=[$on] off=[$off]"
say quit
gate_end
