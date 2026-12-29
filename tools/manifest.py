#!/usr/bin/env python3
"""The per-variant OTA manifest, written unsigned where images are built and signed where
the release key is (TODO 22a rulings 15, 22; docs/ota.md).

    manifest.py unsigned <image.bin> <variant> <features> <version> <base-version> <build>
                         <partsig-file> <out.json>
    manifest.py alias <arrc|asarrc .unsigned.json> ar|rc|arrc <out.json>
    manifest.py candidate <candidate-dir>
    manifest.py sign <unsigned.json> <image.bin> <file-url> <release-key-file> <out.json>
    manifest.py verify <manifest.json> <release-pubkey-hex>
    manifest.py index <release-dir> <tag> <base-url> <release-key-file> [<owner/repo>]
    manifest.py verify-index <firmware-index.json|firmware-combinations.json> <release-pubkey-hex>
    manifest.py pointer <signed-release-dir> <out> <release-pubkey-hex> [--old <list>] [--online]
                        [--tag <tag>]
    manifest.py --pubkey <release-key-file>       prints the public key build.sh bakes in
    manifest.py --keygen <release-key-file>       makes a new key (refuses to overwrite)

A node fetches `<channel>/<variant>.json`, where the variant is `<env>-<features>`. `sig` is
the release key's Ed25519 signature over "sha256|version|file", which every release since
ar-11 checks; `sig2` is over "sha256|version|file|variant|features", which every lou-14 image
checks against its own variant and features, so a node only ever installs its own
combination. `sign` refuses an unsigned manifest whose image is not the one given, whose
version does not name its features, or whose variant does not end in them. The key file
holds the 32-byte seed as 64 hex and lives outside every repository and CI.

From lou-21 an Observer board has one image, the full one (arrc), and its nodes on ar and rc
reach it by their ordinary update: `alias` writes the manifest such a node asks for,
`<env>-ar.json` or `<env>-rc.json`, with that variant and those features (what the node
compares with its own, and what `sig2` covers) and the arrc image's version, file and hash.
`"aliasOf": "<env>-arrc"` marks it; the node reads its fields by name and never sees it. An
alias is refused unless it is for ar or rc, of an Observer board, and offers an arrc version.
`candidate` says what does not hold together in a directory of images and unsigned
manifests: a manifest not named for its variant, an Observer image without exactly one
manifest of its own, or an arrc image that leaves the board's ar or rc nodes without one.

`pointer` (L24-38) makes the pointer set for the old channel, sweden-mesh/MeshCore-lou, whose
`releases/latest/download` every lou-14 to lou-23rc2 Observer node polls: the signed manifests of
a MeshCore-lou-observer release, copied byte for byte, aliases included, and nothing else (no
image, no firmware-index.json). A manifest's `file` is under its signature, so the copy served
from the old repository sends the node to the image in the new one. Refused, with nothing
written: a manifest that the release key did not sign (sig and sig2) or that is not named for
its variant; a `file` outside `https://github.com/sweden-mesh/MeshCore-lou-observer/releases/
download/<v…-lou-N>/`, the moving `beta` tag included; a field longer than an old node copies
(it is cut, and the signature fails); a revision not above every old release's (a downgrade,
which old nodes would not take); an image whose sha256 is not the manifest's, which does not
carry the release key or is not baked for MeshCore-lou-observer's prod channel (checked on the
image beside the manifests, or downloaded with --online); and a manifest name an old node polls
(`--old`, default tools/old-channel-manifests.txt) that the set does not answer. It prints the
`gh release create` it would run and never runs it.
"""
import hashlib
import json
import os
import re
import secrets
import shutil
import sys

# base: none of the three, only what every image has (from lou-25)
FEATURE_TOKENS = ("base", "as", "ar", "rc", "asar", "asrc", "arrc", "asarrc")
# The one image of an Observer board, by release: arrc in lou-21, asarrc from lou-22. Each full
# image is offered, through an alias, to the board's nodes on every older combination.
ALIASES_OF = {"arrc": ("ar", "rc"), "asarrc": ("ar", "rc", "arrc")}
FULL = "asarrc"                  # the current one
ALIAS_FEATURES = ALIASES_OF[FULL]
OBSERVER_ENV = "_observer_mqtt"
# The release's own lists, which are no manifests: every image (index), and which combinations a
# board has and what each leaves out (board_images.py list).
COMBINATIONS_FILE = "firmware-combinations.json"
LIST_FILES = ("firmware-index.json", COMBINATIONS_FILE)


