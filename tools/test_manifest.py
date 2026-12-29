#!/usr/bin/env python3
"""Tests of tools/manifest.py and tools/release-candidate.sh: the manifests of a release,
the alias manifests of an Observer board's full image, and the candidate check. Every key
here is made for the test; the fixtures under test/data are signed with the host suites'
test key (seed 40..5f), which test_ota_verify verifies them with on the node's side.

    python3 tools/test_manifest.py          (needs pycryptodome, as signing does)
    UPDATE_FIXTURES=1 python3 tools/test_manifest.py   after a deliberate change of format
"""
import hashlib
import json
import os
import shutil
import subprocess
import sys
import tempfile
import unittest

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
sys.path.insert(0, os.path.join(ROOT, "tools"))
import manifest  # noqa: E402

ENV = "Heltec_v3_repeater_observer_mqtt"
HASH = "1a2b3c4d"
BASE_URL = "https://github.com/sweden-mesh/MeshCore-lou/releases/download/v1.18.0-lou-21"
TEST_SEED = bytes(range(0x40, 0x60)).hex()
TEST_PUB = "2543B92FF1095511476ADC8369DB6DDC933665A11978DDA1404EE1066CA9559D"
FIXTURE_IMAGE = b"a firmware image, lou-21 arrc\n"
REPO = "sweden-mesh/MeshCore-lou-observer"
OTHER = "sweden-mesh/MeshCore-lou-gdpr"


def channel_tags(repo):
    """The OTA channel tags an Observer image built for repo carries (OtaChannel.h)."""
    prod = f"https://github.com/{repo}/releases/latest/download"
    return (f"ota-base-native:{prod}\0ota-base-stable:{prod}\0"
            f"ota-base-dev:https://github.com/{repo}/releases/download/beta\0").encode()


def run(*args, ok=True):
    r = subprocess.run([sys.executable, os.path.join(ROOT, "tools", "manifest.py"), *args],
                       capture_output=True, text=True)
    if ok and r.returncode != 0:
        raise AssertionError(f"manifest.py {' '.join(args)}: {r.stdout}{r.stderr}")
    return r


def text(path):
    with open(path, encoding="utf-8") as f:
        return f.read()


def load(path):
    return json.loads(text(path))


class Case(unittest.TestCase):
    def setUp(self):
        self.tmp = tempfile.TemporaryDirectory()
        self.d = self.tmp.name
        self.key = os.path.join(self.d, "test.key")
        run("--keygen", self.key)
        self.pub = run("--pubkey", self.key).stdout.strip()

    def tearDown(self):
        self.tmp.cleanup()

    def path(self, name):
        return os.path.join(self.d, name)

    def image(self, features, env=ENV, where=None, rev="lou-21", repo=REPO):
        """An image file as build.sh names it; it carries the key, as a real one does, and an
        Observer image the OTA channel of repo."""
        name = f"{env}-esp32s3-v1.18.0-{rev}-{features}-{HASH}.bin"
        with open(os.path.join(where or self.d, name), "wb") as f:
            f.write(f"image {env} {features} {self.pub}\n".encode())
            if env.endswith("_observer_mqtt"):
                f.write(channel_tags(repo))
        return name

    def unsigned(self, features, env=ENV, where=None):
        where = where or self.d
        name = self.image(features, env, where)
        out = os.path.join(where, f"{env}-{features}.unsigned.json")
        run("unsigned", os.path.join(where, name), f"{env}-{features}", features,
            name[len(env) + 1:-len(".bin")], "v1.18.0", "0", self.path("no.partsig"), out)
        return name, out

    def signed(self, unsigned_json, image, out):
        run("sign", unsigned_json, self.path(image), f"{BASE_URL}/{image}", self.key, self.path(out))
        return self.path(out)


