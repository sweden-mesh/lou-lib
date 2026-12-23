#!/usr/bin/env python3
"""Verify every built observer binary is baked for the expected OTA channel.

Observer builds carry four manifest bases (src/helpers/OtaChannel.h), each stored
behind a tag so it can be read back from the binary (plus an ota-compat tag, which a
channel switch reads from the downloaded image before booting it):

  ota-base-native:<url>   the channel the build OTAs from by default
  ota-base-stable:<url>   production, the target of `ota branch prod`
  ota-base-dev:<url>      beta, the target of `ota branch beta`
  ota-base-poll:<url>     repeater polling, the target of `ota branch poll`

Each tag must appear with exactly one value. The named tags must match their
workflow URLs, and the native tag must match the channel named by --expect.

  python3 tools/verify_ota_channel.py --expect prod
  python3 tools/verify_ota_channel.py --expect poll
  python3 tools/verify_ota_channel.py --expect prod --no-compat <image.bin> ...
  python3 tools/verify_ota_channel.py --self-test

Named images are checked instead of out/. --no-compat leaves the ota-compat tag out of
the check: the fork's images carry none, since nothing in their update path reads one
(tools/build-matrix.sh checks each Observer image it builds this way).

With no poll URL (the fork has no polling channel) the poll tag is not checked.

Each lou repository has its own channel (one per lineage): prod is
https://github.com/<repo>/releases/latest/download and beta .../releases/download/beta.
--repo owner/name sets the URLs from the repository; without it they come from the
OTA_MANIFEST_BASE*_URL environment variables, else from LOU_OTA_REPO or GITHUB_REPOSITORY
(the repository a workflow runs in). A --*-url option wins over all of these. So an image
baked for another repository's channel is refused:

  python3 tools/verify_ota_channel.py --repo sweden-mesh/MeshCore-lou-observer --expect prod --no-compat <image.bin>

Stdlib only.
"""
import argparse
import os
import re
import sys

TAG_RE = re.compile(rb"ota-base-(native|stable|dev|poll):([\x21-\x7e]*)\x00")
COMPAT_RE = re.compile(rb"ota-compat:([0-9]+(?:\+[a-z]+)*)\x00")
REPO_RE = re.compile(r"^[A-Za-z0-9_.-]+/[A-Za-z0-9_.-]+$")


def channel_urls(repo):
    """The prod and beta manifest bases of a lou repository (owner/name)."""
    if not REPO_RE.match(repo or ""):
        raise ValueError("repository must be owner/name, not %r" % repo)
    return ("https://github.com/%s/releases/latest/download" % repo,
            "https://github.com/%s/releases/download/beta" % repo)


def resolve_urls(cli, repo, env):
    """(native, stable, dev) for --expect prod/beta: --*-url, else --repo, else the
    OTA_MANIFEST_BASE*_URL environment, else LOU_OTA_REPO or GITHUB_REPOSITORY."""
    keys = ("native", "stable", "dev")
    envs = {k: env.get(v) for k, v in zip(keys, ("OTA_MANIFEST_BASE_URL", "OTA_MANIFEST_BASE_STABLE_URL",
                                                 "OTA_MANIFEST_BASE_DEV_URL"))}
    if not repo and not any(envs.values()):
        repo = env.get("LOU_OTA_REPO") or env.get("GITHUB_REPOSITORY")
    if repo:
        prod, beta = channel_urls(repo)
        base = {"native": None, "stable": prod, "dev": beta}
    else:
        base = envs
    return {k: cli.get(k) or base[k] for k in keys}


def read_tags(data):
    tags = {"native": set(), "stable": set(), "dev": set(), "poll": set()}
    for m in TAG_RE.finditer(data):
        tags[m.group(1).decode()].add(m.group(2).decode())
    return tags


def check(data, expect, native_url, stable_url, dev_url, poll_url=None, compat=True):
    """Return a list of problems with one binary's tags (empty when it passes)."""
    problems = []
    named = {"prod": stable_url, "beta": dev_url}
    if poll_url is not None:
        named["poll"] = poll_url
    if len(set(named.values())) != len(named):
        problems.append("%s URLs must be distinct" % ", ".join(named))
    expected_native = named.get(expect, native_url)
    if expect == "custom" and native_url in named.values():
        problems.append("OTA_MANIFEST_BASE_URL %s is a named channel URL" % native_url)
    if native_url != expected_native:
        problems.append("OTA_MANIFEST_BASE_URL %s is not the %s URL %s"
                        % (native_url, expect, expected_native))
    tags = read_tags(data)
    for name, want in (("native", expected_native), ("stable", stable_url), ("dev", dev_url), ("poll", poll_url)):
        if want is None:
            continue
        found = sorted(tags[name])
        if found != [want]:
            problems.append("ota-base-%s: expected [%s], found %s" % (name, want, found or "nothing"))
    if not compat:
        return problems
    # Without its compat tag a build cannot be the target of a channel switch.
    found = sorted({m.group(1).decode() for m in COMPAT_RE.finditer(data)})
    if len(found) != 1:
        problems.append("ota-compat: expected one value, found %s" % (found or "nothing"))
    return problems


