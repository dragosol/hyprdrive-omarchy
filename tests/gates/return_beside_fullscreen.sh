#!/usr/bin/env bash
# return_beside_fullscreen -- a window brought out of a scratchpad (or the minimize stash) onto a desktop where an app is fullscreen goes beside it; a deliberate move still takes the app out (11-11) (general:returns_beside_fullscreen).
#
# Owner, fedora, 2026-12-17: "windows cannot move to desktops with fullscreen
# apps running other than special cases like sushi and other floating
# exceptions"; asked: restores and drags out of a scratchpad go beside, a
# deliberate move keeps "if I move a window into a desktop with a fullscreen app
# it should un-fullscreen the app in the target desktop" (2026-11-11).
#
# Fixture: kitty "cover" made fullscreen ALONE on desktop 3 (settled there, no
# trip). The minimize stash needs no separate case: a desktop a minimized
# window belongs to is not empty, so an app made fullscreen there takes a
# desktop of its own (a trip) and the restore lands beside it already; both
# arrive through the same path (SMoved, not `arrived`).
#   0. cover fullscreen on desktop 3, alone
#   B. "sp" moved from special:scratchpad onto desktop 3: it goes beside (not
#      on 3), cover still fullscreen on 3
#   C. "mv" moved from desktop 5 onto desktop 3 (a deliberate move): cover
#      leaves fullscreen and mv is on 3 (the 11-11 rule, unchanged)
#   D. general:returns_beside_fullscreen = false: "sp2" out of the scratchpad
#      onto desktop 3 lands on 3
# Control: the build before this change (GATE_SO=<old build>): B fails.
source "$(dirname "$0")/lib.sh"
gate_begin rbf
rig_start
trace_on

fsc() { win cover .fullscreen; }
mvto() { ev "hl.dispatch(hl.dsp.window.move({ window = [[address:$(addr_of $1)]], workspace = \"$2\", follow = false }))"; }
cover_fs() { go 3; sleep 0.4; focus "$(addr_of cover)"; fs "$(addr_of cover)" set; sleep 1.2; }

go 3; kw cover 800 500; cover_fs
check "0: cover fullscreen on desktop 3, alone" "$([ "$(fsc)" = 2 ] && [ "$(win cover .workspace.id)" = 3 ] && echo 1)" "cover fs $(fsc) on $(win cover .workspace.id) | $(geom)"

# B
go 6; kw sp 700 450; mvto sp special:scratchpad; sleep 0.8; go 3; sleep 0.5
mvto sp 3; sleep 1.8
check "B: out of the scratchpad onto desktop 3: sp beside; cover fullscreen on 3" "$([ "$(win sp .workspace.id)" != 3 ] && [ "$(fsc)" = 2 ] && [ "$(win cover .workspace.id)" = 3 ] && echo 1)" "sp on $(win sp .workspace.id), cover fs $(fsc) on $(win cover .workspace.id) | $(geom)"

# C
go 5; kw mv 600 400; go 3; sleep 0.5
mvto mv 3; sleep 1.8
check "C: a deliberate move onto desktop 3: cover leaves fullscreen, mv on 3 (11-11)" "$([ "$(win mv .workspace.id)" = 3 ] && [ "$(fsc)" = 0 ] && echo 1)" "mv on $(win mv .workspace.id), cover fs $(fsc)"

# D
mvto mv 5; sleep 0.8; cover_fs
cfg '{plugin={hyprdrive={general={returns_beside_fullscreen=false}}}}'; sleep 0.3
go 7; kw sp2 600 400; mvto sp2 special:scratchpad; sleep 0.8; go 3; sleep 0.5
mvto sp2 3; sleep 1.8
check "D: setting off: sp2 out of the scratchpad lands on desktop 3" "$(is "$(win sp2 .workspace.id)" 3)" "sp2 on $(win sp2 .workspace.id), cover fs $(fsc)"

# sp2 off desktop 3 again before the exit. A window left behind a fullscreen app
# that has a beside link (sp's, from B) crashes Hyprland's own cleanup at exit
# (CWorkspace::updateWindows on a stale target, after the plugin is unloaded):
# a bug of its own, older than this rule -- the build before it crashes the
# same way with a link made by a window opening over the app. Not this gate's.
mvto sp2 7; sleep 0.8
trace | grep -aE "fsdesk" | tail -30 > "$GOUT/fsdesk.txt"
gate_end
