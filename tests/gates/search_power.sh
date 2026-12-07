#!/usr/bin/env bash
# search_power -- the search's Lock / Log Out / Restart / Shut Down / Hibernate rows: the query offers them, Lock runs at once, the others only on a second Enter, and what ran is the exact argv.
# Protects search:power_actions (src/search/PowerActions.hpp, PowerRun.cpp,
# activatePowerRow in src/search/SearchActions.hpp) -- user 2026-11-26:
# "universal logout, lock session, reboot and shutdown buttons when I search
# for them in search, regardless of OS".
#
# NOTHING REAL RUNS. The rig's HOME is a scratch home of hyprtest's whose
# ~/.local/bin holds a stub for EVERY program an action can resolve to
# (omarchy-system*, loginctl, systemctl, hyprctl, uwsm, hyprlock); hl.sh puts
# $HOME/.local/bin first on the compositor's PATH, so the stubs win. Each stub
# appends the argv it got to $HOME/canary/<name>.log and exits -- except
# hyprctl, which hands anything that is NOT Hyprland's exit to the real
# /usr/bin/hyprctl. Before every press the gate reads the row's `bin=` (the
# absolute program the plugin would run NOW, from `hyprdrive:debug search`)
# and STOPS (RESULT FAIL, nothing pressed) unless it is one of those stubs.
#
# Asserts:
#   1. "shutdown": a power row "Shut Down" in column 0, its program a stub; the
#      menu's own Shut Down row is not also there. "lock" and "rebo" (step 5, 9)
#      put the power row ahead of apps that only contain the word (Clocks)
#   2. Enter: the row asks (ask=shutdown@I), the overview stays up, NOTHING ran
#   3. Enter again: the overview closes and the systemctl stub got exactly
#      "systemctl poweroff" (no word of the query in it)
#   4. Escape while asking: the question goes (ask=none), the overview and the
#      query stay; the next Enter asks again, nothing ran
#   5. typing while asking cancels it; nothing ran
#   6. moving the selection off the row (Tab, to the tiles) cancels it; nothing ran
#   7. the timeout (4 s) cancels it by itself; the next Enter asks again
#   8. a click asks, a second click runs ("reboot" -> systemctl reboot)
#   9. "lock", Enter: runs at once (hyprlock, or loginctl lock-session with an idle daemon
#      of this session); a command that locks nothing leaves the overview up, one
#      that locks (sessionlock.py) closes it through the session lock, then unlocks
#  10. "log out", Enter, Enter: the hyprctl stub got Hyprland's exit -- and the
#      rig is still up (the stub did not pass it on)
#  11. "lockscreen wallpaper": no power row at all
#  12. Hibernate shows exactly when logind's CanHibernate says "yes"
#  13. search:power_actions = false: no power rows (the menu's rows are back)
# Control: a build with tests/gates/search_controls/power_confirm_off.patch
# (the question never asked). Its checks that FAIL: 2 (the first Enter runs and
# closes the overview), then "the row is up before the next press" -- where the
# gate stops, pressing nothing more (recorded 2026-11-26, both lines).
#   git apply tests/gates/search_controls/power_confirm_off.patch && make hyprdrive.so \
#     && cp hyprdrive.so /tmp/ctl-power_confirm_off.so && git apply -R tests/gates/search_controls/power_confirm_off.patch
#   tests/gates/run.sh --control --control-so /tmp/ctl-power_confirm_off.so search_power
source "$(dirname "$0")/lib.sh"
gate_begin sp
control_build "a build from tests/gates/search_controls/power_confirm_off.patch"
source "$(dirname "$0")/search.lib"

# ---- the scratch home and its stubs (hyprtest's own, so the rig can use it)
FH=${GATE_POWER_HOME:-/tmp/hdg-power-home-$HL_NAME}
SU rm -rf "$FH"
SU mkdir -p "$FH/.local/bin" "$FH/canary" "$FH/.config"
STUBS=(omarchy-system omarchy-system-lock omarchy-system-logout omarchy-system-reboot omarchy-system-shutdown loginctl systemctl uwsm hyprlock)
for n in "${STUBS[@]}"; do
    printf '#!/bin/sh\n{ printf "%%s" "$0"; for a in "$@"; do printf "|%%s" "$a"; done; printf "\\n"; } >> "%s/canary/%s.log"\n' "$FH" "$n" | SU tee "$FH/.local/bin/$n" >/dev/null
