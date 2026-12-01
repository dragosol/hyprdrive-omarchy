#!/usr/bin/env bash
# ime -- an input method (fcitx5 pinyin) types into Hyprdrive's own fields through the hyprdrive-ime helper; with none running, typing is unchanged.
# Protects hyprdrive-omarchy#20 (src/core/Ime.hpp): "Hyprdrive's text fields
# never reach an input method, so fcitx5 cannot type Chinese into the search".
# State from `hyprdrive:debug ime` (the helper, the field, the preedit, who has
# the seat's keyboard) and `hyprdrive:debug search` (the query); the window
# behind is tests/gates/lockclient.py (a "game" that logs the keys and the
# keyboard focus it gets, fullscreen, holding a pointer lock).
# Skips when fcitx5 or its pinyin engine is not installed.
# Asserts:
#   1. CONTROL, no input method running: "nihao" types nihao into the search,
#      no helper is started; Escape twice closes
#   2. fcitx5 running: the overview's field opens the helper (a layer
#      hyprdrive-ime with the keyboard and the text input); "nihao" is a preedit
#      ("ni hao"), not in the query; Space commits 你好 into the query
#   3. Backspace during a preedit edits the preedit, not the query
#   4. arrows still walk (Down into the results, Up back to the field)
#   5. Escape with a preedit drops the preedit only (overview open, query
#      untouched, search asleep again); the next Escape closes
#   6. every close route leaves no helper surface and the keyboard where it
#      was: Escape, a click on the game's tile, Return on a result (the
#      game's window row: the preedit "game" is first committed by Return,
#      as fcitx does), Super; the game is still fullscreen, has the keyboard
#      (kbenter, and a key typed after reaches it) and holds its pointer lock
#      as in the control
#   7. general:input_method off: the old path (nihao typed, no helper surface)
#   8. the helper killed mid-composition: the field types plain keys at once;
#      the next open starts a new helper
#   9. attacks: fast typing (no ASCII leaks into the query); 30 quick
#      open/close cycles (no helper surface left, one helper, keyboard back);
#      the dock menu's filter inside the overview (its own preedit and
#      commit, then the search again); a search result's Add Tag… field
#      (composes 你好, stores it as the folder's tag, and 你好 typed finds the
#      folder by it); two monitors (the helper on the
#      keyboard's monitor, typing works)
# Control (--control): no fcitx5 started at all -- 2..6 and 8..9 fail.
source "$(dirname "$0")/lib.sh"
gate_begin ime
command -v fcitx5 >/dev/null 2>&1 || skip "fcitx5 is not installed"
ls /usr/lib*/fcitx5/libpinyin.so >/dev/null 2>&1 || skip "fcitx5's pinyin engine (fcitx5-chinese-addons) is not installed"

# The helper beside the loaded .so (run.sh copies it there), else the tree's.
HELPER=$(dirname "$SO")/hyprdrive-ime
if [ ! -x "$HELPER" ]; then
    [ -x "$ROOT/.build/hyprdrive-ime" ] || skip "no hyprdrive-ime built (make)"
    install -m755 "$ROOT/.build/hyprdrive-ime" "$GOUT/hyprdrive-ime"; HELPER=$GOUT/hyprdrive-ime
fi

# An interrupted run leaves fcitx5's files behind, owned by the rig user.
SU rm -rf "$GOUT/fcitx" "$GOUT/ev" 2>/dev/null
EV=$GOUT/ev; mkdir -p "$EV" "$GOUT/py" "$GOUT/fcitx/fcitx5"; chmod 777 "$EV" "$GOUT/py" "$GOUT/fcitx" "$GOUT/fcitx/fcitx5"
cp "$GATES_DIR/lockclient.py" "$GOUT/"; chmod 644 "$GOUT/lockclient.py"
SU python3 -m pywayland.scanner -i /usr/share/wayland/wayland.xml \
    /usr/share/wayland-protocols/stable/xdg-shell/xdg-shell.xml \
    /usr/share/wayland-protocols/unstable/pointer-constraints/pointer-constraints-unstable-v1.xml \
    /usr/share/wayland-protocols/unstable/relative-pointer/relative-pointer-unstable-v1.xml \
    -o "$GOUT/py/lcproto" >/dev/null 2>&1 || skip "pywayland scanner failed for hyprtest"
