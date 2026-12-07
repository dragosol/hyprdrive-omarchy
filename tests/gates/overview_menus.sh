#!/usr/bin/env bash
# overview_menus -- the overview's context menus (a desktop in the strip, a search result) and what search learns.
# Protects: the owner's request 2026-11-26 ("a context menu inside overview, for
# both desktop strip and search results, with useful options ... 'move this
# desktop' or 'clear empty desktops' ... 'suggest this result first on filter'
# ... improve search results automatically when user frequently ... presses
# enter on something that isn't the first result ... 'never show this'").
# Asserts (one window on 1 2 4, desktop 3 an empty hole, 1 shown):
#   A. THE STRIP'S MENU
#    1. a right click (press, release, no move) on desktop 2's cell opens an
#       overlay menu (debug dockmenu: "menu overlay") with Move Left | Move
#       Right, New Desktop After This, Move Windows to, Clear Empty Desktops,
#       Close All Windows; the overview stays open
#    2. Escape closes the menu and NOT the overview
#    3. reopened, a click on Move Right: desktop 2's window is on 3 now (the
#       hole moved left: populated 1 3 4), the overview still open
#    4. Clear Empty Desktops: populated 1 2 3, the windows in their order
#    5. a right PRESS on the empty desktop after the last opens its menu at
#       once (the drag would not pick it up): Remove This Desktop greyed (the
#       spare), Move Windows to greyed (nothing to move)
#    6. Close All Windows asks again in place ("Click again to close 1
#       window"), the window still there; the second click closes it. The
#       plate is as wide before the click as after it (measured for the
#       confirm when the menu was built), and the confirm row's text, hovered
#       (the lift), ends MENU_PAD_X (14 px) inside the plate's right edge
#       (owner, 2026-11-26: it ran over the edge)
#    7. a right DRAG of a desktop still moves it (no menu): the owner's
#       right-drag reorder (2026-11-08) is kept
#   B. A RESULT'S MENU (search.lib's fixtures: gsalpha running, gslaunch not)
#    8. typed "gs", a right click on the gslaunch row: an overlay menu with
#       Open, Add to Dock, Suggest First for "gs", Never Show This, Copy Name;
#       its widest row (Suggest First for "gs", no hint), hovered, ends 14 px
#       inside the plate's right edge
#    9. Suggest First: gslaunch is row 0, " pinned", and selected; the
#       store (the gate's own state dir)/hyprdrive/search is 0600 with a pin line;
#       `hyprdrive:debug searchprefs` answers with the one pin
#   10. retyped "gsl" (extends the pin's query) and "g s" -> no ("g" is one
#       letter): the pin applies to "gsl", the row order is untouched for "g"
#   11. Never Show This on gsalpha: its row is gone for "gs" and "gsalpha"
#   12. the Menu key on the selected row opens its menu, first row lit
#       ("key"); Down moves the key mark; Escape closes the menu, not the
#       overview; Shift+F10 opens it too
#   C. LEARNING (search:learn on)
#   13. with no pins or hidden left (the settings' hdpanel search-prefs), a
#       query whose first row is A, Down to B (the Gslaunch fixture, its window
#       closed before each round), Enter -- twice, the overview reopened
#       between: the third time B is row 0, " learned"
# Control (--control): search:learn off and a build whose Dock::openOverlayMenu
#   returns false (tests/gates/search_controls/overview_menus.patch, see
#   search.lib for how a control build is made) -- 1, 3-6, 8, 9, 11-13 fail;
#   with only search:learn off (no control build), 13 fails. Recorded
#   2026-11-26 on the 1.9.70 integration, both trees: with the build 1-10, 12
#   and 13 fail (no menu: the clicks fall through, so 2 and 7 go too); learn
#   off alone, 13 only. Control FAILS as it must.
#   The text-edge, plate-width and searchprefs checks (6, 8, 9) have the
#   build before them as their control (1.9.70 e3a59ce / dbb9d859, run with
#   --so on it): recorded 2026-11-26, both trees: the plate widened under the
#   click, the confirm's text ended 4 px inside the edge and Suggest First's
#   inside the padding too, and the dispatcher refused `searchprefs`.
source "$(dirname "$0")/lib.sh"
gate_begin ovm
# The full control is a build (overview_menus.patch); without --control-so the
# control is search:learn off alone (gate fix 2026-11-26: the build was never
# loaded -- no control_build here, as that would skip the learn-only control).
[ "$CONTROL" = 1 ] && [ -n "${GATE_CONTROL_SO:-}" ] && SO=$GATE_CONTROL_SO
source "$GATES_DIR/search.lib"
SN= # snap's dump: overviews() snaps in a subshell, so a check's detail reads a fresh one
search_start
# search:learn is off by default (1.9.71.4): on here, off for the control.
if [ "$CONTROL" = 1 ]; then cfg '{plugin={hyprdrive={search={learn=false}}}}'; else cfg '{plugin={hyprdrive={search={learn=true}}}}'; fi
# The search's store is in the gate's own state dir (search_start's XDG_STATE_HOME).
STORE_STATE=$GOUT/state
STORE=$STORE_STATE/hyprdrive/search
SU rm -f "$STORE"

