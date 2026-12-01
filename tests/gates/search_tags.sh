#!/usr/bin/env bash
# search_tags -- search tags on results (search:tags): add from the result's menu, find by tag, remove, persist.
# Protects: the owner's request 2026-12-01 ("for search results context menu,
# add an option to add search tags to results so I can search by the tag too").
# The store is the gate's own (search.lib's XDG_STATE_HOME), seeded first with
# a file from before tags. Asserts (search.lib's fixtures; gsalpha running):
#    0. an old store (pin, hide, learn lines; no tags) loads as it was --
#       debug searchprefs: pins 1 hidden 1 learned 1 tags 0, none skipped --
#       and its unknown record line ("frobnicate", a newer build's) is kept
#       when this build writes the file
#    1. "gslaunch" typed, a right click on its row: the menu has Add Tag…;
#       clicking it turns the menu into one text field (kind 40, the dock's
#       Rename field), the row still selected
#    2. typed "work, Play  WORK" + Enter: the menu goes, the overview stays;
#       the store holds tag lines work and Play (WORK a duplicate, any case),
#       0600, and the row is still the selection
#    3. typed "wor": Gslaunch Fixture is listed (its name does not match) with
#       tag="work", and its secondary text drawn; "pl" finds it by Play;
#       "p" (one letter) does not
#    4. a name prefix beats a tag: gsalpha (running, which otherwise leads)
#       tagged "gslaunchy"; for "gslaunch" the Gslaunch row (name) comes
#       before Gsalpha (tag="gslaunchy")
#    5. the menu lists "Remove Tag “work”"; it takes the tag off, and "wor"
#       no longer lists the row
#    6. odd entries: a tab-free entry with quotes and 60 letters adds
#       "\"q'x\"" and the letters cut to 32; Escape in the field adds nothing
#       and closes the menu, the overview stays
#    7. the plugin unloaded and loaded again: "pl" still finds it
#    8. search:tags = false: "pl" finds nothing, the menu has no Add Tag, the
#       tag lines are still in the store; back on, found again
#   9. 20 tags in one entry: 16 kept (the cap); the menu folds them into
#      "Remove a Tag" (16 ›), whose list removes one
# Control (--control): search:tags = false from the start -- 1-7, 9 fail.
source "$(dirname "$0")/lib.sh"
gate_begin stg
source "$GATES_DIR/search.lib"
SN=
SU rm -rf "$GOUT/state" 2>/dev/null; rm -rf "$GOUT/state" 2>/dev/null # a kept log dir of an earlier run holds its state
STORE=$GOUT/state/hyprdrive/search
mkdir -p "$GOUT/state/hyprdrive"; chmod -R 777 "$GOUT/state"
printf 'hyprdrive-search 1\npin\t1796000000\tzz\tapp:gsalpha\tGsalpha Fixture\nhide\t1796000000\tfile:/nonexistent-gate\tgone\nlearn\t1796000000\t1\tqq\tapp:gslaunch\nfrobnicate\t9\tkeep me\n' > "$STORE"
chmod 666 "$STORE"
search_start
[ "$CONTROL" = 1 ] && cfg '{plugin={hyprdrive={search={tags=false}}}}'

menu() { dbg dockmenu | sed 's/^.*debug: //'; }
menu_up() { menu | grep -q '^ menu overlay '; }
row_of() { menu | grep "^ row [0-9]* kind [0-9]* \"$1\"" | head -1; }
centre() { grep -o '[-0-9]*,[-0-9]* [0-9]*x[0-9]*' | head -1 | awk -F'[, x]' '{ printf "%d %d", $1 + $3 / 2, $2 + $4 / 2 }'; }
click_row() { local c; c=$(row_of "$1" | sed 's/action=.*//' | centre); [ -n "$c" ] || return 1; $R ptr move $c >/dev/null; sleep 0.2; $R ptr click left >/dev/null; sleep 0.6; }
rowidx() { echo "$SN" | sed -n "s/^  row \([0-9]*\) c[0-9] [a-z-]* \"$1\".*/\1/p" | head -1; }
rowline() { echo "$SN" | grep "^  row [0-9]* c[0-9] [a-z-]* \"$1\"" | head -1; }
hitbox_of() { local i; i=$(rowidx "$1"); [ -n "$i" ] && echo "$SN" | grep -A99 '^  mon HEADLESS-1 ' | grep "^    hit $i " | grep -o 'box [0-9,]*' | cut -c5- | head -1; }
rclick_row() { local b; b=$(hitbox_of "$1"); [ -n "$b" ] || return 1; $R ptr move $(echo "$b" | awk -F, '{printf "%d %d",$1+$3/2,$2+$4/2}') >/dev/null; sleep 0.2; $R ptr click right >/dev/null; sleep 0.6; }
query() { # query TEXT -- the search holds exactly TEXT
    local i; for i in $(seq 40); do $R tap BackSpace >/dev/null; done
    [ -n "$1" ] && $R type "$1" >/dev/null
    until_s 3 "[ \"\$(sq)\" = '$1' ]"; sleep 1.2; snap
}
store_has() { SU grep -qP "$1" "$STORE" 2>/dev/null; }
prefs() { dbg searchprefs | grep -o 'searchprefs:.*'; }

