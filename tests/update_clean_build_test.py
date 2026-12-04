#!/usr/bin/env python3
"""ui/bin/hyprdrive: an update builds the commit it installs and nothing else
(marketplace review, 2026-12-03: "builds in a reused checkout that can contain
untracked files", and the Makefile compiles every src/*/*.cpp it finds).

A local fixture: a repository whose Makefile "builds" by listing the sources
it sees and the content of its one tracked source into hyprdrive.so, and a
checkout of it holding an untracked source, an ignored one and a stale .build/
from an older build. The update -- a release fetched and checked out, and a
--rebuild -- runs the real make, offline, and the result must name the
commit's sources only, with the commit's content. Then export_commit alone:
an edit to a tracked file and a staged file are not in the export.

THE APPROVED OBJECT, NOT HEAD (marketplace review, 2026-12-04: HEAD read again
after the release was chosen; "a concurrent checkout can make it build a
different commit"): something else checks out another commit after the release
is selected (update) or after the rebuild started -- the commit selected is
still the one built, and the move is reported, not a silent success.

THE README'S INSTALL (same review: the Marketplace section built in the
existing checkout): <checkout>/ui/bin/hyprdrive install, run for real, builds
the commit checked out from an export -- no untracked header or source, no
ignored file, no older .build/ -- refuses an edited tracked file, holds
against the same race, and README.md's install blocks run it, never make in a
checkout they did not just clone (the developer section aside).

Control (the CLI and README before the fix):
UPDATE_BUILD_TEST_CLI=/path/to/old/hyprdrive UPDATE_BUILD_TEST_README=/path/to/old/README.md
python3 tests/update_clean_build_test.py -- it must fail."""
import contextlib
import importlib.machinery
import importlib.util
import io
import json
import os
import pathlib
import re
import subprocess
import sys
import tempfile

import pathlib as _pl, sys as _sys
_sys.path.insert(0, str(_pl.Path(__file__).resolve().parent))
import realpython  # noqa: E402
realpython.pin()

ROOT = pathlib.Path(__file__).resolve().parent.parent
SRC = pathlib.Path(os.environ.get("UPDATE_BUILD_TEST_CLI") or ROOT / "ui/bin/hyprdrive")
README = pathlib.Path(os.environ.get("UPDATE_BUILD_TEST_README") or ROOT / "README.md")
os.environ["HYPRDRIVE_HYPRLAND_VERSION"] = "0.56"
os.environ.pop("HYPRLAND_INSTANCE_SIGNATURE", None)  # nothing is reloaded here
os.environ.pop("SCROLLOVERVIEW_BUILD_VERSION", None)
failed = checks = 0
D = chr(36)  # a dollar sign, for the fixture


def expect(ok, what):
    global failed, checks
    checks += 1
    if not ok:
        failed += 1
        print("FAIL", what)


def flavored(flavor):
    return SRC.read_text().replace('FLAVOR = "native"', 'FLAVOR = "%s"' % flavor).replace('FLAVOR = "omarchy"', 'FLAVOR = "%s"' % flavor)


def load(flavor, home):
    os.environ["HOME"] = str(home)
    for k in ("XDG_STATE_HOME", "XDG_CACHE_HOME", "XDG_CONFIG_HOME"):
        os.environ.pop(k, None)
    text = flavored(flavor)
    path = pathlib.Path(home) / ("hd_%s.py" % flavor)
    path.write_text(text)
    spec = importlib.util.spec_from_loader("hd_" + flavor, importlib.machinery.SourceFileLoader("hd_" + flavor, str(path)))
    m = importlib.util.module_from_spec(spec)
    spec.loader.exec_module(m)
    return m


def g(repo, *args):
    return subprocess.run(["git", "-C", str(repo), "-c", "user.name=t", "-c", "user.email=t@t", "-c", "init.defaultBranch=main", *args],
                          check=True, capture_output=True, text=True).stdout.strip()


# The fixture's build: what it saw, and what the one tracked source says. It
# fails when an older build's .build/ is there (it must never be), and an
# older build's .d file, which make reads, would leave evil-dep.txt. Its
# install step writes into the checkout it is told of (HYPRDRIVE_CHECKOUT) and
# names it, as scripts/install-fragments.sh records it in install.json.
MAKEFILE = """\
-include .build/*.d
all:
\t@[ ! -e .build/stale.o ] || { echo "a stale .build/ in the build tree"; exit 1; }
\t@ls src/*/*.cpp | sort > hyprdrive.so
\t@ls src/*/*.hpp 2>/dev/null | sort >> hyprdrive.so
\t@cat src/core/good.cpp >> hyprdrive.so
\t@echo "version=$$SCROLLOVERVIEW_BUILD_VERSION" >> hyprdrive.so
clean:
\trm -rf .build hyprdrive.so
install: all
\t@cp hyprdrive.so "$${HYPRDRIVE_CHECKOUT:-$$PWD}/installed.so"
\t@echo "source=$${HYPRDRIVE_CHECKOUT:-$$PWD}" >> "$${HYPRDRIVE_CHECKOUT:-$$PWD}/installed.so"
"""