menu() { dbg dockmenu | sed 's/^.*debug: //'; }
menu_up() { menu | grep -q '^ menu overlay '; }
row_of() { menu | grep "^ row [0-9]* kind [0-9]* \"$1\"" | head -1; }                     # a row by its label
seg_of() { menu | grep -o "| $1 [-0-9]*,[-0-9]* [0-9]*x[0-9]*[^|]*" | head -1; }          # a segment by its label
centre() { grep -o '[-0-9]*,[-0-9]* [0-9]*x[0-9]*' | head -1 | awk -F'[, x]' '{ printf "%d %d", $1 + $3 / 2, $2 + $4 / 2 }'; }
click_row() { local c; c=$(row_of "$1" | sed 's/action=.*//' | centre); $R ptr tap $c >/dev/null; sleep 0.5; }
click_seg() { local c; c=$(seg_of "$1" | centre); $R ptr tap $c >/dev/null; sleep 0.8; }
plate() { dbg stripclean | grep -o 'plate=[-0-9]*,[-0-9]* [0-9]*x[0-9]*' | head -1 | sed 's/plate=//; s/[,x]/ /g'; }
cells() { dbg stripclean | grep -o 'images=[0-9]*' | cut -d= -f2; }
cell_xy() { # i N -> the centre of strip cell i of N (cells evenly spaced over the plate)
    set -- "$1" "$2" $(plate)
    echo $(( $3 + $5 * (2 * $1 + 1) / (2 * $2) )) $(( $4 + $6 / 2 ))
}
overviews() { snap; sk overviews; }
menu_w() { menu | grep -o '^ menu overlay [-0-9]*,[-0-9]* [0-9]*x' | grep -o '[0-9]*x$' | tr -d x; }
PAD=14 # MENU_PAD_X
# text_margin PNG LABEL -> px between the right end of the row's drawn text and
# the plate's right edge, read off the shot (the pixels of the row's band that
# are not its fill), the plate and row boxes from debug dockmenu (scale 1).
text_margin() {
    local m; m=$(menu)
    python3 -I - "$1" "$(echo "$m" | grep -o '^ menu overlay [-0-9]*,[-0-9]* [0-9]*x[0-9]*' | cut -d' ' -f4-)" \
        "$(echo "$m" | grep "^ row [0-9]* kind [0-9]* \"$2\"" | head -1 | sed 's/action=.*//' | grep -o '[-0-9]*,[-0-9]* [0-9]*x[0-9]*' | head -1)" <<'PY' 2>/dev/null
import sys
from collections import Counter
from PIL import Image
png, plate, row = sys.argv[1:4]
def box(s):
    xy, wh = s.split()
    x, y = map(int, xy.split(',')); w, h = map(int, wh.split('x'))
    return x, y, w, h
px, py, pw, ph = box(plate); rx, ry, rw, rh = box(row)
im = Image.open(png).convert('RGB'); P = im.load()
right = px + pw
band = [(x, y) for y in range(ry + 3, ry + rh - 3) for x in range(rx, right - 3)]  # the border's columns left out
fill = Counter(P[q] for q in band).most_common(1)[0][0]
ink = [x for (x, y) in band if max(abs(a - b) for a, b in zip(P[x, y], fill)) > 60]
print(right - (max(ink) + 1) if ink else -1)
PY
}

for n in 1 2 4; do go $n; kw "w$n" 900 600; done
go 1; sleep 0.6
check "start: populated 1 2 4" "$(is "$(pop)" '1 2 4')" "$(pop)"

# ------------------------------------------------------------ A. the strip
$R overview >/dev/null; sleep 1.2
N=$(cells); N=${N:-5}
read -r X Y <<<"$(cell_xy 1 "$N")"
$R ptr move "$X" "$Y" >/dev/null; sleep 0.3
$R ptr click right >/dev/null; sleep 0.6
M=$(menu)
check "1: a right click on desktop 2: an overlay menu" "$(menu_up && echo 1)" "$M"
for r in "New Desktop After This" "Move Windows to" "Clear Empty Desktops" "Close All Windows"; do
    check "1: ... with $r" "$([ -n "$(row_of "$r")" ] && echo 1)" "$M"
