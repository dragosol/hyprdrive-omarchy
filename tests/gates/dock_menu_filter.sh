#!/usr/bin/env bash
# dock_menu_filter -- typing filters a dock menu's windows and options; Maximize / Fullscreen ride each window row when the app has several windows.
# Protects (owner, 2026-11-26): "a filter on dock context menus that filters
# windows and options. maximize and fullscreen buttons don't make sense to show
# independently when there's more than one window open. they need to be beside
# the app when there's more than 1 window of that app open. when only 1 app
# open, makes sense to have those buttons".
# Fixtures: appa x3 (titles alpha / beta / gamma), appb x1 (title solo).
# Asserts (all read from `hyprdrive:debug dockmenu`, pointer and keys real):
#   1. appb's menu (1 window): the standalone Maximize | Fullscreen row is there;
#      its window row has no Maximize / Fullscreen buttons
#   2. appa's menu (3 windows): no standalone row; every window row has both
#      buttons, right of its other four
#   3. a click on beta's Maximize button maximizes beta (hyprctl fullscreen 1)
#      and no other window; its menu, reopened, shows beta's as Restore
#   4. typing "GAM" (any case): filter "GAM", gamma's row kept, alpha's and
#      beta's hidden, Show Windows / Quit hidden, the selection on gamma
#   5. mid-collapse (menu_anim_ms 800, read 200 ms after a key): the plate is
#      between its full and its filtered height -- an eased collapse, not a jump
#   4b. no pill before the first key (debug's "pill 0"), one after it
#   4c. the pill comes out of the BOTTOM of the plate (the edge over the
#      icon), centred: its box (debug's "field") centred on the plate's within
#      +-1 px, its top at or below the last kept row's bottom, inside the plate
#   6. Backspace x3 widens again: no row hidden, the pill gone, the plate back
#      at its height; with a query the first Escape clears it (the pill leaves,
#      the menu stays), the next closes
#   7. "zzqx": "nomatch", every row hidden, the plate still has a height
#   8. Down / Return on the filtered list ("et": beta only) focuses beta
#   9. dock:menu_filter = false: typing changes nothing (filter stays ""), and
#      Escape is not taken (this tree's menu never closed on Escape)
#  10. no menu open: typed keys are not taken (no menu reported, kitty gets them:
#      the window's title is not ours to read, so only "no menu" is checked)
# PNGs for the owner in /tmp/hdg-dockmenu/sheets/: 1-window.png, 3-window.png,
# filtered.png, filtered-nomatch.png, mid-collapse.png (kept whatever the verdict).
# Control (--control --control-so <a build of rel/1.9.69, c99784d>): 2, 4 and
# 7 fail -- no per-row buttons, no filter line. 4c's control is the build
# before it (1.9.70 0dfc902, run with --so on it): its pill sat at the top
# left of the plate, and its report has no "field" -- 4c fails there; its
# filtered.png against this build's shows the move. Recorded 2026-11-26.
source "$(dirname "$0")/lib.sh"
gate_begin dmf
control_build "a build of rel/1.9.69 (c99784d), before the filter and the per-row buttons"
SHEETS=${SHEETS:-/tmp/hdg-dockmenu/sheets}; mkdir -p "$SHEETS"
rig_start
cfg '{plugin={hyprdrive={dock={autohide=false}}}}'
kwt() { local n0; n0=$(nclients); $R win kitty -o cursor_blink_interval=0 -o remember_window_size=no -o initial_window_width=700 -o initial_window_height=450 --class "$1" --title "$2" >/dev/null
        wait_for 5 "[ \$(nclients) -gt $n0 ]" || echo "warn: $1/$2 never mapped"; }