def find_bins(root):
    for name in os.listdir(root):
        if name.endswith(".bin"):
            yield os.path.join(root, name)


def self_test():
    P = "https://h/v"
    B = "https://h/beta/v"
    T = "https://h/poll/v"
    C = "https://other/v"

    def blob(native, stable=P, dev=B, poll=T):
        return (b"\x00junk\x00ota-base-native:%s\x00ota-base-stable:%s"
                b"\x00ota-base-dev:%s\x00ota-base-poll:%s\x00ota-compat:2\x00") % (
                    native.encode(), stable.encode(), dev.encode(), poll.encode())

    cases = [
        ("prod build passes", blob(P), "prod", P, True),
        ("beta build passes", blob(B), "beta", B, True),
        ("poll build passes", blob(T), "poll", T, True),
        ("custom build passes", blob(C), "custom", C, True),
        ("beta build fails prod check", blob(B), "prod", P, False),
        ("prod build fails beta check", blob(P), "beta", B, False),
        ("beta build fails poll check", blob(B), "poll", T, False),
        ("poll build fails custom check", blob(T), "custom", T, False),
        ("missing tags fail", b"\x00https://h/v\x00https://h/beta/v\x00", "prod", P, False),
        ("missing poll tag fails", blob(P).replace(b"ota-base-poll:", b"poll:"), "prod", P, False),
        ("wrong poll URL fails", blob(P, poll=C), "prod", P, False),
        ("wrong dev URL fails", blob(P, dev=C), "prod", P, False),
        ("conflicting native tags fail", blob(P) + blob(B), "prod", P, False),
        ("workflow URL off-channel fails", blob(P), "prod", B, False),
        ("missing compat tag fails", blob(P).replace(b"ota-compat:2", b"ota-compat:"), "prod", P, False),
        ("conflicting compat tags fail", blob(P) + b"ota-compat:2+eth\x00", "prod", P, False),
    ]
    failed = 0
    for name, data, expect, native, ok in cases:
        got = not check(data, expect, native, P, B, T)
        if got != ok:
            failed += 1
            print("FAIL: %s" % name)
    # The fork's release images: the latest full release by default and as prod, the beta
    # release as beta, and no compat tag. Up to lou-20 all three were the one address.
    L = "https://github.com/sweden-mesh/MeshCore-lou/releases/latest/download"
    D = "https://github.com/sweden-mesh/MeshCore-lou/releases/download/beta"
    bare = lambda dev: COMPAT_RE.sub(b"", blob(L, L, dev))
    fork_cases = [
        ("fork image with a beta address passes", bare(D), D, False, True),
        ("fork image with one address for both fails", bare(L), D, False, False),
        ("one address asked for both fails", bare(L), L, False, False),
        ("fork image fails the compat check", bare(D), D, True, False),
    ]
    for name, data, dev, compat, ok in fork_cases:
        got = not check(data, "prod", L, L, dev, compat=compat)
        if got != ok:
            failed += 1
            print("FAIL: %s" % name)
    cases += fork_cases
    # Each lou repository bakes its own channel (L24-32): an image is checked against the
    # repository it runs in, and one baked for another repository is refused.
    def repo_blob(repo):
        prod, beta = channel_urls(repo)
        return COMPAT_RE.sub(b"", blob(prod, prod, beta))
    OBS, GDPR, OLD = ("sweden-mesh/MeshCore-lou-observer", "sweden-mesh/MeshCore-lou-gdpr",
                      "sweden-mesh/MeshCore-lou")
    repo_cases = [
        ("observer image passes for observer", repo_blob(OBS), OBS, True),
        ("gdpr image passes for gdpr", repo_blob(GDPR), GDPR, True),
        ("observer image fails for gdpr", repo_blob(OBS), GDPR, False),
        ("gdpr image fails for observer", repo_blob(GDPR), OBS, False),
        ("old MeshCore-lou image fails for observer", bare(D), OBS, False),
    ]
    for name, data, repo, ok in repo_cases:
        u = resolve_urls({}, repo, {})
        got = not check(data, "prod", u["native"] or u["stable"], u["stable"], u["dev"], compat=False)
        if got != ok:
            failed += 1
            print("FAIL: %s" % name)
    cases += repo_cases
    prod, beta = channel_urls(OBS)
    E = {"OTA_MANIFEST_BASE_URL": "https://e/v", "OTA_MANIFEST_BASE_STABLE_URL": "https://e/v",
         "OTA_MANIFEST_BASE_DEV_URL": "https://e/beta/v"}
    derive_cases = [
        ("derived prod URL", channel_urls(OBS)[0] == "https://github.com/" + OBS + "/releases/latest/download"),
        ("derived beta URL", channel_urls(OBS)[1] == "https://github.com/" + OBS + "/releases/download/beta"),
        ("--repo wins over the URL environment", resolve_urls({}, OBS, E)["stable"] == prod),
        ("URL environment wins over GITHUB_REPOSITORY",
         resolve_urls({}, None, dict(E, GITHUB_REPOSITORY=OBS))["dev"] == "https://e/beta/v"),
        ("GITHUB_REPOSITORY without URLs", resolve_urls({}, None, {"GITHUB_REPOSITORY": GDPR})["dev"]
         == channel_urls(GDPR)[1]),
        ("LOU_OTA_REPO before GITHUB_REPOSITORY",
         resolve_urls({}, None, {"LOU_OTA_REPO": GDPR, "GITHUB_REPOSITORY": OBS})["stable"] == channel_urls(GDPR)[0]),
        ("--stable-url wins over --repo", resolve_urls({"stable": "https://x/v"}, OBS, {})["stable"] == "https://x/v"),
    ]
    for bad in ("", "MeshCore-lou-observer", "a/b/c", "a b/c"):
        try:
            channel_urls(bad)
            derive_cases.append(("refuses repository %r" % bad, False))
        except ValueError:
            derive_cases.append(("refuses repository %r" % bad, True))
    for name, ok in derive_cases:
        if not ok:
            failed += 1
            print("FAIL: %s" % name)
    cases += derive_cases
    print("self-test: %d/%d passed" % (len(cases) - failed, len(cases)))
    return 1 if failed else 0