# fcitx5's own config for this run: pinyin, active from the start.
printf '[Groups/0]\nName=Default\nDefault Layout=us\nDefaultIM=pinyin\n\n[Groups/0/Items/0]\nName=keyboard-us\n\n[Groups/0/Items/1]\nName=pinyin\n\n[GroupOrder]\n0=Default\n' > "$GOUT/fcitx/fcitx5/profile"
printf '[Behavior]\nActiveByDefault=True\nShareInputState=All\n' > "$GOUT/fcitx/fcitx5/config"
chmod 666 "$GOUT/fcitx/fcitx5/"*

# One desktop entry of the gate's own, for the result route: Return launches it.
D=$GOUT/data/applications; mkdir -p "$D"
printf '[Desktop Entry]\nType=Application\nName=Gslaunch Fixture\nExec=kitty -o cursor_blink_interval=0 -o remember_window_size=no -o initial_window_width=700 -o initial_window_height=450 --class gslaunch\nStartupWMClass=gslaunch\nIcon=utilities-terminal\n' > "$D/gslaunch.desktop"
chmod -R a+rX "$GOUT/data"
# Its own state dir: launching the fixture teaches the search a lesson, which
# must not reach the rig user's real one (search_activate reads it).
mkdir -p "$EV/state"; chmod 777 "$EV/state"
rig_start --env "HYPRDRIVE_IME_HELPER=$HELPER" --env "XDG_DATA_DIRS=$GOUT/data:/usr/local/share:/usr/share" --env "XDG_STATE_HOME=$EV/state"
cfg '{general={layout="dwindle"}, plugin={hyprdrive={dock={autohide=false}}}}'

ime() { dbg ime | grep -o 'hyprdrive ime:.*'; }
ik() { echo "$IM" | grep -o " $1=[^ ]*" | head -1 | cut -d= -f2-; }   # a key of the last ime snap
ipre() { echo "$IM" | sed -n 's/.* preedit="\([^"]*\)" preeditField=.*/\1/p'; }
itext() { echo "$IM" | sed -n 's/.* text="\(.*\)" seatKb=.*/\1/p'; }
isnap() { IM=$(ime); }
srch() { dbg search | sed 's/^.*debug: hyprdrive search:/hyprdrive search:/' | head -1; }
sq() { srch | sed -n 's/.* q="\(.*\)" active=.*/\1/p'; }
sk() { srch | grep -o " $1=[^ ]*" | head -1 | cut -d= -f2-; }
layers_ime() { J layers | grep -c '"namespace": "hyprdrive-ime"'; }
iwait() { local end=$(( $(date +%s%N) + ${1%.*} * 1000000000 )); while [ "$(date +%s%N)" -lt $end ]; do isnap; eval "$2" 2>/dev/null && return 0; sleep 0.1; done; return 1; }
ov_open() { $R overview >/dev/null; wait_for 4 '[ "$(sk overviews)" = 1 ]'; sleep 0.4; }
ov_closed() { wait_for 4 '[ "$(sk overviews)" = 0 ]'; }
ime_ready() { iwait 5 '[ "$(ik open) $(ik focus) $(ik holds) $(ik routing)" = "1 1 1 1" ]'; }
n() { grep -c "^$2" "$1" 2>/dev/null || true; }
lastfocus() { grep -E '^kb(enter|leave)' "$1" | tail -1; }

game() {
    ev "hl.dispatch(hl.dsp.exec_cmd(\"env PYTHONPATH=$GOUT/py python3 $GOUT/lockclient.py $1 $2 $3\"))"
    wait_for 6 "[ -n \"\$(addr_of $2)\" ]" || echo "warn: $2 never mapped"
}
GL=$EV/game.log
game "$GL" game lock
G=$(addr_of game); focus "$G"; sleep 0.3; fs "$G" set; sleep 1.5
$R ptr move 960 540 >/dev/null; sleep 0.5

