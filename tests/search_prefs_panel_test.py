#!/usr/bin/env python3
"""The settings' Search section and the plugin agree on the search preferences.

ui/bin/hdpanel reads and edits $XDG_STATE_HOME/hyprdrive/search -- the file the
plugin writes (src/search/SearchPrefsModel.hpp) -- for the Suggested first and
Hidden results lists and the Forget button. Checked here, against a throwaway
XDG_STATE_HOME:
  - `search-prefs unpin|unhide|forget` edit only what they name, keep the rest
    and the file 0600; a bad command changes nothing; a newer version's file
    is refused, untouched;
  - the summary `dump` hands the panel (labels, kinds, groups, the count);
  - escapes (tab, newline, backslash) survive both ways;
  - the plugin's search tags, and a record of a kind neither knows, are kept
    through every edit, as they were;
  - ROUND TRIP WITH THE PLUGIN'S OWN CODE: SearchPrefsModel.hpp, compiled here,
    parses what hdpanel wrote and writes it back byte for byte, and hdpanel
    parses what it wrote (skipped when no C++ compiler is installed).
Part of `make check`.
"""
import json
import os
import pathlib
import shutil
import stat
import subprocess
import sys
import tempfile

import pathlib as _pl, sys as _sys
_sys.path.insert(0, str(_pl.Path(__file__).resolve().parent))
import realpython  # noqa: E402
realpython.pin()

ROOT = pathlib.Path(__file__).resolve().parent.parent
HDPANEL = ROOT / "ui" / "bin" / "hdpanel"
fails = []


def check(name, ok, detail=""):
    print("  %s %s%s" % ("ok  " if ok else "FAIL", name, (" -- " + detail) if detail and not ok else ""))
    if not ok:
        fails.append(name)


FIXTURE = (
    "hyprdrive-search 1\n"
    "pin\t1800000000\tfire\tapp:org.mozilla.firefox\tFirefox\n"
    "pin\t1800000001\tnotes\tfile:/home/u/a\\tb\\nc\\\\d.md\tnotes\\tfile\n"
    "hide\t1800000002\tagent:opencode\tAsk OpenCode\n"
    "hide\t1800000003\tgroup:web\tWeb Search\n"
    "learn\t1800000004\t3\tterm\tapp:foot\n"
    "learn\t1800000005\t1\tcode\tapp:code\n"
    "tag\t1800000006\tapp:foot\twork\n"
    "tag\t1800000007\tfile:/home/u/x\t\u5de5\u4f5c\n"
    "frobnicate\t1\ta newer build's record\n"
)