def main():
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    ap.add_argument("--expect", choices=("prod", "beta", "poll", "custom"))
    ap.add_argument("--bin-dir", default="out")
    ap.add_argument("--repo", help="owner/name: check against this repository's channel")
    ap.add_argument("--native-url")
    ap.add_argument("--stable-url")
    ap.add_argument("--dev-url")
    ap.add_argument("--poll-url", default=os.environ.get("OTA_MANIFEST_BASE_POLL_URL"))
    ap.add_argument("--self-test", action="store_true")
    ap.add_argument("--no-compat", action="store_true", help="do not ask for an ota-compat tag")
    ap.add_argument("bins", nargs="*", help="images to check instead of every .bin in --bin-dir")
    args = ap.parse_args()

    if args.self_test:
        return self_test()
    if not args.expect:
        ap.error("--expect is required")
    try:
        urls = resolve_urls({"native": args.native_url, "stable": args.stable_url, "dev": args.dev_url},
                            args.repo, os.environ)
    except ValueError as e:
        ap.error(str(e))
    args.stable_url, args.dev_url = urls["stable"], urls["dev"]
    # from a repository, the build's own channel is the one --expect names
    args.native_url = urls["native"] or {"prod": urls["stable"], "beta": urls["dev"]}.get(args.expect)
    for opt in ("native_url", "stable_url", "dev_url", "poll_url"):
        if opt == "poll_url" and args.expect != "poll":
            continue   # the fork has no polling channel; its tag is checked only when named
        if not getattr(args, opt):
            ap.error("--%s (or its environment variable) is required" % opt.replace("_", "-"))

    bins = args.bins or (sorted(find_bins(args.bin_dir)) if os.path.isdir(args.bin_dir) else [])
    if not bins:
        print("ERROR: no .bin files in %s" % args.bin_dir, file=sys.stderr)
        return 1
    bad = 0
    for path in bins:
        with open(path, "rb") as f:
            problems = check(f.read(), args.expect, args.native_url, args.stable_url, args.dev_url,
                             args.poll_url, not args.no_compat)
        for p in problems:
            print("ERROR: %s: %s" % (path, p), file=sys.stderr)
        bad += bool(problems)
    if bad:
        print("ERROR: %d of %d builds are not baked for %s" % (bad, len(bins), args.expect), file=sys.stderr)
        return 1
    print("OK: %d builds default to %s (%s) and carry all named channels" % (len(bins), args.expect, args.native_url))
    return 0


if __name__ == "__main__":
    sys.exit(main())