# ---- 1. control: no input method
ov_open
$R type nihao >/dev/null; wait_for 3 '[ "$(sq)" = nihao ]'
isnap
check "1: no input method: nihao is typed into the search, no helper" "$(is "$(sq) $(ik pid) $(layers_ime)" "nihao -1 0")" "q=$(sq) | $IM"
L0=$(n "$GL" locked)
$R tap Escape >/dev/null; sleep 0.3; $R tap Escape >/dev/null; ov_closed; sleep 0.8
CTL_LOCKED=$(( $(n "$GL" locked) - L0 ))
CTL_FOCUS=$(lastfocus "$GL")
check "1: closed, the game has the keyboard back" "$(is "$CTL_FOCUS $(J activewindow | jq -r .class)" "kbenter game")" "$CTL_FOCUS"

# ---- 2. fcitx5
if [ "$CONTROL" != 1 ]; then
    $R win env XDG_CONFIG_HOME="$GOUT/fcitx" bash -c "fcitx5 -D > $EV/fcitx.log 2>&1" >/dev/null 2>&1
    iwait 10 '[ "$(ik registered)" = 1 ]' || echo "warn: fcitx5 never registered: $(tail -3 "$EV/fcitx.log")"
fi
ov_open
ime_ready
check "2: the field opens the helper: its layer, the keyboard, the text input" "$(is "$(ik open) $(ik focus) $(ik holds) $(layers_ime) $(ik field)" "1 1 1 1 search")" "$IM"
$R type nihao >/dev/null; iwait 3 '[ "$(ipre)" = "ni hao" ]'
check "2: nihao is a preedit (ni hao), not in the query" "$(is "$(ipre)|$(sq)|$(sk active)" "ni hao||1")" "preedit=$(ipre) q=$(sq) active=$(sk active)"
$R tap space >/dev/null; wait_for 3 '[ "$(sq)" = 你好 ]'; isnap
check "2: Space commits 你好 into the query" "$(is "$(sq)|$(ipre)" "你好|")" "q=$(sq) preedit=$(ipre)"

# ---- 3. Backspace in a preedit
$R type nihao >/dev/null; iwait 3 '[ "$(ipre)" = "ni hao" ]'
$R tap BackSpace >/dev/null; iwait 3 '[ "$(ipre)" = "ni ha" ]'
check "3: Backspace edits the preedit, not the query" "$(is "$(ipre)|$(sq)" "ni ha|你好")" "preedit=$(ipre) q=$(sq)"

# ---- 5 (first half). Escape with a preedit
$R tap Escape >/dev/null; iwait 3 '[ -z "$(ipre)" ]'; sleep 0.3
check "5: Escape with a preedit drops only the preedit" "$(is "$(ipre)|$(sq)|$(sk overviews)" "|你好|1")" "preedit=$(ipre) q=$(sq) overviews=$(sk overviews)"

# ---- 4. arrows, replayed from the input method (typing selected the first row)
$R tap Up >/dev/null; wait_for 3 '[ "$(sk zone)" = search ]'
Z1=$(sk zone)
$R tap Down >/dev/null; wait_for 3 '[ "$(sk zone)" = result ]'
check "4: Up walks off the first row to the field, Down back into the results" "$(is "$Z1 $(sk zone) $(sk sel)" "search result 0")" "zone after Up $Z1, after Down $(sk zone) sel $(sk sel)"

# ---- 5 (second half). from an empty query: Escape drops the preedit, the next closes
$R tap Escape >/dev/null; wait_for 3 '[ -z "$(sq)" ]'   # the query (as before)
$R type nihao >/dev/null; iwait 3 '[ "$(ipre)" = "ni hao" ]'
$R tap Escape >/dev/null; iwait 3 '[ -z "$(ipre)" ]'; sleep 0.3
check "5: empty query: Escape takes the preedit, the overview stays, the search asleep" "$(is "$(sq)|$(sk active)|$(sk overviews)" "|0|1")" "q=$(sq) active=$(sk active) overviews=$(sk overviews)"
L0=$(n "$GL" locked); K0=$(n "$GL" key)
$R tap Escape >/dev/null; ov_closed; sleep 0.8; isnap
check "6 Escape: closed, no helper surface, the game has the keyboard" "$(is "$(sk overviews) $(layers_ime) $(ik open) $(lastfocus "$GL") $(ik seatKb)" "0 0 0 kbenter other")" "layers=$(layers_ime) last=$(lastfocus "$GL") | $IM"
check "6 Escape: the game still fullscreen, its pointer lock back at least as in the control" \
    "$( [ "$(win game .fullscreen)" = 2 ] && [ $(( $(n "$GL" locked) - L0 )) -ge "$CTL_LOCKED" ] && echo 1)" "fullscreen $(win game .fullscreen), relocked $(( $(n "$GL" locked) - L0 )) (control $CTL_LOCKED)"
