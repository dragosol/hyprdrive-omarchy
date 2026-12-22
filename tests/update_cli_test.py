#!/usr/bin/env python3
"""ui/bin/hyprdrive: versions, the bounded no-redirect fetch, the
marketplace reading, the check's cache and the update decision -- offline (the
network calls are replaced)."""
import contextlib
import importlib.machinery
import importlib.util
import io
import json
import os
import pathlib
import sys
import tempfile

# python3 on PATH is this interpreter, not a version manager's shim (issue #15).
import pathlib as _pl, sys as _sys
_sys.path.insert(0, str(_pl.Path(__file__).resolve().parent))
import realpython  # noqa: E402
realpython.pin()

ROOT = pathlib.Path(__file__).resolve().parent.parent
# The Hyprland of the machine running the tests never decides the line: the
# checks below that do not set it are the same-line case (0.56, as installed).
os.environ["HYPRDRIVE_HYPRLAND_VERSION"] = "0.56"
SRC = ROOT / "ui/bin/hyprdrive"
failed = checks = 0


def load(flavor, home):
    os.environ["HOME"] = str(home)
    for k in ("XDG_STATE_HOME", "XDG_CACHE_HOME"):
        os.environ.pop(k, None)
    text = SRC.read_text().replace('FLAVOR = "native"', 'FLAVOR = "%s"' % flavor).replace('FLAVOR = "omarchy"', 'FLAVOR = "%s"' % flavor)
    path = pathlib.Path(home) / ("hd_%s.py" % flavor)
    path.write_text(text)
    spec = importlib.util.spec_from_loader("hd_" + flavor, importlib.machinery.SourceFileLoader("hd_" + flavor, str(path)))
    m = importlib.util.module_from_spec(spec)
    spec.loader.exec_module(m)
    return m


def expect(ok, what):
    global failed, checks
    checks += 1
    if not ok:
        failed += 1
        print("FAIL", what)


