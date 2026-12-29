# How-to: cut a lou release in the three repositories

## What this is and why

This runbook makes one lou release, for example lou-24, in the three firmware repositories:
[MeshCore-lou-core](https://github.com/sweden-mesh/MeshCore-lou-core),
[MeshCore-lou-observer](https://github.com/sweden-mesh/MeshCore-lou-observer) and
[MeshCore-lou-gdpr](https://github.com/sweden-mesh/MeshCore-lou-gdpr). At the end, each repository
has a signed release marked Latest. The Observer and gdpr repositories also have a `beta` pre-release
with the same build. The old repository, [MeshCore-lou](https://github.com/sweden-mesh/MeshCore-lou),
has pointer releases that move the field's Observer nodes to MeshCore-lou-observer.

Every Observer node from lou-14 to lou-23rc2 polls the old repository
(`releases/latest/download/<env>-<features>.json`). Images from the new repositories poll their own
repository ([ota.md](ota.md), "The channel"). The pointer releases connect the two: they hold the
new release's signed manifests and no images, so an old node takes the new image with no change of
its own. After one update the node polls the new repository.

Why this way:

- **One lou revision in all three repositories.** lou-24 means the same lou-lib tag everywhere.
  mccontrol and Stafett compare `lou-NN` only, so they need no lineage logic.
- **The release key stays on the release host.** CI builds and does not sign. A leaked CI secret then
  cannot become a firmware weapon.
- **Pointers, not a repository rename.** The target names exist already, and GitHub drops a rename
  redirect when a repository takes the old name.
- **The fleet moves in two steps.** The old `beta` gets the pointers first, then a soak of at least
  3 days, then the prod pointer with its own go. A bad build then reaches a few nodes, not all.

A publish that changes what a live node downloads cannot be recalled. Every such step needs the
operator's go and is marked **[operator go]**.

## Who does what

| Step | Who | Needs |
|---|---|---|
| 1 to 5: check, tag lou-lib, move the pins, build, sign, bench | the release host | nothing beyond this runbook; tagging lou-lib and moving a pin changes no node |
| 6: publish core and Observer, the new `beta` | the release host | **[operator go]**: public releases; every Observer node already on a new image with `ota.auto on` takes it |
| 7: the old `beta` pointers | the release host | **[operator go]**: it changes what old-channel beta nodes download |
| 8: the prod pointer marked Latest | the release host | **[operator go]**, a separate one: every Observer node on the old prod channel moves |
| 9: gdpr | the release host | **[operator go]**: public release |
| The `FIRMWARE_PAGE_TOKEN` secret in each new repository | the operator only | the sweden-mesh token gets HTTP 403 on repository secrets |
| Which revision is the first release from the new repositories (lou-24 or lou-25) | the operator only | |
| Any image outside the size gate (step 4.5) | the operator decides | |

A go is the operator's own word in the session, with the revision. A relay through another session is
not enough for steps 6 to 9. The go names one candidate: if a base's `main` changes after the go, it is
a new candidate and needs a new go.

## 0. Before you start

1. Use the release host, claude-host (10.13.110.25). The release key is there and nowhere else.
2. Find the release key by its pointer. It is `~/.config/mccontrol/release.key` (mode 600), listed in
   the vault's `access/access-api-tokens.md` ("lou firmware release signing key"). Never copy, print
   or commit its content. Its public half is
   `38A263C44AF0E60E766AEF4A2D985ECE2FC16FFC533BF453A37FF4CF15A9325C`. The key is never rotated: the
   pointer manifests must verify on old images, and a new key means a cable flash on every node.
3. Make sure `gh auth status` shows the sweden-mesh account. Push over HTTPS with
   `git -c credential.helper='!gh auth git-credential' push https://github.com/sweden-mesh/<repository>.git …`.
   Never force-push. Never push to an upstream (meshcore-dev, agessaman, MeshCore-observer-gdpr).
4. Make sure the host has 3 GB of free memory and 2 GB of free disk for each candidate
   (`free -g`, `df -h /var/tmp`). A candidate is 90 to 180 MB, its signed copy the same again.
5. Use a scratch directory on disk, not in `/tmp` (RAM):

   ```bash
   W=/var/tmp/claude-mesh-scratch/release-lou-24     # one directory per release
   mkdir -p "$W"
   ```
6. Use the Python of the workspace for the tools (it has pycryptodome):
   `export PYTHON=/code/Mesh-Health/.venv/bin/python`.
7. Use a checkout of each base at its `main`. Run every tool through the base's
   `tools/lou-tool.sh`: it runs lou-lib's tool at the tag the base pins, and sets `LOU_BASE`, which
   gives the default target repository. To run the tools of a lou-lib checkout instead, set
   `LOU_LIB=<path to the checkout>`.
8. Keep these names apart. They are different things:
   - the **lou-lib tag**: `lou-24` (or `lou-24rc1`, `lou-24.1`), in lou-lib only;
   - the **revision**: `lou-24`, the fork-matrix input, in every image name and version string;
   - the **release tag**: `v1.19.0-lou-24` (`v<upstream version>-lou-<nn>[rc<n>]`), in each firmware
     repository.

## 1. Check the state

1. Read the heads of the four `main` branches:

   ```bash
   for r in lou-lib MeshCore-lou-core MeshCore-lou-observer MeshCore-lou-gdpr; do
     echo "$r $(git ls-remote https://github.com/sweden-mesh/$r.git refs/heads/main | cut -c1-12)"; done
   ```
2. Make sure CI is green on each head:

   ```bash
   for r in lou-lib MeshCore-lou-core MeshCore-lou-observer MeshCore-lou-gdpr; do
     gh run list -R sweden-mesh/$r -b main -L 3 --json workflowName,conclusion,headSha \
       -q '.[]|"'$r' \(.headSha[0:8]) \(.workflowName): \(.conclusion)"'; done
   ```
   Each base shows `Run Unit Tests: success` and `Fork PR build check: success` on its head. lou-lib
   shows `CI: success`. A run that is not `success` stops the release.
3. Make sure lou-lib's CI builds the bases' current heads. The base commits are pinned in
   `.github/workflows/ci.yml` of lou-lib. If a base's `main` has moved by code, move the pin there
   first (lou-lib README, "Moving a base's pin").
4. Measure the boards of `tools/board-images.txt` again on the code to be released, before lou-lib is
   tagged: try each left-out part back in each image (`BOARD_IMAGES=<your own table>` for the trial
   builds), first `upkeep`, last `get-config`, and keep what leaves 200 bytes free. The table says
   what fitted when it was measured. In lou-25 three boards had room again for the battery cut-off,
   and nothing but this step would have said so. In the workspace:
   `planning/firmware/bench-tools/image-parts-sweep.py`, about 6 minutes a board.
5. Make sure the release notes exist, one file for each lineage, outside every repository:
   `/code/Mesh-Health/planning/firmware/release-notes-lou-24.md` (core and Observer) and, for step 9, the gdpr notes.

## 2. Tag lou-lib and move the pins

1. In lou-lib, on a branch, set `"version"` in `library.json` to the revision's library version
   (`0.24.0` for `lou-24`, `0.24.0-rc6` for `lou-24rc6`). Merge it when CI is green.
2. Tag lou-lib's `main` (annotated) and push the tag:

   ```bash
   git -C <lou-lib> tag -a lou-24 <full sha of main> -m "lou-24: library version 0.24.0"
   git -C <lou-lib> -c credential.helper='!gh auth git-credential' push https://github.com/sweden-mesh/lou-lib.git lou-24
   ```
   Read the full sha with `git rev-parse origin/main`. Never type a hash from memory.
3. In each base, on a branch, move the pin and check it:

   ```bash
   sed -i 's|lou-lib.git#lou-[0-9a-z.]*|lou-lib.git#lou-24|' platformio.ini
   grep -n 'lou-lib.git#' platformio.ini       # 21:lib = https://github.com/sweden-mesh/lou-lib.git#lou-24
   ```
   The gdpr README names the pin too: change it there as well.
4. Push each branch, start its CI and wait for green:

   ```bash
   gh workflow run run-unit-tests.yml -R sweden-mesh/<repository> --ref <branch>
   gh workflow run fork-pr.yml -R sweden-mesh/<repository> --ref <branch>
   ```
   Then fast-forward `main` to the branch and push `main`.
5. Move lou-lib's `ci.yml` base pins to the three new `main` heads (step 1.3).

## 3. Build the candidates

Build one candidate in each repository. CI builds; it never signs, tags or publishes.

1. Get the release key's public half:

   ```bash
   tools/lou-tool.sh manifest.py --pubkey ~/.config/mccontrol/release.key
   ```
   It prints 64 hex. It must be `38A263C4…325C` (step 0.2).
2. Start the build matrix in each base. Always give `revision`: its default (`lou-24rc2`) is old.

   ```bash
   gh workflow run fork-matrix.yml -R sweden-mesh/MeshCore-lou-core --ref main \
     -f ref=<full sha of main> -f revision=lou-24 -f release_pubkey=<64 hex> -f companions=yes
   gh workflow run fork-matrix.yml -R sweden-mesh/MeshCore-lou-observer --ref main \
     -f ref=<full sha of main> -f revision=lou-24 -f release_pubkey=<64 hex>
   ```
   Only core has the `companions` input. A run takes 15 to 60 minutes. Each leaves the artifact
   `candidate-lou-24`: the images, the unsigned manifests with their aliases, and `SHA256SUMS`.
3. Make sure the run's job "Every Observer image is baked for this repository's channel" is green
   (Observer and gdpr).

## 4. Sign and check each candidate

1. Download each candidate:

   ```bash
   gh run download <run id> -R sweden-mesh/MeshCore-lou-observer -n candidate-lou-24 -D "$W/cand-obs"
   gh run download <run id> -R sweden-mesh/MeshCore-lou-core -n candidate-lou-24 -D "$W/cand-core"
   ```
2. Sign the Observer candidate, from the Observer base. Give `-k` as an **absolute** path: the
   script changes into the candidate directory before it reads the key, so a relative path fails
   with `FileNotFoundError`. Do not give `-p`.

   ```bash
   cd <MeshCore-lou-observer checkout>
   tools/lou-tool.sh release-candidate.sh -c "$W/cand-obs" -t v1.19.0-lou-24 \
     -k ~/.config/mccontrol/release.key -o "$W/out-obs"
   ```
   The target repository comes from `-r`, else `LOU_OTA_REPO`, else `GITHUB_REPOSITORY`, else the
   base's `build.sh`. In the Observer and gdpr bases it is the base's own repository. Expect:

   ```
   OK: 68 builds default to prod (https://github.com/sweden-mesh/MeshCore-lou-observer/releases/latest/download) and carry all named channels
   release v1.19.0-lou-24 to sweden-mesh/MeshCore-lou-observer: 207 assets in …/out-obs (136 signed manifests, 102 of them aliases, firmware-index.json, firmware-combinations.json), key 38A263C44AF0...
   to upload as a draft: (cd …/out-obs && gh release create v1.19.0-lou-24 --repo sweden-mesh/MeshCore-lou-observer …)
   ```
   (The counts are lou-24rc2's: 34 boards, 136 manifests.)
3. Sign the core candidate. Core's `build.sh` names no repository, so give `-r`:

   ```bash
   cd <MeshCore-lou-core checkout>
   tools/lou-tool.sh release-candidate.sh -c "$W/cand-core" -t v1.19.0-lou-24 \
     -k ~/.config/mccontrol/release.key -r sweden-mesh/MeshCore-lou-core -o "$W/out-core"
   ```
   Without `-r` it stops: `no repository to release to: give -r owner/name`, exit 2. Core has no
   manifests (`0 signed manifests`): its images have no pull OTA.
4. Read a refusal as a stop. The script writes no out directory when it refuses. The most important
   one is the channel check: `REFUSED: an image above is baked for another OTA channel than
   <repository>'s`. It means the candidate is for another repository. Observer and gdpr images have the
   same names, and `sig2` does not cover the lineage, so never work around this check. Other
   refusals: a hash that is not what `SHA256SUMS` says, an image of another revision, an Observer
   image without this key's public half, a manifest that does not fit its image, an ESP32 image
   larger than its app slot, a board of `tools/board-images.txt` with an image missing or one too many.
5. Do the size gate. Compare the candidate with the previous release's candidate:

   ```bash
   "$PYTHON" /code/Mesh-Health/Meshcore-observer-autoreply/l24-34-compare.py <previous candidate dir> "$W/cand-obs" --tol 32768
   ```
   The script is on the release host only, not in a repository. It prints the names on one side only
   and each image's size change. Exit 1 means a board was lost or added, or an image grew or shrank
   by more than the tolerance. Then the operator decides. For the first release from the new
   repositories, the gate is the equivalence gate against the fork (`--tol 16`, L24-34): the operator
   decides on its known exceptions (Xiao S3 −80 B, three ikoka_stick nRF52 images +32 B).
6. Check the count against GitHub's limit of 1 000 assets for each release: `ls "$W/out-obs" | wc -l`.
   The script also refuses more than 1 000.
7. Put the release notes in each out directory as `RELEASE_NOTES.md`.

### The list of combinations: `firmware-combinations.json`

Most boards have two repeater images: `asarrc`, and from lou-25 `base`, without the three features
(operator 2026-12-29). A board that `asarrc` does not fit has `base` and every combination
that fits, some of them with a part left out (operator 2026-12-23). `tools/board-images.txt` is the
one source: the build plan, the pull request check, the refusal above and this file are all made from
it. `release-candidate.sh` writes the file into the out directory, so it is an asset of each release
from lou-24, beside `firmware-index.json`:

```json
{
 "format": 1,
 "release": "v1.19.0-lou-25",
 "parts": {"at": "at, a remote command held until a set time", "…": "…"},
 "images": [
  {"board": "RAK_4631_repeater", "features": "base", "leftOut": []},
  {"board": "RAK_4631_repeater", "features": "asarrc", "leftOut": []},
  {"board": "wio-e5_repeater", "features": "asrc", "leftOut": ["get-config", "filter", "at", "ladder"]}
 ],
 "repo": "sweden-mesh/MeshCore-lou-core",
 "lineage": "core",
 "sig": "<128 hex>"
}
```

- `images`: one row per board and combination in the release, by board and then in the order `base`, `as`,
  `ar`, `rc`, `asar`, `asrc`, `arrc`, `asarrc`. A combination with no row does not fit that board,
  or fits only without the battery cut-off.
  `board` and `features` are those of `firmware-index.json`, which has the files. Companion images are
  not in it.
- `leftOut`: the parts this image is built without, as keys of `parts`; empty when it has everything
  its features bring. A part that belongs to a feature the image does not have is not named (an `asar`
  image has no `at`, and does not say so).
- `parts`: every part that can be left out, each with a short English text. A page with texts of its
  own uses the keys: `get-config`, `at`, `trigger`, `retx`, `filter`, `mesh-clock`, `ladder`, `upkeep`.
- `sig`: as in `firmware-index.json`; `tools/manifest.py verify-index` checks either file.

A reader ignores a key it does not know; `format` changes only if one of these changes meaning.

## 5. Bench the candidate

Do this before every pre-release and every release (the firmware working agreement on the release host,
`/code/Mesh-Health/planning/firmware/WORKING-AGREEMENT.md`, "OTA bench before any pre-release"). The host suites cannot see a stack, and CI only compiles.

1. On SE-JKP-LOUTEST (ESP32 Observer), flash the candidate's own image by USB.
2. Run `ota check` and `ota update` against a signed image on a channel no field node follows
   (the new repository's `beta`, or a numbered pre-release). Both complete with no restart other
   than the update's own. `get ota` reports the result.
3. On SE-JKP-LOUTEST2 (XIAO nRF52840, no Wi-Fi), flash the core image by DFU. Check `ver` and that
   the settings are kept.
4. Write both results in the bench note (`/code/Mesh-Health/planning/firmware/bench-lou24-<date>.md`).

## 6. Publish core and Observer **[operator go]**

Do this for core and then for Observer. Use the commit that CI built (step 3.2).

1. Tag the built commit (annotated) and push the tag:

   ```bash
   git -C <base checkout> tag -a v1.19.0-lou-24 <full sha that was built> -m "lou-24 · Observer"
   git -C <base checkout> -c credential.helper='!gh auth git-credential' push https://github.com/sweden-mesh/MeshCore-lou-observer.git v1.19.0-lou-24
   ```
2. Upload as a draft. Run the command that `release-candidate.sh` printed, with `--verify-tag`
   added, so that GitHub uses the pushed tag and makes no tag of its own:

   ```bash
   (cd "$W/out-obs" && gh release create v1.19.0-lou-24 --repo sweden-mesh/MeshCore-lou-observer \
     --title v1.19.0-lou-24 --notes-file RELEASE_NOTES.md --draft --verify-tag ./*)
   ```
   Nobody sees a draft, and no node fetches one.
3. Give the release its lineage title:
   `gh release edit v1.19.0-lou-24 -R sweden-mesh/MeshCore-lou-observer --title "lou-24 · Observer"`
   ("lou-24 · core" in core, "lou-24 · Observer-gdpr" in gdpr).
4. Check the draft: the asset count and names are those of the out directory
   (`gh release view v1.19.0-lou-24 -R sweden-mesh/MeshCore-lou-observer --json assets -q '.assets|length'`).
5. Publish it as Latest:

   ```bash
   gh release edit v1.19.0-lou-24 -R sweden-mesh/MeshCore-lou-observer --draft=false --latest
   ```
   From this moment every node on a new Observer image with `ota.auto on` takes it, outside
   00:00 to 06:00 node-local.
6. Check that the new channel serves the signed manifest:

   ```bash
   curl -sL https://github.com/sweden-mesh/MeshCore-lou-observer/releases/latest/download/Heltec_v3_repeater_observer_mqtt-arrc.json \
     | "$PYTHON" -c 'import json,sys; m=json.load(sys.stdin); print(m["version"], m["file"])'
   ```
   It prints `esp32s3-v1.19.0-lou-24-asarrc-<hash> https://github.com/sweden-mesh/MeshCore-lou-observer/releases/download/v1.19.0-lou-24/…`.
   Before the first release this URL gives 404.
7. Put the same build on the new `beta` (Observer and gdpr only). The manifests name the versioned
   tag, so `beta` needs the manifests only:

   ```bash
   # the first time only:
   gh release create beta -R sweden-mesh/MeshCore-lou-observer --target main --prerelease \
     --title "beta (lou-24)" --notes "The beta channel: the manifests of the build on test." \
     $(ls "$W"/out-obs/*.json | grep -v '/firmware-')
   # every later time:
   gh release upload beta -R sweden-mesh/MeshCore-lou-observer --clobber \
     $(ls "$W"/out-obs/*.json | grep -v '/firmware-')
   gh release edit beta -R sweden-mesh/MeshCore-lou-observer --title "beta (lou-24)"
   ```
   Do not move the `beta` tag: moving a tag needs a force-push, and the nodes read only the
   manifests. **Every refresh of the new `beta` also refreshes the old `beta` pointers (step 7).**
8. Check the firmware page. With the `FIRMWARE_PAGE_TOKEN` secret set, the publish starts the
   page's index (the `firmware-page.yml` run logs `index.yml started`). Without it, the run only
   warns (`FIRMWARE_PAGE_TOKEN is not set`); then run the index by hand:
   `gh workflow run index.yml -R sweden-mesh/firmware`. The secret is set by the operator only.

## 7. The old `beta` pointers **[operator go]**

The old `beta` pre-release (`sweden-mesh/MeshCore-lou`, tag `beta`) gets pointers to the same build
as the new `beta`. Nodes on lou-21 to lou-23rc2 with `ota branch beta` poll it.

1. Save the old `beta`'s manifests. This copy is the rollback:

   ```bash
   gh release download beta -R sweden-mesh/MeshCore-lou -p '*.json' -D "$W/old-beta-before"
   ```
2. Make the pointer set from the signed Observer release directory, with the release key's public
   half (no key file):

   ```bash
   cd <MeshCore-lou-observer checkout>
   tools/lou-tool.sh manifest.py pointer "$W/out-obs" "$W/ptr" <64 hex public half>
   ```
   Expect `…: 136 pointer manifests (102 aliases) to sweden-mesh/MeshCore-lou-observer v1.19.0-lou-24,
   34 images checked; answers all 136 names of 14 old releases`. The tool refuses, and writes nothing,
   when a manifest names the moving `beta` tag, another repository (gdpr included), a revision not
   above lou-23, a field too long for an old node, or when an old name has no answer. The tool needs
   lou-lib `lou-24rc5` or later.
3. Upload the pointers into the existing old `beta`. Do not use the `gh release create beta …` that
   the tool prints with `--tag beta`: the old `beta` release exists, so `create` fails.

   ```bash
   gh release upload beta -R sweden-mesh/MeshCore-lou --clobber "$W"/ptr/*.json
   gh release edit beta -R sweden-mesh/MeshCore-lou --title "beta (pointer to lou-24)"
   ```
   The old `beta` also holds a `firmware-index.json` of lou-23rc2. No node reads it; leave it.
4. Check the old `beta` channel:

   ```bash
   curl -sL https://github.com/sweden-mesh/MeshCore-lou/releases/download/beta/Heltec_v3_repeater_observer_mqtt-arrc.json \
     | "$PYTHON" -c 'import json,sys; m=json.load(sys.stdin); print(m["version"], m["file"])'
   ```
   The `file` names `MeshCore-lou-observer/releases/download/v1.19.0-lou-24/`.
5. Check that a lou-23rc2 node follows the pointer:
   1. Flash LOUTEST by USB with the lou-23rc2 image of its board, from MeshCore-lou
      `v1.19.0-lou-23rc2`.
   2. Run `ota branch beta`. It answers `channel set to beta, base https://github.com/sweden-mesh/MeshCore-lou/releases/download/beta; run ota update to switch`.
   3. Run `ota check`. It answers `update available: … (rev 23 -> 24)`. On a board with no PSRAM
      and two MQTT sessions it answers `ERR: no room for a third TLS session here …`: go to the next
      step, where update mode reads the manifest.
   4. Run `ota update`. After the update-mode boot, `ver` shows `…-lou-24-…` and `get ota` names
      `MeshCore-lou-observer`.
   5. Let the image prove itself (one signed command, for example `cmd ping` from mccontrol, or ten
      minutes with an MQTT publish). Then reboot it. `ver` must still show lou-24 (no rollback).
   6. Run `ota branch prod`.
6. Soak for at least 3 days. Write the start date in the release record. The soak passes when no
   node on the old or new `beta` reported a refused update or a rollback.

## 8. The prod pointer marked Latest **[operator go]**

This step moves every Observer node on the old prod channel. It has its own go, after the soak.

1. Make sure, before the go:
   - the soak (step 7.6) passed;
   - the firmware page's index and mccontrol skip a release with no images (L24-45, L24-48);
   - the new Observer release is Latest in MeshCore-lou-observer (step 6.6).
2. Make the pointer set again, for the final release, with no `--tag` (the tag is then the target's,
   `v1.19.0-lou-24`):

   ```bash
   tools/lou-tool.sh manifest.py pointer "$W/out-obs" "$W/ptr-prod" <64 hex public half>
   ```
3. Run the command it prints, with `--target fork/observer`. The pointer tag is on the frozen
   `fork/observer` head (also the old repository's default branch):

   ```bash
   gh release create v1.19.0-lou-24 -R sweden-mesh/MeshCore-lou --target fork/observer \
     --title 'v1.19.0-lou-24 · pointer to sweden-mesh/MeshCore-lou-observer' \
     --notes 'Pointer manifests: the images are in sweden-mesh/MeshCore-lou-observer v1.19.0-lou-24.' \
     --latest "$W"/ptr-prod/*.json
   ```
4. Check the old prod channel:

   ```bash
   gh api repos/sweden-mesh/MeshCore-lou/releases/latest -q .tag_name          # v1.19.0-lou-24
   curl -sIL https://github.com/sweden-mesh/MeshCore-lou/releases/latest/download/Heltec_v3_repeater_observer_mqtt-arrc.json \
     | grep -iE '^(HTTP|location)'                                                  # ends HTTP/2 200
   curl -sL https://github.com/sweden-mesh/MeshCore-lou/releases/latest/download/Heltec_v3_repeater_observer_mqtt-arrc.json \
     | "$PYTHON" -c 'import json,sys; print(json.load(sys.stdin)["file"])'          # names MeshCore-lou-observer
   ```
5. Check a bench node on the old prod channel: as step 7.5, with `ota branch prod` instead of
   `ota branch beta`.
6. Watch for 48 hours. After 48 hours, the new images' downloads exceed the bench's own:

   ```bash
   gh api repos/sweden-mesh/MeshCore-lou-observer/releases/tags/v1.19.0-lou-24 \
     -q '[.assets[]|select(.name|endswith(".bin"))|.download_count]|add'
   ```
   **Stop rule:** at any report of a refused or rolled-back update, mark the previous release Latest
   again (Rollback, below) and tell the operator.

## 9. gdpr **[operator go]**

Do steps 3 to 6 in MeshCore-lou-gdpr, with the same revision as core and Observer (or the next one),
when its own preconditions are met (the gdpr fork's review passes, a gdpr fork tag cut after them,
and the page token). First see that the base holds all of the gdpr fork's reviewed work: on 2026-12-26 it
lacked the last review round, and no test showed it. In the gdpr base (empty output = all of it is there):

```bash
git fetch -q https://github.com/sweden-mesh/MeshCore-observer-gdpr.git feat/gdpr
git log --oneline HEAD..FETCH_HEAD
```

Sign from the gdpr base, so the default repository is MeshCore-lou-gdpr.
**gdpr gets no pointer**: no lou-gdpr node exists on the old channel, and the pointer tool refuses a
gdpr release (`REFUSED: 144 problems, nothing written`).

## 10. Release candidates

**No candidate while the version's backlog has open tasks, not even after a full day's work.** When it is
empty: one, and never more than one a day. One fix or feature never gets a candidate of its own. Until then, build and bench from the commit: such an image is
named by its commit hash, never by an `rc` number, and the bases may pin lou-lib by commit. Tag lou-lib once,
with the candidate. Number candidates `rc1`, `rc2` and so on, and use no number for a bench build.

A release candidate has a revision that ends in `rc` or `rc<n>` (`lou-24rc1`, tag
`v1.19.0-lou-24rc1`). Do steps 1 to 5 as for a release. `release-candidate.sh` then prints a
`gh release create … --draft --prerelease`. GitHub's `latest` skips a pre-release, so no prod node is
offered it. To put a candidate on test:

1. Publish it as a pre-release (`gh release edit <tag> -R <repository> --draft=false`).
   **[operator go]**
2. Put its manifests on the new `beta` (step 6.7). **[operator go]**
3. Refresh the old `beta` pointers to it (step 7, steps 1 to 4). The pointer tool accepts an rc tag;
   it refuses the `beta` tag. **[operator go]**

## 11. Verify and document

1. Make sure each release is Latest in its repository:
   `gh api repos/sweden-mesh/<repository>/releases/latest -q .tag_name`.
2. Make sure the firmware page lists the new release (https://sweden-mesh.github.io/firmware/).
3. Write the release record (`/code/Mesh-Health/planning/firmware/`): the go (date and the operator's words), the
   built commits, the run ids, the asset counts, the bench results, the soak dates, the watch result.
4. Move the done rows to the done log (the `done-log` skill).
5. Delete the scratch directory after the release: `rm -rf "$W"`.

## Rollback

| What went wrong | Do | Result |
|---|---|---|
| A bad image in a new repository, after an earlier release there | `gh release edit <previous tag> -R sweden-mesh/<repository> --latest` | the older build is the newest on offer. Nodes do not downgrade, but no more nodes take the bad one |
| A bad image in the first release of a new repository | `gh release edit v1.19.0-lou-24 -R sweden-mesh/<repository> --prerelease` | `latest/download` gives 404; nodes see no manifest and keep their image |
| The prod pointer moves nodes to a bad build | `gh release edit v1.19.0-lou-22 -R sweden-mesh/MeshCore-lou --latest` (the previous Latest) | old-channel nodes are offered lou-22 again, which they have; nodes already moved stay |
| The old `beta` pointers name a bad build | `gh release upload beta -R sweden-mesh/MeshCore-lou --clobber "$W"/old-beta-before/*.json` | the old `beta` offers the previous build again |
| A pointer set misses a manifest name | add the missing manifest to the pointer release (`gh release upload … <name>.json`) | the tool's old-name check makes this rare |
| An image with a wrong channel that boots | none over the air: a cable flash | `release-candidate.sh` and the build both refuse such an image, and the bench is the last gate |

The bootloader rollback covers a bad boot only. A node returns to its old image when the new one
never proves itself ([ota.md](ota.md), "The new image must prove itself").

## Until when

The pointer steps (7 and 8) are part of every lou release until the first release after
2027-12-31. After that, no pointer is published. A node still on the old channel then answers
`up to date: the channel offers an older build` and keeps running. The old repository is never
archived before 2028: an archived repository cannot get releases.
