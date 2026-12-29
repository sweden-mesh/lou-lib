#!/usr/bin/env python3
"""Tests of tools/board-images.txt and what reads it: board_images.py, build-matrix.sh's plan, the
Actions plans and the release's firmware-combinations.json. The plan is made in a made-up core base
with the listed boards and two others.   python3 tools/test_board_images.py   (needs pycryptodome)"""
import json
import os
import subprocess
import sys
import tempfile
import unittest

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
TOOLS = os.path.join(ROOT, "tools")
sys.path.insert(0, TOOLS)
import board_images as bi  # noqa: E402
import manifest  # noqa: E402

OTHERS = ["Heltec_v3_repeater", "RAK_4631_repeater"]
TABLE = bi.parse(open(bi.TABLE, encoding="utf-8").read())
SPLIT = [b for b in TABLE if "asarrc" not in TABLE[b]]
C3 = ["Xiao_C3_repeater", "Tenstar_C3_sx1262_repeater", "Tenstar_C3_sx1268_repeater"]
STM32 = ["RAK_3x72_repeater", "Tiny_Relay_repeater", "wio-e5_repeater", "wio-e5-mini_repeater"]


class Table(unittest.TestCase):
    def test_what_a_table_may_not_say(self):
        for text, why in (("A", "without a combination"),
                          ("A arsa", "not a combination"),
                          ("A as ladders", "not a part"),
                          ("A as\nA as filter", "twice"),
                          ("A as filter filter", "named twice"),
                          ("A as at", "as has no at"),
                          ("A rc trigger", "rc has no trigger"),
                          ("A asar ladder", "asar has no ladder"),
                          ("A as upkeep filter", "retx goes with upkeep"),
                          ("A rc upkeep retx filter", "mesh-clock goes with upkeep")):
            with self.assertRaisesRegex(ValueError, why, msg=text):
                bi.parse(text)

    def test_comments_and_order(self):
        self.assertEqual(bi.parse("# x\nA as  # y\n\nA rc at filter\n"), {"A": {"as": (), "rc": ("at", "filter"), "base": ()}})

    def test_every_listed_board_has_base_and_a_line_can_cut_it(self):
        self.assertTrue(all(TABLE[b]["base"] == () for b in TABLE))
        self.assertEqual(bi.parse("A as\nA base filter\n")["A"]["base"], ("filter",))
        with self.assertRaisesRegex(ValueError, "base has no ladder"):
            bi.parse("A base ladder")

    def test_the_flags_are_the_sources_own(self):
        # as Fork.h, MqttControl.h, AutoReplyHooks.cpp and GetConfigHooks.cpp of the bases name them
        self.assertEqual(bi.flags(bi.PARTS).replace("-DNO_FORK_", "").replace("=1", ""),
                         "GET_CONFIG AT TRIGGER RETX FILTER MESH_CLOCK LADDER UPKEEP")

    def test_the_boards_that_are_split(self):
        self.assertEqual(sorted(SPLIT), sorted(C3 + STM32))
        for b in SPLIT:
            for combo in ("as", "ar", "rc", "asar"):
                self.assertIn(combo, TABLE[b])

    def test_the_stm32_boards_keep_what_they_had(self):
        # what fitted with 200 bytes to spare when each part was tried (L25-6, L25-8, L25-9): a line may lose a part again only
        # because the image grew, and then this changes with it
        for b in STM32:
            if b == "wio-e5-mini_repeater":
                most = {"as": set(), "ar": {"get-config"}, "rc": {"get-config", "retx", "filter", "at", "ladder"},
                        "asar": {"get-config", "filter"}}
            else:
                most = {"as": set(), "ar": set(), "rc": {"get-config", "filter"}, "asar": set(),
                        "asrc": {"get-config", "filter", "ladder"}}
            most["base"] = set()
            self.assertEqual({c: set(p) for c, p in TABLE[b].items()}, most, b)

    def test_every_split_image_has_upkeep(self):
        # the battery cut-off and the radio watchdog are what keeps a node safe without a visit
        for b in C3 + STM32:
            for combo, parts in TABLE[b].items():
                self.assertNotIn("upkeep", parts, (b, combo))
        self.assertNotIn("arrc", TABLE["Tenstar_C3_sx1262_repeater"])   # it only fits without it (operator 2026-12-23)