done
# hyprctl: Hyprland's exit is recorded and swallowed; anything else is real.
printf '#!/bin/sh\ncase "$*" in\n  "eval return hl.dispatch(hl.dsp.exit())"|"dispatch exit")\n    { printf "%%s" "$0"; for a in "$@"; do printf "|%%s" "$a"; done; printf "\\n"; } >> "%s/canary/hyprctl.log"; exit 0 ;;\nesac\nexec %s/hyprctl "$@"\n' "$FH" "$([ -n "${HL_PREFIX:-}" ] && echo "$HL_PREFIX/bin" || echo /usr/bin)" | SU tee "$FH/.local/bin/hyprctl" >/dev/null
SU chmod 755 "$FH/.local/bin/"*
STUB_DIR=$FH/.local/bin

search_start --home "$FH"
cfg '{plugin={hyprdrive={search={power_actions=true}}}}'
M=HEADLESS-1
# The Omarchy line's build prefers Omarchy's commands (their stubs are here
# too); the native build, started without Omarchy, runs systemctl / hyprctl /
# hyprlock. Which build this is shows in the first row's program (step 1).
expect_for() {  # expect_for omarchy|native
if [ "$1" = native ]; then
    SHUT_PROG=systemctl; E_SHUT="$STUB_DIR/systemctl|poweroff"; E_REBOOT="$STUB_DIR/systemctl|reboot"
    LOGOUT_PROG=hyprctl; E_LOGOUT="$STUB_DIR/hyprctl|eval|return hl.dispatch(hl.dsp.exit())"
    E_LOCK1="$STUB_DIR/hyprlock"; E_LOCK2="$STUB_DIR/loginctl|lock-session"
else
    SHUT_PROG=omarchy-system; E_SHUT="$STUB_DIR/omarchy-system|shutdown"; E_REBOOT="$STUB_DIR/omarchy-system|reboot"
    LOGOUT_PROG=omarchy-system; E_LOGOUT="$STUB_DIR/omarchy-system|logout"
    E_LOCK1="$STUB_DIR/omarchy-system-lock"; E_LOCK2="$STUB_DIR/omarchy-system-lock"
fi
}
last() { SU sh -c "ls -t '$FH/canary/'*.log 2>/dev/null | head -1 | xargs -r tail -1"; }   # the newest record of any stub

