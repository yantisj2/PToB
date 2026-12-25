# Selective firmware releases for the web flasher

Copyright © 2026 Jonathan Yantis. MIT.

A maintainer chooses the boards for each release. Ordinary builds stay local.
A W12-only release leaves the other boards on their previous approved tags.
The flasher discovers published signed catalogs per target. Stable takes
priority over prerelease, then the highest numeric version wins. Bump the
version for changed bytes. Conflicts at the winning version block that board.
Never select a repository-wide latest release. PToB 1.0 identifies the wire
protocol. Firmware versions advance independently.

## Stable v1 releases

Use `--channel stable` and a tag such as `firmware-v1-t096-0.15.473`
for the corresponding reviewed build. The asset is
`ptob-v1-t096-0.15.473.bin`. The example version is illustrative.
Use the exact version from the build receipt. Omit RC suffixes for stable
builds. The manifest keeps protocol `1.0`, setup `P4` and storage `P1`.
Sign the final manifest with status `signed-release` only after review.
Preserve previous signed releases and their exact recovery bytes.

For UF2, hash the original bytes of `INFO_UF2.TXT`, including CRLF line endings.
Verify the loader, export family and predecessor application on hardware.
Do not derive loader fingerprints from text copied into a terminal.

## Historical Nordic prerelease