class Alias(Case):
    def test_an_alias_takes_the_full_images_version_file_and_hash(self):
        image, full = self.unsigned("arrc")
        out = self.path(f"{ENV}-ar.unsigned.json")
        run("alias", full, "ar", out)
        a, m = load(out), load(full)
        self.assertEqual((a["variant"], a["features"], a["aliasOf"]), (f"{ENV}-ar", "ar", f"{ENV}-arrc"))
        for field in ("version", "baseVersion", "build", "fileName", "sha256", "partSig"):
            self.assertEqual(a[field], m[field])
        self.assertIn("-lou-21-arrc-", a["version"])
        self.assertNotIn("aliasOf", m)

    def test_an_alias_is_signed_over_its_own_names_and_verifies(self):
        from Crypto.Signature import eddsa
        image, full = self.unsigned("arrc")
        for old in ("ar", "rc"):
            run("alias", full, old, self.path(f"{ENV}-{old}.unsigned.json"))
            out = self.signed(self.path(f"{ENV}-{old}.unsigned.json"), image, f"{ENV}-{old}.json")
            self.assertEqual(run("verify", out, self.pub).returncode, 0)
            a = load(out)
            self.assertEqual(a["file"], f"{BASE_URL}/{image}")
            v = eddsa.new(eddsa.import_public_key(bytes.fromhex(self.pub)), "rfc8032")
            v.verify(f"{a['sha256']}|{a['version']}|{a['file']}".encode(), bytes.fromhex(a["sig"]))
            v.verify(f"{a['sha256']}|{a['version']}|{a['file']}|{ENV}-{old}|{old}".encode(),
                     bytes.fromhex(a["sig2"]))
        # The full image's own sig2 is not the alias's: the names are under the signature.
        own = load(self.signed(full, image, f"{ENV}-arrc.json"))
        self.assertNotEqual(own["sig2"], a["sig2"])
        self.assertEqual(own["sig"], a["sig"])

    def test_an_alias_of_anything_but_an_arrc_image_is_refused(self):
        _, ar = self.unsigned("ar")
        r = run("alias", ar, "rc", self.path("x.json"), ok=False)
        self.assertNotEqual(r.returncode, 0)
        self.assertFalse(os.path.exists(self.path("x.json")))
        # Written by hand, then: neither signed nor accepted once signed by other means.
        image = self.image("ar")
        m = dict(load(ar), variant=f"{ENV}-rc", features="rc", aliasOf=f"{ENV}-arrc")
        manifest.write(self.path("hand.unsigned.json"), m)
        r = run("sign", self.path("hand.unsigned.json"), self.path(image), f"{BASE_URL}/{image}",
                self.key, self.path("hand.json"), ok=False)
        self.assertIn("is not one", r.stderr)
        self.assertFalse(os.path.exists(self.path("hand.json")))

    def test_an_alias_for_arrc_itself_or_another_combination_is_refused(self):
        _, full = self.unsigned("arrc")
        for features in ("arrc", "as", "asar", "nope"):
            self.assertNotEqual(run("alias", full, features, self.path("x.json"), ok=False).returncode, 0)
        self.assertEqual(manifest.check_names(f"{ENV}-arrc", "arrc", "esp32s3-v1.18.0-lou-21-arrc-1a2b3c4d",
                                              f"{ENV}-arrc"), "an alias of arrc is for ar or rc, not arrc")

    def test_an_alias_for_a_core_image_is_refused(self):
        image, full = self.unsigned("arrc", env="RAK_4631_repeater")
        r = run("alias", full, "ar", self.path("x.json"), ok=False)
        self.assertIn("not an Observer image", r.stderr)
        m = dict(load(full), variant="RAK_4631_repeater-ar", features="ar", aliasOf="RAK_4631_repeater-arrc")
        manifest.write(self.path("hand.unsigned.json"), m)
        r = run("sign", self.path("hand.unsigned.json"), self.path(image), f"{BASE_URL}/{image}",
                self.key, self.path("hand.json"), ok=False)
        self.assertIn("not an Observer image", r.stderr)

    def test_an_alias_must_name_the_full_image_of_its_own_board(self):
        self.assertIsNone(manifest.check_names(f"{ENV}-ar", "ar", "esp32s3-v1.18.0-lou-21-arrc-1a2b3c4d",
                                               f"{ENV}-arrc"))
        self.assertIsNotNone(manifest.check_names(f"{ENV}-ar", "ar", "esp32s3-v1.18.0-lou-21-arrc-1a2b3c4d",
                                                  "heltec_v4_repeater_observer_mqtt-arrc"))
        self.assertIsNotNone(manifest.check_names(f"{ENV}-ar", "ar", "esp32s3-v1.18.0-lou-21-arrc-1a2b3c4d", ""))

    def test_the_mark_cannot_be_taken_off_or_put_on_after_signing(self):
        image, full = self.unsigned("arrc")
        run("alias", full, "ar", self.path(f"{ENV}-ar.unsigned.json"))
        a = load(self.signed(self.path(f"{ENV}-ar.unsigned.json"), image, f"{ENV}-ar.json"))
        del a["aliasOf"]
        manifest.write(self.path("stripped.json"), a)
        self.assertEqual(run("verify", self.path("stripped.json"), self.pub, ok=False).returncode, 1)
        own = dict(load(self.signed(full, image, f"{ENV}-arrc.json")), aliasOf=f"{ENV}-arrc")
        manifest.write(self.path("marked.json"), own)
        self.assertEqual(run("verify", self.path("marked.json"), self.pub, ok=False).returncode, 1)


