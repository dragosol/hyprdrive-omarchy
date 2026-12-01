#!/usr/bin/env bash
# result_menu_hold -- a search result's context menu keeps its row selected while it is open.
# Protects: the owner's request 2026-12-01 ("when right clicking an item in
# search results, that item should stay selected while context menu is open").
# The cause it guards: the overview's tile hover (COverview::updateTileHover,
# X62) made the row under the pointer the selection on every motion, menu or
# no menu -- so the pointer on its way to the menu, or anywhere over another
# row, moved the highlight off the row the menu was for.
# Asserts (search.lib's fixtures, "gs" typed; A = the second row of the first
# column, B = the first row, F = a row of another column when there is one):
#    1. a right click on A opens its menu; A is the selection (sel, selRow, and
#       the monitor's drawn sel)
#    2. the pointer moved onto B (outside the menu), onto F, and onto every row
#       of the menu in turn: A stays the selection after each motion
#    3. typing while the menu is up is the menu's: the query and the selection
#       do not change
#    4. Escape closes the menu (the overview stays); A is still the selection
#    5. the keyboard's way: Down to another row C, the Menu key, the pointer
#       over B and over the menu: C stays the selection; Escape: still C
#    6. right-click spam across rows no menu covers (B, F, B, F, B, no wait --
#       a right press ON an open menu is the menu's): one menu, on the last
#       row clicked, and that row the selection after the pointer moves on
#    7. the menu's own keys are the menu's alone: with A's menu up (Menu
#       key), Down walks the menu and not the results (the selection, and
#       explicit/intent, unchanged), End then Return runs the menu's last row
#       (Copy Name) and nothing else -- the overview stays up, no window opens
#       (an overlay menu's Enter also ran the search's selected result, which
#       closed the overview: the overview's own key listener saw the press
#       the menu had taken)
#    8. the rows re-rank under the open menu (the store edited on disk, as the
#       settings do: Gsalpha, a row above A, hidden): A is still the
#       selection, at its new index, and the menu still up
# Control (--control --control-so <a build before the fix>, e.g.
#   ~/Projects/hd-170-native/hyprdrive.so): 2 fails (B becomes the selection
#   when the pointer reaches it), and with it 4-6. Recorded 2026-12-01 on
#   1.9.70 (hd-170-native) and on 1.9.71 feat/ime 97afab3: FAIL 2.
source "$(dirname "$0")/lib.sh"
gate_begin rmh
control_build "a build before the fix (1.9.70: ~/Projects/hd-170-native/hyprdrive.so)"
source "$GATES_DIR/search.lib"
SN=
search_start

menu() { dbg dockmenu | sed 's/^.*debug: //'; }
menu_up() { menu | grep -q '^ menu overlay '; }
centre() { awk -F'[, x]' '{ printf "%d %d", $1 + $3 / 2, $2 + $4 / 2 }'; }
hitbox() { echo "$SN" | grep -A99 '^  mon HEADLESS-1 ' | grep "^    hit $1 " | grep -o 'box [0-9,]*' | cut -c5- | head -1; }
rowname() { echo "$SN" | sed -n "s/^  row $1 c[0-9] [a-z-]* \"\\(.*\\)\".*/\\1/p" | head -1; }
dsel() { mk HEADLESS-1 sel; }
held() { snap; [ "$(sk sel)" = "$1" ] && [ "$(dsel)" = "$1" ] && echo 1; }
now() { srch | sed -n 1p | cut -c19-; }
menu_rows() { menu | grep '^ row ' | sed 's/action=.*//' | grep -o '[-0-9]*,[-0-9]* [0-9]*x[0-9]*'; }

$R win kitty --class gsalpha >/dev/null; wait_for 5 '[ -n "$(win gsalpha)" ]'
$R overview >/dev/null; until_s 4 '[ "$(sk overviews)" = 1 ]'
$R type gs >/dev/null; until_s 4 '[ "$(sq)" = gs ] && [ "$(hasrow "Gslaunch Fixture" 0)" = 1 ]'
sleep 1.5; snap # the file provider answers late: the rows settle first
B=$(echo "$SN" | grep -A99 '^  mon HEADLESS-1 ' | grep -m1 '^    hit [0-9]* col 0 row 0 ' | awk '{print $2}')
A=$(echo "$SN" | grep -A99 '^  mon HEADLESS-1 ' | grep -m1 '^    hit [0-9]* col 0 row 1 ' | awk '{print $2}')
F=$(echo "$SN" | grep -A99 '^  mon HEADLESS-1 ' | grep -m1 '^    hit [0-9]* col [12] row 0 ' | awk '{print $2}')
check "setup: two rows in the first column" "$([ -n "$A" ] && [ -n "$B" ] && echo 1)" "$(echo "$SN" | grep '^    hit' | head -4)"
AN=$(rowname "$A")

# 1. the right click
$R ptr move $(hitbox "$A" | centre) >/dev/null; sleep 0.3
$R ptr click right >/dev/null; sleep 0.6
check "1: a right click on \"$AN\": its menu" "$(menu_up && echo 1)" "$(menu | head -3)"
check "1: ... \"$AN\" is the selection" "$(held "$A")" "$(now)"
snap; check "1: ... selRow names it" "$(is "$(selrow)" "$AN")" "$(now)"

# 2. the pointer elsewhere
$R ptr move $(hitbox "$B" | centre) >/dev/null; sleep 0.4
check "2: the pointer on \"$(rowname "$B")\" (outside the menu): \"$AN\" stays selected" "$(held "$A")" "$(now)"
if [ -n "$F" ]; then
    $R ptr move $(hitbox "$F" | centre) >/dev/null; sleep 0.4
    check "2: ... on a row of another column: still \"$AN\"" "$(held "$A")" "$(now)"
