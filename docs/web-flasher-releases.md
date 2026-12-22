# Selective firmware releases for the web flasher

Copyright © 2026 Jonathan Yantis. MIT.

A maintainer chooses the boards for each release. Ordinary builds stay local.
A W12-only release leaves the other boards on their previous approved tags.
Keep separate stable and prerelease pins for each target. A pin identifies
the repository, tag, channel, board, firmware version and asset digest.
Never select a repository-wide latest release. PToB 1.0 identifies the wire
protocol. Firmware versions advance independently.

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
   HT1 still requires its host journal procedure. Keep N30 experimental.
   HTV4 RC requires an existing compatible P1 layout. It cannot replace a
   primary or migrate a partition table through this path.
3. After separate approval, sign the exact approved manifest bytes using a
   dedicated release key. Ship a detached signature alongside the manifest
   and approved assets at
   `https://github.com/yantisj2/PToB/releases/download/<tag>/ptob-<target>-<version>.bin`.
   Use a new tag for every correction. Change only the selected site pins.
   Production signing, key rotation, revocation, publication and deployed
   browser fetch checks remain open.
4. Verify signatures, pins, transitions and the entire download before any
   device drain. Test cross-origin delivery from the deployed site. If needed,
   restrict a read-only relay to approved hosts, tags and filenames.
   Keep installation disabled until the device-specific path passes review.

Start browser integration with the [synthetic T096 P4 transcripts](../firmware/common/provisioning/web_p4.md).
Test setup on an already installed image separately from loader support.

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