class Lou22(Case):
    """From lou-22 the full image is asarrc, and its aliases also reach the board's arrc nodes."""

    def image(self, features, env=ENV, where=None, rev="lou-22"):
        return super().image(features, env, where, rev)

    def test_the_asarrc_image_is_aliased_for_ar_rc_and_arrc(self):
        image, full = self.unsigned("asarrc")
        for old in ("ar", "rc", "arrc"):
            out = self.path(f"{ENV}-{old}.unsigned.json")
            run("alias", full, old, out)
            a = load(out)
            self.assertEqual((a["variant"], a["features"], a["aliasOf"]), (f"{ENV}-{old}", old, f"{ENV}-asarrc"))
            self.assertIn("-lou-22-asarrc-", a["version"])
            signed = self.signed(out, image, f"{ENV}-{old}.json")
            self.assertEqual(run("verify", signed, self.pub).returncode, 0)

    def test_an_alias_of_asarrc_for_itself_or_another_combination_is_refused(self):
        _, full = self.unsigned("asarrc")
        for features in ("asarrc", "as", "asar", "asrc", "base"):
            self.assertNotEqual(run("alias", full, features, self.path("x.json"), ok=False).returncode, 0)
        self.assertIsNotNone(manifest.check_names(f"{ENV}-arrc", "arrc", "esp32s3-v1.18.0-lou-22-asarrc-1a2b3c4d",
                                                  f"{ENV}-arrc"))
        self.assertIsNone(manifest.check_names(f"{ENV}-arrc", "arrc", "esp32s3-v1.18.0-lou-22-asarrc-1a2b3c4d",
                                               f"{ENV}-asarrc"))

    def test_a_base_image_is_an_alias_of_nothing_and_has_none(self):
        # the letters of 'base' are no features: it is offered to base nodes and to no other
        _, base = self.unsigned("base")
        for features in ("ar", "rc", "arrc", "asarrc", "base"):
            self.assertNotEqual(run("alias", base, features, self.path("x.json"), ok=False).returncode, 0)
        for older in manifest.ALIASES_OF.values():
            self.assertNotIn("base", older)
        self.assertIsNotNone(manifest.check_names(f"{ENV}-base", "base", "esp32s3-v1.19.0-lou-25-asarrc-1a2b3c4d",
                                                  f"{ENV}-asarrc"))

    def candidate_with(self, name, images):
        cand = self.path(name)
        os.mkdir(cand)
        for env, combos in images.items():
            for features in combos:
                if not env.endswith("_observer_mqtt"):
                    self.image(features, env, cand)      # a core image has no manifest
                    continue
                _, m = self.unsigned(features, env=env, where=cand)
                if features == "asarrc":
                    for old in ("ar", "rc", "arrc"):
                        run("alias", m, old, os.path.join(cand, f"{env}-{old}.unsigned.json"))
        r = run("candidate", cand, ok=False)
        return r.returncode, r.stdout.strip()

    def test_every_observer_board_has_the_same_images_or_the_candidate_is_refused(self):
        a, b, both = "A_repeater_observer_mqtt", "B_repeater_observer_mqtt", ("base", "asarrc")
        self.assertEqual(self.candidate_with("both", {a: both, b: both}), (0, ""))
        self.assertEqual(self.candidate_with("without", {a: ("asarrc",), b: ("asarrc",)}), (0, ""))   # before lou-25
        for i, (images, missing) in enumerate([
                ({a: both, b: ("asarrc",)}, f"{b}: no base image"),
                ({a: both, b: ("base",)}, f"{b}: no asarrc image"),
                ({a: ("base",), b: ("base",)}, f"{a}: no asarrc image"),
                ({a: ("base",)}, f"{a}: no asarrc image")]):
            code, said = self.candidate_with(f"part{i}", images)
            self.assertEqual(code, 1, images)
            self.assertIn(missing, said)
        # a core image beside them has no such rule here: board_images.py check has its table
        self.assertEqual(self.candidate_with("core", {a: both, "RAK_4631_repeater": ("asarrc",)})[0], 0)

    def test_an_asarrc_image_that_leaves_arrc_nodes_without_a_manifest_is_refused(self):
        cand = self.path("candidate-lou-22")
        os.mkdir(cand)
        _, full = self.unsigned("asarrc", where=cand)
        for old in ("ar", "rc"):
            run("alias", full, old, os.path.join(cand, f"{ENV}-{old}.unsigned.json"))
        r = subprocess.run([sys.executable, os.path.join(ROOT, "tools", "manifest.py"), "candidate", cand],
                           capture_output=True, text=True)
        self.assertEqual(r.returncode, 1)
        self.assertIn("nothing is offered to its arrc nodes", r.stdout)


class Real(Case):
    def test_a_real_ar_manifest_of_an_observer_image_still_verifies(self):
        image, ar = self.unsigned("ar")
        out = self.signed(ar, image, f"{ENV}-ar.json")
        self.assertEqual(run("verify", out, self.pub).returncode, 0)
        self.assertNotIn("aliasOf", load(out))
        # and the one an old release holds
        old = os.path.join(ROOT, "test", "data", "manifest-lou-14-example.json")
        self.assertEqual(run("verify", old, TEST_PUB).returncode, 0)

    def test_a_real_manifest_whose_version_names_other_features_is_refused(self):
        name = self.image("arrc")
        r = run("unsigned", self.path(name), f"{ENV}-ar", "ar", name[len(ENV) + 1:-4], "v1.18.0", "0",
                self.path("no.partsig"), self.path("x.json"), ok=False)
        self.assertIn("does not name the features ar", r.stderr)

    def test_the_fixtures_are_what_manifest_py_writes(self):
        """test/data/manifest-lou-21-*.json, which test_ota_verify reads: made again with the
        host suites' test key and compared whole (Ed25519 signs the same bytes the same way)."""
        key = self.path("suite.key")
        with open(key, "w") as f:
            f.write(TEST_SEED + "\n")
        self.assertEqual(run("--pubkey", key).stdout.strip(), TEST_PUB)
        name = f"{ENV}-esp32s3-v1.18.0-lou-21-arrc-{HASH}.bin"
        with open(self.path(name), "wb") as f:
            f.write(FIXTURE_IMAGE)
        full = self.path(f"{ENV}-arrc.unsigned.json")
        run("unsigned", self.path(name), f"{ENV}-arrc", "arrc", name[len(ENV) + 1:-4], "v1.18.0", "0",
            self.path("no.partsig"), full)
        run("alias", full, "ar", self.path(f"{ENV}-ar.unsigned.json"))
        for variant, fixture in ((f"{ENV}-arrc", "manifest-lou-21-example-arrc.json"),
                                 (f"{ENV}-ar", "manifest-lou-21-example-alias-ar.json")):
            run("sign", self.path(f"{variant}.unsigned.json"), self.path(name), f"{BASE_URL}/{name}", key,
                self.path(fixture))
            committed = os.path.join(ROOT, "test", "data", fixture)
            if os.environ.get("UPDATE_FIXTURES"):
                with open(committed, "w") as f:
                    f.write(text(self.path(fixture)))
            self.assertEqual(text(committed), text(self.path(fixture)))
            self.assertEqual(run("verify", committed, TEST_PUB).returncode, 0)


