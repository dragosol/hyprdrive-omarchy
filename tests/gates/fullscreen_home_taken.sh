#!/usr/bin/env bash
# fullscreen_home_taken -- a window out of fullscreen does not go "home" to a desktop where another app is fullscreen.
#
# Owner, fedora, 2026-12-17: Zen, fullscreened out of the scratchpad shown over
# a fullscreen WoW, left fullscreen and was sent home to WoW's desktop -- "it
# was on the same desktop as fullscreen wow ... which made wow invisible from
# overview tiles ... windows cannot move to desktops with fullscreen apps
# running".
#
# Fixtures: kitty "cover" fullscreen on desktop 1; kitties sa and sb in
# special:scratchpad, shown over desktop 1.
#   1. sa made fullscreen in the scratchpad: it leaves for a desktop of its own
#      (general:scratchpad_fullscreen_desktop), not desktop 1
#   2. sa out of fullscreen: it stays on that desktop -- not on desktop 1
#   3. cover is still fullscreen and still alone on desktop 1
# Control: the build before this fix (GATE_SO=<old build>): 2 and 3 fail there.
source "$(dirname "$0")/lib.sh"
gate_begin fht
rig_start
go 1

kw cover 800 500; fs "$(addr_of cover)" set; sleep 1
for c in sa sb; do kw $c 700 450; ev "hl.dispatch(hl.dsp.window.move({ window = [[address:$(addr_of $c)]], workspace = \"special:scratchpad\", follow = false }))"; done
sleep 0.6; go 1; sleep 0.4
ev 'hl.dispatch(hl.dsp.workspace.toggle_special("scratchpad"))'; sleep 1

fs "$(addr_of sa)" set; sleep 2
TRIP=$(win sa .workspace.id)
check "1: sa fullscreen in the scratchpad leaves for a desktop of its own, not 1" "$([ -n "$TRIP" ] && [ "$TRIP" -ge 1 ] && [ "$TRIP" != 1 ] && echo 1)" "sa on $TRIP, $(geom)"

fs "$(addr_of sa)" unset; sleep 2
check "2: sa out of fullscreen stays off desktop 1" "$([ "$(win sa .workspace.id)" != 1 ] && echo 1)" "sa on $(win sa .workspace.id), $(geom)"
ON1=$(J clients | jq '[.[] | select(.workspace.id == 1)] | length')
check "3: cover still fullscreen, alone on desktop 1" "$([ "$(win cover .fullscreen)" = 2 ] && [ "$ON1" = 1 ] && echo 1)" "cover fs $(win cover .fullscreen), $ON1 on 1"

gate_end
