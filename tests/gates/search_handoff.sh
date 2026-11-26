#!/usr/bin/env bash
# search_handoff -- a window the search promotes off desktop 2's card into desktop 1's grid, and releases back when the filter is cleared, hands over pixel-continuously at both ends.
# Protects the owner's report (2026-11-26, 4K recording at 60 fps): "herdr is on
# desktop 2 and I'm on desktop 1, if I start filtering for it and cancel filter
# ... the animation where it moves out puts it in a place that it's not on
# desktop 2 at the tail end of the animation so it snaps into where it's
# visible on desktop 2 instead of smoothly going there". Motion rules 1, 2, 4
# (reversible, spam-proof, nothing pops).
# Fixtures (one output, 60 Hz): hfx (the target, kitty) on desktop 2, kbase on
# desktop 1 and focused; overview opened with the dispatcher on desktop 1, so
# desktop 2's card peeks in at the right with hfx's tile on it. Per frame the
# PAINTED box of hfx comes from the grid trace's `tile` lines
# (GridLayout.hpp gridTraceTile: frame, path H own card / P promoted /
# R releasing / G own grid, box in render px). Per layout (mosaic, then
# scrolling -- the owner's):
#   1. three type-then-Escape cycles: every promotion's FIRST frame is within
#      TOL px (x, y, w, h) of the last frame hfx was painted on its own card,
#      and every release's LAST frame within TOL px of the first frame back on
#      its card; the frames are consecutive (nothing skipped at the hand-off)
#   2. the travel really is animated both ways (>= 6 promoted, >= 6 released
#      frames per cycle): a hand-off that is continuous because nothing moved
#      proves nothing
#   3. a type-then-BackSpace-to-empty cycle: the same two hand-offs
#   4. re-typed mid-release (reflow lengthened to 1500 ms for this check): the
#      turning frame moves hfx no more than 2x the release's own last
#      per-frame step (+ TOL) -- the exit curve accelerates and the turning
#      frame still draws the release's next position (measured on the rig:
#      steps 35 39 43 45, turn 54, then back) -- it turns around where it is;
#      the old build reseeded it on its card (576 px against a 7 px step)
# TOL = 2 render px (the transform rounds each box).
# Control: a build with the fix reverted and the trace kept,
#   tests/gates/search_controls/filter_handoff.patch (search.lib says how to
#   build one); checks 1, 3 and 4 must FAIL on it (2 passes on both: the old
#   release did travel, just to the wrong place).
source "$(dirname "$0")/lib.sh"
gate_begin sh
control_build "a build from tests/gates/search_controls/filter_handoff.patch"
source "$(dirname "$0")/search.lib"
search_start
M=HEADLESS-1
TOL=${HANDOFF_TOL:-2}
T=hfx

# tiles -- this run's painted hfx boxes, one per frame: "FRAME PATH X Y W H"
# (the last line of a frame wins; a tile can be painted by more than one pass)
tiles() {
    trace | awk -v c="$T" '$2 == "grid" && $3 == "tile" && $9 == c {
        split($13, b, ","); f = $5; line[f] = f " " $11 " " b[1] " " b[2] " " b[3] " " b[4]; if (!(f in seen)) { seen[f] = 1; order[n++] = f } }
        END { for (i = 0; i < n; i++) print line[order[i]] }'
}
# handoffs FROM TO -- every FROM->TO path change: "FRAMEGAP MAXDELTA RUNLEN" (RUNLEN = frames in the FROM run)
handoffs() {
    tiles | awk -v from="$1" -v to="$2" '
        function abs(v) { return v < 0 ? -v : v }
        { if (NR > 1 && pp == from && $2 == to) {
              d = abs($3 - px); if (abs($4 - py) > d) d = abs($4 - py); if (abs($5 - pw) > d) d = abs($5 - pw); if (abs($6 - ph) > d) d = abs($6 - ph)
              print $1 - pf, d, run }
          if ($2 == pp) run++; else run = 1
          pf = $1; pp = $2; px = $3; py = $4; pw = $5; ph = $6 }'
}
# turn -- at each R->P change: "JUMP RELEASESTEP" (the turning frame's move, the largest move of the 3 release frames before it)
turn() {
    tiles | awk '
        function abs(v) { return v < 0 ? -v : v }
        function dl(i, j,   d) { d = abs(x[i] - x[j]); if (abs(y[i] - y[j]) > d) d = abs(y[i] - y[j]); if (abs(w[i] - w[j]) > d) d = abs(w[i] - w[j]); if (abs(h[i] - h[j]) > d) d = abs(h[i] - h[j]); return d }
        { p[NR] = $2; x[NR] = $3; y[NR] = $4; w[NR] = $5; h[NR] = $6
          if (NR > 4 && p[NR - 1] == "R" && p[NR] == "P") { s = 0; for (k = NR - 3; k < NR; k++) if (p[k - 1] == "R" && dl(k, k - 1) > s) s = dl(k, k - 1); print dl(NR, NR - 1), s } }'
}
maxcol() { awk -v c="$1" 'BEGIN { m = 0 } { if ($c + 0 > m) m = $c + 0 } END { print m }'; }
mincol() { awk -v c="$1" 'BEGIN { m = 1e9 } { if ($c + 0 < m) m = $c + 0 } END { print (m == 1e9 ? 0 : m) }'; }

clear_trace() { SU sh -c ": > '$TRACE'" 2>/dev/null || true; }

