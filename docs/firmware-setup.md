# Install and configure a mesh clock

Copyright (c) 2026 Jonathan Yantis. MIT.

Choose the board and **installed storage layout** first. PToB 1.0 Standard
BLE specifies radio compatibility. P1 stores settings. P4 handles wired
setup. None authorizes a flash write. Start from a clean commit and run
commands from the repository root.

| Board and build guide | Image | Configuration path |
| --- | --- | --- |
| [T096](t096/build.md) | Common Fixed500 GM/RC | USB enrollment, separate map and battery setting. DC is a separate GNSS/USB image |
| [HT1](ht1/build.md) | Common Fixed500 GM/RC | USB enrollment and names together. The enrolled role applies on restart |
| [W12](w12/build.md) | Standard BLE100 receiver | Existing P1 factory layout, configuration at `0x400000` |
| [N30](n30/build.md) | Experimental BLE100 receiver | Existing P1 OTA layout, app0, configuration at `0x33a000` |
| [CoreS3-SE](corese/build.md), [StickS3](ss3/build.md) | Device-bound receiver | Add `--standard-ble` to the board build |
| [HV4](hv4/build.md) | Common RC or device-bound primary | RC uses P1 OTA app0 with storage at `0x400000`. Keep GM/RC primary installations separate |
| [T-Watch](twatch/build.md) | Device-bound | Use board-specific inputs and controls |

For the web flasher, [prepare an offline release preview](web-flasher-releases.md).
The browser modules verify downloads and generate setup records. Browser
installation remains disabled.

## Public mesh setup

Use [one versioned JSON plan in Chrome and ptobctl](../tools/ptobctl/README.md#manage-one-mesh-file-with-chrome-and-the-cli)
to plan clocks, verify bindings and provision one common Nordic device at a time.
The 1.0 candidate uses a shared public group. Anyone can impersonate a member.
Use a separate private group for restricted membership.

## Prepare private inputs

Verify each factory ID. Save [group enrollment](security/psk.md) in an
owner-only file and [display aliases](../registry/README.md) in a separate
registry under ignored `artifacts/local/`. Keep device-bound images private.
Use Python 3.11 or newer for setup and audit. Only the trusted host should
own the USB port. Keys travel in plaintext during provisioning. Keep them
out of TOML, terminal arguments and captures.
Aliases grant no access. Discover the mesh locally and require fresh
authenticated admission on context changes.

## T096 and HT1

Build once per board with the [pinned SDK](t096/build.md#prerequisites-and-dependencies).
Set `board=ht1` for the Time Card. Use fresh output directories.

```sh
board=t096
bundle="artifacts/mesh-$board"
artifacts/deps/venv/bin/python "firmware/$board/tools/build.py" \
  --common-image --deps artifacts/deps --out "$bundle"
python3.11 -B tools/ptobctl prepare-update --target "$board" --bundle "$bundle"
```

Run the [paired checks](../firmware/common/provisioning/README.md#one-image-per-nordic-board).
Reject dirty or development builds. Preflight only inspects files.
The common Nordic image also includes Fixed500 reception. Test LoRa,
host outputs and estimated transmissions separately from Standard BLE.

For first enrollment, copy [node.example.toml](../firmware/common/provisioning/node.example.toml)
to `artifacts/local/node.toml`. Set `name = "Roof clock"`. RC is the default.
Add `boot_mode = "GM"` for a GNSS source. Only T096 accepts `battery_installed`.

```sh
python3.11 -B firmware/common/provisioning/node_config.py "$board" \
  artifacts/local/node.toml --name-map artifacts/local/registry.json
```

After [installation](#install-and-verify), empty devices enter setup.
For an enrolled common image use `enter-setup` only when changing settings.
Follow the [P4 commands](../tools/ptobctl/README.md) with exclusive USB access.
Read `status` for the full factory ID and current generations, then
`provision`, verify and `restart`. T096 commits enrollment before the map.
If interrupted, inspect both generations before repairing the map.
HT1 takes a complete snapshot. Omit `--map-generation` on HT1.
Use the verified 16-digit silicon ID even if the USB label changes.
Preserve valid settings during routine updates.

## W12 and N30 on existing P1 storage

Use the [ESP build and layout guide](../firmware/common/provisioning/README.md#esp-development-images)
in the pinned ESP-IDF environment. Set `catalog` to the verified installed
catalog and `previous_receipt` to its installation receipt. Use the matching
registry. Set `enrollment` to the original owner-only JSON file.
Select `board=n30` for N30. Supply a fresh output directory for each candidate.

```sh
board=w12
bundle="artifacts/local/$board-standard"
registry=artifacts/local/registry.json
python -B firmware/common/provisioning/esp/build.py "$board" --standard-ble \
  --out "$bundle" --name-map "$registry" --p1-upgrade-from "$catalog"
python3.11 -B tools/check_p1_map.py --bundle "$bundle" --registry "$registry" \
  --enrollment "$enrollment" --predecessor "$previous_receipt"
```

Without `--p1-upgrade-from` the build is development-only. The audit
reconstructs all six sectors from generation-one first banks, using the
device alias as its name and clockwise N30 rotation. Stop on mismatch or
unsupported history. The registry snapshot cannot replace stored names.
No estimated TX, RC9 or LoRa runs in these receivers.

An app update cannot create P1. A different table requires separate migration
review. Empty devices require a compatible ESP setup host. For an enrolled
ESP image, send `identify` followed
by LF within two seconds of startup on USB Serial/JTAG (W12) or UART0
(N30). An empty image enters setup directly. The public live
`ptobctl` commands support T096 and HT1 only.

## Install and verify

1. Require exact-device authorization, a reviewed writer, verified identity,
   exclusive ownership, current boot and application, recovery and protected
   ranges. Archive faults and check diagnostic capacity. For every HT1
   update use [update_firmware](ht1/build.md#firmware-update-checks).
   Verify the full journal archive, clear occupied slots once after review
   and require 16 free slots before installation and on the fresh boot.
   Skip journal writes when empty. Never erase new records automatically.
2. Respect the original drain deadline. Write only the approved application.
   Reuse verified recovery. Verify actual readback, protected prefix,
   final sector tail, configuration and partition table. Repeat the P1 audit with
   `--installed "$new_receipt"` on W12 or N30.
3. Confirm the new boot, firmware, generations, name, mode, aliases, fault
   capacity and fresh admission to the expected parent. Stop on new faults
   or uncertain results. Recheck status before any further write. Measure
   timing separately.