# What the CLI prints is a report for a user, and in a build log its made-up
# versions ("installed v1.9.36", "Waiting for marketplace approval: v1.9.38")
# read as a real one that is out of date (2026-11-09). Shown when a check fails.
shown = io.StringIO()
with contextlib.redirect_stdout(shown), tempfile.TemporaryDirectory() as tmp:
    home = pathlib.Path(tmp)
    m = load("native", home)

    # versions
    expect(m.parse_version("v1.9.36.7") == (1, 9, 36, 7) and m.parse_version("1.9.36") == (1, 9, 36), "versions parse with or without v")
    expect(m.parse_version("1.9.36; rm -rf ~") is None and m.parse_version("latest") is None and m.parse_version(None) is None, "anything else is no version")
    expect(m.newer((1, 9, 36, 8), (1, 9, 36, 7)) and not m.newer((1, 9, 36), (1, 9, 36, 0)) and m.newer((1, 9, 37), (1, 9, 36, 9)), "newer compares numerically, missing parts are 0")

    # the fetch refuses anything but GitHub over HTTPS
    for bad in ("http://api.github.com/x", "https://example.org/", "https://api.github.com.evil.org/", "file:///etc/passwd"):
        try:
            m.fetch(bad)
            expect(False, "refused " + bad)
        except ValueError:
            expect(True, "refused " + bad)
    expect(m._NoRedirect().redirect_request(None, None, 302, "", {}, "https://example.org") is None, "redirects are not followed")

    # NATIVE check: installed from make install's record, latest from releases
    (home / ".local/state/hyprdrive").mkdir(parents=True)
    (home / ".local/state/hyprdrive/install.json").write_text(json.dumps({"version": "1.9.36.7", "source": str(home / "src"), "prefix": str(home / ".local")}))
    calls = []
    m.fetch_json = lambda url, limit=0: calls.append(url) or {"tag_name": "v1.9.36.8"}
    r = m.check()
    expect(r["available"] and r["installed"] == "1.9.36.7" and r["latest"]["version"] == "1.9.36.8", "native: a newer release is available")
    expect(r["latest"]["url"] == "https://github.com/dragosol/Hyprdrive/releases/tag/v1.9.36.8", "native: the release URL is built, not taken from the response")
    m.check()
    expect(len(calls) == 1, "a second check inside 6 hours is answered from the cache")
    m.check(refresh=True)
    expect(len(calls) == 2, "--refresh asks again")
    m.fetch_json = lambda url, limit=0: {"tag_name": "v1.9.36.7"}
    expect(not m.check(refresh=True)["available"], "native: the same version is not an update")
    cache = home / ".cache/hyprdrive/update-check.json"
    c = json.loads(cache.read_text())
    c["repo"] = "dragosol/hyprdrive-omarchy"
    c["remote"]["latest"]["version"] = "9.9.9"
    cache.write_text(json.dumps(c))
    expect(m.check()["latest"]["version"] == "1.9.36.7", "the other Hyprdrive's cached answer is not used")
    (home / ".local/state/hyprdrive/no-update-check").write_text("x")
    m.fetch_json = lambda url, limit=0: expect(False, "no network while checks are off") or {}
    expect(m.check()["disabled"] and not m.check()["available"], "--never-check: the settings stop asking")
    (home / ".local/state/hyprdrive/no-update-check").unlink()

    def boom(url, limit=0):
        raise OSError("offline")
    m.fetch_json = boom
    r = m.check(refresh=True)
    expect(r["error"] and r["latest"]["version"] == "1.9.36.7", "offline: the stale answer, with the error")

    # OMARCHY: the approved version is the marketplace's PUBLISHED snapshot,
    # from its registry -- never issue text (marketplace review, #11392).
    o = load("omarchy", home)
    (home / ".local/state/hyprdrive/install.json").write_text(json.dumps({"version": "1.9.36"}))
    A, B = "a" * 40, "b" * 40
    PID, REPO = "dragos.hyprdrive", "dragosol/hyprdrive-omarchy"

    def source(sha=A, base=None, review=None, history=None, repo="https://github.com/" + REPO, plugins=None):
        s = {"repo": repo, "listingValidatedCommit": sha, "plugins": plugins if plugins is not None else {PID: {}}}
        if base is not None:
            s["automatedSecurityBaseline"] = base
        if review is not None:
            s["maintainerVerificationReview"] = review
        if history is not None:
            s["maintainerVerificationReviewHistory"] = history
        return {"sources": [s], "retiredPluginIds": []}

    rec = lambda commit=A, **kw: dict({"commit": commit, "repository": REPO, "pluginIds": [PID], "findings": []}, **kw)
    snap = o.published_snapshot
    expect(snap(source(review=rec(requestEventId=7))) == A, "a maintainer review of the listed commit: approved")
    expect(snap(source(base=rec(outcome="passed", capabilities=[]))) == A, "a passed baseline of the listed commit: approved")
    expect(snap(source(base=rec(outcome="review-required", capabilities=["installer"]))) is None, "review-required with no review: not approved")
    expect(snap(source(review=rec(B))) is None, "evidence for another commit does not cover the listed one")
    expect(snap(source(review=rec(findings=["x"]))) is None, "a review with findings: not approved")
    expect(snap(source(review=rec(requestEventId=7),
                       history=[{"maintainerVerificationRevocation": {"commit": A, "requestEventId": 7}}])) is None, "a revoked review: not approved")
    expect(snap(source(review=rec(), repo="https://github.com/evil/hyprdrive-omarchy")) is None, "another repository: not ours")
    expect(snap(source(review=rec(), plugins={"other.id": {}})) is None, "another plugin id: not ours")
    expect(snap(source(sha="a" * 39 + "; rm", review=rec())) is None, "a listed commit that is not a full SHA: nothing")
    expect(snap(dict(source(review=rec()), retiredPluginIds=[PID])) is None, "a retired id: nothing")

    registry = source(review=rec(requestEventId=7))
    # The case the review raised: an old approved issue edited to name a later,
    # unreviewed commit. Issues are only ever read for the pending link now.
    search = {"items": [
        {"number": 12000, "state": "open", "title": "[Verify]: Hyprdrive 1.9.38 (dragos.hyprdrive)", "body": "commit %s" % B, "html_url": "https://evil.example/"},
        {"number": 11900, "state": "closed", "closed_at": "2026-11-01T00:00:00Z", "title": "[Verify]: Hyprdrive 9.9.9 (dragos.hyprdrive)",
         "labels": [{"name": "approved-and-verified"}], "body": "edited later to name %s" % B},
    ]}
    seen = []

    def fake_fetch(url, limit=0, etag=None):
        seen.append((url, etag))
        if url == o.REGISTRY_URL:
            if etag == "W/1":
                return None
            o.fetch.etag = "W/1"
            return json.dumps(registry).encode()
        if url.endswith("/%s/HYPRLAND_VERSION" % A):
            o.fetch.etag = "W/line"
            return b"0.56\n"
        raise AssertionError("unexpected fetch " + url)

    def fake_json(url, limit=0):
        if "search/issues" in url:
            return search
        if url.endswith("/releases/latest"):
            return {"tag_name": "v1.9.38"}
        if url.endswith("/%s/manifest.json" % A):
            # The real fetch_json goes through fetch(), which sets fetch.etag:
            # the registry's own must be the one cached (review, 2026-11-09).
            o.fetch.etag = "W/manifest"
            return {"version": "1.9.37"}
        raise AssertionError("unexpected json " + url)
    o.fetch = fake_fetch
    o.fetch.etag = None
    o.fetch_json = fake_json
    r = o.check(refresh=True)
    mk = r["marketplace"]
    expect(mk["approved"] == {"sha": A, "version": "1.9.37", "line": "0.56"}, "approved: the registry's published commit, its manifest's version and line")
    expect(B not in json.dumps(mk), "a SHA in issue text is never taken")
    expect(mk["pending"] == {"issue": 12000, "url": "https://github.com/omacom/omarchy-plugin-marketplace/issues/12000", "version": "1.9.38"},
           "pending: the open request's link and title version only, URL built here")
    expect(r["available"] and r["approvedNewer"], "omarchy: an approved version newer than the installed one")
    o.check(refresh=True)
    expect(seen[-1] == (o.REGISTRY_URL, "W/1") and o.marketplace()["approved"]["sha"] == A, "an unchanged registry (304) reuses the last answer")

    # the update decision, without installing
    picked = []
    o.install = lambda ref, label, yes, info: picked.append(ref) or 0
    o.update({"--approved"})
    o.update({"--github"})
    expect(picked == [A, "v1.9.38"], "--approved installs the published commit, --github the newest tag")
    o.SNAPSHOT_CACHE.unlink()
    registry = source(base=rec(outcome="review-required", capabilities=["installer"]))
    picked.clear()
    o.update({"--approved"})
    expect(picked == [], "nothing published as verified: --approved installs nothing")
    o.update({"--yes"})
    expect(picked == ["v1.9.38"], "nothing approved: offer GitHub")

    # CACHES CANNOT CARRY AN APPROVAL (marketplace review, #11392): an old
    # issue-derived update-check.json, a failed refresh, and the install path.
    import time as _t
    import urllib.error as _ue
    registry = source(review=rec(requestEventId=7))  # the registry publishes A (1.9.37)
    o.SNAPSHOT_CACHE.unlink()  # the registry changed: a real server would send a new ETag
    old_answer = {"latest": {"version": "9.9.9", "tag": "v9.9.9", "url": "x"},
                  "marketplace": {"approved": {"sha": B, "version": "9.9.9", "issue": 11900}, "pending": None}}
    legacy = {"repo": REPO, "checkedAt": _t.time(), "remote": old_answer}  # written before 1.9.40: no schema
    o.CHECK_CACHE.write_text(json.dumps(legacy))
    r = o.check(refresh=False)
    expect(r["marketplace"]["approved"]["sha"] == A and B not in json.dumps(r), "a legacy cache, still fresh, is not used: the registry is asked")

    def offline(url, limit=0):
        raise _ue.URLError("offline")
    good_json = o.fetch_json
    o.fetch_json = offline
    o.CHECK_CACHE.write_text(json.dumps(legacy))
    r = o.check(refresh=True)
    expect(r["error"] and r["marketplace"] is None and B not in json.dumps(r), "a failed refresh does not restore a legacy cache")
    picked.clear()
    rc = o.update({"--approved", "--yes"})
    expect(picked == [] and rc == 1, "failed refresh + legacy cache: nothing installed")

    current = dict(legacy, schema=o.CACHE_SCHEMA, checkedAt=0)  # current format, stale, naming B
    current["remote"] = {"latest": {"version": "9.9.9", "tag": "v9.9.9", "url": "x"},
                         "marketplace": {"approved": {"sha": B, "version": "9.9.9", "line": "0.56"}, "pending": None}}
    o.CHECK_CACHE.write_text(json.dumps(current))
    r = o.check(refresh=True)
    expect(r["error"] and r["marketplace"]["approved"]["sha"] == B, "a failed refresh shows a current-format cache, marked as an error")
    picked.clear()
    for flags in ({"--approved", "--yes"}, {"--github", "--yes"}, {"--yes"}):
        o.update(flags)
    expect(picked == [], "failed refresh: nothing installed from any cache, whatever it names")
    o.fetch_json = good_json

    # The install path: the check's answer names B (as a cache could), the
    # registry -- read again in full, no ETag -- names A. Only A is built.
    fresh_answer = {"latest": {"version": "9.9.9", "tag": "v9.9.9", "url": "x"},
                    "marketplace": {"approved": {"sha": B, "version": "9.9.9", "line": "0.56"}, "pending": None}}
    o.CHECK_CACHE.write_text(json.dumps({"schema": o.CACHE_SCHEMA, "repo": REPO, "checkedAt": _t.time(), "remote": fresh_answer}))
    o.SNAPSHOT_CACHE.write_text(json.dumps({"schema": o.CACHE_SCHEMA, "etag": "W/1", "approved": {"sha": B, "version": "9.9.9", "line": "0.56"}}))
    real_check = o.check
    o.check = lambda refresh=False: real_check(refresh=False)  # use the cached answer naming B
    picked.clear(); seen.clear()
    o.update({"--approved", "--yes"})
    expect(picked == [A], "--approved builds the commit the registry names now, not the cached one")
    expect((o.REGISTRY_URL, None) in seen, "the install reads the whole registry again (no ETag, no snapshot cache)")
    registry = source(base=rec(outcome="review-required", capabilities=["installer"]))  # nothing verified any more
    picked.clear()
    o.update({"--approved", "--yes"})
    expect(picked == [], "the registry no longer verifies it: --approved installs nothing")

    def registry_down(url, limit=0, etag=None):
        raise _ue.URLError("offline")
    o.fetch = registry_down
    picked.clear()
    o.update({"--approved", "--yes"})
    expect(picked == [], "the registry cannot be read at install time: nothing installed")
    o.check = real_check

    # AN UPDATE BUILDS FROM SCRATCH (2026-11-09): what an older build left in
    # .build/ stopped every update across 1.9.50. It builds in a fresh export
    # of the commit (2026-12-03), never in the checkout: tests/update_clean_build_test.py.
    # A real checkout with one commit, since install() asks git about it and
    # exports it; run() is replaced.
    import subprocess as _sp
    os.environ.pop("HYPRLAND_INSTANCE_SIGNATURE", None)  # nothing is reloaded here
    for mod in (load("native", home), load("omarchy", home)):  # fresh: install() is replaced above
        co = home / ("checkout-" + mod.FLAVOR)
        _sp.run(["git", "-c", "init.defaultBranch=main", "init", "-q", str(co)], check=True)
        _sp.run(["git", "-C", str(co), "remote", "add", "origin", "https://github.com/%s.git" % mod.REPO], check=True)
        (co / "manifest.json").write_text('{"version": "9.9.9"}')
        _sp.run(["git", "-C", str(co), "add", "manifest.json"], check=True)
        _sp.run(["git", "-C", str(co), "-c", "user.name=t", "-c", "user.email=t@t", "commit", "-q", "-m", "fixture"], check=True)
        # The release the failure tests below install: resolved to its commit once, before the checkout.
        _sp.run(["git", "-C", str(co), "tag", "v9.9.9"], check=True)
        ran, cwds, real_run = [], [], mod.run
        mod.run = lambda cmd, cwd=None, env=None: ran.append(cmd) or cwds.append((cmd, cwd)) or 0
        rc = mod.install("", "x", True, {"source": str(co)}, rebuild=True)
        mod.run = real_run
        makes = [(c, d) for c, d in cwds if c[0] == "make"]
        expect(rc == 0 and len(makes) == 1 and makes[0][0][:2] == ["make", "install"] and makes[0][1] and pathlib.Path(makes[0][1]) != co
               and not pathlib.Path(makes[0][1]).exists(), "%s: an update builds in a fresh export, removed after, never in the checkout (%r)" % (mod.FLAVOR, makes))

        # NO RELOAD INTO A REPLACED HYPRLAND (review, 2026-11-09): the unload
        # could not be undone this session. Otherwise: unload, load, reload,
        # and the config's errors shown. hyprctl itself is never run here.
        import types as _ty
        import shutil as _shutil
        mod.shutil = _ty.SimpleNamespace(which=lambda n: "/usr/bin/" + n, rmtree=_shutil.rmtree)
        os.environ["HYPRLAND_INSTANCE_SIGNATURE"] = "test"
        mod.hypr_env = lambda: None
        mod.run = lambda cmd, cwd=None, env=None: ran.append(cmd) or 0
        ran.clear()
        mod.hyprland_replaced = lambda: True
        rc = mod.install("", "x", True, {"source": str(co)}, rebuild=True)
        expect(rc == 0 and not [c for c in ran if c[:3] == ["hyprctl", "plugin", "unload"]],
               "%s: Hyprland replaced under the session: installed, nothing unloaded" % mod.FLAVOR)
        ran.clear()
        mod.hyprland_replaced = lambda: False
        rc = mod.install("", "x", True, {"source": str(co)}, rebuild=True)
        hy = [c[1:3] for c in ran if c[0] == "hyprctl"]
        expect(rc == 0 and hy[:4] == [["plugin", "unload"], ["plugin", "load"], ["reload"], ["configerrors"]],
               "%s: the reload is unload, load, reload, configerrors (%r)" % (mod.FLAVOR, hy))
        mod.hypr_env = lambda: {"HYPRLAND_INSTANCE_SIGNATURE": "test"}
        mod.loaded = lambda env: False
        rc = mod.install("", "x", True, {"source": str(co)}, rebuild=True)
        expect(rc == 1, "%s: a plugin that did not load after the reload is reported" % mod.FLAVOR)

        # THE PANEL IS COMPILED ONCE (user, 2026-11-10: "the setting is not
        # visible"): make install leaves the Omarchy shell alone here
        # (HYPRDRIVE_SHELL_RESTART=0) and the update restarts it after the
        # plugin reload -- on Omarchy, when the shell shows an older panel, and
        # not when Hyprland was replaced (nothing was reloaded then).
        envs = []

        def rec(cmd, cwd=None, env=None):
            ran.append(cmd)
            envs.append((cmd, env))
            return 0
        mod.run = rec
        mod.hypr_env = lambda: None
        for stale, replaced in ((True, False), (False, False), (True, True)):
            ran.clear()
            envs.clear()
            mod.shell_stale = lambda s=stale: s
            mod.hyprland_replaced = lambda r=replaced: r
            rc = mod.install("", "x", True, {"source": str(co)}, rebuild=True)
            want = stale and not replaced and mod.FLAVOR == "omarchy"
            expect(rc == 0 and (["omarchy-restart-shell"] in ran) == want,
                   "%s: shell %s, Hyprland %s: the shell is %srestarted after the reload" % (
                       mod.FLAVOR, "stale" if stale else "current", "replaced" if replaced else "running",
                       "" if want else "not "))
        menv = next((e for c, e in envs if c[:2] == ["make", "install"]), None) or {}
        expect(menv.get("HYPRDRIVE_SHELL_RESTART") == ("0" if mod.FLAVOR == "omarchy" else None),
               "%s: %s (%r)" % (mod.FLAVOR, "make install leaves the shell restart to the update" if mod.FLAVOR == "omarchy"
                                else "make install restarts a stale shell itself", menv))
        mod.hyprland_replaced = lambda: False
        os.environ.pop("HYPRLAND_INSTANCE_SIGNATURE", None)

        # ONE UPDATE AT A TIME (#15): while another holds the lock nothing runs,
        # and once it is gone the update goes ahead.
        import fcntl
        ran.clear()
        mod.STATE.mkdir(parents=True, exist_ok=True)
        with open(mod.STATE / "update.lock", "w") as other:
            fcntl.flock(other, fcntl.LOCK_EX)
            rc = mod.install("", "x", True, {"source": str(co)}, rebuild=True)
            expect(rc == 1 and not ran, "%s: a second update while one runs does nothing (rc %s, ran %s)" % (mod.FLAVOR, rc, ran))
        rc = mod.install("", "x", True, {"source": str(co)}, rebuild=True)
        expect(rc == 0 and any(c[:2] == ["make", "install"] for c in ran), "%s: the lock is free again once the other update ends" % mod.FLAVOR)

        # A PARTIAL INSTALL IS NOT ROLLED BACK (review, 2026-11-09): once make
        # install has copied the new .so, checking the old version out would put
        # old settings over the new plugin. A plain build failure still goes back.
        pfx = home / ("prefix-" + mod.FLAVOR)
        so = pfx / "lib/hyprdrive/hyprdrive.so"

        def make_install_fails(copied):
            def fake(cmd, cwd=None, env=None):
                ran.append(cmd)
                if cmd[:2] == ["make", "install"]:
                    if copied:
                        so.parent.mkdir(parents=True, exist_ok=True)
                        so.write_bytes(b"new")
                    return 2
                return 0
            return fake
        for copied, want_back in ((True, False), (False, True)):
            so.unlink(missing_ok=True)
            ran.clear()
            mod.run = make_install_fails(copied)
            rc = mod.install("v9.9.9", "x", True, {"source": str(co), "prefix": str(pfx)})
            went_back = any(c[:2] == ["git", "-C"] and c[3:5] == ["checkout", "-q"] for c in ran)
            expect(rc == 1 and went_back == want_back,
                   "%s: make install failed %s the .so was copied: checkout %s" % (
                       mod.FLAVOR, "after" if copied else "before", "goes back" if want_back else "stays"))
        mod.run = real_run

    # ONE RELEASE LINE PER HYPRLAND MINOR: the wanted line is the Hyprland on
    # PATH; another line than the one installed is installed whatever its number.
    def said(fn, *a):
        out = io.StringIO()
        with contextlib.redirect_stdout(out):
            rc = fn(*a)
        return rc, out.getvalue()

    n = load("native", home)
    state = home / ".local/state/hyprdrive"
    record = lambda version, line=None: (state / "install.json").write_text(json.dumps(
        dict({"version": version, "source": str(home / "nowhere")}, **({"hyprland": line} if line else {}))))
    record("1.9.80", "0.56")
    n.CHECK_CACHE.unlink(missing_ok=True)
    os.environ["HYPRDRIVE_HYPRLAND_VERSION"] = "0.57.1"
    expect(n.running_hyprland() == "0.57" and n.lines_of(n.install_info()) == ("0.57", "0.56"), "the wanted line is the override's minor")
    record("1.9.80")
    expect(n.lines_of(n.install_info())[1] == "0.56", "an install record without a line is 0.56")
    record("1.9.80", "0.56")
    # The real probe: Hyprland on PATH, run with an XDG_RUNTIME_DIR (it refuses without one).
    fakebin = home / "fakebin"
    fakebin.mkdir()
    (fakebin / "Hyprland").write_text('#!/bin/sh\n[ -n "$XDG_RUNTIME_DIR" ] || exit 1\n'
                                      '[ "$1" = --version-json ] && printf \'{\\n    "version": "0.57.2",\\n    "commit": "x"\\n}\\n\'\n')
    (fakebin / "Hyprland").chmod(0o755)
    saved = {k: os.environ.pop(k, None) for k in ("HYPRDRIVE_HYPRLAND_VERSION", "XDG_RUNTIME_DIR", "PATH")}
    os.environ["PATH"] = str(fakebin) + ":/usr/bin:/bin"
    expect(n.running_hyprland() == "0.57", "Hyprland --version-json on PATH gives the minor, with no XDG_RUNTIME_DIR set")
    os.environ["PATH"] = str(home / "empty")
    expect(n.running_hyprland() is None and n.lines_of(n.install_info()) == ("0.56", "0.56"), "no Hyprland: the installed line")
    for k, v in saved.items():
        if v is not None:
            os.environ[k] = v

    rels = [{"tag_name": t, "draft": d, "prerelease": pr} for t, d, pr in (
        ("v1.9.90", False, False),             # 0.56's, higher: not this line
        ("v1.9.75-hl57", True, False),         # a draft
        ("v1.9.74-hl57", False, True),         # a prerelease
        ("v1.9.9-hl57", False, False),         # 1.9.9 < 1.9.72
        ("v1.9.72-hl57", False, False),
        ("v1.9.73-hl57x", False, False), ("xv1.9.79-hl57", False, False), ("v1.9.78-hl57", None, False),
        ("v1.9.69-hl57", False, False))]
    urls = []
    LIST = "https://api.github.com/repos/dragosol/Hyprdrive/releases?per_page=100"

    def nj(url, limit=0):
        urls.append(url)
        if url == LIST:
            return rels
        if url.endswith("/releases/latest"):
            return {"tag_name": "v1.9.90"}
        raise AssertionError("unexpected json " + url)
    n.fetch_json = nj
    r = n.check(refresh=True)
    expect(r["latest"] == {"version": "1.9.72", "tag": "v1.9.72-hl57", "line": "0.57",
                           "url": "https://github.com/dragosol/Hyprdrive/releases/tag/v1.9.72-hl57"},
           "0.57: the highest -hl57 tag, not a higher plain tag, a draft or a prerelease (%r)" % r["latest"])
    expect(urls == [LIST], "0.57: the release list is read, not /releases/latest")
    expect(r["line"] == "0.57" and r["installedLine"] == "0.56" and r["switch"] and r["available"] and not r["unsupported"],
           "switch: available although v1.9.72-hl57 is lower than the installed v1.9.80")
    urls.clear()
    os.environ["HYPRDRIVE_HYPRLAND_VERSION"] = "0.56"
    r = n.check()
    expect(urls and urls[-1].endswith("/releases/latest") and r["latest"]["tag"] == "v1.9.90" and not r["switch"],
           "the cache holds one line's answer: another line asks again")
    os.environ["HYPRDRIVE_HYPRLAND_VERSION"] = "0.57"
    urls.clear()
    n.check()
    expect(urls == [LIST], "...and back")

    picked = []
    n.install = lambda ref, label, yes, info, rebuild=False: picked.append((ref, rebuild)) or 0
    for version in ("1.9.80", "1.9.72"):
        record(version, "0.56")
        picked.clear()
        rc, text = said(n.update, {"--yes"})
        expect(rc == 0 and picked == [("v1.9.72-hl57", False)] and "Your Hyprland is 0.57; the Hyprdrive you have is built for 0.56." in text,
               "switch: v1.9.72-hl57 installed over v%s, and why (%r)" % (version, text))
    record("1.9.72", "0.57")
    picked.clear()
    rc, text = said(n.update, {"--yes"})
    expect(rc == 0 and picked == [] and "newest" in text, "same line 0.57: the same version is not an update")
    record("1.9.70", "0.57")
    picked.clear()
    n.update({"--yes"})
    expect(picked == [("v1.9.72-hl57", False)], "same line 0.57: a newer -hl57 release is")

    rels[:] = [x for x in rels if not x["tag_name"].endswith("-hl57") or x["draft"] or x["prerelease"]]
    record("1.9.80", "0.56")
    r = n.check(refresh=True)
    expect(r["latest"] is None and r["switch"] and not r["available"], "no -hl57 release: nothing available")
    picked.clear()
    rc, text = said(n.update, {"--yes"})
    expect(rc == 1 and picked == [] and "no release for Hyprland 0.57" in text, "no -hl57 release: nothing installed, and said (%r)" % text)
    record("1.9.64", "0.57")
    r = n.check(refresh=True)
    expect(r["latest"] is None and not r["switch"] and not r["available"], "same line 0.57, no -hl57 release: nothing available")
    rc, text = said(n.update, {"--check"})
    expect(rc == 0 and "Hyprdrive has no release for Hyprland 0.57 on GitHub yet." in text,
           "same line 0.57, no -hl57 release: --check says so (%r)" % text)
    picked.clear()
    rc, text = said(n.update, {"--yes"})
    expect(rc == 0 and picked == [] and "no release for Hyprland 0.57" in text,
           "same line 0.57, no -hl57 release: nothing installed, and said (%r)" % text)

    os.environ["HYPRDRIVE_HYPRLAND_VERSION"] = "0.58.0"
    n.fetch_json = lambda url, limit=0: expect(False, "unsupported: no network") or {}
    r = n.check(refresh=True)
    expect(r["unsupported"] == "0.58" and not r["available"] and r["latest"] is None, "an unknown minor is reported as unsupported")
    picked.clear()
    rc, text = said(n.update, {"--yes"})
    expect(rc == 1 and picked == [] and "Hyprdrive has no release for Hyprland 0.58 yet; nothing to install." in text,
           "unsupported: nothing installed (%r)" % text)
    n.fetch_json = nj

    # --rebuild builds the checkout as it is: for another Hyprland it does not.
    co = home / "checkout-native"
    record("1.9.80", "0.56")
    (state / "install.json").write_text(json.dumps({"version": "1.9.80", "source": str(co), "hyprland": "0.56"}))
    os.environ["HYPRDRIVE_HYPRLAND_VERSION"] = "0.57"
    picked.clear()
    rc, text = said(n.update, {"--rebuild", "--yes"})
    expect(rc == 1 and picked == [] and "Hyprland 0.56" in text and "`hyprdrive update` switches" in text,
           "--rebuild, a 0.56 checkout on Hyprland 0.57: nothing built (%r)" % text)
    (co / "HYPRLAND_VERSION").write_text("0.57\n")
    n.update({"--rebuild", "--yes"})
    expect(picked == [("", True)], "--rebuild, a 0.57 checkout on Hyprland 0.57: rebuilt")
    (co / "HYPRLAND_VERSION").unlink()

    # A fresh clone is of the wanted line's branch.
    n = load("native", home)
    (state / "install.json").write_text(json.dumps({"version": "1.9.80", "hyprland": "0.56", "prefix": str(home / "pfx")}))
    ran = []
    n.run = lambda cmd, cwd=None, env=None: ran.append(cmd) or 0
    n.install("v1.9.72-hl57", "x", True, n.install_info())
    clone = next((c for c in ran if c[:2] == ["git", "clone"]), [])
    expect(clone[2:4] == ["-b", "hyprland-0.57"], "a fresh clone for Hyprland 0.57 is of hyprland-0.57 (%r)" % clone)

    # OMARCHY: the marketplace approves one commit. One of the other line is never installed.
    q = load("omarchy", home)
    q.SNAPSHOT_CACHE.unlink(missing_ok=True)
    (state / "install.json").write_text(json.dumps({"version": "1.9.70", "hyprland": "0.56"}))
    os.environ["HYPRDRIVE_HYPRLAND_VERSION"] = "0.57"
    lines_at = {A: None, B: b"0.57\n"}  # None: no HYPRLAND_VERSION at A (404)
    approve = [A]
    qrels = [{"tag_name": "v1.9.72-hl57", "draft": False, "prerelease": False}]

    def qfetch(url, limit=0, etag=None):
        if url == q.REGISTRY_URL:
            q.fetch.etag = None
            review = {"commit": approve[0], "repository": REPO, "pluginIds": [PID], "findings": [], "requestEventId": 7}
            return json.dumps(source(sha=approve[0], review=review)).encode()
        for sha, body in lines_at.items():
            if url == "https://raw.githubusercontent.com/%s/%s/HYPRLAND_VERSION" % (REPO, sha):
                if body is None:
                    raise _ue.HTTPError(url, 404, "Not Found", {}, None)
                if body == "down":
                    raise _ue.HTTPError(url, 502, "Bad Gateway", {}, None)  # not a 404: not "no file"
                return body
        raise AssertionError("unexpected fetch " + url)

    def qjson(url, limit=0):
        if "search/issues" in url:
            return {"items": []}
        if url == "https://api.github.com/repos/%s/releases?per_page=100" % REPO:
            return qrels
        if url.endswith("/%s/manifest.json" % A):
            return {"version": "1.9.71"}
        if url.endswith("/%s/manifest.json" % B):
            return {"version": "1.9.72"}
        raise AssertionError("unexpected json " + url)
    q.fetch = qfetch
    q.fetch.etag = None
    q.fetch_json = qjson
    q.install = lambda ref, label, yes, info, rebuild=False: picked.append(ref) or 0
    picked.clear()
    rc, text = said(q.update, {"--yes"})
    expect(picked == ["v1.9.72-hl57"] and "is not approved on the marketplace yet" in text,
           "omarchy switch, the approved commit is 0.56's: the -hl57 release from GitHub, never the approved commit (%r)" % text)
    picked.clear()
    rc, text = said(q.update, {"--approved", "--yes"})
    expect(rc == 1 and picked == [], "omarchy switch --approved, the approved commit is 0.56's: nothing installed")
    approve[0] = B
    picked.clear()
    q.update({"--yes"})
    expect(picked == [B], "omarchy switch, the approved commit is 0.57's: the marketplace path")
    # The check saw B (0.57); right before building the registry names A (0.56).
    real_q_check = q.check
    seen_r = q.check(refresh=True)
    approve[0] = A
    q.check = lambda refresh=False: seen_r
    picked.clear()
    rc, text = said(q.update, {"--approved", "--yes"})
    expect(rc == 1 and picked == [], "omarchy switch: re-resolved to a 0.56 commit before building: nothing installed (%r)" % text)
    q.check = real_q_check
    lines_at[A] = "down"
    picked.clear()
    rc, text = said(q.update, {"--yes"})
    expect(rc == 1 and picked == [], "omarchy switch: the approved commit's line cannot be read: nothing installed")
    # ISSUE #24: SAME LINE (already on Hyprland 0.57, switch == False).
    # The approved commit is checked against HYPRLAND_VERSION ALWAYS, not only
    # when switching lines -- in check(), plain update, --approved, and at
    # revalidation before building.
    lines_at[A] = b"0.56\n"
    approve[0] = A  # marketplace approved v1.9.71 for 0.56
    qrels[:] = [{"tag_name": "v1.9.72-hl57", "draft": False, "prerelease": False}]
    (state / "install.json").write_text(json.dumps({"version": "1.9.70", "hyprland": "0.57"}))
    os.environ["HYPRDRIVE_HYPRLAND_VERSION"] = "0.57"
    q.SNAPSHOT_CACHE.unlink(missing_ok=True)
    q.CHECK_CACHE.unlink(missing_ok=True)
    r = q.check(refresh=True)
    expect(not r["switch"] and not r["approvedNewer"] and r["available"] and r["marketplace"]["approved"]["line"] == "0.56",
           "#24 same-line 0.57 check: 0.56 approved commit is not counted as approvedNewer (%r)" % r)
    expect("for Hyprland 0.56; none approved for 0.57 yet" in q.describe(r),
           "#24 same-line 0.57 describe: notes the line mismatch (%r)" % q.describe(r))
    picked.clear()
    rc, text = said(q.update, {"--approved", "--yes"})
    expect(rc == 1 and picked == [] and "The marketplace has approved no version for Hyprland 0.57 yet" in text,
           "#24 same-line 0.57 --approved: refuses 0.56 approved build (%r)" % text)
    picked.clear()
    rc, text = said(q.update, {"--yes"})
    expect(rc == 0 and picked == ["v1.9.72-hl57"] and "is not approved on the marketplace yet" in text,
           "#24 same-line 0.57 plain update: offers GitHub -hl57 release, never 0.56 approved (%r)" % text)
    # Same-line 0.57 when already on newest -hl57 (1.9.71) and marketplace approves 1.9.71 (0.56) or newer 0.56:
    qrels[:] = [{"tag_name": "v1.9.70-hl57", "draft": False, "prerelease": False}]
    r = q.check(refresh=True)
    expect(not r["approvedNewer"] and not r["available"],
           "#24 same-line 0.57: higher 0.56 approved version does not flag available when no newer -hl57 exists (%r)" % r)
    picked.clear()
    rc, text = said(q.update, {"--yes"})
    expect(rc == 0 and picked == [] and "newest" in text,
           "#24 same-line 0.57 plain update: does not install higher 0.56 approved build (%r)" % text)
    # Pre-#24 cache without "line" on approved is ignored and refreshed.
    qrels[:] = [{"tag_name": "v1.9.72-hl57", "draft": False, "prerelease": False}]
    q.CHECK_CACHE.write_text(json.dumps({"schema": q.CACHE_SCHEMA, "repo": REPO, "line": "0.57", "checkedAt": _t.time(),
                                         "remote": {"latest": {"version": "1.9.72", "tag": "v1.9.72-hl57", "url": "x", "line": "0.57"},
                                                    "marketplace": {"approved": {"sha": A, "version": "1.9.71"}, "pending": None}}}))
    q.SNAPSHOT_CACHE.write_text(json.dumps({"schema": q.CACHE_SCHEMA, "etag": "W/old",
                                            "approved": {"sha": A, "version": "1.9.71"}}))
    r = q.check(refresh=False)
    expect(not r["approvedNewer"] and r["marketplace"]["approved"].get("line") == "0.56",
           "#24: pre-#24 cache lacking line is refreshed automatically (%r)" % r)
    # Same-line 0.57 revalidation race: check saw 0.57 B, registry changed to 0.56 A before build.
    approve[0] = B
    seen_same = q.check(refresh=True)
    expect(seen_same["approvedNewer"] and seen_same["marketplace"]["approved"]["line"] == "0.57",
           "#24 same-line 0.57: 0.57 approved commit IS accepted")
    approve[0] = A
    q.check = lambda refresh=False: seen_same
    picked.clear()
    rc, text = said(q.update, {"--approved", "--yes"})
    expect(rc == 1 and picked == [] and "built for Hyprland 0.56, not 0.57" in text,
           "#24 same-line 0.57 revalidation: refuses commit switched to 0.56 before build (%r)" % text)
    q.check = real_q_check
    # Same-line 0.57: unreadable HYPRLAND_VERSION (502) refuses rather than guessing.
    lines_at[A] = "down"
    q.SNAPSHOT_CACHE.unlink(missing_ok=True)
    picked.clear()
    rc, text = said(q.update, {"--approved", "--yes"})
    expect(rc == 1 and picked == [], "#24 same-line 0.57: 502 reading approved line installs nothing (%r)" % text)
    os.environ["HYPRDRIVE_HYPRLAND_VERSION"] = "0.56"

    # ISSUE #7: check() reports dirty checkout live, and --discard-local forwards discard=True.
    dco = home / "checkout-dirty-check"
    _sp.run(["git", "-c", "init.defaultBranch=main", "init", "-q", str(dco)], check=True)
    _sp.run(["git", "-C", str(dco), "remote", "add", "origin", "https://github.com/dragosol/Hyprdrive.git"], check=True)
    (dco / "manifest.json").write_text('{"version": "1.9.70"}')
    _sp.run(["git", "-C", str(dco), "add", "manifest.json"], check=True)
    _sp.run(["git", "-C", str(dco), "-c", "user.name=t", "-c", "user.email=t@t", "commit", "-q", "-m", "init"], check=True)
    dn = load("native", home)
    (state / "install.json").write_text(json.dumps({"version": "1.9.70", "source": str(dco), "hyprland": "0.56"}))
    dn.fetch_json = lambda url, limit=0: {"tag_name": "v1.9.74"}
    r_clean = dn.check(refresh=True)
    expect(not r_clean["dirty"] and r_clean["dirtySource"] is None and r_clean["dirtyFiles"] == [],
           "#7: clean checkout reports dirty=False")
    (dco / "manifest.json").write_text('{"version": "1.9.70-local"}')
    r_dirty = dn.check(refresh=False)  # live even while check cache is fresh
    expect(r_dirty["dirty"] and r_dirty["dirtySource"] == str(dco) and any("manifest.json" in l for l in r_dirty["dirtyFiles"]),
           "#7: dirty checkout reported live even on cached check (%r)" % r_dirty)
    got_discard = []
    dn.install = lambda ref, label, yes, info, rebuild=False, discard=False: got_discard.append((ref, rebuild, discard)) or 0
    dn.update({"--yes", "--discard-local"})
    dn.update({"--rebuild", "--yes", "--discard-local"})
    expect(got_discard == [("v1.9.74", False, True), ("", True, True)],
           "#7: --discard-local forwards discard=True to update and --rebuild (%r)" % got_discard)

    # Qt 6.12 Color qualification & panel update UX regression checks.
    import re as _re
    panel_qml = (ROOT / "ui/HyprdrivePanel.qml").read_text()
    expect("import qs.Commons as Commons" in panel_qml, "Qt 6.12: HyprdrivePanel.qml imports qs.Commons as Commons")
    bare_color = [l.strip() for l in panel_qml.splitlines()
                  if not l.strip().startswith("//") and _re.search(r"(?<![.\w])Color\.", l)]
    expect(bare_color == [], "Qt 6.12: no unqualified Color. in HyprdrivePanel.qml (%r)" % bare_color)
    expect("--discard-local" in panel_qml and "updDirty" in panel_qml and "updApprovedWrongLine" in panel_qml,
           "#7/#24: HyprdrivePanel.qml handles dirty checkout and wrong-line approved build")
    sp_path = ROOT / "ui/settings/SettingsPage.qml"
    if sp_path.is_file():
        sp_qml = sp_path.read_text()
        expect("--discard-local" in sp_qml and "updDirty" in sp_qml and "updApprovedWrongLine" in sp_qml,
               "#7/#24: SettingsPage.qml handles dirty checkout and wrong-line approved build")

    # the terminal
    os.environ["PATH"] = str(home / "bin")
    (home / "bin").mkdir()
    for t in ("kitty",):
        (home / "bin" / t).write_text("#!/bin/sh\n")
        (home / "bin" / t).chmod(0o755)
    os.environ.pop("TERMINAL", None)
    cmd = o.terminal_command(["hyprdrive", "update"])
    expect(cmd and cmd[1:] == ["-e", "hyprdrive", "update"], "a terminal is found and runs the command")
    (home / "bin" / "kitty").unlink()
    expect(o.terminal_command(["x"]) is None, "no terminal: None (the settings open GitHub instead)")

if failed:
    sys.stdout.write(shown.getvalue())
print("update_cli_test: %d checks, %d failed" % (checks, failed))
sys.exit(1 if failed else 0)
