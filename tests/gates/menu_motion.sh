#!/usr/bin/env bash
# menu_motion -- the overview's context menus open and close exactly as a dock icon's does: same curves, grown out of what they hang off.
# Protects (owner, 2026-11-26, after testing 1.9.70): "the way the context menu
# in dock vs context menu in desktop strip is diff, make desktop strip context
# menu animate the same way" -- and the search result's menu with it.
# Read from `hyprdrive:debug menutrace` (every frame a menu drew: anim-clock ms
# since it opened / closed, the drawn box, the plate's full box, its anchor,
# the plate's and rows' fade), anim_scale 16 so each open is ~170 frames at 60 Hz.
# Per frame, against the plate's full box F and the anchor A (the dock's icon,
# the strip's cell, the result's row): scale s = vis.w / F.w, height h =
# vis.h / F.h, the centre's offset (vis centre - F centre) / F.w, the near
# edge's offset (the edge facing A, vis vs F) / F.h, and the two fades; the
# time normalised by the motion's length (menu_anim_ms open, 0.75 of it close).
# Asserts:
#   1. the dock menu (appa's icon): an open was traced, and it grows out of
#      its icon: centred (|centre offset| < 0.02), its near (bottom) edge still
#   2. the strip menu (desktop 2's cell, a right click off the cell's centre):
#      F is centred on the cell (+-1 px) and MENU_GAP below it
#   3. its open curves (s, h, centre offset, near edge, both fades) match the
#      dock menu's at the same normalised times within 0.02, and so do its
#      close curves (Escape)
#   4. the strip menu's frames come as often as the dock menu's (>= 80% of
#      the dock's count over the open)
#   5. the same for a result's menu (typed "gs", a right click on the
#      Gslaunch row, a third of the way in): F centred on the pointer's x
#      (+-1 px), MENU_GAP below the row; curves within 0.02; frames as often
# Control (--control --control-so <a build of 0dfc902: 1.9.70 + this trace,
# the overview menus as they were>): 2, 3 and 5 fail -- the menu's top-left
# corner hangs 4 px off the pointer and it grows out of that corner (strip:
# centre 148.5 px off, gap 3; the centre-offset curve 0.29 off the dock's at
# worst, open and close; the result's likewise); 1 and 4 pass there (the
# dock's own, and the overview's pacer: 224 frames against 227). Recorded
# 2026-11-26: control FAILS as it must. With the fix (native 1.9.70): worst
# curve difference 0.012 (a fade, between two frames), offsets 0.5 / 1.0 px.
source "$(dirname "$0")/lib.sh"
gate_begin mmo
control_build "a build of 0dfc902 (1.9.70 with debug menutrace), the overview menus as they were"
source "$GATES_DIR/search.lib"
SHEETS=${SHEETS:-$GOUT}
search_start
cfg '{plugin={hyprdrive={dock={autohide=false, menu_anim_ms=180}, anim_scale=16}}}'
for n in 1 2 3; do go $n; kw "w$n" 900 600; done
kw appa 700 450; kw gsalpha 700 450
go 1; sleep 1

mt() { dbg menutrace "$@" | sed 's/^.*debug: //'; }
menu() { dbg dockmenu | sed 's/^.*debug: //'; }
box_of() { menu | grep -o "$1 [-0-9]*,[-0-9]* [0-9]*x[0-9]*" | head -1 | awk '{print $(NF-1), $NF}'; }
centre() { set -- $(echo "$1" | tr ',x' '  '); echo "$(( $1 + $3 / 2 )) $(( $2 + $4 / 2 ))"; }
plate() { dbg stripclean | grep -o 'plate=[-0-9]*,[-0-9]* [0-9]*x[0-9]*' | head -1 | sed 's/plate=//; s/[,x]/ /g'; }
cells() { dbg stripclean | grep -o 'images=[0-9]*' | cut -d= -f2; }
# one open + close of a menu: clear the trace, OPEN (a command), 3.6 s, Escape, 3 s, the trace
film() { mt clear >/dev/null; eval "$1"; sleep 3.6; $R tap Escape >/dev/null; sleep 3; mt > "$GOUT/$2.trace"; }

# ------------------------------------------------------------ the dock menu
ICON=$(box_of 'icon appa')
[ -n "$ICON" ] || check "dockmenu reports appa's icon" 0 "$(menu | tr '\n' ' ')"
$R ptr move $(centre "$ICON") >/dev/null; sleep 1.5
film '$R ptr click right >/dev/null' dock