$R tap a >/dev/null; sleep 0.4
check "6 Escape: a key typed after the close reaches the game" "$(ge "$(( $(n "$GL" key) - K0 ))" 2)" "keys $(( $(n "$GL" key) - K0 ))"

# ---- 6. the other close routes
route_check() {
    ov_closed; sleep 0.8; isnap
    check "6 $1: no helper surface, the keyboard on the game" "$(is "$(sk overviews) $(layers_ime) $(ik open) $(lastfocus "$GL") $(J activewindow | jq -r .class)" "0 0 0 kbenter game")" \
        "overviews=$(sk overviews) layers=$(layers_ime) last=$(lastfocus "$GL") active=$(J activewindow | jq -r .class) | $IM"
}
# a click on the game's tile
ov_open; ime_ready; $R type nihao >/dev/null; iwait 3 '[ -n "$(ipre)" ]'
T=$(dbg tile game | grep -o 'tile game [0-9-]* [0-9-]* [0-9]* [0-9]*')
if [ -n "$T" ]; then
    set -- $T; $R ptr move $(( $3 + $5 / 2 )) $(( $4 + $6 / 2 )) >/dev/null; sleep 0.3; $R ptr click left >/dev/null
    route_check click
else
    check "6 click: the game's tile is on screen" 0 "$(dbg tile game)"
    $R tap Escape >/dev/null; $R tap Escape >/dev/null; $R tap Escape >/dev/null; ov_closed