kwt appa alpha; kwt appa beta; kwt appa gamma; kwt appb solo; sleep 1.5
dm() { dbg dockmenu; }
centre() { set -- $(echo "$1" | tr ',x' '  '); echo "$(( $1 + $3 / 2 )) $(( $2 + $4 / 2 ))"; }
box_of() { dm | grep -o "$1 [-0-9]*,[-0-9]* [0-9]*x[0-9]*" | head -1 | awk '{print $(NF-1), $NF}'; }
rows() { dm | grep '^ row '; }
menuh() { dm | sed -n 's/^ menu [a-z]* [-0-9]*,[-0-9]* [0-9]*x\([0-9]*\).*/\1/p'; }
filt() { dm | sed -n 's/^ filter "\(.*\)" sel.*/\1/p'; }
pillw() { dm | sed -n 's/^ filter .* pill \([0-9]*\).*/\1/p'; }
park() { $R ptr move $1 $2 >/dev/null; sleep 1; }
open_menu() { local B; B=$(box_of "icon $1"); [ -n "$B" ] || return 1; park $(centre "$B"); $R ptr click right >/dev/null; sleep 0.8; }
away() { $R tap Escape >/dev/null; sleep 0.3; $R tap Escape >/dev/null; sleep 0.5; }
fsof() { J clients | jq -r ".[] | select(.title == \"$1\") | .fullscreen"; }

# 1. one window
open_menu appb || check "1: dockmenu reports appb's icon" 0 "$(dm | tr '\n' ' ')"
SOLO=$(rows | grep '"solo"')
check "1: one window: the standalone Maximize | Fullscreen row" "$(rows | grep -v '"solo"' | grep -q '| Maximize .*| Fullscreen' && echo 1)" "$(rows | tr '\n' ' ')"
check "1: one window: its row has no Maximize / Fullscreen buttons" "$(echo "$SOLO" | grep -qE '\| (Maximize|Fullscreen) ' || echo 1)" "$SOLO"
$R shot "$SHEETS/1-window.png" >/dev/null 2>&1
away

# 2. three windows
open_menu appa || check "2: dockmenu reports appa's icon" 0 "$(dm | tr '\n' ' ')"
W=$(rows | grep -E '"(alpha|beta|gamma)"')
check "2: three windows: three window rows" "$(is "$(echo "$W" | grep -c .)" 3)" "$W"
check "2: no standalone size row" "$(rows | grep -vE '"(alpha|beta|gamma)"' | grep -qE '\| (Maximize|Restore) ' || echo 1)" "$(rows | tr '\n' ' ')"
check "2: every window row has Maximize and Fullscreen" "$(is "$(echo "$W" | grep -cE '\| (Maximize|Restore) [^|]*\| (Fullscreen|Exit Fullscreen) ')" 3)" "$W"
$R shot "$SHEETS/3-window.png" >/dev/null 2>&1

# 3. beta's Maximize acts on beta
BMAX=$(rows | grep '"beta"' | grep -o '| Maximize [-0-9]*,[-0-9]* [0-9]*x[0-9]*' | awk '{print $3, $4}')
if [ -n "$BMAX" ]; then
    park $(centre "$BMAX"); $R ptr click left >/dev/null; sleep 1
    check "3: beta's Maximize maximized beta" "$(is "$(fsof beta)" 1)" "beta=$(fsof beta)"
    check "3: ... and no other window" "$( [ "$(fsof alpha)" = 0 ] && [ "$(fsof gamma)" = 0 ] && echo 1)" "alpha=$(fsof alpha) gamma=$(fsof gamma)"
    open_menu appa
    check "3: reopened, beta's button says Restore" "$(rows | grep '"beta"' | grep -q '| Restore ' && echo 1)" "$(rows | grep '"beta"')"
    # ...and Restore restores it. (It must: a window left maximized among
    # several crashed Hyprland's own exit on 1.9.69 too -- not this gate's
    # subject, but it would read as this build's core dump.)
    BRES=$(rows | grep '"beta"' | grep -o '| Restore [-0-9]*,[-0-9]* [0-9]*x[0-9]*' | awk '{print $3, $4}')
    [ -n "$BRES" ] && { park $(centre "$BRES"); $R ptr click left >/dev/null; sleep 1; }
    check "3: beta's Restore restored it" "$(is "$(fsof beta)" 0)" "beta=$(fsof beta)"
    away