# ------------------------------------------------------------ the strip menu
$R overview >/dev/null; sleep 2.5
N=$(cells); N=${N:-4}
read -r PX PY PW PH <<<"$(plate)"
# desktop 2's cell, a third of the way in: the pointer is not the cell's centre
SX=$(( PX + PW * 3 / (2 * N) - PW / (6 * N) )); SY=$(( PY + PH / 2 ))
$R ptr move "$SX" "$SY" >/dev/null; sleep 1
film '$R ptr click right >/dev/null' strip

# ------------------------------------------------------------ a result's menu
$R type gs >/dev/null; until_s 3 '[ "$(sq)" = gs ] && [ "$(hasrow "Gslaunch Fixture" 0)" = 1 ]'
hb() { echo "$SN" | grep -A99 '^  mon HEADLESS-1 ' | grep '^    hit ' | while read -r _ idx _ _ _ _ _ b; do
    row=$(echo "$SN" | sed -n "s/^  row $idx c0 [a-z-]* \"\\(.*\\)\".*/\\1/p"); [ "$row" = "Gslaunch Fixture" ] && echo "$b"; done | head -1; }
# the pane unfolds on the slowed clock: its rows' boxes come once it has
for i in $(seq 1 40); do snap; HB=$(hb); [ -n "$HB" ] && break; sleep 0.25; done
sleep 1; snap; HB=$(hb)
read -r RX RY <<<"$(echo "$HB" | awk -F, '{ printf "%d %d", $1 + $3 / 3, $2 + $4 / 2 }')"
[ -n "$HB" ] || check "result: the Gslaunch row has a hit box" 0 "$(echo "$SN" | head -20)"
$R ptr move "$RX" "$RY" >/dev/null; sleep 1
film '$R ptr click right >/dev/null' result
$R tap Escape >/dev/null; $R tap Escape >/dev/null; sleep 0.5

