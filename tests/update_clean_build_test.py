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

NOTHING RUN FROM THE CHECKOUT (marketplace review, 2026-12-04: "the
Marketplace install still invokes hdpanel refresh from the live checkout
before the final commit check"): a checkout moved to another commit before
the install is reported and nothing is installed; one moved while make runs
is still reported after it. scripts/install-fragments.sh, run for real from
an export of this tree for a marketplace checkout whose hdpanel,
hd-layout-cycle and hyprdrive write a marker when run -- at one commit, and
then moved to another whose hdpanel rewrites 40-panel.lua -- runs none of
them: 40-panel.lua binds the hd-layout-cycle installed from the export, the
hyprdrive link is the copy installed from it, install.json names the
checkout, and nothing points into the checkout or the export. The CLI's
shell-stale question goes to the installed hdpanel, not the one beside it.

Control (the CLI, README and install before the fix):
UPDATE_BUILD_TEST_CLI=/path/to/old/hyprdrive UPDATE_BUILD_TEST_README=/path/to/old/README.md
UPDATE_BUILD_TEST_EXPORT_REV=<old commit> python3 tests/update_clean_build_test.py -- it must fail."""
import contextlib
import importlib.machinery
import importlib.util
import io
import json
import os
import pathlib
import re
import shlex
import shutil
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
        # then something else checks out another commit before the install.
        # Nothing is installed (no plugin, no keybinding rewritten), and the
        # move is said.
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
        expect(rc == 1 and out == "" and "Nothing was installed" in said.getvalue(),
               "%s: race: a checkout moved before the install installs nothing (rc %s, %r, %r)" % (flavor, rc, out, said.getvalue()[-300:]))
        expect("something else changed it" in said.getvalue() and SHA2[:12] in said.getvalue(),
               "%s: race: the moved checkout is reported, not a silent success (%r)" % (flavor, said.getvalue()[-300:]))
        expect(g(co, "rev-parse", "HEAD") == SHA1, "%s: race: the checkout is left where the other change put it" % flavor)
        left = sorted(p.name for p in cache.glob("update-build-*")) if cache.is_dir() else []
        expect(left == [], "%s: race: no build directory is left behind (%r)" % (flavor, left))

        # 3c. THE RACE, --rebuild: moved after it started, nothing installed.
        g(co, "checkout", "-q", "--detach", SHA2)
        (co / "installed.so").unlink(missing_ok=True)
        m.git = racing(co, lambda a: a[:1] == ("status",))
        said = io.StringIO()
        with contextlib.redirect_stdout(said):
            rc = m.install("", "x", True, info, rebuild=True)
        m.git = real_git
        out = built()
        expect(rc == 1 and out == "" and "Nothing was installed" in said.getvalue(),
               "%s: race: --rebuild installs nothing from a checkout moved after it started (rc %s, %r)" % (flavor, rc, out))

        # 3e. THE RACE WHILE MAKE RUNS: the commit selected is what is built
        # and installed, and the check after the install still says the move.
        g(co, "checkout", "-q", "--detach", SHA2)
        (co / "installed.so").unlink(missing_ok=True)

        def moving_make(cmd, cwd=None, env=None):
            if cmd[:2] == ["make", "install"]:
                g(co, "checkout", "-q", "--detach", SHA1)
            return real_run(cmd, cwd, env)
        m.run = moving_make
        said = io.StringIO()
        with contextlib.redirect_stdout(said):
            rc = m.install("", "x", True, info, rebuild=True)
        m.run = real_run
        out = built()
        expect("GOOD-2" in out and "GOOD-1" not in out and rc == 1 and "something else changed it while this built" in said.getvalue(),
               "%s: race: moved while make runs, the commit selected is built and the move said (rc %s, %r)" % (flavor, rc, out))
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
            expect(rc == 1 and out == "" and "Nothing was installed" in said.getvalue(),
                   "%s: race: install installs nothing from a checkout moved after it started (rc %s, %r)" % (flavor, rc, out))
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
        # 4b. #7 / #19263 --discard-local: declining leaves edits intact; confirming
        # reverts listed tracked edits only (untracked and newly staged files stay
        # on disk untouched) and builds cleanly; colliding untracked files, dirs,
        # symlinks, and staged/deleted replacements are refused without touching
        # anything.
        real_ask = m.ask
        m.ask = lambda prompt, yes: False
        rc = m.install("", "x", False, info, rebuild=True, discard=True)
        m.ask = real_ask
        expect(rc == 0 and (co / "src/core/good.cpp").read_text() == "EVIL-EDITED\n" and not (co / "installed.so").exists(),
               "%s: --discard-local declined leaves local edits untouched (rc %s)" % (flavor, rc))
        rc = m.install("", "x", True, info, rebuild=True, discard=True)
        out = built()
        expect(rc == 0 and (co / "src/core/good.cpp").read_text() == "GOOD-2\n" and "GOOD-2" in out and "EVIL" not in out,
               "%s: --discard-local confirmed reverts tracked edits and builds cleanly (rc %s, %r)" % (flavor, rc, out))
        expect((co / "src/core/evil.cpp").is_file(),
               "%s: --discard-local never deletes untracked files" % flavor)
        expect((co / "src/core/staged.cpp").is_file() and (co / "src/core/staged.cpp").read_text() == "EVIL-STAGED\n",
               "%s: --discard-local unstages newly added files without deleting them from disk" % flavor)
        (co / "src/core/staged.cpp").unlink()

        # 4c. #19263 collision guards: NEVER overwrite or delete untracked files,
        # directories, symlinks, or staged-deleted replacements colliding with a
        # tracked path or its ancestors.
        # (i) `git rm --cached` leaving an untracked file at the tracked path.
        g(co, "rm", "--cached", "src/core/good.cpp")
        (co / "src/core/good.cpp").write_text("USER-UNTRACKED-NOTES\n")
        (co / "installed.so").unlink(missing_ok=True)
        rc = m.install("", "x", True, info, rebuild=True, discard=True)
        expect(rc == 1 and (co / "src/core/good.cpp").read_text() == "USER-UNTRACKED-NOTES\n" and not (co / "installed.so").exists(),
               "%s: --discard-local refuses staged-delete + untracked file replacement (rc %s)" % (flavor, rc))
        (co / "src/core/good.cpp").unlink()
        g(co, "restore", "--source=HEAD", "--staged", "--worktree", "--", "src/core/good.cpp")

        # (ii) Deleted tracked file replaced by an untracked directory with user files.
        (co / "src/core/good.cpp").unlink()
        (co / "src/core/good.cpp").mkdir()
        (co / "src/core/good.cpp/keep.txt").write_text("KEEP-IN-DIR\n")
        rc = m.install("", "x", True, info, rebuild=True, discard=True)
        expect(rc == 1 and (co / "src/core/good.cpp/keep.txt").read_text() == "KEEP-IN-DIR\n" and not (co / "installed.so").exists(),
               "%s: --discard-local refuses untracked directory at tracked path (rc %s)" % (flavor, rc))
        shutil.rmtree(co / "src/core/good.cpp")
        g(co, "restore", "--source=HEAD", "--staged", "--worktree", "--", "src/core/good.cpp")

        # (iii) Deleted tracked file replaced by an empty untracked directory.
        (co / "src/core/good.cpp").unlink()
        (co / "src/core/good.cpp").mkdir()
        rc = m.install("", "x", True, info, rebuild=True, discard=True)
        expect(rc == 1 and (co / "src/core/good.cpp").is_dir() and not (co / "installed.so").exists(),
               "%s: --discard-local refuses empty untracked directory at tracked path (rc %s)" % (flavor, rc))
        (co / "src/core/good.cpp").rmdir()
        g(co, "restore", "--source=HEAD", "--staged", "--worktree", "--", "src/core/good.cpp")

        # (iv) Deleted tracked subtree where an ancestor dir is replaced by an untracked file.
        shutil.rmtree(co / "src/core")
        (co / "src/core").write_text("UNTRACKED-ANCESTOR-FILE\n")
        rc = m.install("", "x", True, info, rebuild=True, discard=True)
        expect(rc == 1 and (co / "src/core").read_text() == "UNTRACKED-ANCESTOR-FILE\n" and not (co / "installed.so").exists(),
               "%s: --discard-local refuses untracked file at ancestor of tracked path (rc %s)" % (flavor, rc))
        (co / "src/core").unlink()

        # (v) Ancestor replaced by an untracked symlink pointing outside the repo.
        outside = home / ("outside-%s" % flavor)
        outside.mkdir()
        (outside / "good.cpp").write_text("OUTSIDE-SECRET\n")
        os.symlink(outside, co / "src/core")
        rc = m.install("", "x", True, info, rebuild=True, discard=True)
        expect(rc == 1 and (co / "src/core").is_symlink() and (outside / "good.cpp").read_text() == "OUTSIDE-SECRET\n",
               "%s: --discard-local refuses untracked symlink at ancestor of tracked path (rc %s)" % (flavor, rc))
        (co / "src/core").unlink()
        g(co, "restore", "--source=HEAD", "--staged", "--worktree", "--", "src/core/good.cpp")

        # (vi) Staged-delete + untracked symlink replacement at tracked path.
        g(co, "rm", "--cached", "src/core/good.cpp")
        (co / "src/core/good.cpp").unlink()
        os.symlink(outside / "good.cpp", co / "src/core/good.cpp")
        rc = m.install("", "x", True, info, rebuild=True, discard=True)
        expect(rc == 1 and (co / "src/core/good.cpp").is_symlink() and (outside / "good.cpp").read_text() == "OUTSIDE-SECRET\n",
               "%s: --discard-local refuses staged-delete + untracked symlink replacement (rc %s)" % (flavor, rc))
        (co / "src/core/good.cpp").unlink()
        g(co, "restore", "--source=HEAD", "--staged", "--worktree", "--", "src/core/good.cpp")

        # (vi-b) Gitignored untracked file colliding with a `git rm --cached` tracked path.
        (co / ".gitignore").write_text(".build/\nsrc/core/good.cpp\n")
        g(co, "rm", "--cached", "src/core/good.cpp")
        (co / "src/core/good.cpp").write_text("IGNORED-USER-DATA\n")
        rc = m.install("", "x", True, info, rebuild=True, discard=True)
        expect(rc == 1 and (co / "src/core/good.cpp").read_text() == "IGNORED-USER-DATA\n",
               "%s: --discard-local refuses gitignored untracked file colliding with tracked path (rc %s)" % (flavor, rc))
        (co / "src/core/good.cpp").unlink()
        g(co, "restore", "--source=HEAD", "--staged", "--worktree", "--", ".gitignore", "src/core/good.cpp")

        # (vii) Renamed tracked file: destination is kept on disk (unstaged),
        # original tracked path is restored from HEAD.
        g(co, "mv", "src/core/good.cpp", "src/core/renamed.cpp")
        (co / "src/core/renamed.cpp").write_text("USER-RENAMED-EDIT\n")
        rc = m.install("", "x", True, info, rebuild=True, discard=True)
        expect(rc == 0 and (co / "src/core/good.cpp").read_text() == "GOOD-2\n"
               and (co / "src/core/renamed.cpp").read_text() == "USER-RENAMED-EDIT\n",
               "%s: --discard-local keeps renamed destination on disk and restores HEAD path (rc %s)" % (flavor, rc))
        (co / "src/core/renamed.cpp").unlink()

        # (viii) TOCTOU guard: a colliding file appearing while waiting at the prompt
        # aborts without writing anything.
        (co / "src/core/good.cpp").write_text("EDIT-BEFORE-PROMPT\n")
        def race_ask(prompt, yes):
            (co / "src/core/good.cpp").unlink()
            (co / "src/core/good.cpp").mkdir()
            (co / "src/core/good.cpp/raced.txt").write_text("RACED-UNTRACKED\n")
            return True
        m.ask = race_ask
        rc = m.install("", "x", False, info, rebuild=True, discard=True)
        m.ask = real_ask
        expect(rc == 1 and (co / "src/core/good.cpp/raced.txt").read_text() == "RACED-UNTRACKED\n",
               "%s: --discard-local re-checks collisions after prompt before writing (rc %s)" % (flavor, rc))
        shutil.rmtree(co / "src/core/good.cpp")
        g(co, "restore", "--source=HEAD", "--staged", "--worktree", "--", "src/core/good.cpp")
        (co / "src/core/evil.cpp").write_text("EVIL-UNTRACKED\n")

        # (ix) Verify `git reset --hard` does not exist anywhere in ui/bin/hyprdrive.
        expect("reset\", \"--hard" not in (ROOT / "ui/bin/hyprdrive").read_text(),
               "%s: ui/bin/hyprdrive never runs git reset --hard" % flavor)

        # 4d. #19263 follow-up: release and rollback checkout MUST NEVER overwrite
        # ignored local files, directories (including empty ones), or symlinks.
        # Build v3.0.0 (starts tracking src/ignored/evil.cpp, which is ignored in v2.0.0).
        (work / "src/ignored").mkdir(exist_ok=True)
        (work / "src/ignored/evil.cpp").write_text("RELEASE-TRACKED-OVERWRITE\n")
        (work / "manifest.json").write_text('{"version": "3.0.0"}')
        g(work, "add", "-f", "src/ignored/evil.cpp", "manifest.json")
        g(work, "commit", "-q", "-m", "three-tracks-ignored")
        g(work, "tag", "v3.0.0")
        SHA3 = g(work, "rev-parse", "HEAD")

        # v3.1.0 starts tracking ign_empty, ign_dir, ign_link as regular files.
        g(work, "checkout", "-q", "v2.0.0")
        (work / "ign_empty").write_text("TRACKED-FILE-EMPTY\n")
        (work / "ign_dir").write_text("TRACKED-FILE-DIR\n")
        (work / "ign_link").write_text("TRACKED-FILE-LINK\n")
        (work / "manifest.json").write_text('{"version": "3.1.0"}')
        g(work, "add", "-f", "ign_empty", "ign_dir", "ign_link", "manifest.json")
        g(work, "commit", "-q", "-m", "three-one-tracks-ignored-shapes")
        g(work, "tag", "v3.1.0")

        # v4.0.0 tracks src/ignored/rb.txt; v4.1.0 stops tracking it and fails `make install`
        # so rollback checkout runs from v4.1.0 back to v4.0.0.
        g(work, "checkout", "-q", "v2.0.0")
        (work / "src/ignored").mkdir(exist_ok=True)
        (work / "src/ignored/rb.txt").write_text("TRACKED-IN-V4\n")
        (work / "manifest.json").write_text('{"version": "4.0.0"}')
        g(work, "add", "-f", "src/ignored/rb.txt", "manifest.json")
        g(work, "commit", "-q", "-m", "four-tracks-rb")
        g(work, "tag", "v4.0.0")
        SHA4 = g(work, "rev-parse", "HEAD")
        g(work, "rm", "-q", "src/ignored/rb.txt")
        (work / "Makefile").write_text("install:\n\t@exit 2\n")
        (work / "manifest.json").write_text('{"version": "4.1.0"}')
        g(work, "commit", "-q", "-am", "four-one-untracks-rb-and-fails")
        g(work, "tag", "v4.1.0")
        SHA41 = g(work, "rev-parse", "HEAD")
        g(work, "push", "-q", str(origin), "--tags")

        # (i) Plain update to v3.0.0 refuses when release starts tracking ignored file.
        (co / "installed.so").unlink(missing_ok=True)
        (co / "src/ignored/evil.cpp").write_text("USER-IGNORED-SECRET\n")
        rc = m.install("v3.0.0", "x", True, info)
        expect(rc == 1 and g(co, "rev-parse", "HEAD") == SHA2
               and (co / "src/ignored/evil.cpp").read_text() == "USER-IGNORED-SECRET\n"
               and not (co / "installed.so").exists(),
               "%s: release checkout refuses to overwrite ignored local file (rc %s)" % (flavor, rc))

        # (ii) --discard-local with dirty tracked file + release tracking ignored file:
        # refuses BEFORE reverting tracked edits or touching ignored file.
        (co / "src/core/good.cpp").write_text("USER-DIRTY-KEEP\n")
        rc = m.install("v3.0.0", "x", True, info, discard=True)
        expect(rc == 1 and g(co, "rev-parse", "HEAD") == SHA2
               and (co / "src/ignored/evil.cpp").read_text() == "USER-IGNORED-SECRET\n"
               and (co / "src/core/good.cpp").read_text() == "USER-DIRTY-KEEP\n",
               "%s: --discard-local refuses release colliding with ignored file before reverting tracked edits (rc %s)" % (flavor, rc))
        g(co, "restore", "--source=HEAD", "--staged", "--worktree", "--", "src/core/good.cpp")

        # (iii) --discard-local with newly staged (`git add -f`) ignored file colliding with v3.0.0:
        # refuses without deleting or overwriting it.
        g(co, "add", "-f", "src/ignored/evil.cpp")
        rc = m.install("v3.0.0", "x", True, info, discard=True)
        expect(rc == 1 and g(co, "rev-parse", "HEAD") == SHA2
               and (co / "src/ignored/evil.cpp").read_text() == "USER-IGNORED-SECRET\n",
               "%s: --discard-local refuses release colliding with newly staged ignored file (rc %s)" % (flavor, rc))
        g(co, "reset", "-q", "HEAD", "--", "src/ignored/evil.cpp")

        # (iv) Release checkout refuses ignored empty dir, non-empty dir, and external symlink.
        (co / ".git/info/exclude").write_text("ign_empty/\nign_dir/\nign_link\n")
        (co / "ign_empty").mkdir()
        rc = m.install("v3.1.0", "x", True, info)
        expect(rc == 1 and (co / "ign_empty").is_dir() and g(co, "rev-parse", "HEAD") == SHA2,
               "%s: release checkout refuses ignored empty directory at tracked path (rc %s)" % (flavor, rc))
        (co / "ign_empty").rmdir()

        (co / "ign_dir").mkdir()
        (co / "ign_dir/keep.txt").write_text("KEEP-IGNORED-DIR\n")
        rc = m.install("v3.1.0", "x", True, info)
        expect(rc == 1 and (co / "ign_dir/keep.txt").read_text() == "KEEP-IGNORED-DIR\n" and g(co, "rev-parse", "HEAD") == SHA2,
               "%s: release checkout refuses ignored non-empty directory at tracked path (rc %s)" % (flavor, rc))
        shutil.rmtree(co / "ign_dir")

        os.symlink(outside / "good.cpp", co / "ign_link")
        rc = m.install("v3.1.0", "x", True, info)
        expect(rc == 1 and (co / "ign_link").is_symlink() and (outside / "good.cpp").read_text() == "OUTSIDE-SECRET\n"
               and g(co, "rev-parse", "HEAD") == SHA2,
               "%s: release checkout refuses ignored symlink at tracked path (rc %s)" % (flavor, rc))
        (co / "ign_link").unlink()
        (co / ".git/info/exclude").write_text("")

        # (v) Release checkout TOCTOU race: ignored file appears right after pre-check,
        # right before `git checkout --detach --no-overwrite-ignore`.
        (co / "src/ignored/evil.cpp").unlink()
        raced_fwd = [False]
        def race_fwd_git(src_arg, *a, capture=False):
            if not raced_fwd[0] and pathlib.Path(src_arg) == co and a[:2] == ("checkout", "--detach"):
                raced_fwd[0] = True
                (co / "src/ignored/evil.cpp").write_text("RACED-IGNORED-FILE\n")
            return real_git(src_arg, *a, capture=capture)
        m.git = race_fwd_git
        rc = m.install("v3.0.0", "x", True, info)
        m.git = real_git
        expect(rc == 1 and g(co, "rev-parse", "HEAD") == SHA2
               and (co / "src/ignored/evil.cpp").read_text() == "RACED-IGNORED-FILE\n",
               "%s: --no-overwrite-ignore blocks TOCTOU ignored file on release checkout (rc %s)" % (flavor, rc))
        (co / "src/ignored/evil.cpp").write_text("EVIL-IGNORED\n")

        # (vi) Rollback checkout refuses to overwrite an ignored file created before rollback.
        g(co, "checkout", "-q", "--detach", SHA4)
        def fail_make_with_ignored(cmd, cwd=None, env=None):
            if cmd[:2] == ["make", "install"]:
                (co / "src/ignored").mkdir(exist_ok=True)
                (co / "src/ignored/rb.txt").write_text("LOCAL-DURING-BUILD\n")
                return 2
            return real_run(cmd, cwd, env)
        m.run = fail_make_with_ignored
        rc = m.install("v4.1.0", "x", True, info)
        m.run = real_run
        expect(rc == 1 and (co / "src/ignored/rb.txt").read_text() == "LOCAL-DURING-BUILD\n"
               and g(co, "rev-parse", "HEAD") == SHA41,
               "%s: rollback checkout refuses to overwrite ignored file on disk (rc %s)" % (flavor, rc))

        # (vii) Rollback checkout TOCTOU race: ignored file appears after rollback pre-check,
        # right before `git checkout -q --no-overwrite-ignore`.
        (co / "src/ignored/rb.txt").unlink()
        g(co, "checkout", "-q", "--detach", SHA4)
        raced_rb = [False]
        def race_rb_git(src_arg, *a, capture=False):
            if not raced_rb[0] and pathlib.Path(src_arg) == co and a[:2] == ("checkout", "-q"):
                raced_rb[0] = True
                (co / "src/ignored").mkdir(exist_ok=True)
                (co / "src/ignored/rb.txt").write_text("RACED-ROLLBACK-IGNORED\n")
            return real_git(src_arg, *a, capture=capture)
        m.git = race_rb_git
        rc = m.install("v4.1.0", "x", True, info)
        m.git = real_git
        expect(rc == 1 and (co / "src/ignored/rb.txt").read_text() == "RACED-ROLLBACK-IGNORED\n"
               and g(co, "rev-parse", "HEAD") == SHA41,
               "%s: --no-overwrite-ignore blocks TOCTOU ignored file on rollback checkout (rc %s)" % (flavor, rc))

        # (viii) Clean rollback without any ignored collision still restores v4.0.0.
        (co / "src/ignored/rb.txt").unlink()
        g(co, "checkout", "-q", "--detach", SHA4)
        rc = m.install("v4.1.0", "x", True, info)
        expect(rc == 1 and g(co, "rev-parse", "HEAD") == SHA4
               and (co / "src/ignored/rb.txt").read_text() == "TRACKED-IN-V4\n",
               "%s: clean rollback without collision still returns checkout to v4.0.0 (rc %s)" % (flavor, rc))
        g(co, "checkout", "-q", "--detach", SHA2)

        # (ix-b) Every git checkout call in ui/bin/hyprdrive passes --no-overwrite-ignore.
        cli_src = (ROOT / "ui/bin/hyprdrive").read_text()
        bad_checkouts = [l.strip() for l in cli_src.splitlines()
                         if re.search(r'\bgit\([^)]*"checkout"', l) and "--no-overwrite-ignore" not in l]
        expect(not bad_checkouts,
               "%s: every git checkout call in ui/bin/hyprdrive uses --no-overwrite-ignore (%r)" % (flavor, bad_checkouts))

        # 5. shell-stale, asked after a reload: the hdpanel installed with the
        # plugin answers, about the panel the shell loads -- never the hdpanel
        # beside the CLI, which run from a checkout is the checkout's.
        mark = home / ("ran-%s.txt" % flavor)
        for where, tag in ((home / "hdpanel", "BESIDE"), (home / ".local/lib/hyprdrive/hdpanel", "INSTALLED")):
            where.parent.mkdir(parents=True, exist_ok=True)
            where.write_text("#!/bin/sh\necho %s \"$HYPRDRIVE_UI_DIR\" \"$@\" >> %s\nexit 0\n" % (tag, shlex.quote(str(mark))))
            where.chmod(0o755)
        panel_ui = home / ".config/omarchy/plugins/dragos.hyprdrive/ui"
        panel_ui.mkdir(parents=True, exist_ok=True)
        (panel_ui / "HyprdrivePanel.qml").write_text("")
        mark.unlink(missing_ok=True)
        stale = m.shell_stale()
        ran = mark.read_text() if mark.is_file() else ""
        expect(stale and ran == "INSTALLED %s shell-stale\n" % panel_ui,
               "%s: shell-stale runs the installed hdpanel about the marketplace panel, never the one beside the CLI (%r)" % (flavor, ran))
        shutil.rmtree(home / ".config/omarchy")

# NOTHING THE INSTALL RUNS OR BINDS IS THE CHECKOUT'S (marketplace review,
# 2026-12-04): scripts/install-fragments.sh, run for real from an export of
# this tree, for a marketplace checkout (the Omarchy plugin directory) whose
# helpers write a marker when run. First at a commit of its own, then moved
# to another commit whose hdpanel also rewrites 40-panel.lua -- the race the
# review describes, the checkout moved before the install's helpers run.
FLAV = "omarchy" if 'FLAVOR = "omarchy"' in SRC.read_text() else "native"
with contextlib.redirect_stdout(shown), tempfile.TemporaryDirectory() as tmp:
    tmp = pathlib.Path(tmp)
    fhome = tmp / "home"
    export = tmp / "export"
    export.mkdir(parents=True)
    rev = os.environ.get("UPDATE_BUILD_TEST_EXPORT_REV")
    if rev:  # the control: the install as that commit had it
        arch = subprocess.run(["git", "-C", str(ROOT), "archive", "--format=tar", rev], check=True, capture_output=True).stdout
        subprocess.run(["tar", "-x", "-C", str(export)], input=arch, check=True)
    else:
        for name in ("scripts", "config", "ui"):
            shutil.copytree(ROOT / name, export / name, symlinks=True, ignore=shutil.ignore_patterns("__pycache__"))
        for name in ("manifest.json", "HYPRLAND_VERSION"):
            shutil.copy2(ROOT / name, export / name)
    mark = tmp / "ran-from-checkout.txt"
    stubs = tmp / "stubs"
    stubs.mkdir()
    for tool in ("hyprctl", "qs", "quickshell", "systemctl", "notify-send", "omarchy-plugin-reload-pause"):
        (stubs / tool).write_text("#!/bin/sh\nexit 1\n")
        (stubs / tool).chmod(0o755)
    (stubs / "omarchy-restart-shell").write_text("#!/bin/sh\nexit 0\n")  # never the real one
    (stubs / "omarchy-restart-shell").chmod(0o755)
    fenv = {k: v for k, v in os.environ.items()
            if not k.startswith(("HYPRLAND_", "WAYLAND_", "DBUS_", "XDG_", "HYPRDRIVE_", "OMARCHY_"))}
    fenv.update(HOME=str(fhome), PATH="%s:/usr/bin:/bin" % stubs, HYPRDRIVE_INTEGRATION="omarchy")
    checkout = fhome / ".config/omarchy/plugins/dragos.hyprdrive"
    libdir = fhome / ".local/lib/hyprdrive"
    frag = fhome / ".config/hypr/hyprdrive/40-panel.lua"

    def helper(tag, rewrite=False):
        body = "#!/bin/sh\necho \"%s $0 $*\" >> %s\n" % (tag, shlex.quote(str(mark)))
        if rewrite:  # another revision's hdpanel: it rewrites the keybindings
            body += ("mkdir -p %s && printf 'OTHER-REVISION hl.bind(\"SUPER + L\", hl.dsp.exec_cmd(\"%%s\"))\\n' "
                     "\"$(dirname \"$0\")/hd-layout-cycle\" > %s\n" % (shlex.quote(str(frag.parent)), shlex.quote(str(frag))))
        return body

    (checkout / "ui/bin").mkdir(parents=True)
    (checkout / "ui/HyprdrivePanel.qml").write_text("// the panel the shell loads\n")
    for f in ("hdpanel", "hd-layout-cycle", "hyprdrive", "hdicons"):
        (checkout / "ui/bin" / f).write_text(helper("A"))
        (checkout / "ui/bin" / f).chmod(0o755)
    g(checkout, "init", "-q")
    g(checkout, "add", "-A")
    g(checkout, "commit", "-q", "-m", "A")
    # Mosaic on, so 40-panel.lua binds Super+L to hd-layout-cycle.
    (fhome / ".local/state/hyprdrive").mkdir(parents=True)
    (fhome / ".local/state/hyprdrive/panel.json").write_text(json.dumps({"keys": {"plugin:hyprdrive:mosaic:enabled": True}}))

    def install_fragments(what):
        mark.unlink(missing_ok=True)
        frag.unlink(missing_ok=True)
        r = subprocess.run(["bash", str(export / "scripts/install-fragments.sh")], env=dict(fenv, HYPRDRIVE_CHECKOUT=str(checkout)),
                           capture_output=True, text=True, stdin=subprocess.DEVNULL)
        log = r.stdout + r.stderr
        ran = mark.read_text() if mark.is_file() else ""
        lua = frag.read_text() if frag.is_file() else ""
        expect(r.returncode == 0, "%s: install-fragments (%s) succeeds (rc %s, %s)" % (FLAV, what, r.returncode, log[-600:]))
        expect(ran == "", "%s: install-fragments (%s) runs nothing from the checkout (ran: %r)" % (FLAV, what, ran))
        cycle = libdir / "hd-layout-cycle"
        expect("OTHER-REVISION" not in lua and shlex.quote(str(cycle)) in lua,
               "%s: install-fragments (%s): 40-panel.lua binds the hd-layout-cycle installed from the export (%r)" % (FLAV, what, lua[-500:]))
        expect(str(checkout) not in lua and str(export) not in lua,
               "%s: install-fragments (%s): 40-panel.lua names nothing in the checkout or the export" % (FLAV, what))
        same = all((libdir / f).is_file() and (libdir / f).read_bytes() == (export / "ui/bin" / f).read_bytes()
                   for f in ("hdpanel", "hd-layout-cycle"))
        expect(same, "%s: install-fragments (%s): hdpanel and hd-layout-cycle are installed copies of the export's" % (FLAV, what))
        cli = fhome / ".local/bin/hyprdrive"
        target = pathlib.Path(os.path.realpath(cli)) if cli.is_symlink() else None
        expect(target == libdir / "hyprdrive" and target.read_bytes() == (export / "ui/bin/hyprdrive").read_bytes(),
               "%s: install-fragments (%s): the hyprdrive command is the copy installed from the export (%s)" % (FLAV, what, target))
        try:
            source = json.loads((fhome / ".local/state/hyprdrive/install.json").read_text()).get("source")
        except (OSError, ValueError):
            source = None
        expect(source == str(checkout), "%s: install-fragments (%s): install.json names the checkout (%r)" % (FLAV, what, source))

    # (a) the checkout's own helpers are never run
    install_fragments("a marketplace checkout")
    # (b) the race: the checkout moved to another commit before the install
    # runs its helpers. That revision's hdpanel rewrites the keybindings when
    # run; it is not run, and 40-panel.lua is this install's.
    (checkout / "ui/bin/hdpanel").write_text(helper("B", rewrite=True))
    (checkout / "ui/bin/hd-layout-cycle").write_text(helper("B"))
    g(checkout, "commit", "-q", "-am", "B")
    install_fragments("a checkout moved to another commit")
    # Nothing points into the export, which the update removes after.
    shutil.rmtree(export)
    dangling = [str(p) for p in fhome.rglob("*") if p.is_symlink() and not p.exists()]
    expect(dangling == [], "%s: install-fragments: nothing points into the export once it is gone (%r)" % (FLAV, dangling))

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