with tempfile.TemporaryDirectory() as tmp:
    state = pathlib.Path(tmp, "state")
    env = dict(os.environ, XDG_STATE_HOME=str(state), HOME=tmp)
    store = state / "hyprdrive" / "search"
    store.parent.mkdir(parents=True)

    def run(*args):
        r = subprocess.run([sys.executable, str(HDPANEL), "search-prefs", *args], env=env, capture_output=True, text=True)
        return r.returncode, r.stdout, r.stderr

    def lines():
        return store.read_text().splitlines()

    print("search_prefs_panel_test:")
    store.write_text(FIXTURE)
    os.chmod(store, 0o644)

    rc, out, _ = run("unpin", "Fire ", "app:org.mozilla.firefox")
    check("unpin: exit 0", rc == 0)
    check("unpin: that pin gone, by its normalised query", not any(l.startswith("pin\t1800000000") for l in lines()))
    check("unpin: the other pin, the hidden and the learned kept", len([l for l in lines() if l.startswith(("pin", "hide", "learn"))]) == 5)
    check("unpin: escapes kept verbatim", "pin\t1800000001\tnotes\tfile:/home/u/a\\tb\\nc\\\\d.md\tnotes\\tfile" in lines())
    check("written 0600", stat.S_IMODE(store.stat().st_mode) == 0o600)
    summary = json.loads(out).get("searchPrefs", {})
    check("summary: one pin, its label and kind", [(p["label"], p["kind"]) for p in summary.get("pins", [])] == [("notes\tfile", "File or folder")])
    check("summary: the escaped id comes back whole", summary["pins"][0]["id"] == "file:/home/u/a\tb\nc\\d.md")
    check("summary: hidden, a group named as one", [(h["label"], h["kind"], h["group"]) for h in summary.get("hidden", [])] ==
          [("Ask OpenCode", "AI agent", False), ("Web Search", "Every result of this kind", True)])
    check("summary: two things learned", summary.get("learned") == 2)

    rc, _, _ = run("unhide", "group:web")
    check("unhide a group", rc == 0 and not any("group:web" in l for l in lines()) and any("agent:opencode" in l for l in lines()))
    rc, _, _ = run("forget")
    check("forget: nothing learned left", rc == 0 and not any(l.startswith("learn") for l in lines()))
    check("forget: pins and hidden kept", any(l.startswith("pin") for l in lines()) and any(l.startswith("hide") for l in lines()))
    check("unpin, unhide, forget: the search tags and a newer record kept as they were",
          [l for l in lines() if l.startswith(("tag", "frob"))] == ["tag\t1800000006\tapp:foot\twork", "tag\t1800000007\tfile:/home/u/x\t\u5de5\u4f5c", "frobnicate\t1\ta newer build's record"])

    before = store.read_text()
    rc, _, err = run("unpin", "only-one-arg")
    check("a bad command is refused", rc != 0 and store.read_text() == before)
    rc, _, _ = run("delete-everything")
    check("an unknown op is refused", rc != 0 and store.read_text() == before)

    store.write_text("hyprdrive-search 2\npin\t1\tq\tapp:x\tX\n")
    newer = store.read_text()
    rc, out, _ = run("forget")
    check("a newer version's file is refused and left alone", rc != 0 and store.read_text() == newer and json.loads(out).get("ok") is False)

    store.write_text("garbage\n\x00\x01\npin\t1\tq\tapp:x\tX\nlearn\tx\t1\tq\tapp:y\n")
    rc, _, _ = run("unhide", "app:none")
    check("a damaged file: the good line survives the rewrite", rc == 0 and lines()[1:] == ["pin\t1\tq\tapp:x\tX"])

    # The plugin's own parser and writer on what hdpanel writes.
    cxx = shutil.which("g++") or shutil.which("clang++")
    if not cxx:
        print("  SKIP round trip with SearchPrefsModel.hpp (no C++ compiler)")
    else:
        src = pathlib.Path(tmp, "rt.cpp")
        src.write_text(
            '#include "SearchPrefsModel.hpp"\n#include <fstream>\n#include <iostream>\n#include <sstream>\n'
            "int main(int, char** argv) { std::ifstream f(argv[1]); std::stringstream b; b << f.rdbuf();\n"
            "  const auto S = Hyprdrive::SearchPrefs::parse(b.str());\n"
            "  if (S.skipped || S.foreign) return 3; std::cout << Hyprdrive::SearchPrefs::serialize(S); }\n")
        binary = pathlib.Path(tmp, "rt")
        r = subprocess.run([cxx, "-std=c++2b", "-O1", "-I", str(ROOT / "src" / "search"), "-o", str(binary), str(src)], capture_output=True, text=True)
        check("SearchPrefsModel.hpp builds alone", r.returncode == 0, r.stderr[-400:])
        if r.returncode == 0:
            store.write_text(FIXTURE)
            run("unhide", "app:none")  # hdpanel rewrites the fixture whole
            written = store.read_text()
            r = subprocess.run([str(binary), str(store)], capture_output=True, text=True)
            check("the plugin parses hdpanel's file with nothing skipped", r.returncode == 0)
            check("...and writes it back byte for byte", r.stdout == written, "%r vs %r" % (r.stdout[:200], written[:200]))
            check("hdpanel writes the fixture as the plugin does", written == FIXTURE)

print("search_prefs_panel_test: %s" % ("OK" if not fails else "%d FAILED" % len(fails)))
sys.exit(1 if fails else 0)