fi
$R ptr move 960 540 >/dev/null; sleep 0.3
# Return on a result: "gslaunch" composed, Return commits the letters (as
# fcitx does), Return again launches the selected app: the new window gets
# the keyboard
ov_open; ime_ready; $R type gslaunch >/dev/null; iwait 3 '[ -n "$(ipre)" ]'
$R tap Return >/dev/null; wait_for 3 '[ "$(sq)" = gslaunch ]'
check "6 result: Return with a preedit commits its letters" "$(is "$(sq)" gslaunch)" "q=$(sq) selRow=$(dbg search | grep -o 'selRow="[^"]*"')"
$R tap Return >/dev/null
ov_closed; wait_for 6 '[ -n "$(addr_of gslaunch)" ]'; sleep 1; isnap
check "6 result: launched, no helper surface, the new window has the keyboard" "$(is "$(sk overviews) $(layers_ime) $(ik open) $(J activewindow | jq -r .class) $(ik seatKb)" "0 0 0 gslaunch other")" \
    "active=$(J activewindow | jq -r .class) layers=$(layers_ime) | $IM"
[ -n "$(addr_of gslaunch)" ] && close_win "$(addr_of gslaunch)"; sleep 0.8; focus "$G"; sleep 0.5
# Super
ov_open; ime_ready; $R type nihao >/dev/null; iwait 3 '[ -n "$(ipre)" ]'
$R tap Super >/dev/null
route_check super

# ---- 7. the setting off
cfg '{plugin={hyprdrive={general={input_method=false}}}}'
ov_open; sleep 0.5
$R type nihao >/dev/null; wait_for 3 '[ "$(sq)" = nihao ]'; isnap
check "7: input_method off: the old path (nihao typed, no helper surface)" "$(is "$(sq) $(ik open) $(layers_ime)" "nihao 0 0")" "q=$(sq) | $IM"
$R tap Escape >/dev/null; sleep 0.3; $R tap Escape >/dev/null; ov_closed
cfg '{plugin={hyprdrive={general={input_method=true}}}}'

# ---- 8. the helper killed mid-composition
ov_open; ime_ready; $R type ni >/dev/null; iwait 3 '[ -n "$(ipre)" ]'
P=$(ik pid); [ -n "$P" ] && [ "$P" -gt 0 ] && SU kill -9 "$P"
iwait 3 '[ "$(ik pid)" = -1 ]'
$R type ab >/dev/null; wait_for 3 '[ "$(sq)" = ab ]'; isnap
check "8: killed: the field types plain keys at once, no helper surface" "$(is "$(sq) $(ik routing) $(layers_ime)" "ab 0 0")" "q=$(sq) | $IM"
$R tap Escape >/dev/null; sleep 0.3; $R tap Escape >/dev/null; ov_closed
ov_open; ime_ready
check "8: the next open starts a new helper" "$(is "$(ik open) $(ik focus) $( [ "$(ik pid)" != "$P" ] && [ "$(ik pid)" -gt 0 ] && echo new)" "1 1 new")" "$IM"
$R tap Escape >/dev/null; ov_closed

# ---- 9. attacks
# fast typing: one burst, then Space; nothing typed reaches the query as ASCII
ov_open; ime_ready
$R type nihaoshijie >/dev/null; $R tap space >/dev/null; wait_for 3 '[ -n "$(sq)" ]'; sleep 0.3
check "9 fast: the burst is composed, no ASCII in the query" "$( [ -n "$(sq)" ] && ! sq | grep -q '[a-z]' && echo 1)" "q=$(sq)"
$R tap Escape >/dev/null; sleep 0.3; $R tap Escape >/dev/null; ov_closed
# 30 quick open/close cycles
P1=$(ime | grep -o ' pid=[-0-9]*' | cut -d= -f2)
for i in $(seq 30); do $R overview >/dev/null; sleep 0.08; $R overview >/dev/null; sleep 0.05; done
ov_closed; sleep 1.5; isnap
check "9 30 cycles: no helper surface, one helper, the game has the keyboard" \
    "$(is "$(sk overviews) $(layers_ime) $(ik open) $(ik pid) $(lastfocus "$GL") $(ik deaths)" "0 0 0 $P1 kbenter 1")" "pid was $P1 | last=$(lastfocus "$GL") | $IM"
# the dock menu's filter inside the overview, then the search again
ov_open; ime_ready
B=$(dbg dockmenu | grep -o 'icon game [0-9-]*,[0-9-]* [0-9]*x[0-9]*' | head -1)
if [ -n "$B" ]; then
    set -- $(echo "$B" | awk '{print $3, $4}' | tr ',x' '  ')
    $R ptr move $(( $1 + $3 / 2 )) $(( $2 + $4 / 2 )) >/dev/null; sleep 0.4; $R ptr click right >/dev/null
    iwait 3 '[ "$(ik field)" = dockfilter ] && [ "$(ik holds)" = 1 ]'
    $R type nihao >/dev/null; iwait 3 '[ -n "$(ipre)" ]'; $R tap space >/dev/null
    iwait 3 '[ "$(itext)" = 你好 ]'
    check "9 fields: the dock menu's filter composes and commits 你好" "$(is "$(ik field) $(itext) $(sq)" "dockfilter 你好 ")" "q=$(sq) | $IM"
    $R tap Escape >/dev/null; sleep 0.3; $R tap Escape >/dev/null
    iwait 3 '[ "$(ik field)" = search ]'
    $R type nihao >/dev/null; $R tap space >/dev/null; wait_for 3 '[ "$(sq)" = 你好 ]'
    check "9 fields: back on the search, it composes there" "$(is "$(ik field) $(sq) $(sk overviews)" "search 你好 1")" "q=$(sq) | $IM"
else
    check "9 fields: the dock shows the game's icon" 0 "$(dbg dockmenu | tr '\n' ' ')"
fi
$R tap Escape >/dev/null; sleep 0.3; $R tap Escape >/dev/null; sleep 0.3; $R tap Escape >/dev/null; ov_closed; sleep 0.5
# a result menu's Add Tag… field (search tags, 2026-12-01): the shared field,
# so the input method composes in it; the CJK tag is stored and found
cfg '{plugin={hyprdrive={search={browse_on_click=true}}}}' # a click on the pill lists the folder shortcuts
ov_open; ime_ready
full() { dbg search | sed 's/^.*debug: hyprdrive search:/hyprdrive search:/'; }
PB=$(full | grep -o ' pill=[0-9]*,[0-9]*,[0-9]*,[0-9]*' | head -1 | cut -d= -f2)
[ -n "$PB" ] && { set -- $(echo "$PB" | tr ',' ' '); $R ptr move $(( $1 + $3 / 2 )) $(( $2 + $4 / 2 )) >/dev/null; $R ptr click left >/dev/null; sleep 1; }
FROW=$(full | sed -n 's/^  row \([0-9]*\) c1 [a-z-]* "\(Downloads\|Documents\|Projects\|Pictures\|Videos\|Desktop\)".*/\1 \2/p' | head -1)
TAGGED=
if [ -n "$FROW" ]; then
    set -- $FROW; FI=$1; TAGGED=$2
    HB=$(full | grep -A99 '^  mon HEADLESS-1 ' | grep "^    hit $FI " | grep -o 'box [0-9,]*' | cut -c5- | head -1)
    set -- $(echo "$HB" | tr ',' ' '); $R ptr move $(( $1 + $3 / 2 )) $(( $2 + $4 / 2 )) >/dev/null; sleep 0.3; $R ptr click right >/dev/null; sleep 0.6
    AT=$(dbg dockmenu | grep '^ row [0-9]* kind [0-9]* "Add Tag…"' | grep -o '[-0-9]*,[-0-9]* [0-9]*x[0-9]*' | head -1)
    if [ -n "$AT" ]; then
        set -- $(echo "$AT" | tr ',x' '  '); $R ptr move $(( $1 + $3 / 2 )) $(( $2 + $4 / 2 )) >/dev/null; sleep 0.2; $R ptr click left >/dev/null
        iwait 3 '[ "$(ik field)" = dockrename ] && [ "$(ik holds)" = 1 ]'
        $R type nihao >/dev/null; iwait 3 '[ -n "$(ipre)" ]'; $R tap space >/dev/null
        iwait 3 '[ "$(itext)" = 你好 ]'
        check "9 fields: a result menu's Add Tag… field composes and commits 你好" "$(is "$(ik field) $(itext)" "dockrename 你好")" "$IM"
        $R tap Return >/dev/null; sleep 2
        check "9 fields: ... Enter stores the tag 你好 on $TAGGED" "$(SU grep -qP "^tag\t[0-9]+\tfile:.*/$TAGGED\t你好$" "$EV/state/hyprdrive/search" && echo 1)" "$(SU cat "$EV/state/hyprdrive/search" 2>&1 | tr '\t\n' ' |')"
        $R type nihao >/dev/null; iwait 3 '[ -n "$(ipre)" ]'; $R tap space >/dev/null; wait_for 3 '[ "$(sq)" = 你好 ]'; sleep 1
        check "9 fields: ... and typing 你好 finds $TAGGED by it" "$(full | grep -q "^  row [0-9]* c1 [a-z-]* \"$TAGGED\" tag=\"你好\"" && echo 1)" "$(full | grep '^  row' | head -5)"
    else
        check "9 fields: the folder's menu has Add Tag…" 0 "$(dbg dockmenu | grep '^ row')"
    fi