# 0
check "0: an old store loads as it was" "$(prefs | grep -q ' pins 1 hidden 1 learned 1 tags 0 owed' && echo 1)" "$(prefs)"

$R overview >/dev/null; until_s 4 '[ "$(sk overviews)" = 1 ]'

# 1
query gslaunch
rclick_row "Gslaunch Fixture"
check "1: the result's menu has Add Tag…" "$([ -n "$(row_of 'Add Tag…')" ] && echo 1)" "$(menu | grep '^ row')"
click_row "Add Tag…"
check "1: Add Tag…: one text field in the menu's place" "$([ "$(menu | grep -c '^ row ')" = 1 ] && menu | grep -q '^ row 0 kind 40 ' && echo 1)" "$(menu | grep '^ row')"
snap
check "1: ... the row still selected" "$(is "$(selrow)" "Gslaunch Fixture")" "$(line)"
shot "$GOUT/field.png"

# 2
$R type "work, Play  WORK" >/dev/null; sleep 0.3
check "2: the field shows what is typed" "$(row_of 'work, Play  WORK│' | grep -q . && echo 1)" "$(menu | grep '^ row')"
$R tap Return >/dev/null; sleep 0.8; snap
check "2: Enter: the menu goes, the overview stays" "$( ! menu_up && [ "$(sk overviews)" = 1 ] && echo 1)" "$(line)"
check "2: ... Gslaunch still selected" "$(is "$(selrow)" "Gslaunch Fixture")" "$(line)"
sleep 2 # the store is written 1.5 s after the edit
check "2: the store: work and Play, WORK not again" "$(store_has '^tag\t[0-9]+\tapp:gslaunch\twork$' && store_has '^tag\t[0-9]+\tapp:gslaunch\tPlay$' && [ "$(SU grep -c '^tag' "$STORE")" = 2 ] && echo 1)" "$(SU cat "$STORE" | tr '\t\n' ' |')"
check "2: ... 0600, the old lines and the unknown record kept" "$([ "$(SU stat -c %a "$STORE")" = 600 ] && store_has '^pin\t' && store_has '^learn\t' && store_has '^frobnicate\t9\tkeep me$' && echo 1)" "$(SU stat -c %a "$STORE") $(SU cat "$STORE" | tr '\t\n' ' |')"

# 3
query wor
check "3: \"wor\": Gslaunch listed by its tag" "$(rowline 'Gslaunch Fixture' | grep -q ' tag="work"$' && echo 1)" "$(echo "$SN" | grep '^  row' | head -6)"
I=$(rowidx "Gslaunch Fixture"); HB=$(hitbox_of "Gslaunch Fixture")
check "3: ... its secondary text drawn" "$(echo "$SN" | grep -A99 '^  mon HEADLESS-1 ' | grep '^    text d ' | grep -q "in $(echo "$HB" | tr -d ' ')" && echo 1)" "row box $HB; $(echo "$SN" | grep '^    text d' | head -3)"
shot "$GOUT/found.png"
query pl
check "3: \"pl\": found by Play" "$(rowline 'Gslaunch Fixture' | grep -q ' tag="Play"$' && echo 1)" "$(echo "$SN" | grep '^  row' | head -4)"
query p
check "3: \"p\": one letter finds no tag" "$(echo "$SN" | grep -q ' tag=' || echo 1)" "$(echo "$SN" | grep '^  row' | head -4)"

# 4
query gsalpha
rclick_row "Gsalpha Fixture"; click_row "Add Tag…"; $R type gslaunchy >/dev/null; $R tap Return >/dev/null; sleep 0.6
query gslaunch
A=$(rowidx "Gslaunch Fixture"); B=$(rowidx "Gsalpha Fixture")
check "4: \"gslaunch\": the name match (Gslaunch, row $A) before the tag match (running Gsalpha, row $B)" "$([ -n "$A" ] && [ -n "$B" ] && [ "$A" -lt "$B" ] && rowline 'Gsalpha Fixture' | grep -q 'tag="gslaunchy"' && echo 1)" "$(echo "$SN" | grep '^  row' | head -5)"

# 5
query wor
rclick_row "Gslaunch Fixture"
check "5: the menu lists Remove Tag “work”" "$([ -n "$(row_of 'Remove Tag “work”')" ] && echo 1)" "$(menu | grep '^ row')"
shot "$GOUT/remove.png"
click_row "Remove Tag “work”"; sleep 0.3
query wor
check "5: removed: \"wor\" no longer lists Gslaunch" "$(is "$(rowidx 'Gslaunch Fixture')" "")" "$(echo "$SN" | grep '^  row' | head -4)"