ran() { SU cat "$FH/canary/$1.log" 2>/dev/null; }                     # every record of one stub
nran() { SU cat "$FH/canary/"*.log 2>/dev/null | grep -c .; }          # records of all stubs
powerrow() { echo "$SN" | grep "^  row [0-9]* c0 power \"$1\"" | head -1; }
rowidx() { powerrow "$1" | awk '{print $2}'; }
rowbin() { powerrow "$1" | sed -n 's/.* bin="\(.*\)"$/\1/p'; }
# guard NAME -- stop the gate before ANY press unless the row runs a stub
guard() {
    local b; b=$(rowbin "$1")
    case $b in
        "$STUB_DIR"/*) return 0 ;;
        # No row up to press (the overview closed early: a control build that
        # ran on the first Enter): nothing is pressed, the gate ends here.
        "") check "the \"$1\" row is up before the next press" 0 "$(line)"; gate_end ;;
        *) echo "SAFETY: row \"$1\" would run '${b:-nothing}', not a stub in $STUB_DIR -- nothing pressed"
           echo "RESULT FAIL safety guard: the power row does not resolve to a stub"; exit 1 ;;
    esac
}
open_with() {  # open_with QUERY -- a fresh overview with QUERY typed
    $R tap Escape >/dev/null 2>&1; until_s 3 '[ "$(sk overviews)" = 0 ]'
    $R ptr move 300 900 >/dev/null
    $R overview >/dev/null; until_s 4 '[ "$(sk overviews)" = 1 ] && [ "$(mk $M drawable)" = 1 ]'
    $R type "$1" >/dev/null; until_s 4 "[ \"\$(sq)\" = \"$1\" ] && [ \"\$(rowsin 0)\" -ge 1 ] 2>/dev/null"; settle_s $M
}
close_all() { until_s 1 '[ "$(sk overviews)" = 0 ]' || { $R tap Escape >/dev/null; $R tap Escape >/dev/null; until_s 3 '[ "$(sk overviews)" = 0 ]'; }; }
alive() { hq -j monitors >/dev/null 2>&1 && echo 1 || echo 0; }

# 1. the row
open_with shutdown
I=$(rowidx "Shut Down")
check "1: \"shutdown\" offers a Shut Down power row in column 0" "$([ -n "$I" ] && echo 1 || echo 0)" "$(echo "$SN" | grep '^  row' | head -8 | tr '\n' ' ')"
check "1: one Shut Down only (the menu's own row is replaced)" "$(is "$(echo "$SN" | grep -c '^  row [0-9]* c0 [a-z-]* "Shut\( \)\?[Dd]own"')" 1)" "$(echo "$SN" | grep '^  row' | head -8 | tr '\n' ' ')"
[ -n "$I" ] || { echo "RESULT FAIL no Shut Down row: nothing else can be checked"; exit 1; }
guard "Shut Down"
[ "$(rowbin "Shut Down")" = "$STUB_DIR/omarchy-system" ] && expect_for omarchy || expect_for native
check "1: it runs the $SHUT_PROG stub" "$(is "$(rowbin "Shut Down")" "$STUB_DIR/$SHUT_PROG")" "$(powerrow "Shut Down")"

# 2. the first Enter asks
N0=$(nran)
$R tap Return >/dev/null; sleep 0.4; snap
check "2: Enter asks: ask=shutdown@$I, the overview stays up, nothing ran" \
    "$(is "$(sk ask) $(sk overviews) $(nran)" "shutdown@$I 1 $N0")" "$(line) runs=$(nran)"

# 3. the second runs
guard "Shut Down"
$R tap Return >/dev/null; until_s 3 '[ "$(sk overviews)" = 0 ]'; sleep 0.3
check "3: Enter again: the overview closes, the stub got exactly ${E_SHUT##*/}" \
    "$(is "$(sk overviews)|$(last)" "0|$E_SHUT")" "overviews $(sk overviews), last run: $(last)"
close_all

# 4. Escape cancels only the question
open_with reboot; guard Restart; N0=$(nran)
$R tap Return >/dev/null; until_s 2 '[ "$(sk ask)" != none ]'
$R tap Escape >/dev/null; sleep 0.3; snap
check "4: Escape: the question goes, the overview and the query stay" "$(is "$(sk ask) $(sk overviews) $(sq)" "none 1 reboot")" "$(line)"
$R tap Return >/dev/null; sleep 0.3; snap
check "4: the next Enter asks again; nothing ran" "$(is "$(sk ask | cut -d@ -f1) $(sk overviews) $(nran)" "restart 1 $N0")" "$(line) runs=$(nran)"
close_all

# 5. typing cancels
open_with rebo; guard Restart; N0=$(nran)
$R tap Return >/dev/null; until_s 2 '[ "$(sk ask)" != none ]'
$R type o >/dev/null; sleep 0.4; snap
check "5: typing cancels the question; nothing ran" "$(is "$(sk ask) $(sq) $(nran)" "none reboo $N0")" "$(line) runs=$(nran)"
close_all

# 6. moving the selection cancels
open_with "shut down"; guard "Shut Down"; N0=$(nran)
$R tap Return >/dev/null; until_s 2 '[ "$(sk ask)" != none ]'
# Tab: the keyboard leaves the results for the tiles (Down would stay put:
# Shut Down is the only row of its column here).
$R tap Tab >/dev/null; sleep 0.4; snap
check "6: Tab moves the selection off the row and cancels; nothing ran" "$(is "$(sk ask) $(sk zone) $(nran)" "none tile $N0")" "$(line) runs=$(nran)"
close_all