else
    subskip "9 fields: Add Tag…" "no folder shortcut row in the browse"
fi
$R tap Escape >/dev/null; sleep 0.3; $R tap Escape >/dev/null; sleep 0.3; $R tap Escape >/dev/null; ov_closed; sleep 0.5
cfg '{plugin={hyprdrive={search={browse_on_click=false}}}}'
# two monitors
$R mon2 >/dev/null 2>&1; sleep 2
ov_open; ime_ready
$R type nihao >/dev/null; $R tap space >/dev/null; wait_for 3 '[ "$(sq)" = 你好 ]'; isnap
check "9 two monitors: the helper on a monitor of the overview, typing works" "$(is "$(sq) $(echo "$IM" | grep -o 'caret=HEADLESS-[12]' | wc -l)" "你好 1")" "q=$(sq) | $IM"
$R tap Escape >/dev/null; sleep 0.3; $R tap Escape >/dev/null; ov_closed; sleep 0.8; isnap
check "9 two monitors: closed, no helper surface" "$(is "$(layers_ime) $(ik open)" "0 0")" "$IM"

# The game quits on its own before the rig stops (pywayland dies with a SIGSEGV
# when the compositor goes away under it, which the core check would count).
[ -n "$(addr_of game)" ] && close_win "$(addr_of game)"; wait_for 4 '[ -z "$(addr_of game)" ]'; sleep 0.5
gate_end
