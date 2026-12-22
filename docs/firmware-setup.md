# Install and configure a mesh clock

Copyright (c) 2026 Jonathan Yantis. MIT.

Start with the board marking and verified factory identity. A display name
can change. Use the build guide in your row for the SDK, wiring, recovery
requirements and application boundaries. Run commands from the repository
root on a clean commit. The public tools build and inspect images. Installation
requires a reviewed device-specific writer and exclusive access to USB.

| Board and build guide | Image | Where settings live |
| --- | --- | --- |
| [T096](t096/build.md) | Common Fixed500 GM/RC | Enrollment and a separate name map with optional battery setting |
| [HT1](ht1/build.md) | Common Fixed500 GM/RC | Combined enrollment and names. Saved menu role takes precedence |
| [W12](w12/build.md) | Experimental common RC, base board without GNSS | P1 storage on the matching factory-app layout |
| [N30](n30/build.md) | Experimental common RC | P1 storage on the matching OTA layout, including screen rotation |
| [Heltec V4](hv4/build.md#private-device-configuration) | Device-bound RC or GNSS GM build | Private build inputs and supported on-device controls |
| [T-Watch Ultra](twatch/build.md#inputs-and-build) | Device-bound receiver | Private build inputs and saved face selection |

## Prepare a common image

Build once per board. Never interchange binaries between rows. For T096
and HT1, install the [pinned dependencies](t096/build.md#prerequisites-and-dependencies)
and use the SDK Python. Substitute `ht1` for `t096` for a Time Card.

```sh
board=t096
bundle="artifacts/mesh-$board"
artifacts/deps/venv/bin/python "firmware/$board/tools/build.py" \
  --common-image --deps artifacts/deps --out "$bundle"
python3.11 -B tools/ptobctl prepare-update --target "$board" --bundle "$bundle"
```

Run the [paired checks](../firmware/common/provisioning/README.md#one-image-per-nordic-board).
Reject a dirty or development-only candidate. T096 DC is a separate GNSS/USB
image. Never select it as a mesh mode.

For W12 or N30, activate the target's ESP-IDF environment and follow the
[ESP build commands and layout table](../firmware/common/provisioning/README.md#esp-development-images).
Check the complete table and selected slot on the device. The 24 KiB store
starts at `0x400000` on W12 and `0x33a000` on N30. Stop if the layout differs.
An application update cannot create that partition. A migration needs its own
exact-device review and authorization.

## Set the name and role

Copy the [commented example](../firmware/common/provisioning/node.example.toml)
to a fresh private file under `artifacts/local/`. A minimal receiver needs one line.

```toml
name = "Roof clock"
```

Add `boot_mode = "GM"` on a GNSS-equipped T096 or HT1 to offer time.
RC is the default. The board supplies its receive correction. Use
`battery_installed = true` only on a T096 with a battery or
`screen_rotation = "counterclockwise"` on an inverted N30.
Check the file offline with the matching target name.

```sh
python3.11 -B firmware/common/provisioning/node_config.py t096 artifacts/local/node.toml
```

Keep [group credentials](security/psk.md) in a separate owner-only file.
Use the [name map](../registry/README.md) for peer aliases. The clock discovers
local meshes and requires fresh authenticated admission after a change.
A rename does not grant access. For HV4 and T-Watch, use the device JSON,
enrollment and registry inputs in the board guide instead of this TOML.
Keep the resulting device-bound binaries private.

## Install and verify

1. Match factory ID, installed image, boot and board to the maintenance record.
   Verify the recovery image, flash boundaries, protected data and fault capacity.
   Check that an older app does not occupy new storage. Stop on unexplained bytes.
2. On HT1 use [update_firmware](ht1/build.md#firmware-update-checks) for every
   update. Archive and verify the entire journal. Clear occupied slots once
   through the reviewed procedure. Require 16 free slots before installation
   and again on the fresh boot. Preserve any new fault and stop.
3. Complete the board's bounded shutdown and enter its loader within the
   original deadline. Write only the reviewed application range. Compare actual
   readback with the image and verify the protected prefix, final sector tail
   and other protected data. Preserve existing settings during an update.
4. On T096 or HT1, an empty device enters USB setup automatically. For an
   enrolled common image use `enter-setup`. Follow the [USB commands](../tools/ptobctl/README.md)
   to read `status`, supply the current generations, `provision` and `restart`.
   T096 uses a second generation for its map. HT1 takes the complete snapshot.
   A routine firmware update with intact settings needs no enrollment write.
5. On W12 or N30 use a reviewed P4 host over USB Serial/JTAG or UART0,
   respectively. An enrolled unit accepts `identify` followed by LF during
   the first two seconds. Empty units enter setup directly. The public
   `ptobctl` live commands support only T096 and HT1. Without a compatible
   ESP setup host, defer installation on an empty device.
6. Verify a new boot, exact firmware identity, stored generations, display
   name, role, map and fault capacity. Confirm fresh admission and the
   expected parent before using time. After an uncertain reply, read status
   again before deciding what to write. Record timing qualification separately
   from installation and from independent PPS measurements.