# 6
query gslaunch
rclick_row "Gslaunch Fixture"; click_row "Add Tag…"
$R type "\"q'x\" abcdefghijklmnopqrstuvwxyzabcdefghijklmnopqrstuvwxyzabcdefgh" >/dev/null; $R tap Return >/dev/null; sleep 2.2
check "6: quotes kept, 60 letters cut to 32" "$(store_has "^tag\t[0-9]+\tapp:gslaunch\t\"q'x\"$" && store_has '^tag\t[0-9]+\tapp:gslaunch\tabcdefghijklmnopqrstuvwxyzabcdef$' && echo 1)" "$(SU grep '^tag' "$STORE" | tr '\t\n' ' |')"
N0=$(SU grep -c '^tag' "$STORE")
rclick_row "Gslaunch Fixture"; click_row "Add Tag…"; $R type nope >/dev/null; $R tap Escape >/dev/null; sleep 2; snap
check "6: Escape in the field: nothing added, the menu gone, the overview up" "$([ "$(SU grep -c '^tag' "$STORE")" = "$N0" ] && ! menu_up && [ "$(sk overviews)" = 1 ] && echo 1)" "tags $N0 -> $(SU grep -c '^tag' "$STORE"), $(line)"

# 7
$R tap Escape >/dev/null; $R tap Escape >/dev/null; sleep 0.6
hq plugin unload "$LOADED" >/dev/null 2>&1; sleep 1; hq plugin load "$LOADED" >/dev/null 2>&1; sleep 2
[ "$CONTROL" = 1 ] && cfg '{plugin={hyprdrive={search={tags=false}}}}'
$R overview >/dev/null; until_s 4 '[ "$(sk overviews)" = 1 ]'
query pl
check "7: after an unload and load: \"pl\" still finds it by Play" "$(rowline 'Gslaunch Fixture' | grep -q ' tag="Play"$' && echo 1)" "$(echo "$SN" | grep '^  row' | head -4)"

# 8
cfg '{plugin={hyprdrive={search={tags=false}}}}'; sleep 0.3
query p; query pl
check "8: search:tags off: \"pl\" finds no tag" "$(echo "$SN" | grep -q ' tag=' || echo 1)" "$(echo "$SN" | grep '^  row' | head -4)"
query gslaunch; rclick_row "Gslaunch Fixture"
check "8: ... no Add Tag in the menu" "$(menu_up && [ -z "$(row_of 'Add Tag…')" ] && echo 1)" "$(menu | grep '^ row')"
$R tap Escape >/dev/null; sleep 0.3
check "8: ... the tags still stored" "$(store_has '^tag\t[0-9]+\tapp:gslaunch\tPlay$' && echo 1)" "$(SU grep '^tag' "$STORE" | tr '\t\n' ' |')"
[ "$CONTROL" = 1 ] || cfg '{plugin={hyprdrive={search={tags=true}}}}'; sleep 0.3
query p; query pl
check "8: back on: found again" "$(rowline 'Gslaunch Fixture' | grep -q ' tag="Play"$' && echo 1)" "$(echo "$SN" | grep '^  row' | head -4)"

# 9
query gslaunch; rclick_row "Gslaunch Fixture"; click_row "Add Tag…"
$R type "t1 t2 t3 t4 t5 t6 t7 t8 t9 t10 t11 t12 t13 t14 t15 t16 t17 t18 t19 t20" >/dev/null; $R tap Return >/dev/null; sleep 2.2
check "9: 20 tags typed: 16 kept on the result" "$(is "$(SU grep -c '^tag.*app:gslaunch' "$STORE")" 16)" "$(SU grep -c '^tag.*app:gslaunch' "$STORE") $(SU grep '^tag.*app:gslaunch' "$STORE" | cut -f4 | tr '\n' ' ')"
rclick_row "Gslaunch Fixture"
check "9: the menu folds them: Remove a Tag (16 ›)" "$(row_of 'Remove a Tag' | grep -q . && [ -z "$(row_of 'Remove Tag “Play”')" ] && echo 1)" "$(menu | grep '^ row')"
click_row "Remove a Tag"
check "9: ... its list in place" "$([ -n "$(row_of 'Remove Tag “Play”')" ] && [ -n "$(row_of Back)" ] && echo 1)" "$(menu | grep '^ row' | head -5)"
shot "$GOUT/taglist.png"
click_row "Remove Tag “Play”"; sleep 2.2
check "9: ... removes one" "$(is "$(SU grep -c '^tag.*app:gslaunch' "$STORE")" 15)" "$(SU grep '^tag.*app:gslaunch' "$STORE" | cut -f4 | tr '\n' ' ')"
$R tap Escape >/dev/null; $R tap Escape >/dev/null; $R tap Escape >/dev/null

gate_end