# ------------------------------------------------------------ the curves
cmp() { # KIND (strip|result) [POINTER_X] -> the analysis lines
    python3 -I - "$GOUT/dock.trace" "$GOUT/$1.trace" "$1" "${2:-}" <<'PY'
import sys, re
dock_f, other_f, kind, px = sys.argv[1:5]
ANIM = 180.0  # dock:menu_anim_ms (set above)
def load(path, want):
    fr = []
    for l in open(path):
        m = re.match(r' f (\S+) (open|close) real=(\S+) ms=(\S+) p=(\S+) pa=(\S+) ra=(\S+) vis=(\S+) (\S+) plate=(\S+) (\S+) anchor=(\S+) (\S+)', l)
        if not m or m.group(1) not in want: continue
        b = lambda xy, wh: tuple(map(float, xy.split(','))) + tuple(map(float, wh.split('x')))
        fr.append(dict(kind=m.group(1), phase=m.group(2), real=float(m.group(3)), ms=float(m.group(4)), pa=float(m.group(6)), ra=float(m.group(7)),
                       vis=b(m.group(8), m.group(9)), plate=b(m.group(10), m.group(11)), anchor=b(m.group(12), m.group(13))))
    return fr
def metrics(f):
    vx, vy, vw, vh = f['vis']; x, y, w, h = f['plate']; ax, ay, aw, ah = f['anchor']
    below = y >= ay + ah - 1  # the plate hangs below its anchor: its near edge is its top
    near = (vy - y) if below else ((vy + vh) - (y + h))
    return dict(s=vw / w, h=vh / h, cx=((vx + vw / 2) - (x + w / 2)) / w, near=near / h, pa=f['pa'], ra=f['ra'])
def curve(fr, phase):
    dur = ANIM if phase == 'open' else ANIM * 0.75
    out = [(f['ms'] / dur, metrics(f)) for f in fr if f['phase'] == phase]
    return [(u, m) for u, m in out if 0.02 < u < 0.98]
def at(c, u, k):
    for (u0, m0), (u1, m1) in zip(c, c[1:]):
        if u0 <= u <= u1:
            t = 0 if u1 == u0 else (u - u0) / (u1 - u0)
            return m0[k] + (m1[k] - m0[k]) * t
    return None
D = load(dock_f, ('app',)); O = load(other_f, ('overlay',))
print('frames dock open %d close %d, %s open %d close %d' % (sum(f['phase'] == 'open' for f in D), sum(f['phase'] == 'close' for f in D),
      kind, sum(f['phase'] == 'open' for f in O), sum(f['phase'] == 'close' for f in O)))
if not D or not O:
    print('M: nodata'); sys.exit()
# placement
x, y, w, h = O[-1]['plate']; ax, ay, aw, ah = O[-1]['anchor']
cxo = (x + w / 2) - ((float(px) if px else ax + aw / 2))
gap = y - (ay + ah)
print('placement %s: plate %s anchor %s centre-offset %.1f gap %.1f' % (kind, O[-1]['plate'], O[-1]['anchor'], cxo, gap))
dx, dy, dw, dh = D[-1]['plate']; dax, day, daw, dah = D[-1]['anchor']
print('placement dock: centre-offset %.1f gap-to-foot %.1f' % ((dx + dw / 2) - (dax + daw / 2), day - (dy + dh)))
for phase in ('open', 'close'):
    cd, co = curve(D, phase), curve(O, phase)
    worst = {}
    for u, m in co:
        for k, v in m.items():
            ref = at(cd, u, k)
            if ref is None: continue
            worst[k] = max(worst.get(k, 0), abs(v - ref))
    dk = max((abs(m['cx']) for _, m in cd), default=9)
    nk = max((abs(m['near']) for _, m in cd), default=9)
    print('%s %s: n=%d dock n=%d dock|cx|max %.4f dock|near|max %.4f worst %s' % (phase, kind, len(co), len(cd), dk, nk, ' '.join('%s=%.4f' % kv for kv in sorted(worst.items()))))
    print('M: %s %d %d %.4f %.4f %.4f' % (phase, len(co), len(cd), max(worst.values(), default=9), dk, nk))
print('M: place %.1f %.1f' % (cxo, gap))
# frames over the open, real time
print('M: frames %d %d' % (sum(f['phase'] == 'open' for f in O), sum(f['phase'] == 'open' for f in D)))
PY
}
TOL=0.02
for K in strip result; do
    if [ $K = result ]; then A=$(cmp result "$RX"); else A=$(cmp strip); fi
    echo "$A" | grep -v '^M: ' | sed "s/^/  /"
    R_OPEN=$(echo "$A" | sed -n 's/^M: open //p'); R_CLOSE=$(echo "$A" | sed -n 's/^M: close //p')
    R_PLACE=$(echo "$A" | sed -n 's/^M: place //p'); R_FR=$(echo "$A" | sed -n 's/^M: frames //p')
    ok_curve() { awk -v t=$TOL -v w="$2" -v n="$1" 'BEGIN { print (n >= 10 && w + 0 <= t) ? 1 : 0 }'; }
    if [ $K = strip ]; then
        set -- $R_OPEN
        check "1: the dock menu traced its open ($2 frames)" "$(ge "${2:-0}" 10)" "$A"
        check "1: ... centred on its icon, its foot still (|cx| ${4:-?}, |near| ${5:-?})" "$(awk -v a="${4:-9}" -v b="${5:-9}" 'BEGIN { print (a < 0.02 && b < 0.02) ? 1 : 0 }')" "$A"
    fi
    set -- $R_PLACE
    check "$K: centred on its anchor (offset ${1:-?} px) and MENU_GAP off it (gap ${2:-?})" \
        "$(awk -v c="${1:-99}" -v g="${2:-99}" 'BEGIN { print (c >= -1 && c <= 1 && g >= 7 && g <= 9) ? 1 : 0 }')" "$A"
    set -- $R_OPEN
    check "$K: its open follows the dock menu's within $TOL (worst ${3:-?}, $1 frames)" "$(ok_curve "${1:-0}" "${3:-9}")" "$A"
    set -- $R_CLOSE
    check "$K: its close (Escape) follows the dock menu's within $TOL (worst ${3:-?}, $1 frames)" "$(ok_curve "${1:-0}" "${3:-9}")" "$A"
    set -- $R_FR
    check "$K: its frames come as often as the dock's ($1 vs $2 over the open)" "$(awk -v a="${1:-0}" -v b="${2:-1}" 'BEGIN { print (a >= 0.8 * b) ? 1 : 0 }')" "$A"
done
cp "$GOUT"/*.trace "$SHEETS/" 2>/dev/null || true
gate_end