class Release(Case):
    """release-candidate.sh on a candidate as build-matrix.sh leaves one; nothing is uploaded."""

    def candidate(self, aliases=("ar", "rc")):
        cand = self.path("candidate-lou-21")
        os.mkdir(cand)
        _, full = self.unsigned("arrc", where=cand)
        for old in aliases:
            run("alias", full, old, os.path.join(cand, f"{ENV}-{old}.unsigned.json"))
        for features in ("ar", "rc", "arrc"):
            self.image(features, env="RAK_4631_repeater", where=cand)
        self.sums(cand)
        return cand

    def sums(self, cand):
        if os.path.exists(os.path.join(cand, "SHA256SUMS")):
            os.remove(os.path.join(cand, "SHA256SUMS"))
        names = sorted(os.listdir(cand))
        with open(os.path.join(cand, "SHA256SUMS"), "w") as f:
            subprocess.run(["sha256sum", *names], cwd=cand, stdout=f, check=True)

    def release(self, cand, *repo, **env):
        """repo: the -r arguments (default -r REPO); env: what the caller's environment holds
        (no repository at all unless given)."""
        clean = {k: v for k, v in os.environ.items() if k not in ("LOU_OTA_REPO", "GITHUB_REPOSITORY", "LOU_BASE")}
        return subprocess.run(
            ["bash", os.path.join(ROOT, "tools", "release-candidate.sh"), "-c", cand, "-t", "v1.18.0-lou-21",
             "-k", self.key, "-o", self.path("release"), *(repo if repo or env else ("-r", REPO))],
            capture_output=True, text=True, env=dict(clean, PYTHON=sys.executable, **env))

    def test_one_observer_image_is_released_with_three_manifests(self):
        r = self.release(self.candidate())
        self.assertEqual(r.returncode, 0, r.stdout + r.stderr)
        self.assertIn("3 signed manifests, 2 of them aliases", r.stdout)
        out = self.path("release")
        image = f"{ENV}-esp32s3-v1.18.0-lou-21-arrc-{HASH}.bin"
        for features in ("ar", "rc", "arrc"):
            m = load(os.path.join(out, f"{ENV}-{features}.json"))
            self.assertEqual(run("verify", os.path.join(out, f"{ENV}-{features}.json"), self.pub).returncode, 0)
            self.assertEqual((m["fileName"], m["features"]), (image, features))
        self.assertEqual(sorted(n for n in os.listdir(out) if n.endswith(".json")),
                         [f"{ENV}-ar.json", f"{ENV}-arrc.json", f"{ENV}-rc.json",
                          "firmware-combinations.json", "firmware-index.json"])
        index = os.path.join(out, "firmware-index.json")
        self.assertEqual(run("verify-index", index, self.pub).returncode, 0)
        self.assertEqual((load(index)["repo"], load(index)["lineage"]), (REPO, "observer"))
        self.assertIn(f"https://github.com/{REPO}/releases/download/v1.18.0-lou-21/{image}",
                      load(os.path.join(out, f"{ENV}-arrc.json"))["file"])
        rows = {r["file"]: r for r in load(index)["images"]}
        self.assertEqual(rows[image]["manifest"], f"{ENV}-arrc.json")
        self.assertEqual(rows[image]["manifests"], [f"{ENV}-arrc.json", f"{ENV}-ar.json", f"{ENV}-rc.json"])
        core = rows[f"RAK_4631_repeater-esp32s3-v1.18.0-lou-21-ar-{HASH}.bin"]
        self.assertEqual((core["manifest"], core["manifests"]), (None, []))
        # a changed list is a changed index: the signature covers it
        doc = load(index)
        doc["images"][0]["manifests"] = ["other.json"]
        manifest.write(self.path("edited.json"), doc)
        self.assertEqual(run("verify-index", self.path("edited.json"), self.pub, ok=False).returncode, 1)

    def test_an_arrc_image_that_leaves_ar_or_rc_nodes_without_a_manifest_is_refused(self):
        r = self.release(self.candidate(aliases=("ar",)))
        self.assertEqual(r.returncode, 1)
        self.assertIn("nothing is offered to its rc nodes", r.stderr)
        self.assertFalse(os.path.exists(self.path("release")))

    def test_all_three_images_of_a_board_need_no_alias(self):
        cand = self.candidate(aliases=())
        for features in ("ar", "rc"):
            self.unsigned(features, where=cand)
        self.sums(cand)
        r = self.release(cand)
        self.assertEqual(r.returncode, 0, r.stdout + r.stderr)
        self.assertIn("3 signed manifests, 0 of them aliases", r.stdout)

    def test_a_second_manifest_of_its_own_or_a_misnamed_one_is_refused(self):
        cand = self.candidate()
        m = load(os.path.join(cand, f"{ENV}-arrc.unsigned.json"))
        manifest.write(os.path.join(cand, f"{ENV}-copy.unsigned.json"), m)
        self.sums(cand)
        r = self.release(cand)
        self.assertEqual(r.returncode, 1)
        self.assertIn("not the variant it is named for", r.stderr)
        self.assertIn("has 2 manifests of its own", r.stderr)

    def test_a_core_image_has_no_manifest_and_no_alias(self):
        cand = self.candidate()
        name = f"RAK_4631_repeater-esp32s3-v1.18.0-lou-21-arrc-{HASH}.bin"
        m = dict(load(os.path.join(cand, f"{ENV}-ar.unsigned.json")), variant="RAK_4631_repeater-ar",
                 aliasOf="RAK_4631_repeater-arrc", fileName=name,
                 sha256=hashlib.sha256(f"image RAK_4631_repeater arrc {self.pub}\n".encode()).hexdigest())
        manifest.write(os.path.join(cand, "RAK_4631_repeater-ar.unsigned.json"), m)
        self.sums(cand)
        r = self.release(cand)
        self.assertEqual(r.returncode, 1)
        self.assertIn("not an Observer image", r.stderr)

    def test_a_candidate_of_core_images_alone_is_released(self):
        cand = self.path("candidate-lou-21")
        os.mkdir(cand)
        self.image("ar", env="RAK_4631_repeater", where=cand)
        self.sums(cand)
        r = self.release(cand)
        self.assertEqual(r.returncode, 0, r.stdout + r.stderr)
        self.assertIn("0 signed manifests, 0 of them aliases", r.stdout)


    def test_an_image_baked_for_another_repositorys_channel_is_refused(self):
        r = self.release(self.candidate(), "-r", OTHER)
        self.assertEqual(r.returncode, 1, r.stdout + r.stderr)
        self.assertIn(f"baked for another OTA channel than {OTHER}'s", r.stderr)
        self.assertIn(f"expected [https://github.com/{OTHER}/releases/latest/download]", r.stderr)
        self.assertFalse(os.path.exists(self.path("release")))

    def test_an_observer_image_with_no_channel_or_another_in_its_merged_image_is_refused(self):
        for case in ("no tags", "merged"):
            with self.subTest(case):
                self.tearDown()
                self.setUp()
                cand = self.candidate()
                image = os.path.join(cand, f"{ENV}-esp32s3-v1.18.0-lou-21-arrc-{HASH}.bin")
                if case == "no tags":
                    with open(image, "wb") as f:
                        f.write(f"image {self.pub}\n".encode())
                else:
                    with open(image.replace(".bin", "-merged.bin"), "wb") as f:
                        f.write(b"boot" + channel_tags(OTHER))
                self.sums(cand)
                r = self.release(cand)
                self.assertEqual(r.returncode, 1, r.stdout + r.stderr)
                self.assertIn("baked for another OTA channel", r.stderr)

    def test_a_core_image_that_carries_a_channel_is_checked_too(self):
        cand = self.path("candidate-lou-21")
        os.mkdir(cand)
        name = self.image("ar", env="RAK_4631_repeater", where=cand)
        with open(os.path.join(cand, name), "ab") as f:
            f.write(channel_tags(REPO))
        self.sums(cand)
        r = self.release(cand, "-r", "sweden-mesh/MeshCore-lou-core")
        self.assertEqual(r.returncode, 1, r.stdout + r.stderr)
        self.assertIn("baked for another OTA channel", r.stderr)

    def test_the_repository_is_the_callers(self):
        """-r, else LOU_OTA_REPO, else GITHUB_REPOSITORY, else the LOU_OTA_REPO the base's
        build.sh bakes; with none of them (core's build.sh names none) it asks for -r."""
        for env, code in (({"GITHUB_REPOSITORY": REPO}, 0), ({"LOU_OTA_REPO": REPO}, 0), ({"LOU_BASE": "obs"}, 0),
                          ({"GITHUB_REPOSITORY": OTHER}, 1), ({"LOU_BASE": "obs", "GITHUB_REPOSITORY": OTHER}, 1),
                          ({"LOU_OTA_REPO": REPO, "GITHUB_REPOSITORY": OTHER}, 0), ({"LOU_BASE": "core"}, 2)):
            with self.subTest(env):
                self.tearDown()
                self.setUp()
                if "LOU_BASE" in env:   # a base directory with its build.sh
                    base = self.path(env["LOU_BASE"])
                    os.mkdir(base)
                    with open(os.path.join(base, "build.sh"), "w") as f:
                        f.write('  LOU_OTA_REPO="${LOU_OTA_REPO:-%s}"\n' % REPO if env["LOU_BASE"] == "obs" else "true\n")
                    env = dict(env, LOU_BASE=base)
                r = self.release(self.candidate(), **env)
                self.assertEqual(r.returncode, code, r.stdout + r.stderr)
                if code == 0:
                    self.assertIn(f"to {REPO}:", r.stdout)
                    self.assertEqual(load(self.path("release/firmware-index.json"))["repo"], REPO)
                if code == 2:
                    self.assertIn("give -r owner/name", r.stderr)
        r = self.release(self.path("candidate-lou-21"), "-r", "no/such/repo")
        self.assertEqual(r.returncode, 2, r.stdout + r.stderr)
        self.assertIn("must be owner/name", r.stderr)