class Plans(unittest.TestCase):
    @classmethod
    def setUpClass(cls):
        cls.tmp = tempfile.TemporaryDirectory()
        cls.base = cls.tmp.name
        os.makedirs(os.path.join(cls.base, "examples/simple_repeater"))
        os.makedirs(os.path.join(cls.base, "scripts"))
        cls.write("platformio.ini", "")
        cls.write("build.sh", "".join(f"echo {b}\n" for b in [*OTHERS, *TABLE]))
        cls.write("examples/simple_repeater/MyMesh.h", '#define FIRMWARE_VERSION   "v1.19.0"\n')
        cls.write("scripts/boards-core.txt", "\n".join([*OTHERS, *TABLE]) + "\n")

    @classmethod
    def tearDownClass(cls):
        cls.tmp.cleanup()

    @classmethod
    def write(cls, name, text):
        with open(os.path.join(cls.base, name), "w", encoding="utf-8") as f:
            f.write(text)

    def tool(self, name, *args, **env):
        return subprocess.run(["bash", os.path.join(TOOLS, name), *args], capture_output=True, text=True,
                              cwd=self.base, env=dict(os.environ, LOU_BASE=self.base, **env))

    def plan(self, *args, **env):
        r = self.tool("build-matrix.sh", "-n", *args, **env)
        self.assertEqual(r.returncode, 0, r.stderr)
        rows = [line.split(" ", 2) for line in r.stdout.splitlines()]
        got = {(b, c): rest for b, c, rest in rows}
        self.assertEqual(len(got), len(rows), "an image planned twice")
        return got

    def test_every_listed_image_and_asarrc_and_base_for_every_other_board(self):
        want = {(b, c) for b in TABLE for c in TABLE[b]} | {(b, c) for b in OTHERS for c in ("asarrc", "base")}
        self.assertEqual(set(self.plan()), want)

    def test_each_image_leaves_out_what_its_line_says(self):
        for (b, c), rest in self.plan().items():
            flags = rest.split("'")[1].split()
            left = [f for f in flags if f.startswith("-DNO_FORK_")]
            self.assertEqual(left, bi.flags(TABLE.get(b, {}).get(c, ())).split(), f"{b} {c}")
            self.assertEqual([f for f in flags if f not in left],
                             [f"-DWITH_{w}=1" for k, w in (("as", "AUTO_SCOPE"), ("ar", "AUTO_REPLY"),
                                                          ("rc", "MQTT_COMMAND")) if bi.has(c, k)])
            self.assertIn(f"version=<mcu>-v1.19.0-lou-14-{c} variant={b}-{c}", rest)

    def test_named_combinations(self):
        # what a release job runs for one board: every image, with its flags
        whole = self.plan()
        for b in TABLE:
            self.assertEqual(self.plan("-b", b, "-c", " ".join(TABLE[b])),
                             {k: v for k, v in whole.items() if k[0] == b})
        self.assertEqual(set(self.plan("-b", "RAK_4631_repeater", "-c", "ar arrc")),
                         {("RAK_4631_repeater", "ar"), ("RAK_4631_repeater", "arrc")})

    def test_a_combination_that_does_not_fit_is_said_and_not_built(self):
        r = self.tool("build-matrix.sh", "-n", "-b", "Xiao_C3_repeater", "-c", "asarrc ar")
        self.assertEqual((r.returncode, len(r.stdout.splitlines())), (0, 1))
        self.assertIn("Xiao_C3_repeater: no asarrc image, it gets", r.stderr)
        self.assertEqual(self.tool("build-matrix.sh", "-n", "-b", "Xiao_C3_repeater", "-c", "asarrc").returncode, 2)

    def test_another_table(self):
        self.assertEqual(set(self.plan(BOARD_IMAGES="/dev/null")), 
                         {(b, c) for b in [*OTHERS, *TABLE] for c in ("asarrc", "base")})
        bad = os.path.join(self.base, "bad.txt")
        self.write("bad.txt", "Xiao_C3_repeater as nothing\n")
        r = self.tool("build-matrix.sh", "-n", BOARD_IMAGES=bad)
        self.assertEqual((r.returncode, r.stdout), (2, ""))
        self.assertIn("'nothing' is not a part", r.stderr)

    def test_the_release_jobs_build_each_image_once(self):
        core = os.path.join(self.base, "core.txt")
        self.write("core.txt", self.tool("build-matrix.sh", "-n").stdout)
        for boards in ("", "Xiao_C3_repeater Station_G2_repeater"):
            r = self.tool("ci-plan.sh", "--from", "/dev/null", core, BOARDS=boards)
            self.assertEqual(r.returncode, 0, r.stderr)
            got = sorted((j["env"], c) for j in json.loads(r.stdout) for c in j["combo"].split())
            self.assertEqual(got, sorted(k for k in self.plan() if not boards or k[0] in boards.split()))

    def test_named_boards_from_a_checkout(self):
        # Station G2 has asarrc and base, the C3 has no asarrc: both are boards of the base
        r = self.tool("ci-plan.sh", self.base, self.base, BOARDS="Xiao_C3_repeater Station_G2_repeater", COMPANION="0")
        self.assertEqual(r.returncode, 0, r.stderr)
        self.assertEqual({j["env"]: j["combo"].split() for j in json.loads(r.stdout) if j["base"] == "core"},
                         {b: list(manifest_order(TABLE[b])) for b in ("Xiao_C3_repeater", "Station_G2_repeater")})

    def test_a_pull_request_builds_every_listed_image(self):
        r = self.tool("ci-pr-plan.sh")
        self.assertEqual(r.returncode, 0, r.stderr)
        got = {(j["env"], c) for j in json.loads(r.stdout) for c in j["combo"].split()}
        self.assertEqual(got, {(b, c) for b in TABLE for c in TABLE[b]}
                         | {("Heltec_v3_repeater", "ar"), ("RAK_4631_repeater", "base"), ("RAK_4631_repeater", "ar"), ("RAK_4631_repeater", "arrc")})