def key_from_file(path):
    from Crypto.PublicKey import ECC
    seed = bytes.fromhex(open(path, encoding="utf-8").read().strip())
    if len(seed) != 32:
        sys.exit("the release key file must hold a 32-byte seed as 64 hex")
    return ECC.construct(curve="Ed25519", seed=seed)


def pubkey_hex(path):
    return key_from_file(path).public_key().export_key(format="raw").hex().upper()


def sha256_of(path):
    return hashlib.sha256(open(path, "rb").read()).hexdigest()


def features_of_version(version):
    # a release candidate's revision ends in rc or rcN (-lou-20rc-arrc-): not the feature rc
    m = re.search(r"-lou-\d+(?:rc\d*)?-([a-z]+)-", version)
    return m.group(1) if m and m.group(1) in FEATURE_TOKENS else None


def check_names(variant, features, version, alias_of=None):
    """A manifest's own names agree; an alias (alias_of given) names the node that asks and
    offers the full image instead, so there the version says arrc and the features do not."""
    if features not in FEATURE_TOKENS:
        return f"'{features}' is not a combination"
    if alias_of is None and features_of_version(version) != features:
        return f"version {version} does not name the features {features}"
    if not variant.endswith("-" + features):
        return f"variant {variant} is not for the features {features}"
    if alias_of is None:
        return None
    env = variant[:-len(features) - 1]
    full = features_of_version(version)
    if full not in ALIASES_OF:
        return f"an alias offers a full image ({' or '.join(ALIASES_OF)}), and version {version} is not one"
    if features not in ALIASES_OF[full]:
        return f"an alias of {full} is for {' or '.join(ALIASES_OF[full])}, not {features}"
    if not env.endswith(OBSERVER_ENV):
        return f"{variant} is not an Observer image, and only those have aliases"
    if alias_of != f"{env}-{full}":
        return f"{variant} is an alias of {env}-{full}, not of {alias_of}"
    return None


def unsigned(image, variant, features, version, base, build, partsig_file, out):
    problem = check_names(variant, features, version)
    if problem:
        sys.exit(problem)
    partsig = open(partsig_file, encoding="utf-8").read().strip() if os.path.exists(partsig_file) else ""
    manifest = {"version": version, "baseVersion": base, "build": int(build) if build.isdigit() else -1,
                "fileName": os.path.basename(image), "sha256": sha256_of(image), "partSig": partsig,
                "variant": variant, "features": features}
    write(out, manifest)
    print(f"{out}: {variant} {version} sha256 {manifest['sha256'][:12]}... unsigned")


def alias(full_json, features, out):
    m = json.load(open(full_json, encoding="utf-8"))
    full_features = m.get("features")
    if "sig" in m or "sig2" in m or "aliasOf" in m or full_features not in ALIASES_OF:
        sys.exit(f"{full_json} is not the unsigned manifest of a full image ({' or '.join(ALIASES_OF)})")
    full = m.get("variant", "")
    a = dict(m, variant=full[:-len(full_features)] + features, features=features, aliasOf=full)
    problem = (check_names(full, full_features, m.get("version", ""))
               or check_names(a["variant"], features, a["version"], full))
    if problem:
        sys.exit(problem)
    write(out, a)
    print(f"{out}: {a['variant']} -> {full} {a['version']} unsigned alias")


