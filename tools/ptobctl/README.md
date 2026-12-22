# USB setup for T096 and HT1

Copyright (c) 2026 Jonathan Yantis. MIT.

`ptobctl` is a macOS Python 3.11+ host for the P4 setup console. Firmware
installation remains a separate operation. Use a trusted, exclusive USB host.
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

The [browser module](browser.mjs) encodes P1 records for T096, HT1, HV4 RC,
W12 and experimental N30. It uses fixed-width lowercase hexadecimal strings
for group and silicon IDs, BigInt for generations, a Map for names and a
32-byte Uint8Array for the enrollment key. Use a browser with Web Crypto
and JSON.parse reviver source support. No device or credential storage is
provided.

Use `identify` with an independently established target, silicon ID and build.
The caller owns port permission, exclusive access, the setup boot and all
deadlines. `provisionBlank` is limited to first enrollment on empty banks.
It expects an async exchange of one ASCII line including LF for one reply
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
