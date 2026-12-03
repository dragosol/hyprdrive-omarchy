#!/usr/bin/env bash
# search_row_identity -- a click, Return or a result menu runs the result it was aimed at after a refresh moved the rows, never the row that took its index.
# Protects SearchRowRefModel.hpp (marketplace review 2026-12-03: "a row index
# from the displayed results is used to run an action against the latest
# result list"). The refresh is the search preferences file edited on disk
# while the overview is up, as the settings do (SearchPrefs.cpp polls it): a
# pin decides which fixture leads the query "gs", a Never Show takes one out.
# Every step opens the overview afresh on an empty desktop, with the file
# pinning Gsalpha first, neither fixture running; pinning Gslaunch instead
# puts Gslaunch at Gsalpha's index (the shift). Asserts:
#   1. press on Gsalpha; the file pins Gslaunch (it takes Gsalpha's index)
#      before the release: the release launches gsalpha, not gslaunch
#   2. press on Gsalpha; the file hides it before the release: the click is
#      cancelled -- nothing launches, the overview stays
#   3. Gsalpha selected; the file pins Gslaunch: the selection follows
#      Gsalpha to its new row, and Return launches gsalpha
#   4. a right click on Gsalpha: its menu; the file pins Gslaunch: the menu's
#      Open launches gsalpha
#   5. a right click on Gsalpha; the file hides it: the menu's Open does
#      nothing -- no launch
#   6. Gsalpha selected; the file hides it: the selection stays on its index
#      (as before the fix), where Gslaunch now is. Return runs what is drawn
#      highlighted: nothing while no frame has drawn the change (the highlight
#      is still on Gsalpha), Gslaunch once one has (told apart by the hit box
#      at that index: re-aimed at Gslaunch's old place, or drawn anew)
# Control (--control --control-so <a build of afb940c, before the fix>):
# recorded 2026-12-03, FAIL 1 (gslaunch launched), 2 (gslaunch launched),
# 3 (the selection stays on the index, now Gslaunch, which Return runs). 4
# and 5 pass there too: the menu already re-found its row by id. 6 passes
# there as well: that build never re-aims its drawn hits, so the gate reads it
# as "a frame drew the change" and expects Gslaunch -- 6 guards the fix's own
# rule, it cannot tell the old build apart.
source "$(dirname "$0")/lib.sh"
gate_begin sri
control_build "a build of afb940c, before the fix"
source "$GATES_DIR/search.lib"
SN=
search_start

