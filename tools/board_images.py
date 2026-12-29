#!/usr/bin/env python3
"""The boards that get other images than one asarrc with everything in it: tools/board-images.txt,
the one place that says which images such a board gets and what each leaves out (L24-81).

    board_images.py flags                    "<board> <combination> <-D flags>", for build-matrix.sh
    board_images.py check <dir>              the listed boards in <dir> have all their images, no other
    board_images.py list <release-dir> <tag> <release-key-file> [<owner/repo>]
                                             writes <release-dir>/firmware-combinations.json, signed

The table is checked each time it is read: a combination or a part nobody knows, a part the
combination does not have, or one that goes with another left out but is not named, is refused.
Every board also has the image without the three features, base: a line for it is needed only
when it leaves parts out.
BOARD_IMAGES names another table (/dev/null: every image with everything in it, for a sweep).
Exit 0, 1 with each problem of `check`, 2 for a table that is wrong.
"""
import os
import sys

HERE = os.path.dirname(os.path.abspath(__file__))
sys.path.insert(0, HERE)
import manifest  # noqa: E402

TABLE = os.path.join(HERE, "board-images.txt")
LIST_NAME = manifest.COMBINATIONS_FILE

# What an image can be built without: the feature that brings it (None: every image has it), and
# what an owner misses. The build flag is NO_FORK_<NAME>, a dash as an underscore.
PARTS = {
    "get-config": (None, "get config, the whole configuration in one answer; each setting still answers its own get"),
    "at": ("rc", "at, a remote command held until a set time"),
    "trigger": ("ar", "trigger test and trigger private; the node still answers every test"),
    "retx": (None, "the retransmit rules, retx.dups and retx.stretch (off by default)"),
    "filter": (None, "the forwarding filter (no rules by default)"),
    "mesh-clock": ("rc", "the clock set from the owner's other nodes, clock.mesh"),
    "ladder": ("rc", "reports to an Observer node nearby; the node floods its report every 23 hours instead"),
    "upkeep": (None, "upkeep: the battery cut-off, the radio watchdog and the advert limits"),
}
WITH_UPKEEP = ("retx", "filter", "mesh-clock")   # built on upkeep (Fork.h): out when it is


def has(combo, code):
    return code in (combo[i:i + 2] for i in range(0, len(combo), 2))


def parse(text):
    """{board: {combination: (part, ...)}} of a table, in its order; ValueError when it is wrong."""
    boards = {}
    for n, line in enumerate(text.splitlines(), 1):
        words = line.split("#", 1)[0].split()
        if not words:
            continue
        if len(words) < 2:
            raise ValueError(f"line {n}: a board without a combination")
        board, combo, parts = words[0], words[1], tuple(words[2:])
        if combo not in manifest.FEATURE_TOKENS:
            raise ValueError(f"line {n}: '{combo}' is not a combination")
        if combo in boards.setdefault(board, {}):
            raise ValueError(f"line {n}: {board} {combo} is there twice")
        for p in parts:
            if p not in PARTS:
                raise ValueError(f"line {n}: '{p}' is not a part (one of {', '.join(PARTS)})")
            if PARTS[p][0] and not has(combo, PARTS[p][0]):
                raise ValueError(f"line {n}: {combo} has no {p} to leave out")
        if len(set(parts)) != len(parts):
            raise ValueError(f"line {n}: a part is named twice")
        for p in WITH_UPKEEP if "upkeep" in parts else ():
            if p not in parts and (not PARTS[p][0] or has(combo, PARTS[p][0])):
                raise ValueError(f"line {n}: {p} goes with upkeep and must be named")
        boards[board][combo] = parts
    for combos in boards.values():
        combos.setdefault("base", ())   # every board has it, whole unless a line says otherwise
    return boards


def table():
    with open(os.environ.get("BOARD_IMAGES") or TABLE, encoding="utf-8") as f:
        return parse(f.read())


def flags(parts):
    return " ".join(f"-DNO_FORK_{p.upper().replace('-', '_')}=1" for p in parts)


def images_in(directory):
    """{board: {combination, ...}} of the repeater images in a directory, by their names."""
    found = {}
    for name in sorted(os.listdir(directory)):
        m = manifest.IMAGE_RE.match(name)
        if m:
            found.setdefault(m.group("env"), set()).add(m.group("features"))
    return found


def problems_of(found, boards):
    problems = []
    for board, combos in found.items():
        if board not in boards:
            continue
        for c in boards[board]:
            if c not in combos:
                problems.append(f"{board}: no {c} image, and tools/board-images.txt says it gets one")
        for c in sorted(combos - set(boards[board])):
            problems.append(f"{board}: a {c} image, and tools/board-images.txt does not name it")
    return problems


def write_list(release_dir, tag, key_file, repo=None):
    boards = table()
    found = images_in(release_dir)
    if not found:
        sys.exit(f"no images in {release_dir}")
    rows = [{"board": b, "features": c, "leftOut": list(boards.get(b, {}).get(c, ()))}
            for b in sorted(found) for c in manifest.FEATURE_TOKENS if c in found[b]]
    body = {"format": 1, "release": tag, "parts": {p: what for p, (_, what) in PARTS.items()}, "images": rows}
    if repo:
        body.update(repo=repo, lineage=manifest.lineage(repo))
    manifest.write(os.path.join(release_dir, LIST_NAME), manifest.signed_doc(body, key_file))
    print(f"{LIST_NAME}: {len(rows)} combinations of {len(found)} boards, signed")


def main(argv):
    try:
        if argv[1:] == ["flags"]:
            for board, combos in table().items():
                for combo, parts in combos.items():
                    print(f"{board} {combo} {flags(parts)}".rstrip())
            return 0
        if len(argv) == 3 and argv[1] == "check":
            problems = problems_of(images_in(argv[2]), table())
            print("\n".join(problems) if problems else "every listed board has all its images")
            return 1 if problems else 0
        if len(argv) in (5, 6) and argv[1] == "list":
            write_list(*argv[2:])
            return 0
    except ValueError as e:
        print(f"board-images.txt: {e}", file=sys.stderr)
        return 2
    sys.exit(__doc__)


if __name__ == "__main__":
    sys.exit(main(sys.argv))
