#!/usr/bin/env bash
# empty_app_scratchpad -- an app on the "Always Open in an Empty Desktop" list never opens in a shown scratchpad: it goes to its empty desktop (fullscreen when also on that list).
#
# Owner, fedora, 2026-12-17: "if I have an app set to always open in an empty
# workspace and fullscreen it should never open in scratchpad even if i have
# scratchpad open". Hyprland maps a new window on the special shown, and both
# rules (Dock.cpp onWindowOpen) skipped a window on a special.
#
# Fixtures: kitty on both lists (empty-desktop-apps, fullscreen-apps, as in
# fs_close_home G); desktop 1 holds "other"; special:scratchpad holds "sp" and
# is shown over desktop 1.
#   1. kitty launched: it is not in the scratchpad, it is alone on a desktop of
#      its own, fullscreen, and that desktop is shown
#   2. the scratchpad is down (the view followed the app)
# Control: the build before this fix (GATE_SO=<old build>): 1 fails there.
source "$(dirname "$0")/lib.sh"
gate_begin eas
rig_start --env "XDG_STATE_HOME=/tmp/hl-$HL_NAME/state"
SU mkdir -p "/tmp/hl-$HL_NAME/state/hyprdrive"
for f in fullscreen-apps empty-desktop-apps; do SU sh -c "echo kitty > /tmp/hl-$HL_NAME/state/hyprdrive/$f"; done
go 1

sp() { J monitors | jq -r '.[0].specialWorkspace.name'; }
kw other 700 450; kw sp 700 450
ev "hl.dispatch(hl.dsp.window.move({ window = [[address:$(addr_of sp)]], workspace = \"special:scratchpad\", follow = false }))"; sleep 0.6
go 1; sleep 0.3
ev 'hl.dispatch(hl.dsp.workspace.toggle_special("scratchpad"))'; sleep 1
check "0: the scratchpad is shown over desktop 1" "$(is "$(sp)" special:scratchpad)" "sp=$(sp)"

ev 'hl.dispatch(hl.dsp.exec_cmd("kitty -o remember_window_size=no -o initial_window_width=900 -o initial_window_height=600"))'
wait_for 6 '[ -n "$(addr_of kitty)" ]'; sleep 2
KD=$(win kitty .workspace.id); KN=$(win kitty .workspace.name)
ALONE=$(J clients | jq "[.[] | select(.workspace.id == $KD)] | length")
check "1: kitty not in the scratchpad: alone on a desktop of its own, fullscreen, shown" "$([ "$KD" -ge 1 ] 2>/dev/null && [ "$ALONE" = 1 ] && [ "$(win kitty .fullscreen)" = 2 ] && [ "$(shown)" = "$KD" ] && echo 1)" "kitty on $KN ($KD), alone=$ALONE, fs=$(win kitty .fullscreen), shown $(shown) | $(geom)"
check "2: the scratchpad is down" "$(is "$(sp)" "")" "sp=$(sp)"

gate_end