done
check "1: ... Move Left | Move Right" "$([ -n "$(seg_of 'Move Left')" ] && [ -n "$(seg_of 'Move Right')" ] && echo 1)" "$M"
check "1: the overview is still open" "$(is "$(overviews)" 1)" "$(overviews)"
shot "$GOUT/strip-menu.png"

$R tap Escape >/dev/null; sleep 0.5
check "2: Escape: the menu goes" "$(menu_up || echo 1)" "$(menu)"
check "2: ... the overview stays" "$(is "$(overviews)" 1)" "$(overviews)"

$R ptr move "$X" "$Y" >/dev/null; $R ptr click right >/dev/null; sleep 0.6
click_seg "Move Right"
check "3: Move Right: desktop 2's window is on 3" "$(is "$(win w2 .workspace.id)" 3)" "$(geom)"
check "3: ... populated 1 3 4" "$(is "$(pop)" '1 3 4')" "$(ids)"
check "3: ... the overview still open, the menu gone" "$([ "$(overviews)" = 1 ] && ! menu_up && echo 1)" "$(menu)"

sleep 0.8; N=$(cells); N=${N:-5}
read -r X Y <<<"$(cell_xy 0 "$N")"
$R ptr move "$X" "$Y" >/dev/null; $R ptr click right >/dev/null; sleep 0.6
click_row "Clear Empty Desktops"; sleep 1
check "4: Clear Empty Desktops: populated 1 2 3" "$(is "$(pop)" '1 2 3')" "$(ids)"
check "4: ... the windows in their order" "$(is "$(win w1 .workspace.id)$(win w2 .workspace.id)$(win w4 .workspace.id)" 123)" "$(geom)"

sleep 0.8; N=$(cells); N=${N:-4}
read -r X Y <<<"$(cell_xy $(( N - 1 )) "$N")"
$R ptr move "$X" "$Y" >/dev/null; $R ptr down right >/dev/null; sleep 0.6
check "5: a right PRESS on the spare desktop: its menu at once" "$(menu_up && echo 1)" "$(menu)"
check "5: ... Remove This Desktop greyed" "$(row_of 'Remove This Desktop' | grep -q disabled && echo 1)" "$(menu)"
check "5: ... Move Windows to greyed" "$(row_of 'Move Windows to' | grep -q disabled && echo 1)" "$(menu)"
$R ptr up right >/dev/null; $R tap Escape >/dev/null; sleep 0.4

read -r X Y <<<"$(cell_xy 2 "$N")"
$R ptr move "$X" "$Y" >/dev/null; $R ptr click right >/dev/null; sleep 0.6
W0=$(menu_w)
click_row "Close All Windows"
check "6: Close All Windows asks again, in place" "$([ -n "$(row_of 'Click again to close 1 window')" ] && echo 1)" "$(menu)"
check "6: ... the window still there" "$([ -n "$(win w4)" ] && echo 1)" "$(geom)"
W1=$(menu_w)
check "6: ... the plate does not widen under the click ($W0 -> $W1)" "$([ -n "$W0" ] && is "$W1" "$W0")" "$(menu)"
shot "$GOUT/strip-confirm.png"
TM=$(text_margin "$GOUT/strip-confirm.png" 'Click again to close 1 window')
check "6: ... the confirm, hovered, ends $PAD px inside the plate (margin $TM)" "$(ge "${TM:--1}" $PAD)" "$(menu)"
click_row "Click again to close 1 window"; sleep 1
check "6: the second click closes it" "$([ -z "$(win w4)" ] && echo 1)" "$(geom)"

read -r X0 Y0 <<<"$(cell_xy 0 "$(cells)")"
read -r X1 Y1 <<<"$(cell_xy 1 "$(cells)")"
$R ptr drag "$X0" "$Y0" "$X1" "$Y1" 30 0 right >/dev/null; sleep 1.2
check "7: a right drag still moves a desktop (w1 on 2)" "$(is "$(win w1 .workspace.id)" 2)" "$(geom)"
check "7: ... and opens no menu" "$(menu_up || echo 1)" "$(menu)"
$R overview >/dev/null; sleep 1