[0.15.470 RC 1](https://github.com/yantisj2/PToB/releases/tag/firmware-nordic-0.15.470-rc.1)
contains the T096 and HT1 application binaries from source
`946b65297f4bd2258664f46a5f7e0c6744253bca`. It uses a detached Ed25519
signature over the exact manifest bytes. The release key is separate from
the public mesh PSK. Pin the public key independently of the download.
The prerelease SPKI in base64 is
`MCowBQYDK2VwAyEAoLlu8K5m09NIjPW4ll/YxhbzIt8/vHYBflzQ3wBJTe0=`.
The manifest SHA-256 is
`18c7d94dc2a26f793672960470578b7b0a6980385c48d5aa69a8fb908b495e61`.

The signed catalog is for distribution and verification. It has no approved
installation transitions. The local preview checker below only accepts
unsigned review manifests. For this prerelease verify the detached signature
and file hashes from a fresh download before use.

```sh
openssl pkeyutl -verify -pubin -inkey ptob-prerelease-ed25519.pem -rawin \
  -in ptob-manifest-v1.json -sigfile ptob-manifest-v1.sig
shasum -a 256 ptob-manifest-v1.json ptob-*.bin
```

Chrome can select an idle supported runtime for one-shot setup entry,
then verify P4 identity, generation changes, reboot and runtime role.
The browser updater must retain records and stop if any journal slot is
occupied. Never infer support for stock or other bootloaders from the board
name alone. A browser test with a virtual drive cannot qualify physical
loader writes or recovery.

## Prepare a local preview

Use a trusted clean checkout and the [common build guide](../firmware/common/provisioning/README.md#esp-public-review).
Native validation runs host simulations from the supplied Nordic bundles.
Use only reviewed local inputs. All selected bundles must share the exact
source commit. Use Python 3.11 and the pinned SDK environment for Nordic
checks. The output directory must be new.

```sh
tag=firmware-preview-01
python3.11 -B firmware/common/provisioning/release_catalog.py \
  --tag "$tag" --channel prerelease --commit "$(git rev-parse HEAD)" \
  --target w12 artifacts/local/review-w12 \
  --target n30 artifacts/local/review-n30

node firmware/common/provisioning/test_release_download.mjs \
  "artifacts/local/release-previews/$tag"
```

Remove a target line to stage one board. Add `--target hv4 artifacts/local/review-hv4`
for the HTV4 receiver. For [Nordic common images](../firmware/common/provisioning/README.md#one-image-per-nordic-board),
add `--deps artifacts/deps` and one or both of `--target t096 artifacts/mesh-t096`
and `--target ht1 artifacts/mesh-ht1`. The command writes only application
binaries and `ptob-manifest-v1.json`. It creates no Git tag, upload or release.
Keep the entire preview private until reviewed. A matching digest confirms
file identity only. The Node 22 test uses a temporary signing key, exercises
Web Crypto verification and rejects changed bytes, wrong pins, revoked tags
or assets, missing files and truncated downloads.

## Approval gates

1. Review a clean, tagged build and the exact selected assets. Scan for
   credentials, identifiers, private paths and names. Keep receipts, maps,
   compiler output, bootloaders and partition tables local. Reject device-bound
   commissioning packages. The preview always denies installation and has
   empty transition lists.
2. Before enabling a transition, bind the hardware revision, loader, transport,
   installed layout, predecessor, recovery image, readback rules, retained
   settings and minimum host version. Record post-install identity and tested
   rollback policy. Reject missing information. Preserve all protected bytes.
   HT1 requires its full diagnostic archive and verified empty journal. Keep N30 experimental.
   HTV4 RC requires an existing compatible P1 layout. It cannot replace a
   primary or migrate a partition table through this path.
3. After separate approval, sign the exact approved manifest bytes using a
   dedicated release key. Ship a detached signature alongside the manifest
   and approved assets at
   `https://github.com/yantisj2/PToB/releases/download/<tag>/ptob-<target>-<version>.bin`.
   Use a new tag for every correction. Keep the signing key outside Git.
   Changes to the trust root or the installation contract require site review.
4. Verify signatures, pins, transitions and the entire download before any
   device drain. Test cross-origin delivery from the deployed site. If needed,
   restrict a read-only relay to approved hosts, tags and filenames.
   Keep installation disabled until the device-specific path passes review.

Start browser integration with the [synthetic T096 P4 transcripts](../firmware/common/provisioning/web_p4.md).
Test setup on an already installed image separately from loader support.

## Release push

Use Node 22 from the repository root. Stage only clean common applications
from one commit and source snapshot per tag. Use a new lowercase
`firmware-*` tag. Push the reviewed source commit through the normal Git
workflow first. Leave the tag uncreated for the publisher. Branch pushes
and ordinary firmware builds never publish assets.

Keep the original unsigned preview intact. In a separate ignored approval
directory, place the reviewed `ptob-manifest-v1.json` and its 64-byte
detached Ed25519 signature `ptob-manifest-v1.sig`. Approval changes
`release_approved` to true and `status` to `signed-release` for stable or
`signed-prerelease` for prerelease. Set `radio_startup` only for reviewed
builds that implement it. Keep `install_allowed` false and
`supported_upgrades` empty for download-only releases, including ESP.

### ESP32-S3 application updates

Only N30, W12 and HV4 have the common-layout ROM update path. Gate each
transition on a physically reviewed upgrade. Keep SS3, CoreSE and T-Watch
download-only until their factory layout and USB recovery paths are verified.
The signed predecessor must remain available from GitHub. A private review
build, a matching version string or a different partition layout cannot
authorize an update.

Set the new image's `install_allowed` flag only with a matching entry in
`supported_upgrades`. Use `transport=ESP-ROM`, `retention=preserve` and
`readback=app-and-tail`. Include these predecessor fields.

| Field | Reviewed value |
| --- | --- |
| `board`, `version`, `commit`, `source` | Target, prior version, Git revision and exact application build ID |
| `recovery`, `size`, `sha256`, `md5` | Prior signed release tag, application byte count, SHA-256 and ESP ROM checksum |
| `layout` | SHA-256 of the partition sector at 0x8000, identical across the transition |
| `boot_sha256` | SHA-256 of bytes from 0 through 0x7fff |
| `ota_sha256` | For app0 only, SHA-256 from 0xe000 through 0xffff for the reviewed app0 selection |

The browser verifies and retains recovery bytes before stopping the radio.
The first ROM inspection binds the complete protected prefix and configuration
to the connected clock. The installer repeats identity and shutdown checks,
compares those regions before erase, reads back the app and sector tail and
compares protected regions again. The saved mesh plan is applied separately
after a verified reboot. No transition permits partition migration.

### Nordic USB installs

For Nordic USB installs, set `install_allowed` only on the corresponding
image and include the tested predecessor in `supported_upgrades`. Each entry
requires board, version, commit, source digest, size, sha256, matching
recovery digest and loader digest of INFO_UF2.TXT. The contract uses
`transport=UF2`, `readback=CURRENT.UF2`, `return=identical-app`,
`retention=preserve` and `host=1`. Only a separately verified legacy export
may set `export_family` to 0x239a0071 (decimal in JSON).
Never sign a device-specific manifest. Do not use a mesh key for signing.

### Configure the offline signer once

Use a trusted POSIX checkout. Point the repository's local Git configuration at
the existing owner-only Ed25519 PEM file. Linked worktrees share the setting.
Keep the key in a durable private location outside tracked files. The setting
stores only its absolute path. If the key moves, update the setting and rerun
the check. Never generate a replacement to get past a pin mismatch.

```sh
tool=firmware/common/provisioning
git config --local ptob.releaseSigner /absolute/path/to/release-key.pem
node "$tool/sign_release.mjs" check
```

### Review and sign each tag

Set `tag` to the exact preview tag. Save the reviewed policy under
`artifacts/local/release-policies/$tag.json`. It has exactly two fields.
For a download-only image without radio startup, use
`{"radio_startup":false,"supported_upgrades":[]}`. For updates, enter only
the reviewed transitions described above. Keep object key order and transition
order fixed when reproducing a signature. Each listed board gets install
permission only when its transitions pass catalog validation.

```sh
tool=firmware/common/provisioning
node "$tool/sign_release.mjs" check
node "$tool/sign_release.mjs" review "$tag"
```

Review uses an ephemeral key to exercise the catalog verifier and compare all
applications against the preview. Inspect the printed source, board versions,
hashes and transitions. Record the displayed SHA-256 of the exact compact
manifest bytes. After approval, set `digest` to that recorded value. Avoid
piping fresh review output directly into signing.

```sh
node "$tool/sign_release.mjs" sign "$tag" "$digest"
```

Signing repeats validation, checks the digest, then verifies the detached
signature and staged files before installing the approval directory. A repeat
with identical bytes verifies the existing approval. A different approval
requires a new tag. Keep the preview, policy and approval together locally.

### Publish and verify production

```sh
tool=firmware/common/provisioning
approval="artifacts/local/approvals/$tag"
PTOB_PREVIEW="artifacts/local/release-previews/$tag" node --test "$tool/test_publish_release.mjs"
node "$tool/publish_release.mjs" "$tag" "$approval"
# Only after separate publication approval, with GH_TOKEN in the environment
node "$tool/publish_release.mjs" "$tag" "$approval" --publish
```

The test uses a temporary key and a simulated GitHub API. The default command
checks the real signature, preview equality and binary hashes offline.
Only the publication command uses a repository-scoped token with Contents write
permission. It creates a GitHub draft, uploads just the signed manifest,
signature and listed preview applications, checks each upload and downloads
it for byte comparison. It checks the draft again before publishing and
verifies the new tag points at the selected source. On failure, inspect the
draft or published tag before retrying. Never replace an existing release.
Verify the public catalog and downloads after publication. Allow two
five-minute refresh intervals for the relay and open browser tabs.

For each tag expected to be selected in production, run this read-only check
before opening a device. It checks the live board selection, exact manifest,
signature and every application against the local approval. It needs neither
the signer nor a GitHub token. A superseded tag will fail selection.

```sh
node "$tool/publish_release.mjs" "$tag" "$approval" --verify-live
```

The standalone verifier and public bootstrap constants are the selected
MIT modules shared with the PToB site under `src/lib/`. Their original
SHA-256 values are `9d8372fb2e5860e24f4cde96da26d9b5373bae153fc7113161a265b3591ee63e`
for `firmware-catalog.mjs` and
`06e2e512be6e0544ad4f3c89ceb89e679b45f984ad525afea7722579a2273722`
for `firmware-pin.mjs`. Keep both implementations in sync when changing
the release format. Ordinary verification needs no site checkout.

## Scope of the ESP integration check

The host tested the three exact application previews from commit
`0c804e94811ace20d5b30c3326d381e8f29e9956`. One device per target passed
application readback, protected storage checks, reboot, live P4 identification
and reconnect. All three reported sync in the final sample. W12 and experimental
N30 retained prior enrollment and maps. N30 also retained preferences.
HV4 RC used an authorized host migration from the two-slot OTA layout,
followed by first enrollment and a separate map. The host verified the
configuration bytes after reboot and compared the journal with its archive.
The common RC image does not capture new journal entries.

The JavaScript client replayed the three identify and reboot exchanges.
Chrome exercised a synthetic T096 session, verified all three local ESP
assets with a temporary key and rejected altered copies. No physical browser install,
deployed-origin download, rollback or power interruption was tested.
These checks do not measure continuity, failover or timing accuracy.
Keep live installation disabled until the approval gates above pass.