def candidate(cand_dir):
    """Exit 0 when the candidate's images and unsigned manifests hold together, 1 with each
    problem otherwise. Nothing is signed before this passes (release-candidate.sh)."""
    problems, by_image, variants, boards = [], {}, set(), {}
    names = sorted(os.listdir(cand_dir))
    for name in names:
        if not name.endswith(".unsigned.json"):
            continue
        m = json.load(open(os.path.join(cand_dir, name), encoding="utf-8"))
        if m.get("variant") != name[:-len(".unsigned.json")]:
            problems.append(f"{name} is for {m.get('variant')}, not the variant it is named for")
        problem = check_names(m.get("variant", ""), m.get("features", ""), m.get("version", ""),
                              m.get("aliasOf"))
        if problem:
            problems.append(f"{name}: {problem}")
        by_image.setdefault(m.get("fileName"), []).append(m)
        variants.add(m.get("variant"))
    for name in names:
        im = IMAGE_RE.match(name)
        if not im or im.group("merged") or im.group("ext") != "bin" \
                or not im.group("env").endswith(OBSERVER_ENV):
            continue
        env, features = im.group("env"), im.group("features")
        boards.setdefault(env, set()).add(features)
        of = by_image.get(name, [])
        own = [m for m in of if m.get("aliasOf") is None]
        if len(own) != 1 or own[0].get("variant") != f"{env}-{features}":
            problems.append(f"{name} has {len(own)} manifests of its own, not one for {env}-{features}")
        for m in of:
            if m.get("aliasOf") is not None and m["aliasOf"] != f"{env}-{features}":
                problems.append(f"{m.get('variant')} is an alias of {m['aliasOf']}, but describes {name}")
        if features in ALIASES_OF:
            for old in ALIASES_OF[features]:
                if f"{env}-{old}" not in variants:
                    problems.append(f"{env}: nothing is offered to its {old} nodes (no {env}-{old} "
                                    f"manifest, its own or an alias of {env}-{features})")
    # board-images.txt lists no Observer board, so they are held to each other: once one has a base
    # image, each needs both. A node takes only its own combination, and gets no updates without it.
    if any("base" in combos for combos in boards.values()):
        for env, combos in sorted(boards.items()):
            for features in sorted({"base", FULL} - combos):
                problems.append(f"{env}: no {features} image")
    for p in problems:
        print(p)
    return 1 if problems else 0


def sign(unsigned_json, image, file_url, key_file, out):
    from Crypto.Signature import eddsa
    m = json.load(open(unsigned_json, encoding="utf-8"))
    sha = sha256_of(image)
    if sha != m.get("sha256"):
        sys.exit(f"{image} is not the image {unsigned_json} describes (sha256 differs)")
    if os.path.basename(image) != m.get("fileName") or not file_url.endswith("/" + m["fileName"]):
        sys.exit(f"{file_url} does not name {m.get('fileName')}")
    problem = check_names(m.get("variant", ""), m.get("features", ""), m.get("version", ""),
                          m.get("aliasOf"))
    if problem:
        sys.exit(problem)
    signer = eddsa.new(key_from_file(key_file), "rfc8032")
    m["file"] = file_url
    m["sig"] = signer.sign(f"{sha}|{m['version']}|{file_url}".encode("ascii")).hex()
    m["sig2"] = signer.sign(
        f"{sha}|{m['version']}|{file_url}|{m['variant']}|{m['features']}".encode("ascii")).hex()
    write(out, m)
    print(f"{out}: {m['variant']} {m['version']} signed (sig, sig2)")


def verify(manifest_json, pub_hex):
    """Exit 0 when both signatures are the release key's and the names agree, 1 otherwise."""
    from Crypto.Signature import eddsa
    m = json.load(open(manifest_json, encoding="utf-8"))
    v = eddsa.new(eddsa.import_public_key(bytes.fromhex(pub_hex)), "rfc8032")
    try:
        v.verify(f"{m['sha256']}|{m['version']}|{m['file']}".encode("ascii"), bytes.fromhex(m["sig"]))
        v.verify(f"{m['sha256']}|{m['version']}|{m['file']}|{m['variant']}|{m['features']}".encode("ascii"),
                 bytes.fromhex(m["sig2"]))
    except (KeyError, ValueError) as e:
        print(f"{manifest_json}: not signed by {pub_hex[:12]}... ({e.__class__.__name__})")
        return 1
    problem = check_names(m["variant"], m["features"], m["version"], m.get("aliasOf"))
    if problem:
        print(f"{manifest_json}: {problem}")
        return 1
    print(f"{manifest_json}: {m['variant']} signed" + (f", alias of {m['aliasOf']}" if "aliasOf" in m else ""))
    return 0


IMAGE_RE = re.compile(r"^(?P<env>.+?)-(?P<mcu>[a-z0-9]+)-(?P<base>v[0-9.]+)-(?P<rev>lou-\d+(?:rc\d*)?)-"
                      r"(?P<features>[a-z]+)-(?P<hash>[0-9a-f]{7,})(?P<merged>-merged)?\.(?P<ext>bin|uf2|zip|hex)$")
FLASH = {"bin": "app image at 0x10000 (OTA, or a cable flash that keeps the settings)",
         "merged": "full image at 0x0 (a clean device)",
         "uf2": "drag and drop onto the bootloader drive",
         "zip": "nRF DFU package", "hex": "SWD"}