else
    check "3: beta's row has a Maximize button" 0 "$(rows | grep '"beta"')"
fi

# 4. type to filter
away; open_menu appa
FULLH=$(menuh)
check "4: nothing typed: no filter pill" "$(is "$(pillw)" 0)" "$(dm | grep '^ filter')"
$R type GAM >/dev/null; sleep 1
check "4: typed: the pill is there" "$(ge "$(pillw)" 20)" "$(dm | grep '^ filter')"
check "4: the query is GAM" "$(is "$(filt)" GAM)" "$(dm | grep '^ filter')"
check "4: gamma kept" "$(rows | grep '"gamma"' | grep -qv hidden && echo 1)" "$(rows | grep gamma)"
check "4: alpha, beta, Show Windows, Quit hidden" "$(is "$(rows | grep -E '"(alpha|beta|Show Windows|Quit 3 Windows)"' | grep -c hidden)" 4)" "$(rows | tr '\n' ' ')"
GROW=$(rows | grep '"gamma"' | awk '{print $2}')
check "4: the selection is on gamma" "$(dm | grep -q "^ filter \"GAM\" sel $GROW/-1 key" && echo 1)" "$(dm | grep '^ filter')"
FILTH=$(menuh)
$R shot "$SHEETS/filtered.png" >/dev/null 2>&1
check "4: the plate shrank" "$( [ "${FILTH:-0}" -lt "${FULLH:-0}" ] && echo 1)" "full $FULLH filtered $FILTH"
# 4c. the field at the bottom, centred (owner, 2026-11-26: "make it come out of
# the bottom instead of the top, centered, for the dock context menu")
read -r MX MY MW MH <<<"$(dm | sed -n 's/^ menu [a-z]* \([-0-9]*\),\([-0-9]*\) \([0-9]*\)x\([0-9]*\).*/\1 \2 \3 \4/p')"
read -r FX FY FW FH <<<"$(dm | sed -n 's/^ filter .* field \([-0-9]*\),\([-0-9]*\) \([0-9]*\)x\([0-9]*\).*/\1 \2 \3 \4/p')"
read -r GY GH <<<"$(rows | grep '"gamma"' | sed -n 's/.* [-0-9]*,\([-0-9]*\) [0-9]*x\([0-9]*\).*/\1 \2/p' | head -1)"
FIELD="plate $MX,$MY ${MW}x$MH field $FX,$FY ${FW}x$FH gamma y $GY h $GH"
check "4c: the field is centred in the plate (+-1 px)" "$(awk -v a="${MX:-0}" -v w="${MW:-0}" -v f="${FX:-x}" -v fw="${FW:-0}" 'BEGIN { d = (f + fw / 2) - (a + w / 2); print (f != "x" && fw > 0 && d >= -1 && d <= 1) ? 1 : 0 }')" "$FIELD"
check "4c: ... below the last row, inside the plate's bottom" "$( [ -n "${FY:-}" ] && [ -n "${GY:-}" ] && [ $(( FY )) -ge $(( GY + GH - 1 )) ] && [ $(( FY + FH )) -le $(( MY + MH )) ] && echo 1)" "$FIELD"

# 5. mid-collapse
cfg '{plugin={hyprdrive={dock={menu_anim_ms=800}}}}'; sleep 0.3
$R tap BackSpace >/dev/null; $R tap BackSpace >/dev/null; $R tap BackSpace >/dev/null; sleep 1.2   # all back
$R type GAM >/dev/null; sleep 0.2
MIDH=$(menuh); $R shot "$SHEETS/mid-collapse.png" >/dev/null 2>&1
check "5: 200 ms in, the plate is between full and filtered" "$( [ "${MIDH:-0}" -lt "${FULLH:-0}" ] && [ "${MIDH:-0}" -gt "${FILTH:-0}" ] && echo 1)" "full $FULLH mid $MIDH filtered $FILTH"
cfg '{plugin={hyprdrive={dock={menu_anim_ms=180}}}}'; sleep 1