class ObserverPlans(unittest.TestCase):
    """The same plans in a made-up Observer base: known by its MQTT bridge, boards from build.sh list."""
    def test_every_board_gets_asarrc_and_base(self):
        board = "Heltec_v3_repeater_observer_mqtt"
        with tempfile.TemporaryDirectory() as base:
            for name, text in (("platformio.ini", ""), ("build.sh", f"echo {board}\necho RAK_4631_repeater\n"),
                               ("src/helpers/bridges/MQTTBridge.h", ""),
                               ("examples/simple_repeater/MyMesh.h", '#define FIRMWARE_VERSION   "v1.19.0"\n')):
                os.makedirs(os.path.dirname(os.path.join(base, name)), exist_ok=True)
                with open(os.path.join(base, name), "w", encoding="utf-8") as f:
                    f.write(text)

            def tool(*args):
                r = subprocess.run(["bash", os.path.join(TOOLS, args[0]), *args[1:]], capture_output=True, text=True,
                                   cwd=base, env=dict(os.environ, LOU_BASE=base))
                self.assertEqual(r.returncode, 0, r.stderr)
                return r.stdout
            self.assertEqual([line.split()[:2] for line in tool("build-matrix.sh", "-n").splitlines()],
                             [[board, "base"], [board, "asarrc"]])
            self.assertEqual({(j["env"], j["combo"]) for j in json.loads(tool("ci-pr-plan.sh"))},
                             {(board, "arrc"), (board, "base"), ("RAK_4631_repeater", "ar"), ("RAK_4631_repeater", "arrc")})


def manifest_order(combos):
    return [c for c in manifest.FEATURE_TOKENS if c in combos]