def index_rows(release_dir, base_url):
    """One row per image file in the release, from its name and its bytes: the page reads
    this and never parses a name itself (TODO 22a ruling 25). `manifest` is the image's own;
    `manifests` adds the aliases found beside it, every name a node may ask for it by."""
    aliases = {}
    for name in sorted(os.listdir(release_dir)):
        if not name.endswith(".json") or name.endswith(".unsigned.json") or name in LIST_FILES:
            continue
        doc = json.load(open(os.path.join(release_dir, name), encoding="utf-8"))
        if isinstance(doc, dict) and "aliasOf" in doc:
            aliases.setdefault(doc.get("fileName"), []).append(name)
    rows = []
    for name in sorted(os.listdir(release_dir)):
        m = IMAGE_RE.match(name)
        if not m:
            continue
        form = "merged" if m.group("merged") else m.group("ext")
        env = m.group("env")
        own = f"{env}-{m.group('features')}.json" if env.endswith(OBSERVER_ENV) else None
        app = name.replace("-merged.bin", ".bin")   # a manifest names the app image
        rows.append({
            "board": env, "base": "observer" if env.endswith(OBSERVER_ENV) else "core",
            "features": m.group("features"), "mcu": m.group("mcu"),
            "version": f"{m.group('mcu')}-{m.group('base')}-{m.group('rev')}-{m.group('features')}-{m.group('hash')}",
            "file": name, "url": f"{base_url}/{name}", "sha256": sha256_of(os.path.join(release_dir, name)),
            "form": form, "flash": FLASH[form],
            "manifest": own, "manifests": ([own] + aliases.get(app, [])) if own else [],
        })
    return rows


def canonical(doc):
    return json.dumps(doc, sort_keys=True, separators=(",", ":"), ensure_ascii=True).encode("ascii")


def lineage(repo):
    """observer, core or gdpr for sweden-mesh/MeshCore-lou-<lineage>; None for any other."""
    name = repo.split("/")[-1]
    return name[len("MeshCore-lou-"):].lower() if name.startswith("MeshCore-lou-") else None


def signed_doc(body, key_file):
    from Crypto.Signature import eddsa
    return dict(body, sig=eddsa.new(key_from_file(key_file), "rfc8032").sign(canonical(body)).hex())


def index(release_dir, tag, base_url, key_file, repo=None):
    rows = index_rows(release_dir, base_url)
    if not rows:
        sys.exit(f"no images in {release_dir}")
    body = {"format": 1, "release": tag, "images": rows}
    if repo:   # additive: readers of format 1 take the keys they know
        body.update(repo=repo, lineage=lineage(repo))
    write(os.path.join(release_dir, "firmware-index.json"), signed_doc(body, key_file))
    print(f"firmware-index.json: {len(rows)} images, signed")


def verify_index(index_json, pub_hex):
    """The signature covers the index with `sig` taken out, as canonical JSON (sorted keys,
    no spaces, ASCII): exit 0 when it is the release key's, 1 otherwise."""
    from Crypto.Signature import eddsa
    doc = json.load(open(index_json, encoding="utf-8"))
    sig = doc.pop("sig", "")
    try:
        eddsa.new(eddsa.import_public_key(bytes.fromhex(pub_hex)), "rfc8032").verify(
            canonical(doc), bytes.fromhex(sig))
    except ValueError:
        print(f"{index_json}: not signed by {pub_hex[:12]}...")
        return 1
    print(f"{index_json}: {len(doc['images'])} images, signed")
    return 0


# The old channel and the repository its pointers send nodes to (resplit plan, L24-38).
OLD_CHANNEL_REPO = "sweden-mesh/MeshCore-lou"
POINTER_REPO = "sweden-mesh/MeshCore-lou-observer"
POINTER_FILE_RE = re.compile(r"^https://github\.com/" + re.escape(POINTER_REPO)
                             + r"/releases/download/(?P<tag>[^/]+)/(?P<name>[^/]+)$")
RELEASE_TAG_RE = re.compile(r"^(?P<base>v[0-9.]+)-lou-(?P<rev>\d+)(?P<rc>rc\d*)?$")
# What a lou-14 to lou-23rc2 node copies each field into (ESP32ManifestOTA.cpp, otaCheck): a
# longer one is cut, and the signature over it then fails on the node.
NODE_FIELD_MAX = {"file": 199, "version": 47, "variant": 95, "features": 7,
                  "sha256": 64, "sig": 128, "sig2": 128}
OLD_CHANNEL_LIST = os.path.join(os.path.dirname(os.path.abspath(__file__)), "old-channel-manifests.txt")