M=HEADLESS-1
PREFS=$GOUT/state/hyprdrive/search
centre() { awk -F'[, x]' '{ printf "%d %d", $1 + $3 / 2, $2 + $4 / 2 }'; }
hitbox() { echo "$SN" | grep -A99 "^  mon $M " | grep "^    hit $1 " | grep -o 'box [0-9,]*' | cut -c5- | head -1; }
rowname() { echo "$SN" | sed -n "s/^  row $1 c[0-9] [a-z-]* \"\\(.*\\)\".*/\\1/p" | head -1; }
rowof() { echo "$SN" | sed -n "s/^  row \\([0-9]*\\) c[0-9] [a-z-]* \"$1\".*/\\1/p" | head -1; }
menu() { dbg dockmenu | sed 's/^.*debug: //'; }
menu_up() { menu | grep -q '^ menu overlay '; }
open_box() { menu | grep '^ row .*action=res:open' | grep -o '[-0-9]*,[-0-9]* [0-9]*x[0-9]*' | head -1; }
now() { srch | sed -n 1p | cut -c19-; }
up() { [ -n "$(addr_of "$1")" ] && echo 1 || echo 0; }
# prefs LINE... -- the search preferences file, whole, as the settings write it
prefs() {
    local body='hyprdrive-search 1\n' l
    for l in "$@"; do body+="$l\\n"; done
    SU sh -c "mkdir -p '$GOUT/state/hyprdrive' && printf '$body' > '$PREFS.tmp' && mv '$PREFS.tmp' '$PREFS'"
}
PIN_A='pin\t1796000000\tgs\tapp:gsalpha\tGsalpha Fixture'
PIN_L='pin\t1796000001\tgs\tapp:gslaunch\tGslaunch Fixture'
HIDE_A='hide\t1796000002\tapp:gsalpha\tGsalpha Fixture'
reset() {  # no fixture running, the overview open on "gs", Gsalpha pinned first
    local c
    for c in gsalpha gslaunch; do [ -n "$(addr_of $c)" ] && close_win "$(addr_of $c)"; done
    wait_for 4 '[ -z "$(addr_of gsalpha)" ] && [ -z "$(addr_of gslaunch)" ]'
    snap; [ "$(sk overviews)" = 1 ] && { $R tap Escape >/dev/null; $R tap Escape >/dev/null; $R tap Escape >/dev/null; sleep 0.5; }
    $R ptr move 300 600 >/dev/null
    prefs "$PIN_A"; sleep 0.8
    $R overview >/dev/null; until_s 4 '[ "$(sk overviews)" = 1 ] && [ "$(mk $M drawable)" = 1 ]'
    $R type gs >/dev/null
    until_s 5 '[ "$(sq)" = gs ] && [ -n "$(rowof "Gsalpha Fixture")" ] && [ -n "$(rowof "Gslaunch Fixture")" ]'
    sleep 1.5; snap # the file provider answers late: the rows settle first
    IA=$(rowof "Gsalpha Fixture"); IL=$(rowof "Gslaunch Fixture")
}
# the shift: Gslaunch pinned, now at Gsalpha's old index
pin_l() { prefs "$PIN_L"; until_s 4 '[ "$(rowof "Gslaunch Fixture")" = "$IA" ] && [ -n "$(rowof "Gsalpha Fixture")" ]'; }
shifted() { [ "$(rowof "Gslaunch Fixture")" = "$IA" ] && [ -n "$(rowof "Gsalpha Fixture")" ] && [ "$(rowof "Gsalpha Fixture")" != "$IA" ] && echo 1; }
hide_a() { prefs "$PIN_L" "$HIDE_A"; until_s 4 '[ -z "$(rowof "Gsalpha Fixture")" ] && [ "$(rowof "Gslaunch Fixture")" = "$IA" ]'; }
launched() { wait_for 5 '[ -n "$(addr_of gsalpha)" ] || [ -n "$(addr_of gslaunch)" ]'; sleep 1; }
rows() { echo "$SN" | grep '^  row' | head -6 | tr '\n' ' '; }

go 1

# 1. a press, the rows shift, the release
reset
check "setup: Gsalpha pinned first and drawn" "$([ "$IA" = 0 ] && [ -n "$(hitbox "$IA")" ] && echo 1)" "IA=$IA IL=$IL $(rows)"
$R ptr move $(hitbox "$IA" | centre) >/dev/null; sleep 0.3
$R ptr down >/dev/null; sleep 0.1
pin_l
check "1: the pin landed under the held press: Gslaunch now at Gsalpha's index $IA" "$(shifted)" "$(rows)"
$R ptr up >/dev/null; launched
check "1: the release runs the pressed result: gsalpha launched, gslaunch not" "$(is "$(up gsalpha) $(up gslaunch)" "1 0")" \
    "gsalpha $(up gsalpha) gslaunch $(up gslaunch); clients $(J clients | jq -r '[.[].class] | join(",")')"

# 2. a press, the pressed result leaves the rows, the release
reset
$R ptr move $(hitbox "$IA" | centre) >/dev/null; sleep 0.3
$R ptr down >/dev/null; sleep 0.1
hide_a
check "2: Gsalpha hidden under the held press, Gslaunch at its index" "$(is "$(rowof "Gsalpha Fixture")|$(rowof "Gslaunch Fixture")" "|$IA")" "$(rows)"
$R ptr up >/dev/null; sleep 2.5; snap
check "2: the release is cancelled: nothing launched, the overview still up" "$(is "$(up gsalpha) $(up gslaunch) $(sk overviews)" "0 0 1")" \
    "gsalpha $(up gsalpha) gslaunch $(up gslaunch) overviews $(sk overviews)"