shown = io.StringIO()
with contextlib.redirect_stdout(shown), tempfile.TemporaryDirectory() as tmp:
    home = pathlib.Path(tmp)
    for flavor in ("native", "omarchy"):
        m = load(flavor, home)
        # "origin" is local, under a path naming the repository, so the CLI
        # takes the checkout as this repository's and fetches with no network.
        work = home / ("work-" + flavor)
        origin = home / "remotes" / (m.REPO + ".git")
        origin.parent.mkdir(parents=True, exist_ok=True)
        subprocess.run(["git", "init", "-q", str(work)], check=True)
        (work / "src/core").mkdir(parents=True)
        (work / "Makefile").write_text(MAKEFILE)
        (work / "manifest.json").write_text('{"version": "1.0.0"}')
        (work / ".gitignore").write_text("*.so\n/.build/\n/installed.so\nsrc/ignored/\n")
        (work / "src/core/good.cpp").write_text("GOOD-1\n")
        g(work, "add", "-A")
        g(work, "commit", "-q", "-m", "one")
        g(work, "tag", "v1.0.0")
        SHA1 = g(work, "rev-parse", "HEAD")
        subprocess.run(["git", "clone", "-q", "--bare", str(work), str(origin)], check=True)

        co = home / ("checkout-" + flavor)
        subprocess.run(["git", "clone", "-q", str(origin), str(co)], check=True)
        # The release to update to: a new commit and tag on origin.
        (work / "src/core/good.cpp").write_text("GOOD-2\n")
        (work / "manifest.json").write_text('{"version": "2.0.0"}')
        g(work, "commit", "-q", "-am", "two")
        g(work, "tag", "v2.0.0")
        g(work, "push", "-q", str(origin), "HEAD:main", "--tags")
        SHA2 = g(work, "rev-parse", "HEAD")

        # What the checkout holds besides the commit: an untracked source, an
        # ignored one, and an older build's .build/.
        (co / "src/core/evil.cpp").write_text("EVIL-UNTRACKED\n")
        (co / "src/ignored").mkdir()
        (co / "src/ignored/evil.cpp").write_text("EVIL-IGNORED\n")
        (co / ".build").mkdir()
        (co / ".build/stale.o").write_text("old\n")
        (co / ".build/stale.d").write_text(D + "(shell echo EVIL-DEP > evil-dep.txt)\n")
        pfx = home / ("prefix-" + flavor)
        info = {"source": str(co), "prefix": str(pfx)}

        def built():
            p = co / "installed.so"
            return p.read_text() if p.is_file() else ""

        # 1. an update to v2.0.0: fetched, checked out, built, installed
        rc = m.install("v2.0.0", "x", True, info)
        out = built()
        expect(rc == 0, "%s: the update to v2.0.0 succeeds (rc %s)" % (flavor, rc))
        expect(out.splitlines()[:1] == ["src/core/good.cpp"] and "src/core/evil.cpp" not in out and "src/ignored/evil.cpp" not in out,
               "%s: the update built the commit's sources only (%r)" % (flavor, out))
        expect("GOOD-2" in out and "EVIL" not in out, "%s: with the commit's content (%r)" % (flavor, out))
        expect("version=" + SHA2[:12] in out, "%s: the build is stamped with the commit, not -dirty (%r)" % (flavor, out))
        expect(g(co, "rev-parse", "HEAD") == SHA2, "%s: the checkout is at the release (the settings come from it)" % flavor)
        expect("source=%s\n" % co in out, "%s: the install names the checkout as its source (%r)" % (flavor, out))
        expect((co / "src/core/evil.cpp").is_file(), "%s: the checkout's own files are left as they were" % flavor)
        expect(not (co / "evil-dep.txt").exists(), "%s: make never ran in the checkout (its .build/*.d were not read)" % flavor)

        # 2. --rebuild: the checkout as it is, still the commit alone
        (co / "installed.so").unlink(missing_ok=True)
        rc = m.install("", "x", True, info, rebuild=True)
        out = built()
        expect(rc == 0 and "src/core/evil.cpp" not in out and "EVIL" not in out and "GOOD-2" in out,
               "%s: --rebuild builds the commit only (rc %s, %r)" % (flavor, rc, out))

        # 3. a build that fails: nothing installed, the build directory gone
        (co / "installed.so").unlink(missing_ok=True)
        real_run = m.run
        m.run = lambda cmd, cwd=None, env=None: 2 if cmd[:2] == ["make", "install"] else real_run(cmd, cwd, env)
        rc = m.install("", "x", True, info, rebuild=True)
        m.run = real_run
        expect(rc == 1 and not (co / "installed.so").exists(), "%s: a failed build installs nothing (rc %s)" % (flavor, rc))
        cache = home / ".cache/hyprdrive"
        left = sorted(p.name for p in cache.glob("update-build-*")) if cache.is_dir() else []
        expect(left == [], "%s: no build directory is left behind (%r)" % (flavor, left))

        # 3b. THE RACE, an update: the release is selected and checked out,
        # then something else checks out another commit before the build.
        # The release selected is what is built, and the move is said.
        real_git = m.git

        def racing(where, when):
            def fake(src, *args, capture=False):
                r = real_git(src, *args, capture=capture)
                if when(args) and not fake.moved:
                    fake.moved = True
                    g(where, "checkout", "-q", "--detach", SHA1)  # the concurrent checkout
                return r
            fake.moved = False
            return fake
        g(co, "checkout", "-q", "--detach", "v1.0.0")
        (co / "installed.so").unlink(missing_ok=True)
        m.git = racing(co, lambda a: a[:2] == ("checkout", "--detach"))
        said = io.StringIO()
        with contextlib.redirect_stdout(said):
            rc = m.install("v2.0.0", "x", True, info)
        m.git = real_git
        out = built()
        expect("GOOD-2" in out and "GOOD-1" not in out and "version=" + SHA2[:12] in out,
               "%s: race: the release selected is built, not the commit checked out after it (%r)" % (flavor, out))
        expect(rc == 1 and "something else changed it" in said.getvalue(),
               "%s: race: the moved checkout is reported, not a silent success (rc %s, %r)" % (flavor, rc, said.getvalue()))
        expect(g(co, "rev-parse", "HEAD") == SHA1, "%s: race: the checkout is left where the other change put it" % flavor)

        # 3c. THE RACE, --rebuild: the commit checked out when it started is built.
        g(co, "checkout", "-q", "--detach", SHA2)
        (co / "installed.so").unlink(missing_ok=True)
        m.git = racing(co, lambda a: a[:1] == ("status",))
        said = io.StringIO()
        with contextlib.redirect_stdout(said):
            rc = m.install("", "x", True, info, rebuild=True)
        m.git = real_git
        out = built()
        expect("GOOD-2" in out and "GOOD-1" not in out and rc == 1 and "something else changed it" in said.getvalue(),
               "%s: race: --rebuild builds the commit it started from, and says the checkout moved (rc %s, %r)" % (flavor, rc, out))
        g(co, "checkout", "-q", "--detach", SHA2)

        # 3d. THE README'S INSTALL, run for real: <checkout>/ui/bin/hyprdrive
        # install in a checkout of the release holding an untracked header and
        # source, an ignored source and an older .build/.
        ico = home / ("install-" + flavor)
        subprocess.run(["git", "clone", "-q", str(origin), str(ico)], check=True)
        g(ico, "checkout", "-q", "--detach", "v2.0.0")
        (ico / "ui/bin").mkdir(parents=True)
        (ico / "ui/bin/hyprdrive").write_text(flavored(flavor))
        (ico / "ui/bin/hyprdrive").chmod(0o755)
        (ico / "src/core/evil.cpp").write_text("EVIL-UNTRACKED\n")
        (ico / "src/core/evil.hpp").write_text("EVIL-HEADER\n")
        (ico / "src/ignored").mkdir()
        (ico / "src/ignored/evil.cpp").write_text("EVIL-IGNORED\n")
        (ico / ".build").mkdir()
        (ico / ".build/stale.o").write_text("old\n")
        (ico / ".build/stale.d").write_text(D + "(shell echo EVIL-DEP > evil-dep.txt)\n")
        ihome = home / ("ihome-" + flavor)
        ihome.mkdir()
        env = dict(os.environ, HOME=str(ihome))

        def run_install(*args):
            r = subprocess.run([sys.executable, str(ico / "ui/bin/hyprdrive"), "install", *args], env=env,
                               capture_output=True, text=True, stdin=subprocess.DEVNULL)
            return r.returncode, r.stdout + r.stderr

        def ibuilt():
            p = ico / "installed.so"
            return p.read_text() if p.is_file() else ""
        rc, text = run_install("--yes")
        out = ibuilt()
        expect(rc == 0 and out.splitlines()[:1] == ["src/core/good.cpp"] and "evil" not in out and "EVIL" not in out and "GOOD-2" in out,
               "%s: install builds the commit's files only, from an export (rc %s, %r, %s)" % (flavor, rc, out, text[-400:]))
        expect("version=" + SHA2[:12] in out and "source=%s\n" % ico in out,
               "%s: install: stamped with the commit, and names the checkout as the source (%r)" % (flavor, out))
        expect(not (ico / "evil-dep.txt").exists() and (ico / ".build/stale.o").exists(),
               "%s: install: make never ran in the checkout" % flavor)
        expect(re.search(r"archive [0-9a-f]{40}", text) is not None, "%s: install: the export is of the commit read once (%r)" % (flavor, text[-400:]))
        # An edited tracked file: refused, nothing built (the export would
        # leave the edit out, which could surprise whoever made it).
        (ico / "installed.so").unlink(missing_ok=True)
        (ico / "src/core/good.cpp").write_text("EVIL-EDITED\n")
        rc, text = run_install("--yes")
        expect(rc == 1 and not ibuilt() and "local changes" in text, "%s: install: an edited tracked file is refused (rc %s, %r)" % (flavor, rc, text[-300:]))
        g(ico, "checkout", "--", "src/core/good.cpp")
        # The race, as for an update: the commit read at the start is built.
        expect(hasattr(m, "cmd_install") and hasattr(m, "own_checkout"), "%s: the CLI has an install command" % flavor)
        if hasattr(m, "cmd_install") and hasattr(m, "own_checkout"):
            real_own = m.own_checkout
            m.own_checkout = lambda: ico
            m.git = racing(ico, lambda a: a[:1] == ("status",))
            said = io.StringIO()
            with contextlib.redirect_stdout(said):
                rc = m.cmd_install(["--yes"])
            m.git, m.own_checkout = real_git, real_own
            out = ibuilt()
            expect("GOOD-2" in out and "GOOD-1" not in out and rc == 1 and "something else changed it" in said.getvalue(),
                   "%s: race: install builds the commit it started from, and says the checkout moved (rc %s, %r)" % (flavor, rc, out))
            with contextlib.redirect_stdout(io.StringIO()):
                rc = m.cmd_install(["--yes"])  # this copy is in no checkout
            expect(rc == 1, "%s: install from a copy outside any checkout builds nothing (rc %s)" % (flavor, rc))

        # 4. export_commit alone: an edited tracked file and a staged file are
        # not in what is built (an update refuses such a checkout anyway).
        (co / "src/core/good.cpp").write_text("EVIL-EDITED\n")
        (co / "src/core/staged.cpp").write_text("EVIL-STAGED\n")
        g(co, "add", "src/core/staged.cpp")
        dest = m.export_commit(co, SHA2) if hasattr(m, "export_commit") else None
        expect(dest is not None, "%s: export_commit exports the commit" % flavor)
        if dest is not None:
            names = sorted(str(p.relative_to(dest)) for p in dest.rglob("*") if p.is_file())
            expect(names == [".gitignore", "Makefile", "manifest.json", "src/core/good.cpp"], "%s: the export is the commit's files exactly (%r)" % (flavor, names))
            expect((dest / "src/core/good.cpp").read_text() == "GOOD-2\n", "%s: with the commit's content, not the edit" % flavor)
            import shutil
            shutil.rmtree(dest)
        (co / "installed.so").unlink(missing_ok=True)
        rc = m.install("", "x", True, info, rebuild=True)
        expect(rc == 1 and not (co / "installed.so").exists(), "%s: a checkout with local changes is still left alone (rc %s)" % (flavor, rc))