def revision_of(version):
    """The lou revision a node reads from a version or a tag (otaRevisionOf), or -1."""
    m = re.search(r"-lou-(\d+)", "-" + version)
    return int(m.group(1)) if m else -1


def read_old_channel(path):
    """(releases, names): the `release <tag>` lines and the manifest names of the list."""
    releases, names = [], set()
    with open(path, encoding="utf-8") as f:
        lines = f.read().splitlines()
    for line in lines:
        line = line.split("#", 1)[0].strip()
        if line.startswith("release "):
            releases.append(line.split()[1])
        elif line:
            names.add(line)
    return releases, names


def fetch(url):
    """The bytes a node downloads from url (urllib follows GitHub's redirects)."""
    import urllib.request
    req = urllib.request.Request(url, headers={"User-Agent": "lou-lib-manifest-pointer"})
    with urllib.request.urlopen(req, timeout=120) as r:
        return r.read()


def image_problems(name, data, m, pub_hex):
    import verify_ota_channel as voc
    problems = []
    if hashlib.sha256(data).hexdigest() != m.get("sha256"):
        problems.append(f"{name}: the image's sha256 is not the one its manifests sign")
    if pub_hex.upper().encode() not in data:
        problems.append(f"{name}: the image does not carry the release key {pub_hex[:12]}..., "
                        "so a node that takes it can never verify the next one")
    prod, beta = voc.channel_urls(POINTER_REPO)
    for p in voc.check(data, "prod", prod, prod, beta, compat=False):
        problems.append(f"{name}: not baked for {POINTER_REPO}'s prod channel ({p})")
    return problems


def pointer(release_dir, out, pub_hex, old_list=OLD_CHANNEL_LIST, online=False, tag=None):
    """Exit 0 with the pointer set in out, 1 with each problem and nothing written."""
    from Crypto.Signature import eddsa
    if os.path.exists(out) and os.listdir(out):
        sys.exit(f"{out} exists and is not empty")
    releases, old_names = read_old_channel(old_list)
    if not releases or not old_names:
        sys.exit(f"{old_list} names no old release or no manifest")
    floor = max(revision_of(t) for t in releases)
    v = eddsa.new(eddsa.import_public_key(bytes.fromhex(pub_hex)), "rfc8032")
    problems, manifests, tags, images = [], {}, set(), {}
    for name in sorted(os.listdir(release_dir)):
        if not name.endswith(".json") or name.endswith(".unsigned.json") or name in LIST_FILES:
            continue
        try:
            with open(os.path.join(release_dir, name), encoding="utf-8") as f:
                m = json.load(f)
        except ValueError:
            problems.append(f"{name}: not JSON")
            continue
        if not isinstance(m, dict):
            problems.append(f"{name}: not a manifest")
            continue
        manifests[name] = m
        for field, most in NODE_FIELD_MAX.items():
            if not isinstance(m.get(field), str) or len(m[field]) > most:
                problems.append(f"{name}: no {field}, or longer than the {most} characters an old node reads")
        if any(not isinstance(m.get(k), str) for k in ("sha256", "version", "file", "variant", "features")):
            continue
        try:
            v.verify(f"{m['sha256']}|{m['version']}|{m['file']}".encode("ascii"), bytes.fromhex(m.get("sig", "")))
            v.verify(f"{m['sha256']}|{m['version']}|{m['file']}|{m['variant']}|{m['features']}".encode("ascii"),
                     bytes.fromhex(m.get("sig2", "")))
        except (TypeError, ValueError):
            problems.append(f"{name}: sig and sig2 are not both the release key's {pub_hex[:12]}...")
        problem = check_names(m["variant"], m["features"], m["version"], m.get("aliasOf"))
        if problem:
            problems.append(f"{name}: {problem}")
        if name != m["variant"] + ".json":
            problems.append(f"{name} is for {m['variant']}: a node asks for its own name and refuses it")
        f = POINTER_FILE_RE.match(m["file"])
        if not f:
            problems.append(f"{name}: file {m['file']} is not a release download of {POINTER_REPO}")
            continue
        t = RELEASE_TAG_RE.match(f.group("tag"))
        if not t:
            problems.append(f"{name}: file is under the tag {f.group('tag')}, not a versioned one (v…-lou-N): "
                            "a moving tag such as beta changes the image under the signed hash")
            continue
        tags.add(f.group("tag"))
        if f.group("name") != m.get("fileName"):
            problems.append(f"{name}: file names {f.group('name')}, not its fileName {m.get('fileName')}")
        if f"-{f.group('tag')}-" not in m["version"]:
            problems.append(f"{name}: version {m['version']} is not of the release {f.group('tag')}")
        if revision_of(m["version"]) <= floor:
            problems.append(f"{name}: revision {revision_of(m['version'])} is not above the old channel's "
                            f"lou-{floor}: a downgrade, which old nodes do not take")
        images.setdefault(f.group("name"), (m["file"], m))
    if not manifests:
        problems.append(f"no signed manifests in {release_dir}")
    if len(tags) > 1:
        problems.append(f"the manifests name {len(tags)} releases: {', '.join(sorted(tags))}")
    for name, (url, m) in sorted(images.items()):
        local = os.path.join(release_dir, name)
        if online:
            try:
                data = fetch(url)
            except OSError as e:
                problems.append(f"{name}: download failed ({e})")
                continue
        elif os.path.isfile(local):
            with open(local, "rb") as f:
                data = f.read()
        else:
            problems.append(f"{name}: not in {release_dir}; give the image or --online")
            continue
        problems += image_problems(name, data, m, pub_hex)
    for missing in sorted(old_names - set(manifests)):
        problems.append(f"{missing}: an old node polls it, and the pointer set does not answer it")
    for p in problems:
        print(p)
    if problems:
        print(f"REFUSED: {len(problems)} problems, nothing written")
        return 1
    os.makedirs(out, exist_ok=True)
    for name in manifests:
        shutil.copyfile(os.path.join(release_dir, name), os.path.join(out, name))
    target = tags.pop()
    tag = tag or target
    aliases = sum(1 for m in manifests.values() if "aliasOf" in m)
    print(f"{out}: {len(manifests)} pointer manifests ({aliases} aliases) to {POINTER_REPO} {target}, "
          f"{len(images)} images checked{' online' if online else ''}; answers all {len(old_names)} names "
          f"of {len(releases)} old releases")
    final = RELEASE_TAG_RE.match(tag) and not RELEASE_TAG_RE.match(tag).group("rc")
    print("not run: gh release create " + tag + f" -R {OLD_CHANNEL_REPO} --title '{tag} · pointer to "
          f"{POINTER_REPO}' --notes 'Pointer manifests: the images are in {POINTER_REPO} {target}.' "
          + ("--latest" if final else "--prerelease") + f" {out}/*.json")
    return 0