fi
ok=1
while read -r XY WH; do
    $R ptr move $(echo "$XY $WH" | centre) >/dev/null; sleep 0.2
    [ "$(held "$A")" = 1 ] || { ok=0; break; }
done <<<"$(menu_rows)"
check "2: ... over every row of the menu: still \"$AN\"" "$ok" "$(now)"
check "2: ... the menu still up" "$(menu_up && echo 1)" "$(menu | head -2)"
shot "$GOUT/held.png"

# 3. typing is the menu's
$R type x >/dev/null; sleep 0.4
check "3: typing with the menu up: the query is still gs, \"$AN\" selected" "$([ "$(held "$A")" = 1 ] && [ "$(sq)" = gs ] && echo 1)" "$(now)"

# 4. Escape
$R tap Escape >/dev/null; sleep 0.5; snap
check "4: Escape: the menu goes, the overview stays" "$( ! menu_up && [ "$(sk overviews)" = 1 ] && echo 1)" "$(now)"
check "4: ... \"$AN\" is still the selection" "$(held "$A")" "$(now)"

# 5. the keyboard's way
$R tap Down >/dev/null; sleep 0.3; snap
C=$(sk sel); CN=$(rowname "$C")
$R tap Menu >/dev/null; sleep 0.6
check "5: Down to \"$CN\", the Menu key: its menu" "$(menu_up && [ "$C" != "$A" ] && echo 1)" "$(now)"
$R ptr move $(hitbox "$B" | centre) >/dev/null; sleep 0.3
read -r XY WH <<<"$(menu_rows | head -1)"
$R ptr move $(echo "$XY $WH" | centre) >/dev/null; sleep 0.3
check "5: ... the pointer over \"$(rowname "$B")\" and the menu: \"$CN\" stays selected" "$(held "$C")" "$(now)"
$R tap Escape >/dev/null; sleep 0.5
check "5: ... Escape: still \"$CN\"" "$(held "$C")" "$(now)"

# 6. spam
G=${F:-$A}
for r in "$B" "$G" "$B" "$G" "$B"; do
    $R ptr move $(hitbox "$r" | centre) >/dev/null; $R ptr click right >/dev/null
done
sleep 0.6
check "6: right-click spam: one menu up" "$(is "$(menu | grep -c '^ menu overlay ')" 1)" "$(menu | head -2)"
$R ptr move $(hitbox "$G" | centre) >/dev/null; sleep 0.4
check "6: ... on the last row clicked, \"$(rowname "$B")\", selected after the pointer moves on" "$(held "$B")" "$(now)"
$R tap Escape >/dev/null; sleep 0.5

# 7. the menu's keys
$R ptr move $(hitbox "$A" | centre) >/dev/null; sleep 0.3; $R ptr click right >/dev/null; sleep 0.6
$R tap Escape >/dev/null; sleep 0.4; snap   # A selected, by the pointer's click
N0=$(nclients); L0=$(line | grep -o 'sel=[^ ]* explicit=[^ ]*')
$R tap Menu >/dev/null; sleep 0.5
$R tap Down >/dev/null; sleep 0.4; snap
check "7: Down in the menu walks the menu, not the results" "$([ "$(line | grep -o 'sel=[^ ]* explicit=[^ ]*')" = "$L0" ] && menu | grep -q ' key$' && echo 1)" "$L0 -> $(now)"
$R tap End >/dev/null; sleep 0.3
check "7: ... End lights Copy Name" "$(menu | grep -q '"Copy Name".* key$' && echo 1)" "$(menu | grep key)"
$R tap Return >/dev/null; sleep 1.2; snap
check "7: Return runs Copy Name only: the menu goes, the overview stays, no window opens" "$( ! menu_up && [ "$(sk overviews)" = 1 ] && [ "$(nclients)" = "$N0" ] && echo 1)" "$(now) clients $N0 -> $(nclients)"
$R tap Escape >/dev/null; $R tap Escape >/dev/null; $R tap Escape >/dev/null; sleep 0.5

# 8. a re-rank under the open menu
$R overview >/dev/null; until_s 4 '[ "$(sk overviews)" = 1 ]'
$R type gs >/dev/null; until_s 4 '[ "$(sq)" = gs ]'; sleep 1.5; snap
GA=$(echo "$SN" | sed -n 's/^  row \([0-9]*\) c0 [a-z-]* "Gsalpha Fixture".*/\1/p' | head -1)
A8=$(( ${GA:-0} + 1 )); A8N=$(rowname "$A8")
$R ptr move $(hitbox "$A8" | centre) >/dev/null; sleep 0.3; $R ptr click right >/dev/null; sleep 0.6
SU sh -c "mkdir -p '$GOUT/state/hyprdrive' && printf 'hyprdrive-search 1\nhide\t1796000000\tapp:gsalpha\tGsalpha Fixture\n' > '$GOUT/state/hyprdrive/search'"
sleep 1.5; snap
check "8: Gsalpha hidden under the open menu: \"$A8N\" still selected, now row $(sk sel), the menu up" \
    "$([ "$(selrow)" = "$A8N" ] && [ "$(sk sel)" = "$GA" ] && [ "$(hasrow 'Gsalpha Fixture' 0)" = 0 ] && menu_up && echo 1)" "$(now)"
$R tap Escape >/dev/null; $R tap Escape >/dev/null; $R tap Escape >/dev/null; sleep 0.5

gate_end