one_layout() {
    local L=$1 n
    cfg "{general={layout=\"$L\"}}"; sleep 0.5
    go 2; kw $T 900 600; go 1; kw kbase 700 450; sleep 0.5
    focus "$(addr_of kbase)"; $R ptr move 300 600 >/dev/null; settle 3 geom
    $R overview >/dev/null
    until_s 4 '[ "$(sk overviews)" = 1 ] && [ "$(mk $M drawable)" = 1 ]'; settle_s $M; sleep 0.5
    # an idle overview paints nothing: the open itself left H frames, and
    # every frame from here on paints hfx on its card while it is there
    if [ "$(tiles | grep -c ' H ')" = 0 ]; then
        subskip "$L: all" "hfx is not painted on desktop 2's card (no H frames): the card does not peek in on this rig"
        $R tap Escape >/dev/null; sleep 0.8; return
    fi

    # 1/2. three type-then-Escape cycles
    for n in 1 2 3; do
        $R type $T >/dev/null; until_s 4 "[ \"\$(sq)\" = $T ]"; sleep 0.8
        $R tap Escape >/dev/null; until_s 2 '[ -z "$(sq)" ]'; sleep 0.9
    done
    tiles > "$GOUT/$L-cycles.tiles"
    local P REL
    P=$(handoffs H P); REL=$(handoffs R H)
    echo "$P" > "$GOUT/$L-promote.txt"; echo "$REL" > "$GOUT/$L-release.txt"
    check "1: $L: three promotions, each first frame within $TOL px of hfx on its card" \
        "$( [ "$(echo "$P" | grep -c .)" -ge 3 ] && [ "$(echo "$P" | maxcol 2)" -le "$TOL" ] && [ "$(echo "$P" | maxcol 1)" = 1 ] && echo 1 || echo 0)" \
        "promotion hand-offs (frame gap, max px delta, own-card frames before): $(echo "$P" | tr '\n' ';')"
    check "1: $L: three releases, each last frame within $TOL px of hfx back on its card" \
        "$( [ "$(echo "$REL" | grep -c .)" -ge 3 ] && [ "$(echo "$REL" | maxcol 2)" -le "$TOL" ] && [ "$(echo "$REL" | maxcol 1)" = 1 ] && echo 1 || echo 0)" \
        "release hand-offs (frame gap, max px delta, released frames): $(echo "$REL" | tr '\n' ';')"
    local PR
    PR=$(handoffs P R)
    check "2: $L: both ways animated (>= 6 promoted and >= 6 released frames per cycle)" \
        "$( [ "$(echo "$PR" | mincol 3)" -ge 6 ] && [ "$(echo "$REL" | mincol 3)" -ge 6 ] && echo 1 || echo 0)" \
        "promoted runs: $(echo "$PR" | awk '{print $3}' | tr '\n' ' ') released runs: $(echo "$REL" | awk '{print $3}' | tr '\n' ' ')"

    # 3. BackSpace to empty
    clear_trace; sleep 0.2
    $R type $T >/dev/null; until_s 4 "[ \"\$(sq)\" = $T ]"; sleep 0.8
    for n in 1 2 3; do $R tap BackSpace >/dev/null; done
    until_s 2 '[ -z "$(sq)" ]'; sleep 0.9
    tiles > "$GOUT/$L-backspace.tiles"
    P=$(handoffs H P); REL=$(handoffs R H)
    check "3: $L: BackSpace to empty: promotion and release hand-offs within $TOL px" \
        "$( [ -n "$P" ] && [ -n "$REL" ] && [ "$(echo "$P" | maxcol 2)" -le "$TOL" ] && [ "$(echo "$REL" | maxcol 2)" -le "$TOL" ] && [ "$(printf '%s\n%s\n' "$P" "$REL" | awk '{print $1}' | sort -u | tr -d '\n')" = 1 ] && echo 1 || echo 0)" \
        "promote: $(echo "$P" | tr '\n' ';') release: $(echo "$REL" | tr '\n' ';')"

    # 4. re-typed mid-release: the reflow lengthened for this check only
    #    (1500 ms, so the release runs 1125 ms) so the rig's keystroke latency
    #    lands the re-type inside it; restored after
    cfg '{plugin={hyprdrive={mission_control_reflow_ms=1500}}}'; sleep 0.3
    clear_trace; sleep 0.2
    $R type $T >/dev/null; until_s 4 "[ \"\$(sq)\" = $T ]"; sleep 2
    $R tap Escape >/dev/null; sleep 0.35; $R type $T >/dev/null
    until_s 4 "[ \"\$(sq)\" = $T ]"; sleep 2
    $R tap Escape >/dev/null; until_s 2 '[ -z "$(sq)" ]'; sleep 1.5
    cfg '{plugin={hyprdrive={mission_control_reflow_ms=300}}}'
    tiles > "$GOUT/$L-turn.tiles"
    local TU
    TU=$(turn | head -1)
    if [ -z "$TU" ]; then
        subskip "4: $L: re-typed mid-release" "the re-type did not land inside the release (no R->P frame); timing on this rig"
    else
        set -- $TU
        check "4: $L: re-typed mid-release: the turn moves no more than 2x the release's own per-frame step (+$TOL)" \
            "$(awk -v j="$1" -v s="$2" -v t="$TOL" 'BEGIN { print (j <= 2 * s + t) ? 1 : 0 }')" "turning frame moved $1 px, release frames before it moved up to $2 px"
    fi

    $R tap Escape >/dev/null; until_s 3 '[ "$(sk overviews)" = 0 ]'; sleep 0.5
    close_win "$(addr_of $T)"; close_win "$(addr_of kbase)"; sleep 0.8
}

trace_on
one_layout mosaic
if cfg '{general={layout="scrolling"}}' && [ "$(J getoption general:layout 2>/dev/null | jq -r '.str // empty' 2>/dev/null)" = scrolling ]; then
    one_layout scrolling
else
    subskip "scrolling" "the rig would not take general.layout = scrolling ($(J getoption general:layout 2>/dev/null | head -c 120))"
fi
gate_end