def write(out, manifest):
    with open(out, "w", encoding="utf-8") as f:
        json.dump(manifest, f, indent=1)
        f.write("\n")


def main(argv):
    if len(argv) == 3 and argv[1] == "--pubkey":
        print(pubkey_hex(argv[2]))
        return 0
    if len(argv) == 3 and argv[1] == "--keygen":
        if os.path.exists(argv[2]):
            sys.exit(f"{argv[2]} exists; a release key is replaced on purpose, not by accident")
        fd = os.open(argv[2], os.O_WRONLY | os.O_CREAT | os.O_EXCL, 0o600)
        with os.fdopen(fd, "w") as f:
            f.write(secrets.token_hex(32) + "\n")
        print(f"release key written to {argv[2]} (mode 600); public key: {pubkey_hex(argv[2])}")
        return 0
    if len(argv) == 10 and argv[1] == "unsigned":
        unsigned(*argv[2:])
        return 0
    if len(argv) == 5 and argv[1] == "alias":
        alias(*argv[2:])
        return 0
    if len(argv) == 3 and argv[1] == "candidate":
        return candidate(argv[2])
    if len(argv) == 7 and argv[1] == "sign":
        sign(*argv[2:])
        return 0
    if len(argv) == 4 and argv[1] == "verify":
        return verify(*argv[2:])
    if len(argv) in (6, 7) and argv[1] == "index":
        index(*argv[2:])
        return 0
    if len(argv) == 4 and argv[1] == "verify-index":
        return verify_index(*argv[2:])
    if len(argv) >= 5 and argv[1] == "pointer":
        import argparse
        ap = argparse.ArgumentParser(prog="manifest.py pointer")
        for a in ("release_dir", "out", "pub_hex"):
            ap.add_argument(a)
        ap.add_argument("--old", default=OLD_CHANNEL_LIST)
        ap.add_argument("--online", action="store_true")
        ap.add_argument("--tag")
        a = ap.parse_args(argv[2:])
        return pointer(a.release_dir, a.out, a.pub_hex, a.old, a.online, a.tag)
    sys.exit(__doc__)


if __name__ == "__main__":
    sys.exit(main(sys.argv))