# --------------------------------------------------------- B. a result
$R win kitty --class gsalpha >/dev/null; wait_for 5 '[ -n "$(win gsalpha)" ]'
$R overview >/dev/null; until_s 4 '[ "$(sk overviews)" = 1 ]'
$R type gs >/dev/null; until_s 3 '[ "$(sq)" = gs ] && [ "$(hasrow "Gslaunch Fixture" 0)" = 1 ]'
HB=$(echo "$SN" | grep -A99 '^  mon HEADLESS-1 ' | grep '^    hit ' | while read -r _ idx _ _ _ _ _ b; do
    row=$(echo "$SN" | sed -n "s/^  row $idx c0 [a-z-]* \"\\(.*\\)\".*/\\1/p"); [ "$row" = "Gslaunch Fixture" ] && echo "$b"; done | head -1)
read -r RX RY <<<"$(echo "$HB" | awk -F, '{ printf "%d %d", $1 + $3 / 2, $2 + $4 / 2 }')"
$R ptr move "$RX" "$RY" >/dev/null; $R ptr click right >/dev/null; sleep 0.6
M=$(menu)
check "8: a right click on a result: an overlay menu" "$(menu_up && echo 1)" "$M"
for r in "Open" "Add to Dock" "Never Show This" "Copy Name"; do
    check "8: ... with $r" "$([ -n "$(row_of "$r")" ] && echo 1)" "$M"
done
check "8: ... Suggest First for \"gs\"" "$(echo "$M" | grep -q 'Suggest First for .gs.' && echo 1)" "$M"
SF=$(echo "$M" | sed -n 's/.*kind [0-9]* "\(Suggest First for [^"]*\)".*/\1/p' | head -1)
$R ptr move $(row_of "$SF" | sed 's/action=.*//' | centre) >/dev/null
shot "$GOUT/result-menu.png"
TM=$(text_margin "$GOUT/result-menu.png" "$SF")
check "8: ... Suggest First, hovered, ends $PAD px inside the plate (margin $TM)" "$(ge "${TM:--1}" $PAD)" "$(menu)"
click_row "$SF"; sleep 0.6
snap
check "9: pinned: Gslaunch is row 0, marked pinned" "$(echo "$SN" | grep -q '^  row 0 c0 [a-z-]* "Gslaunch Fixture" pinned$' && echo 1)" "$(echo "$SN" | grep '^  row' | head -4)"
check "9: ... and selected" "$(is "$(selrow)" 'Gslaunch Fixture')" "$(selrow)"
sleep 2 # the store is written 1.5 s after the edit
check "9: the store is 0600" "$(is "$(SU stat -c %a "$STORE" 2>/dev/null)" 600)" "$(SU ls -l "$STORE" 2>&1)"
check "9: ... with the pin" "$(SU grep -qP '^pin\t[0-9]+\tgs\tapp:gslaunch' "$STORE" && echo 1)" "$(SU cat "$STORE" 2>&1)"
check "9: debug searchprefs answers: 1 pin" "$(dbg searchprefs | grep -q 'searchprefs: .* pins 1 hidden ' && echo 1)" "$(dbg searchprefs)"
shot "$GOUT/pinned-row.png"

$R type l >/dev/null; until_s 3 '[ "$(sq)" = gsl ]'
check "10: typed on (gsl): still first" "$(echo "$SN" | grep -q '^  row 0 c0 [a-z-]* "Gslaunch Fixture" pinned$' && echo 1)" "$(echo "$SN" | grep '^  row' | head -3)"
$R tap BackSpace >/dev/null; $R tap BackSpace >/dev/null; until_s 3 '[ "$(sq)" = g ]'
check "10: one letter (g): the pin does not apply" "$(echo "$SN" | grep -q 'pinned$' || echo 1)" "$(echo "$SN" | grep '^  row' | head -3)"
$R type s >/dev/null; until_s 3 '[ "$(sq)" = gs ]'

HB=$(echo "$SN" | grep -A99 '^  mon HEADLESS-1 ' | grep '^    hit ' | while read -r _ idx _ _ _ _ _ b; do
    row=$(echo "$SN" | sed -n "s/^  row $idx c0 [a-z-]* \"\\(.*\\)\".*/\\1/p"); [ "$row" = "Gsalpha Fixture" ] && echo "$b"; done | head -1)
