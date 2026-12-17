#!/usr/bin/env bash
# game_stays_put -- a game asking for the focus while its desktop is not on screen does not switch back to it (general:games_stay_put).
#
# Owner, fedora, 2026-12-17: "it was nearly impossible to super+scroll onto
# another desktop while WoW is windowed". Recorded: desktop 1 -> 2 -> 1 in
# 12 ms; a Wine game asks to be activated (_NET_ACTIVE_WINDOW) the moment it
# loses the focus, and misc:focus_on_activate took the user straight back.
#
# Fixture: an X11 window of class "gate.exe" (a Windows program under
# XWayland, as Hyprdrive tells a game) that sends _NET_ACTIVE_WINDOW for itself
# every 250 ms (more insistent than Wine, which asks on each focus loss), on
# desktop 1; a kitty on desktop 2.
#   0. the game is focused on desktop 1
#   1. switch to desktop 2: still on desktop 2 a second later (no pull back)
#   2. the game did ask (its log has the request): the test saw the real thing
#   3. back on desktop 1 and focusing the game by address still works
#   4. general:games_stay_put = false: the same switch is undone (Hyprland's
#      activation, as before) -- the control inside the gate
source "$(dirname "$0")/lib.sh"
gate_begin gsp
rig_start
ev 'hl.config({misc={focus_on_activate=true}})'

cat > "$GOUT/game.py" <<'EOF'
import os, sys, subprocess, tkinter as t
log = open(sys.argv[1], "a")
r = t.Tk(className="gate.exe"); r.title("gate game"); r.geometry("700x500")
def ask():
    try:
        ids = subprocess.run(["xdotool", "search", "--class", "gate.exe"], capture_output=True, text=True, timeout=1).stdout.split()
        for wid in ids:
            subprocess.run(["xdotool", "windowactivate", wid], stderr=subprocess.DEVNULL, timeout=1)
        rc = ",".join(ids)
    except Exception as e:
        rc = repr(e)
    log.write("activate %s\n" % rc); log.flush()
    r.after(250, ask)
r.after(1500, ask)
r.mainloop()
EOF
chmod 644 "$GOUT/game.py"; : > "$GOUT/asks.log"; chmod 666 "$GOUT/asks.log"

go 1
ev "hl.dispatch(hl.dsp.exec_cmd(\"python3 $GOUT/game.py $GOUT/asks.log\"))"
wait_for 6 '[ -n "$(addr_of Gate.exe)" ]' || echo "warn: the game never mapped"
go 2; kw other 600 400; go 1; sleep 0.6
focus "$(addr_of Gate.exe)"; sleep 0.6
check "0: the game is focused on desktop 1" "$([ "$(shown)" = 1 ] && [ "$(J activewindow | jq -r .class)" = Gate.exe ] && echo 1)" "shown $(shown), focus $(J activewindow | jq -r .class)"

: > "$GOUT/asks.log"
go 2; sleep 1.2
check "1: switched to desktop 2: still there a second later" "$(is "$(shown)" 2)" "shown $(shown), focus $(J activewindow | jq -r .class)"
check "2: the game did ask for the focus" "$(ge "$(grep -c activate "$GOUT/asks.log")" 1)" "asks $(grep -c activate "$GOUT/asks.log")"

go 1; sleep 0.5; focus "$(addr_of Gate.exe)"; sleep 0.6
check "3: on its desktop, focusing the game still works" "$(is "$(J activewindow | jq -r .class)" Gate.exe)" "focus $(J activewindow | jq -r .class)"

cfg '{plugin={hyprdrive={general={games_stay_put=false}}}}'; sleep 0.3
go 2; sleep 1.2
check "4: games_stay_put off: the game pulls the view back to desktop 1" "$(is "$(shown)" 1)" "shown $(shown)"

gate_end