POINTER_TAG = "v1.18.0-lou-24"
LONG_ENV = "heltec_rc32_without_display_repeater_observer_mqtt"   # the longest Observer env at lou-24
POINTER_FIXTURES = (("asarrc", "pointer-lou-24-example-asarrc.json"), ("ar", "pointer-lou-24-example-alias-ar.json"))


class Pointer(Case):
    """manifest.py pointer: the old channel's copy of a MeshCore-lou-observer release's manifests."""

    def setUp(self):
        super().setUp()
        self.rel = self.path("release")
        self.out = self.path("pointer")
        self.old = self.path("old.txt")
        with open(self.old, "w") as f:
            f.write("# test\nrelease v1.18.0-lou-23rc2\nrelease beta\n")
            f.write("".join(f"{ENV}-{x}.json\n" for x in ("ar", "rc", "arrc", "asarrc")))

    def release(self, rev="lou-24", url=None, env=ENV, key=None, repo=REPO):
        """A signed release as release-candidate.sh leaves one: the asarrc image, its manifest and
        its three aliases, the merged image, firmware-index.json and SHA256SUMS."""
        os.makedirs(self.rel, exist_ok=True)
        name = self.image("asarrc", env=env, where=self.rel, rev=rev, repo=repo)
        tag = f"v1.18.0-{rev}"
        full = os.path.join(self.rel, f"{env}-asarrc.unsigned.json")
        run("unsigned", os.path.join(self.rel, name), f"{env}-asarrc", "asarrc", name[len(env) + 1:-4],
            "v1.18.0", "0", self.path("no.partsig"), full)
        for old in ALIAS_OLD:
            run("alias", full, old, os.path.join(self.rel, f"{env}-{old}.unsigned.json"))
        for x in ("asarrc",) + ALIAS_OLD:
            u = os.path.join(self.rel, f"{env}-{x}.unsigned.json")
            run("sign", u, os.path.join(self.rel, name),
                url or f"https://github.com/{REPO}/releases/download/{tag}/{name}", key or self.key,
                os.path.join(self.rel, f"{env}-{x}.json"))
            os.remove(u)
        with open(os.path.join(self.rel, name.replace(".bin", "-merged.bin")), "wb") as f:
            f.write(b"merged")
        run("index", self.rel, tag, f"https://github.com/{REPO}/releases/download/{tag}", key or self.key, REPO)
        with open(os.path.join(self.rel, "SHA256SUMS"), "w") as f:
            f.write("not read\n")
        return name

    def pointer(self, *extra, ok=True):
        return run("pointer", self.rel, self.out, self.pub, "--old", self.old, *extra, ok=ok)

    def refused(self, r, why):
        self.assertEqual(r.returncode, 1, r.stdout + r.stderr)
        self.assertIn(why, r.stdout)
        self.assertIn("REFUSED", r.stdout)
        self.assertFalse(os.path.exists(self.out))

    def edit(self, name, **fields):
        p = os.path.join(self.rel, name)
        manifest.write(p, dict(load(p), **fields))

    def test_a_good_set_is_copied_byte_for_byte_and_nothing_else(self):
        self.release()
        r = self.pointer()
        jsons = [n for n in os.listdir(self.rel) if n.endswith(".json") and n != "firmware-index.json"]
        self.assertEqual(len(jsons), 4)
        self.assertEqual(sorted(os.listdir(self.out)), sorted(jsons))   # ls out | grep -c json, and nothing else
        for n in jsons:
            with open(os.path.join(self.rel, n), "rb") as a, open(os.path.join(self.out, n), "rb") as b:
                self.assertEqual(a.read(), b.read())
            self.assertEqual(run("verify", os.path.join(self.out, n), self.pub).returncode, 0)
        self.assertIn("4 pointer manifests (3 aliases)", r.stdout)
        self.assertIn(f"not run: gh release create {POINTER_TAG} -R sweden-mesh/MeshCore-lou ", r.stdout)
        self.assertIn("--latest", r.stdout)

    def test_a_candidate_or_a_test_tag_is_printed_as_a_pre_release(self):
        self.release(rev="lou-24rc1")
        self.assertIn("--prerelease", self.pointer().stdout)
        self.tearDown()
        self.setUp()
        self.release()
        r = self.pointer("--tag", "pointer-test")
        self.assertIn("gh release create pointer-test ", r.stdout)
        self.assertIn("--prerelease", r.stdout)

    def test_a_tampered_file_is_refused(self):
        name = self.release()
        self.edit(f"{ENV}-ar.json", file=f"https://github.com/{REPO}/releases/download/v1.18.0-lou-25/{name}")
        self.refused(self.pointer(ok=False), f"{ENV}-ar.json: sig and sig2 are not both the release key's")

    def test_an_unsigned_manifest_or_another_keys_is_refused(self):
        self.release()
        p = os.path.join(self.rel, f"{ENV}-rc.json")
        m = load(p)
        del m["sig"], m["sig2"]
        manifest.write(p, m)
        self.refused(self.pointer(ok=False), f"{ENV}-rc.json: sig and sig2 are not both")
        self.tearDown()
        self.setUp()
        other = self.path("other.key")
        run("--keygen", other)
        self.release(key=other)
        self.refused(self.pointer(ok=False), f"{ENV}-asarrc.json: sig and sig2 are not both")

    def test_either_signature_alone_wrong_is_refused(self):
        for field in ("sig", "sig2"):
            with self.subTest(field):
                self.tearDown()
                self.setUp()
                self.release()
                self.edit(f"{ENV}-arrc.json", **{field: load(os.path.join(self.rel, f"{ENV}-ar.json"))["sig2"]})
                self.refused(self.pointer(ok=False), f"{ENV}-arrc.json: sig and sig2 are not both")

    def test_a_manifest_naming_another_repository_is_refused(self):
        for repo in ("sweden-mesh/MeshCore-lou", OTHER, "the-louie/MeshCore-observer"):
            with self.subTest(repo):
                self.tearDown()
                self.setUp()
                name = f"{ENV}-esp32s3-v1.18.0-lou-24-asarrc-{HASH}.bin"
                self.release(url=f"https://github.com/{repo}/releases/download/{POINTER_TAG}/{name}")
                self.refused(self.pointer(ok=False), f"is not a release download of {REPO}")

    def test_a_file_under_the_moving_beta_tag_is_refused(self):
        name = f"{ENV}-esp32s3-v1.18.0-lou-24-asarrc-{HASH}.bin"
        self.release(url=f"https://github.com/{REPO}/releases/download/beta/{name}")
        self.refused(self.pointer(ok=False), "under the tag beta, not a versioned one")

    def test_a_missing_old_manifest_name_is_refused(self):
        self.release()
        os.remove(os.path.join(self.rel, f"{ENV}-rc.json"))
        self.refused(self.pointer(ok=False), f"{ENV}-rc.json: an old node polls it")
        self.tearDown()
        self.setUp()
        self.release()
        with open(self.old, "a") as f:
            f.write("heltec_v4_repeater_observer_mqtt-ar.json\n")
        self.refused(self.pointer(ok=False), "heltec_v4_repeater_observer_mqtt-ar.json: an old node polls it")

    def test_a_manifest_not_named_for_its_variant_is_refused(self):
        self.release()
        os.rename(os.path.join(self.rel, f"{ENV}-rc.json"), os.path.join(self.rel, f"{ENV}-as.json"))
        r = self.pointer(ok=False)
        self.refused(r, f"{ENV}-as.json is for {ENV}-rc")

    def test_a_downgrade_or_the_same_revision_is_refused(self):
        for rev in ("lou-23", "lou-22", "lou-23rc3"):
            with self.subTest(rev):
                self.tearDown()
                self.setUp()
                self.release(rev=rev)
                self.refused(self.pointer(ok=False), "is not above the old channel's lou-23: a downgrade")

    def test_an_image_that_does_not_verify_is_refused(self):
        for case, why in (("bytes", "the image's sha256 is not the one its manifests sign"),
                          ("channel", f"not baked for {REPO}'s prod channel"),
                          ("key", "the image does not carry the release key"),
                          ("missing", "not in ")):
            with self.subTest(case):
                self.tearDown()
                self.setUp()
                name = self.release()
                path = os.path.join(self.rel, name)
                data = open(path, "rb").read()
                if case == "bytes":
                    data += b"x"
                elif case == "channel":
                    data = data.replace(REPO.encode(), OTHER.encode())
                elif case == "key":
                    data = data.replace(self.pub.encode(), b"0" * 64)
                if case == "missing":
                    os.remove(path)
                else:
                    with open(path, "wb") as f:
                        f.write(data)
                self.refused(self.pointer(ok=False), f"{name}: {why}")

    def test_an_image_baked_for_another_channel_is_refused_even_when_its_hash_is_signed(self):
        self.release(repo=OTHER)
        self.refused(self.pointer(ok=False), f"not baked for {REPO}'s prod channel")

    def test_a_field_an_old_node_would_cut_is_refused(self):
        env = "X" * 100 + "_observer_mqtt"
        with open(self.old, "w") as f:
            f.write("release v1.18.0-lou-23rc2\n" + "".join(f"{env}-{x}.json\n" for x in ("ar", "asarrc")))
        self.release(env=env)
        r = self.pointer(ok=False)
        self.refused(r, "no file, or longer than the 199 characters an old node reads")
        self.assertIn("no variant, or longer than the 95 characters", r.stdout)

    def test_online_downloads_each_image_once_and_checks_it(self):
        name = self.release()
        good = open(os.path.join(self.rel, name), "rb").read()
        os.remove(os.path.join(self.rel, name))
        got = []
        real = manifest.fetch
        try:
            for served, code in ((good, 0), (good + b"x", 1)):
                with self.subTest(code):
                    manifest.fetch = lambda url, b=served: got.append(url) or b
                    import contextlib
                    import io
                    with contextlib.redirect_stdout(io.StringIO()) as o:
                        self.assertEqual(manifest.pointer(self.rel, self.out, self.pub, self.old, online=True), code)
                    self.assertIn("checked online" if code == 0 else "REFUSED", o.getvalue())
                    shutil.rmtree(self.out, ignore_errors=True)
        finally:
            manifest.fetch = real
        self.assertEqual(got, [f"https://github.com/{REPO}/releases/download/{POINTER_TAG}/{name}"] * 2)

    def test_an_out_dir_with_files_in_it_is_refused(self):
        self.release()
        os.mkdir(self.out)
        open(os.path.join(self.out, "stale.json"), "w").close()
        r = self.pointer(ok=False)
        self.assertNotEqual(r.returncode, 0)
        self.assertEqual(os.listdir(self.out), ["stale.json"])

    def test_the_old_channel_list_is_every_name_of_lou_14_to_lou_23rc2(self):
        releases, names = manifest.read_old_channel(manifest.OLD_CHANNEL_LIST)
        self.assertEqual((releases[0], releases[-2], releases[-1]), ("v1.17.1-lou-14", "v1.19.0-lou-23rc2", "beta"))
        self.assertEqual(max(manifest.revision_of(t) for t in releases), 23)
        self.assertEqual(len(names), 136)
        for n in names:
            self.assertRegex(n, r"^[A-Za-z0-9_.-]+_observer_mqtt-(ar|rc|arrc|asarrc)\.json$")

    def test_the_pointer_fixtures_are_what_the_tool_writes(self):
        """test/test_ota_verify/pointer-lou-24-*.json, which test_ota_verify parses as a lou-23rc2 node does: a
        release of the longest Observer env signed with the host suites' test key, run through
        pointer, and compared whole."""
        with open(self.key, "w") as f:
            f.write(TEST_SEED + "\n")
        self.pub = TEST_PUB
        with open(self.old, "w") as f:
            f.write("release v1.19.0-lou-23rc2\n" + "".join(f"{LONG_ENV}-{x}.json\n" for x in ("ar", "rc", "arrc", "asarrc")))
        os.makedirs(self.rel)
        name = f"{LONG_ENV}-esp32s3-v1.19.0-lou-24-asarrc-{HASH}.bin"
        with open(os.path.join(self.rel, name), "wb") as f:
            f.write(FIXTURE_IMAGE + TEST_PUB.encode() + channel_tags(REPO))
        full = os.path.join(self.rel, f"{LONG_ENV}-asarrc.unsigned.json")
        run("unsigned", os.path.join(self.rel, name), f"{LONG_ENV}-asarrc", "asarrc", name[len(LONG_ENV) + 1:-4],
            "v1.19.0", "0", self.path("no.partsig"), full)
        for old in ALIAS_OLD:
            run("alias", full, old, os.path.join(self.rel, f"{LONG_ENV}-{old}.unsigned.json"))
        for x in ("asarrc",) + ALIAS_OLD:
            u = os.path.join(self.rel, f"{LONG_ENV}-{x}.unsigned.json")
            run("sign", u, os.path.join(self.rel, name),
                f"https://github.com/{REPO}/releases/download/v1.19.0-lou-24/{name}", self.key,
                os.path.join(self.rel, f"{LONG_ENV}-{x}.json"))
            os.remove(u)
        self.pointer()
        for features, fixture in POINTER_FIXTURES:
            made = text(os.path.join(self.out, f"{LONG_ENV}-{features}.json"))
            # beside the suite, which tools/lou-tests.sh copies whole into each base (test/data/ takes
            # only the names each base's .gitignore lists)
            committed = os.path.join(ROOT, "test", "test_ota_verify", fixture)
            if os.environ.get("UPDATE_FIXTURES"):
                with open(committed, "w") as f:
                    f.write(made)
            self.assertEqual(text(committed), made)
            self.assertEqual(run("verify", committed, TEST_PUB).returncode, 0)
        self.assertEqual(len(load(committed)["file"]), 179)   # the node reads 199 at most


ALIAS_OLD = ("ar", "rc", "arrc")

if __name__ == "__main__":
    unittest.main()