# 7. the timeout
open_with shutdown; guard "Shut Down"; N0=$(nran)
$R tap Return >/dev/null; until_s 2 '[ "$(sk ask)" != none ]'
sleep 4.6; snap
check "7: after 4 s the question is gone by itself; nothing ran" "$(is "$(sk ask) $(sk overviews) $(nran)" "none 1 $N0")" "$(line) runs=$(nran)"
$R tap Return >/dev/null; sleep 0.3; snap
check "7: the next Enter asks again" "$(is "$(sk ask | cut -d@ -f1) $(nran)" "shutdown $N0")" "$(line) runs=$(nran)"
close_all

# 8. click, click
open_with reboot; guard Restart; N0=$(nran)
I=$(rowidx Restart)
H=$(echo "$SN" | grep -A99 "^  mon $M " | grep -m1 "^    hit $I " | grep -o 'box [0-9,]*' | cut -c5-)
if [ -n "$H" ]; then
    IFS=, read -r HX HY HW HH <<< "$H"; CX=$((HX + HW / 2)); CY=$((HY + HH / 2))
    $R ptr move $CX $CY >/dev/null; sleep 0.3
    $R ptr tap $CX $CY >/dev/null; sleep 0.4; snap
    check "8: a click asks; nothing ran" "$(is "$(sk ask) $(sk overviews) $(nran)" "restart@$I 1 $N0")" "$(line) runs=$(nran)"
    guard Restart
    $R ptr tap $CX $CY >/dev/null; until_s 3 '[ "$(sk overviews)" = 0 ]'; sleep 0.3
    check "8: a second click runs ${E_REBOOT##*/}" "$(is "$(last)" "$E_REBOOT")" "last run: $(last)"
else
    check "8: the Restart row has a hit box" 0 "$(mline $M)"
fi
close_all

# 9. Lock runs at once, and the overview waits for the session lock
#    (marketplace review, 2026-12-05): the session lock closes it, so
#    a. a lock command that locks nothing (the plain stub) leaves it up;
open_with lock; guard Lock
$R tap Return >/dev/null
# Given 2 s to close (it closed at once before), it must not: a fresh snap each time.
until_s 2 '[ "$(sk overviews)" = 0 ]'; snap
# hyprlock when no idle daemon of this session runs, loginctl lock-session when one does.
LOCKED=$( { [ "$(last)" = "$E_LOCK1" ] || [ "$(last)" = "$E_LOCK2" ]; } && echo 1 || echo 0)
check "9: Lock runs on the first Enter; nothing locked, so the overview stays up" "$(is "$LOCKED $(sk overviews)" "1 1")" "last run: $(last), overviews $(sk overviews)"
close_all
#    b. one that locks (tests/gates/sessionlock.py, ext-session-lock-v1): the
#       session locks and that closes the overview; then unlocked again.
locked() { dbg lockstate | grep -o 'locked=[0-9]' | cut -d= -f2; }
LEV=$GOUT/lockev; mkdir -p "$LEV" "$GOUT/py"; chmod 777 "$LEV" "$GOUT/py"
cp "$GATES_DIR/lockclient.py" "$GATES_DIR/sessionlock.py" "$GOUT/"; chmod 644 "$GOUT/lockclient.py" "$GOUT/sessionlock.py"
if SU python3 -m pywayland.scanner -i /usr/share/wayland/wayland.xml \
    /usr/share/wayland-protocols/stable/xdg-shell/xdg-shell.xml \
    /usr/share/wayland-protocols/unstable/pointer-constraints/pointer-constraints-unstable-v1.xml \
    /usr/share/wayland-protocols/unstable/relative-pointer/relative-pointer-unstable-v1.xml \
    /usr/share/wayland-protocols/staging/ext-session-lock/ext-session-lock-v1.xml \
    -o "$GOUT/py/lcproto" >/dev/null 2>&1; then
    LL=$LEV/lock.log; : > "$LL"; chmod 666 "$LL"
    LOCKBIN=$E_LOCK1; cp_stub=$(SU cat "$LOCKBIN")
    printf '#!/bin/sh\n{ printf "%%s" "$0"; for a in "$@"; do printf "|%%s" "$a"; done; printf "\\n"; } >> "%s/canary/%s.log"\nexec env PYTHONPATH=%s/py python3 %s/sessionlock.py %s\n' \
        "$FH" "${LOCKBIN##*/}" "$GOUT" "$GOUT" "$LL" | SU tee "$LOCKBIN" >/dev/null
    open_with lock; guard Lock
    $R tap Return >/dev/null
    wait_for 6 "grep -q '^locked' $LL"; until_s 3 '[ "$(sk overviews)" = 0 ]'
    check "9: a Lock that locks: the session is locked and that closed the overview" "$(is "$(locked) $(sk overviews)" "1 0")" "lockstate $(dbg lockstate | grep -o 'locked=.*'), locker: $(tail -2 "$LL" | tr '\n' ' ')"
    LPID=$(sed -n 's/^pid //p' "$LL" | head -1)
    [ -n "$LPID" ] && SU kill -USR1 "$LPID" 2>/dev/null
    wait_for 5 "grep -q '^unlocked' $LL"; wait_for 3 "[ \"\$(locked)\" = 0 ]"; sleep 0.8
    check "9: unlocked again" "$(is "$(locked)" 0)" "lockstate $(dbg lockstate | grep -o 'locked=.*')"
    printf '%s\n' "$cp_stub" | SU tee "$LOCKBIN" >/dev/null