# THE DOCUMENTED INSTALL (README.md): every bash block that builds runs the
# CLI's install, never make in a checkout -- except right after a fresh
# `git clone` in the same block, and the developer section ("Building from a
# checkout"), which builds the working tree by design.
h2 = h3 = ""
blocks = []
for part in re.split(r"(^#{2,3} [^\n]*$|^```bash\n.*?^```$)", README.read_text(), flags=re.M | re.S):
    if part.startswith("## "):
        h2, h3 = part[3:].strip(), ""
    elif part.startswith("### "):
        h3 = part[4:].strip()
    elif part.startswith("```bash"):
        blocks.append((h2 + (" / " + h3 if h3 else ""), part))
bad = []
for sec, b in blocks:
    if sec.startswith("Building from a checkout"):
        continue
    for line in b.splitlines():
        if re.search(r"(^|&&|;)\s*make\s+(clean|install)\b", line) and "git clone" not in b.split(line)[0]:
            bad.append((sec, line.strip()))
expect(blocks and not bad, "README: no install block runs make in a reused checkout (%r)" % bad)
named = [sec for sec, b in blocks if "ui/bin/hyprdrive install" in b]
want = "Install / From the Omarchy plugin marketplace" if 'FLAVOR = "omarchy"' in SRC.read_text() else "Install / From source (recommended)"
expect(want in named, "README: the %s block runs ui/bin/hyprdrive install (blocks naming it: %r)" % (want, named))

if failed:
    sys.stdout.write(shown.getvalue())
print("update_clean_build_test: %d checks, %d failed" % (checks, failed))
sys.exit(1 if failed else 0)