# 6. Backspace widens; Escape order
$R tap BackSpace >/dev/null; $R tap BackSpace >/dev/null; $R tap BackSpace >/dev/null; sleep 0.8
check "6: Backspace x3: nothing hidden" "$(rows | grep -q hidden || echo 1)" "$(dm | grep '^ filter')"
check "6: Backspace to empty: the pill is gone, the plate its old height" "$( [ "$(pillw)" = 0 ] && [ "$(menuh)" = "$FULLH" ] && echo 1)" "$(dm | grep '^ filter') h $(menuh) was $FULLH"
$R type be >/dev/null; sleep 0.5
$R tap Escape >/dev/null; sleep 0.5
check "6: first Escape clears the query, the menu stays" "$( [ "$(filt)" = "" ] && dm | grep -q '^ menu app' && echo 1)" "$(dm | grep -E '^ (menu|filter)')"
sleep 0.8
check "6: ... and the pill leaves" "$( [ "$(pillw)" = 0 ] && [ "$(menuh)" = "$FULLH" ] && echo 1)" "$(dm | grep '^ filter') h $(menuh) was $FULLH"
$R tap Escape >/dev/null; sleep 0.5
check "6: second Escape closes" "$(dm | grep -q 'no menu' && echo 1)" "$(dm | head -3 | tr '\n' ' ')"

# 7. no matches
open_menu appa; $R type zzqx >/dev/null; sleep 1
check "7: zzqx: nomatch, every row hidden" "$( dm | grep -q '^ filter "zzqx" .*nomatch' && ! rows | grep -vq hidden && echo 1)" "$(dm | grep '^ filter')"
check "7: the plate keeps a height (the field and No matches)" "$(ge "$(menuh)" 20)" "h $(menuh)"
$R shot "$SHEETS/filtered-nomatch.png" >/dev/null 2>&1
away

# 8. keys on the filtered list
open_menu appa; $R type et >/dev/null; sleep 0.6; $R tap Down >/dev/null; sleep 0.3
BETA=$(J clients | jq -r '.[] | select(.title == "beta") | .address')
$R tap Return >/dev/null; sleep 1
check "8: \"et\", Return: beta focused" "$(is "$(J activewindow | jq -r .address)" "$BETA")" "active $(J activewindow | jq -r .title)"
away

# 9. the setting off
cfg '{plugin={hyprdrive={dock={menu_filter=false}}}}'; sleep 0.3
open_menu appa; $R type be >/dev/null; sleep 0.5
check "9: menu_filter off: typing changes nothing" "$( [ "$(filt)" = "" ] && ! rows | grep -q hidden && echo 1)" "$(dm | grep '^ filter')"
# This tree's menu never took Escape (native's 564e4f2 is not here): off, it
# still does not -- the menu stays and a click away closes it.
$R tap Escape >/dev/null; sleep 0.5
check "9: menu_filter off: Escape is not taken, as before (menu stays)" "$(dm | grep -q '^ menu app' && echo 1)" "$(dm | head -2 | tr '\n' ' ')"
$R ptr move 700 300 >/dev/null; sleep 0.3; $R ptr click left >/dev/null; sleep 0.8
cfg '{plugin={hyprdrive={dock={menu_filter=true}}}}'; sleep 0.3

# 10. no menu: keys are not ours
$R type abc >/dev/null; sleep 0.4
check "10: no menu open: no menu appears from typing" "$(dm | grep -q 'no menu' && echo 1)" "$(dm | head -2 | tr '\n' ' ')"
gate_end