# 3. the keyboard's selection across a shift, then Return
reset
check "3: Gsalpha is the selection" "$(is "$(sk zone)|$(sk sel)|$(selrow)" "result|$IA|Gsalpha Fixture")" "$(now)"
pin_l; sleep 0.5; snap
check "3: the shift moved Gsalpha: the selection followed it" "$(is "$(shifted)|$(sk sel)|$(selrow)" "1|$(rowof "Gsalpha Fixture")|Gsalpha Fixture")" \
    "shifted '$(shifted)'; $(line); $(rows)"
$R tap Return >/dev/null; launched
check "3: Return runs the highlighted result: gsalpha launched, gslaunch not" "$(is "$(up gsalpha) $(up gslaunch)" "1 0")" \
    "gsalpha $(up gsalpha) gslaunch $(up gslaunch)"

# 4. a result menu across a shift
reset
$R ptr move $(hitbox "$IA" | centre) >/dev/null; sleep 0.3
$R ptr click right >/dev/null; sleep 0.6
check "4: a right click on Gsalpha: its menu, with Open" "$(menu_up && [ -n "$(open_box)" ] && echo 1)" "$(menu | head -4 | tr '\n' ' ')"
pin_l; sleep 0.3
check "4: the shift landed under the open menu" "$(shifted)" "$(rows)"
B=$(open_box)
if [ -n "$B" ]; then
    $R ptr move $(echo "$B" | centre) >/dev/null; sleep 0.3; $R ptr click >/dev/null; launched
fi
check "4: the menu's Open after the shift: gsalpha launched, gslaunch not" "$(is "$(up gsalpha) $(up gslaunch)" "1 0")" \
    "gsalpha $(up gsalpha) gslaunch $(up gslaunch) open box '$B'"

# 5. a result menu whose result leaves the rows
reset
$R ptr move $(hitbox "$IA" | centre) >/dev/null; sleep 0.3
$R ptr click right >/dev/null; sleep 0.6
hide_a; sleep 0.3
B=$(open_box)
check "5: Gsalpha hidden under its open menu, the menu still up" "$(menu_up && [ -n "$B" ] && [ -z "$(rowof "Gsalpha Fixture")" ] && echo 1)" "$(rows) | $(menu | head -2 | tr '\n' ' ')"
if [ -n "$B" ]; then
    $R ptr move $(echo "$B" | centre) >/dev/null; sleep 0.3; $R ptr click >/dev/null; sleep 2.5
fi
check "5: the menu's Open does nothing: no launch" "$(is "$(up gsalpha) $(up gslaunch)" "0 0")" "gsalpha $(up gsalpha) gslaunch $(up gslaunch)"
$R tap Escape >/dev/null; $R tap Escape >/dev/null; $R tap Escape >/dev/null; sleep 0.5

# 6. the selected result leaves the rows, then Return
reset
check "6: Gsalpha is the selection" "$(is "$(sk zone)|$(sk sel)|$(selrow)" "result|$IA|Gsalpha Fixture")" "$(now)"
B0=$(hitbox "$IA")
hide_a; snap
B1=$(hitbox "$IA")
check "6: Gsalpha hidden: the selection kept its index, Gslaunch's now" "$(is "$(sk sel)|$(selrow)" "$IA|Gslaunch Fixture")" "$(now)"
$R tap Return >/dev/null; sleep 2.5; snap
if [ "$B1" = "$B0" ]; then
    check "6: a frame drew Gslaunch highlighted: Return runs it" "$(is "$(up gsalpha) $(up gslaunch)" "0 1")" "gsalpha $(up gsalpha) gslaunch $(up gslaunch)"
else
    check "6: no frame drew the change (the highlight still on Gsalpha): Return runs nothing" "$(is "$(up gsalpha) $(up gslaunch) $(sk overviews)" "0 0 1")" \
        "gsalpha $(up gsalpha) gslaunch $(up gslaunch) overviews $(sk overviews); hit $IA was '$B0' now '$B1'"
fi
$R tap Escape >/dev/null; $R tap Escape >/dev/null; $R tap Escape >/dev/null; sleep 0.5

gate_end