class Release(unittest.TestCase):
    def setUp(self):
        self.tmp = tempfile.TemporaryDirectory()
        self.d = self.tmp.name
        self.key = os.path.join(self.d, "test.key")
        with open(self.key, "w", encoding="utf-8") as f:
            f.write(bytes(range(0x40, 0x60)).hex())
        self.dir = os.path.join(self.d, "release")
        os.mkdir(self.dir)

    def tearDown(self):
        self.tmp.cleanup()

    def put(self, board, combo, ext="bin"):
        name = f"{board}-esp32c3-v1.19.0-lou-24-{combo}-1a2b3c4d"
        for n in (name + "." + ext, name + "-merged.bin"):
            with open(os.path.join(self.dir, n), "w", encoding="utf-8") as f:
                f.write(n)
        return name + "." + ext

    def check(self):
        r = subprocess.run([sys.executable, os.path.join(TOOLS, "board_images.py"), "check", self.dir],
                           capture_output=True, text=True)
        return r.returncode, r.stdout

    def test_a_listed_board_has_every_image_and_no_other(self):
        self.put("RAK_4631_repeater", "asarrc")
        files = {c: self.put("Xiao_C3_repeater", c) for c in TABLE["Xiao_C3_repeater"]}
        self.assertEqual(self.check()[0], 0)
        extra = self.put("Xiao_C3_repeater", "asarrc")
        rc, out = self.check()
        self.assertEqual(rc, 1)
        self.assertIn("a asarrc image, and tools/board-images.txt does not name it", out)
        for n in (extra, extra[:-4] + "-merged.bin"):
            os.remove(os.path.join(self.dir, n))
        for n in (files["rc"], files["rc"][:-4] + "-merged.bin"):
            os.remove(os.path.join(self.dir, n))
        rc, out = self.check()
        self.assertEqual(rc, 1)
        self.assertIn("Xiao_C3_repeater: no rc image", out)

    def test_a_listed_board_without_its_base_image_stops_the_release(self):
        for c in TABLE["Xiao_C3_repeater"]:
            if c != "base":
                self.put("Xiao_C3_repeater", c)
        rc, out = self.check()
        self.assertEqual((rc, out.strip()), (1, "Xiao_C3_repeater: no base image, and tools/board-images.txt says it gets one"))

    def test_the_list(self):
        self.put("RAK_4631_repeater", "asarrc")
        for b in ("Xiao_C3_repeater", "RAK_3x72_repeater"):
            for c in TABLE[b]:
                self.put(b, c)
        open(os.path.join(self.dir, "Heltec_v3_companion_radio_ble-v1.19.0-lou-24-1a2b3c4d.bin"), "w").close()
        r = subprocess.run([sys.executable, os.path.join(TOOLS, "board_images.py"), "list", self.dir, "v1.19.0-lou-24",
                            self.key, "sweden-mesh/MeshCore-lou-core"], capture_output=True, text=True)
        self.assertEqual(r.returncode, 0, r.stderr)
        path = os.path.join(self.dir, "firmware-combinations.json")
        self.assertEqual(manifest.verify_index(path, manifest.pubkey_hex(self.key)), 0)
        doc = json.load(open(path, encoding="utf-8"))
        self.assertEqual((doc["format"], doc["release"], doc["repo"], doc["lineage"]),
                         (1, "v1.19.0-lou-24", "sweden-mesh/MeshCore-lou-core", "core"))
        self.assertEqual(set(doc["parts"]), set(bi.PARTS))
        want = [("RAK_3x72_repeater", c, list(TABLE["RAK_3x72_repeater"][c]))
                for c in manifest_order(TABLE["RAK_3x72_repeater"])]
        want.append(("RAK_4631_repeater", "asarrc", []))
        want += [("Xiao_C3_repeater", c, list(TABLE["Xiao_C3_repeater"][c]))
                 for c in manifest_order(TABLE["Xiao_C3_repeater"])]
        self.assertEqual([(i["board"], i["features"], i["leftOut"]) for i in doc["images"]], want)

    def test_the_list_is_no_manifest(self):
        # it lies beside the signed manifests, which the index and the pointer tool read
        self.put("RAK_4631_repeater", "asarrc")
        with open(os.path.join(self.dir, "firmware-combinations.json"), "w", encoding="utf-8") as f:
            json.dump({"format": 1, "aliasOf": "x"}, f)
        self.assertEqual(len(manifest.index_rows(self.dir, "https://x")), 2)
        r = subprocess.run([sys.executable, os.path.join(TOOLS, "manifest.py"), "pointer", self.dir,
                            os.path.join(self.d, "out"), manifest.pubkey_hex(self.key)], capture_output=True, text=True)
        self.assertNotIn("firmware-combinations.json", r.stdout)


if __name__ == "__main__":
    unittest.main()