read -r RX RY <<<"$(echo "$HB" | awk -F, '{ printf "%d %d", $1 + $3 / 2, $2 + $4 / 2 }')"
$R ptr move "$RX" "$RY" >/dev/null; $R ptr click right >/dev/null; sleep 0.6
click_row "Never Show This"; sleep 0.6; snap
check "11: Never Show This: gsalpha's row is gone" "$(is "$(hasrow "Gsalpha Fixture" 0)" 0)" "$(echo "$SN" | grep '^  row')"
$R tap BackSpace >/dev/null; $R tap BackSpace >/dev/null; $R type gsalpha >/dev/null; until_s 3 '[ "$(sq)" = gsalpha ]'
check "11: ... for any query" "$(is "$(hasrow "Gsalpha Fixture" 0)" 0)" "$(echo "$SN" | grep '^  row')"

for i in 1 2 3 4 5 6 7; do $R tap BackSpace >/dev/null; done
$R type gs >/dev/null; until_s 3 '[ "$(sq)" = gs ] && [ "$(sk zone)" = result ]'
$R tap Menu >/dev/null; sleep 0.6
check "12: the Menu key: the selected row's menu" "$(menu_up && echo 1)" "$(menu)"
check "12: ... its first row lit for Enter" "$(menu | grep -q '^ row [0-9]* kind [0-9]* "Open".* key$' && echo 1)" "$(menu)"
$R tap Down >/dev/null; sleep 0.3
check "12: Down moves the key" "$(menu | grep -q '"Open".* key$' || echo 1)" "$(menu)"
$R tap Escape >/dev/null; sleep 0.4
check "12: Escape closes the menu, not the overview" "$([ "$(overviews)" = 1 ] && ! menu_up && echo 1)" "$(menu)"
$R tap Shift+F10 >/dev/null; sleep 0.6
check "12: Shift+F10 opens it too" "$(menu_up && echo 1)" "$(menu)"
$R tap Escape >/dev/null; $R tap Escape >/dev/null; $R tap Escape >/dev/null; sleep 0.8

# ------------------------------------------------------------ C. learning
hdp() { SU env XDG_STATE_HOME="$STORE_STATE" "$ROOT/ui/bin/hdpanel" search-prefs "$@" >/dev/null 2>&1; }
hdp unpin gs app:gslaunch; hdp unhide app:gsalpha; hdp unpin gs "$(SU grep -oP '^pin\t[0-9]+\tgs\t\K[^\t]+' "$STORE" 2>/dev/null)"
SU sed -i '/^hide\t[0-9]*\tapp:gsalpha\t/d; /^pin\t/d' "$STORE" 2>/dev/null; sleep 0.8
# B is the Gslaunch fixture, run from its row: Enter launches it, and a running
# app sorts ahead (most recent first) -- so "Down to row 1" would be a different
# result the second time (gate fix 2026-11-26: the second pick took the other
# fixture and the lesson cancelled itself). Each round closes B's window first and
# walks Down to B by name, so B is never the row Enter would have run anyway.
LB="Gslaunch Fixture"
close_b() { local a; for a in $(J clients | jq -r '.[] | select(.class == "gslaunch") | .address'); do close_win "$a"; done; wait_for 3 '[ -z "$(win gslaunch)" ]'; }
learn_round() { # one round: open, type, Down to B, Enter
    close_b
    $R overview >/dev/null; until_s 4 '[ "$(sk overviews)" = 1 ]'
    $R type gsl >/dev/null; until_s 3 '[ "$(sq)" = gsl ] && [ "$(sk zone)" = result ]'
    FIRST=$(echo "$SN" | sed -n 's/^  row 0 c[0-9] [a-z-]* "\(.*\)".*/\1/p')
    local i s0
    for i in 1 2 3 4 5 6; do
        [ "$(selrow)" = "$LB" ] && break
        s0=$(sk sel); $R tap Down >/dev/null; until_s 2 "[ \"\$(sk sel)\" != '$s0' ]"
    done
    PICK=$(selrow)
    $R tap Return >/dev/null; until_s 3 '[ "$(sk overviews)" = 0 ]'; sleep 0.8
}
learn_round; P1=$PICK; F1=$FIRST
learn_round
close_b
$R overview >/dev/null; until_s 4 '[ "$(sk overviews)" = 1 ]'
$R type gsl >/dev/null; until_s 3 '[ "$(sq)" = gsl ]'; sleep 0.4; snap
check "13: picked twice instead of the first (\"$P1\" over \"$F1\"): now row 0, learned" \
    "$([ "$P1" = "$LB" ] && [ "$P1" != "$F1" ] && echo "$SN" | grep -q "^  row 0 c[0-9] [a-z-]* \"$P1\" learned$" && echo 1)" "$(echo "$SN" | grep '^  row' | head -4)"
shot "$GOUT/learned.png"
$R tap Escape >/dev/null; $R tap Escape >/dev/null

gate_end