else
    check "9: the session-lock client's protocols were generated (pywayland as the rig user)" 0 "pywayland scanner failed"
fi
close_all

# 10. Log Out
open_with "log out"; guard "Log Out"
check "10: Log Out runs the $LOGOUT_PROG stub" "$(is "$(rowbin "Log Out")" "$STUB_DIR/$LOGOUT_PROG")" "$(powerrow "Log Out")"
$R tap Return >/dev/null; sleep 0.3; guard "Log Out"
$R tap Return >/dev/null; until_s 3 '[ "$(sk overviews)" = 0 ]'; sleep 0.5
check "10: Enter, Enter: the logout went to the stub, the rig is still up" \
    "$(is "$(last) $(alive)" "$E_LOGOUT 1")" "last run: $(last), alive $(alive)"
close_all

# 11. a negative
open_with "lockscreen wallpaper"
check "11: \"lockscreen wallpaper\" offers no power row" "$(is "$(echo "$SN" | grep -c '^  row [0-9]* c[0-9] power ')" 0)" "$(echo "$SN" | grep '^  row' | head -8 | tr '\n' ' ')"
close_all

# 12. Hibernate follows logind
CAN=$(busctl call org.freedesktop.login1 /org/freedesktop/login1 org.freedesktop.login1.Manager CanHibernate 2>/dev/null | awk '{print $2}' | tr -d '"')
open_with hibernate; sleep 0.5; snap   # the probe answers off-thread
check "12: a Hibernate row exactly when CanHibernate is yes (logind: ${CAN:-?})" \
    "$(is "$([ -n "$(powerrow Hibernate)" ] && echo yes || echo no)" "$([ "$CAN" = yes ] && echo yes || echo no)")" "$(echo "$SN" | grep '^  row' | head -6 | tr '\n' ' ')"
close_all

# 13. the setting off
cfg '{plugin={hyprdrive={search={power_actions=false}}}}'; sleep 0.3
open_with shutdown
check "13: power_actions off: no power row" "$(is "$(echo "$SN" | grep -c '^  row [0-9]* c[0-9] power ')" 0)" "$(echo "$SN" | grep '^  row' | head -8 | tr '\n' ' ')"
close_all
cfg '{plugin={hyprdrive={search={power_actions=true}}}}'

check "every stub record is one of the presses above (records: $(nran))" "$(is "$(SU cat "$FH/canary/"*.log 2>/dev/null | grep -vxFc -e "$E_SHUT" -e "$E_REBOOT" -e "$E_LOGOUT" -e "$E_LOCK1" -e "$E_LOCK2")" 0)" "$(SU cat "$FH/canary/"*.log 2>/dev/null | tr '\n' ' ')"
gate_end
