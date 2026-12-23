# Manage a mesh with ptobctl

Copyright (c) 2026 Jonathan Yantis. MIT.

Use `ptobctl mesh` to edit and check the same JSON backup as the
[web flasher](https://ptob.dev/flasher/). Jump to [mesh files](#manage-one-mesh-file-with-chrome-and-the-cli)
for offline planning. Direct USB commands use Python 3.11+ on macOS for
T096 and HT1 setup. Firmware installation is separate. Use a trusted, exclusive USB host.
Anyone controlling the wired console can replace enrollment. Factory and
boot checks prevent mistakes and replay. They do not authenticate the host.
Only clean common candidates support the write and reset commands.

## Start offline

Build the [common firmware](../../firmware/common/provisioning/README.md#one-image-per-nordic-board)
and run the paired checks. Copy the [commented configuration](../../firmware/common/provisioning/node.example.toml)
to an ignored local directory. Only the advertised name is required.
Use the existing private enrollment file with `group_id`, `key_epoch` and
`psk`. It must be an owner-only regular file, such as mode 0600. Keep
credentials out of the TOML, command line, terminal history and logs.

```sh
python3.11 -B tools/ptobctl prepare-update --target t096 --bundle artifacts/mesh-t096
python3.11 -B firmware/common/provisioning/node_config.py t096 artifacts/local/node.toml
python3.11 -B tools/ptobctl/test_cli.py
CC=clang python3.11 -B firmware/common/provisioning/usb_fixture.py artifacts/deps
```

`prepare-update` checks the local bundle and reports its digest, bounds,
storage layout, build classification and margins. It does not access USB,
drain a live device, request bootloader entry or authorize installation.
A successful preflight can still report `DEVELOPMENT_NOT_FLASHABLE`.
Host writes refuse dirty-source builds. The existing firmware integrity
gate prevents normal mesh startup from a dirty build.

## First T096 hardware test

1. Obtain a reviewed clean build and separate authorization for the exact
   factory ID. Verify board, current image, ownership, recovery, diagnostic
   capacity and protected ranges using the [T096 guide](../../docs/t096/build.md).
   Verify that the installed image and loader leave the proposed banks free.
   A historical application can extend into the new map area. Stop on
   unexpected bytes. Never erase those pages simply because setup is blocked.
2. During authorized maintenance, preserve crash evidence and verify the
   installed application and protected pages by readback. Keep the radio
   ledger, diagnostics, journal, credentials and recovery regions intact.
   Never use a mass erase. Do not use this tool to install firmware.
3. A blank enrollment opens setup automatically. On an enrolled common
   image use `enter-setup` with the same target, bundle and silicon arguments
   as `status`. This runs the ordinary prepare and drain procedure and commits
   a one-shot setup request inside the original READY deadline. Allow the
   watchdog reset and USB re-enumeration, then verify the new boot. Holding
   the primary button at startup remains a fallback. Stop other serial users.
   Set `PTOB_ID` to the verified 16-digit lowercase factory ID.

```sh
python3.11 -B tools/ptobctl status --target t096 --bundle artifacts/mesh-t096 \
  --silicon "$PTOB_ID"
```

4. For **empty banks with both generations zero**, the first setup command is
   shown below. Replace both generation values with those from status for
   subsequent operations. Supply the current registry even on first enrollment.
   It must include this factory ID and board family. Reserve explicit
   `--empty-map` for a reviewed recovery without aliases.

```sh
python3.11 -B tools/ptobctl provision --target t096 --bundle artifacts/mesh-t096 \
  --silicon "$PTOB_ID" --generation 0 --map-generation 0 \
  --config artifacts/local/node.toml --enrollment artifacts/local/group.json \
  --name-map artifacts/local/registry.json
```

5. Each transaction has a 60-second window. The host confirms the staged
   action over USB. T096 writes enrollment first, then names and the battery
   flag. If the second step fails, check status and use `map` with the current
   generations, config and map. A previous map becomes stale when enrollment
   changes.
6. Check the returned generations. Use `restart` with the same arguments
   as `status` for a normal boot. Use `bootloader` from idle setup only for
   separately authorized maintenance with verified recovery. Both commands
   acknowledge the request. Verify actual return by the expected USB
   identity and a new boot or the correct bootloader volume.
   Re-enter setup on a fresh boot to verify the new generations and changed
   boot nonce. Restart normally and check mode, advertised name, display
   aliases and fresh authenticated admission. Check RC and GM on the same
   application hash, power-cycle persistence, USB timing, protected-page
   preservation and crash capacity. Stop on new faults or uncertain results.

HT1 requires its own bundle and `--target ht1`. Omit `--map-generation`.
It stores names and enrollment together. Resubmit the full configuration,
name map and credentials with `provision` to replace them. The saved menu
role takes precedence. Firmware updates must follow the separate
[HT1 update_firmware procedure](../../docs/ht1/build.md). Pass
`unit=(factory, label)` to that procedure for common images to bind the
reviewed external identity and use the new runtime USB label.

## Recovery and limits

- `storage` and `map_state` use 0 for quarantine, 1 for empty or tombstoned,
  2 for cleanup required, 3 for active and 4 for stale. HT1 has no separate
  map, so ignore its map fields. `p4: 0` blocks mutations.
- After timeout, disconnect, lost reply or uncertain readback, stop. Reboot
  into setup and inspect status before choosing any new action. No automatic
  retry. Only `cleanup` or `cleanup-map` can reconcile a pending bank. Check
  generation and provenance first. A new confirmation erases only the
  unselected bank. Quarantine requires separate recovery review.
- `reset` revokes enrollment by committing a higher-generation tombstone.
  It preserves unrelated settings and diagnostic history. T096 map bytes
  can remain stale. For an empty display projection, use `map --empty-map`
  while still enrolled. This is not a forensic wipe.
- USB and flash contain plaintext credentials. Use a trusted host and cable.
  File permissions and checksums do not authenticate
  firmware. Avoid serial captures during setup.

## P4 wire format

Send `identify` and LF for public capabilities, boot, identity and generations.
Each request uses ASCII `P4`, hexadecimal bytes and LF. The little-endian
header is `<QQHBB` for silicon, boot nonce, sequence, operation and payload
length. Append 0–64 payload bytes and a little-endian IEEE CRC32 over header
and payload. Stop and wait for `P4 <next sequence> <result>` and LF. The
sequence begins at one and cannot wrap within a boot. Duplicate, misordered
or corrupt frames cancel staging.

| Operation | Body |
| --- | --- |
| E, M, R | Expected uint64 generation and SHA-256 of the uncommitted enrollment, map or reset record |
| C, D | Expected uint64 enrollment or map generation for explicit cleanup |
| W | Next contiguous chunk |
| K | One ASCII byte repeating the opening action. Validate, display, program, verify and retire the old bank |
| B, U | Empty. Request normal restart or UF2 entry from idle setup |
| A | Empty. Discard staging |

The [record codec](../../firmware/common/provisioning/codec.py) supplies
128 bytes for T096 enrollment and 4,092 bytes for T096 maps or HT1 snapshots.
Only the device programs the commit word. Acknowledgments contain no key.
The host checks the resulting generations with a second identify request.

## Browser integration checks

The [browser module](browser.mjs) encodes P1 records for all eight targets.
Heltec V4 GM requires an image that declares both runtime modes. It uses fixed-width lowercase hexadecimal strings
for group and silicon IDs, BigInt for generations, a Map for names and a
32-byte Uint8Array for the enrollment key. Use a browser with Web Crypto
and JSON.parse reviver source support. No device or credential storage is
provided.

Use `identify` with an independently established target, silicon ID and build.
The caller owns port permission, exclusive access, the setup boot and all
deadlines. `provisionBlank` is limited to first enrollment on empty banks.
For a T096 with two active banks, `replaceT096` requires a separate explicit
decision and a fourth argument with the reviewed `boot`, `next`, `generation`
and `mapGeneration`. Both generations must be positive BigInts. The previous
map becomes stale after the enrollment commit until the new map commits.
Keep a recovery copy and warn that existing membership and names will change.

For HT1, `replaceHT1` writes membership and names together. The chart is separate.
For an enrolled T096, `updateT096Map` refreshes only the active name map.
Review the exact boot, sequence and generations immediately before writing.

The operations expect an async exchange of one ASCII line including LF for one reply
within the supplied millisecond limit. Never interleave status polls. Reject
partial reads and disconnects. On any error close the transport, reconnect
and inspect every bank before deciding what to do. Never retry a commit.
A reboot reply still requires reconnection, a fresh boot and verification
of effective state. No method in these modules installs firmware.

Run the synthetic transcript and cross-target record checks from the root
with Node 22 and Python 3.11 or newer.

```sh
node tools/ptobctl/test_browser.mjs
python3.11 -B -m unittest discover -s tools/ptobctl -p test_browser_records.py
```

The [release preview verifier](release.mjs) accepts only a non-installable
preview, a detached test signature and a complete asset. Supply an independent
pin for tag, channel, target board, firmware version, layout, commit and digest.
Supply a trusted exportable Ed25519 public verification key and a revocation
set of tags, asset digests and SHA-256 fingerprints of public SPKI bytes.
The [offline test](../../firmware/common/provisioning/test_release_download.mjs)
uses ephemeral keys and simulated pins. See the [release guide](../../docs/web-flasher-releases.md)
for the remaining production approvals.

## Manage one mesh file with Chrome and the CLI

Use Node.js 22.12+ and Python 3.11+ from the firmware repository root.
The CLI and website use the same `ptob.mesh/v1` format and validation module.
All `mesh` commands are offline. Run `python3.11 -B tools/ptobctl mesh --help`
for options. Store the file under ignored local artifacts. It contains names
and any bound factory IDs. Keep it out of Git and support logs.

```sh
mkdir -p artifacts/local/mesh
file=artifacts/local/mesh/my-mesh.json
python3.11 -B tools/ptobctl mesh init "$file" --name "Home"
python3.11 -B tools/ptobctl mesh add "$file" --node gm --name GM-01 --target t096 --role GM --revision 1
python3.11 -B tools/ptobctl mesh check "$file"
python3.11 -B tools/ptobctl mesh show "$file"
```

The file's UUID distinguishes local plans. It never selects a radio mesh.
A revision records desired settings. Each edit retains the previous revision's
canonical SHA-256 in `history`. The checks detect accidental conflicting edits.
They cannot authenticate an untrusted file. Review the full plan before use.

In **My Mesh**, choose **Mesh settings** and **Restore backup**.
After editing, choose **Download backup**. Import the download back into the original file with
`python3.11 -B tools/ptobctl mesh import "$file" --from "$download"`.
Open the latest file before changing editors. Stale and divergent histories
are refused. Keep both copies and reapply intended changes to one branch.
Encrypted simulator backups have a different format. No automatic cloud sync
or private key import is involved.

### Public membership and rotation

New plans reference `ptob-public-1.0-rc1`, group `254f0edf987d14b9`,
epoch 2. The group is the first eight SHA-256 bytes of the UTF-8 string
`PToB public group v1` with no newline. The public 32-byte interoperability
key is defined in [mesh.mjs](mesh.mjs). Other people can impersonate members.
Do not rely on public membership as evidence of identity, authority or time
quality. A private group requires the [private enrollment workflow](../../docs/security/psk.md).

To upgrade an earlier epoch-1 preview plan, save a backup and run
`python3.11 -B tools/ptobctl mesh rotate-public "$file" --revision "$revision"`.
This advances the local plan only. Devices using different credentials cannot
authenticate each other. Reprovision every retained member deliberately,
one at a time. Expect service interruption. The previous key cannot be used
to start a new enrollment from a legacy plan.

### Bind and provision one clock

Use these target IDs in the shared file. A plan describes the required
hardware and radio settings. The flasher checks the connected build.

| CLI target | Device | Role |
| --- | --- | --- |
| `t096`, `ht1` | T096, HT1 | GM or RC |
| `hv4` | Heltec V4 | RC by default, GM with a compatible image, GNSS and PPS |
| `n30`, `w12`, `twatch` | Heltec V3, W12, T-Watch | RC |
| `corese`, `ss3` | CoreSE, StickS3 | RC without LoRa |

Use `--battery
installed` or `--battery absent` on T096 when known and `--rotation
counterclockwise` on N30 when needed. The advertised name fits 24 UTF-8 bytes.
Supply a separate `--alias` for names outside the ASCII display alphabet.
Only verified bound devices participate in the projected name map.

For an authorized T096 in idle setup, verify the actual factory ID independently
and use a reviewed common bundle matching the running source. Follow the
[maintenance checks](../../docs/t096/build.md) before operating hardware.
Set `PTOB_ID`, `bundle` and `revision` from that review. Never use a sample ID.

```sh
python3.11 -B tools/ptobctl status --target t096 --bundle "$bundle" --silicon "$PTOB_ID"
python3.11 -B tools/ptobctl mesh bind "$file" --node gm --target t096 --silicon "$PTOB_ID" --revision "$revision"
python3.11 -B tools/ptobctl mesh plan "$file" --node gm
```

The last command reports a blank-bank projection. Use the **new** revision
after binding. Only if both banks are empty with generations zero, run the
following once on a trusted USB host.

```sh
python3.11 -B tools/ptobctl provision --mesh "$file" --node gm --revision "$revision" --public \
  --target t096 --bundle "$bundle" --silicon "$PTOB_ID" --generation 0 --map-generation 0
```

Follow the restart and fresh-boot checks above. On any uncertain or partial
result, inspect status before deciding what to do. Never retry blindly.
Existing enrollment requires explicit `--replace` and current generations.
That operation can move a private clock into the public group. A T096 `map`
update can use `--mesh`, `--node` and `--revision` with exact observed
generations to refresh aliases. HT1 carries names in the full enrollment.
After adding nodes, update previously provisioned maps separately.
Removing a node from a file cannot revoke a credential.

### Review an exported name map

Keep a copy of the last synchronized plan before importing a new export.
Use the validated revision from `mesh check`. Write the registry to a fresh
private path separate from both inputs.

```sh
umask 077
python3.11 -B tools/ptobctl mesh names "$file" --from "$previous" --revision "$revision"
python3.11 -B tools/ptobctl mesh registry "$file" --revision "$revision" \
  --metadata "$existing_registry" > "$new_registry"
```

`names` checks plan ancestry and reports changes to bound display aliases.
Its review list covers previously bound clocks that may have an older map.
A newly bound clock needs the current map during setup. The report cannot
determine installed firmware, device connectivity or completed writes.
Chrome stores its last USB observations separately for each site. Importing
the plan into another site or using the CLI leaves those observations unverified.

`registry` emits schema 1 for offline image checks. Omit `--metadata` when
there are no local hardware UUIDs to preserve. Only matching factory IDs and
board families can carry over a UUID. All aliases come from the mesh plan.

For a T096 already on the intended mesh, confirm the battery preference in
the plan. The display page includes that preference. Use fresh setup status
from the exact device and matching bundle before running the following command.

```sh
python3.11 -B tools/ptobctl map --target t096 --bundle "$bundle" --silicon "$PTOB_ID" \
  --mesh "$file" --revision "$revision" --node "$node" \
  --generation "$generation" --map-generation "$map_generation"
```

Verify the map generation advanced once and enrollment stayed unchanged.
Restart and confirm normal service. If a write is interrupted, inspect status
before deciding how to recover. HT1 requires a reviewed full enrollment
replacement. Explicit Nordic LoRa settings require a reviewed
radio-capable build. Use **Apply settings & names** in the web flasher for all six ESP32 targets
running compatible common firmware.

### Additional planning fields

Use `mesh timing FILE --dual on --tx NODE --revision R` to designate one
LoRa transmitter, or omit the transmitter to plan reception only. Use
`--dual off` to turn it off. Node options include `--rx on|off|default`
and `--duty hot|usb|normal`. The optional JSON fields are `dual`, `tx`,
`rx` and `duty`. Keep the CLI and browser modules at matching revisions.
The P1 export refuses unsupported plans. Verify effective radio settings
and timing separately on the device.

### Chrome updates

The site uses the [GitHub firmware catalog](../../docs/web-flasher-releases.md).
There is no local job server or prepared callback. Use the shared JSON file for
CLI exchange. Browser checks of a signed prerelease do not authorize writing
it to a board. The CLI remains available for separate operator workflows.

### Dual timing

Use `mesh timing FILE --dual on --tx NODE` to designate one Nordic GM.
Use `mesh plan FILE --node NODE` to check each device. Other Nordic nodes
default to RX. Use `mesh set FILE --node NODE --rx off` for an exception.
Provision the updated plan on each clock. Disable any previous transmitter
before starting the new one. A name-only update cannot change the radio.
