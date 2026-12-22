# Shared device display registry

Copyright (c) 2026 Jonathan Yantis. MIT.

[example.json](example.json) shows schema 1 with T096, W12, SS3, M-HAT and macOS entries.
The same schema supports N30, HT1 and HV4. Every ID is synthetic. Keep a real deployment registry in an ignored
local file. Use `--registry` with device-bound builders that support it. On macOS run
`sh clients/macos/build.sh --registry FILE` from the repository root.
Common T096 and HT1 applications accept `--name-map` through
[USB setup](../tools/ptobctl/README.md). Include the exact silicon ID and target from first enrollment.
Keep credentials separate.

Before each device-bound CoreSE, SS3, HV4 or T-Watch deployment, compare
the retained bundle with the current registry outside the bundle.

```sh
python3.11 -B tools/check_device_map.py --bundle "$bundle" --registry "$registry"
```

Stop on mismatch. Rebuild stale maps from the authoritative registry.
The check verifies the device binding, full snapshot, generated header and
presence of ID, offset and alias arrays in the application. Compiler layout
changes may require review. Verify installation and displayed names separately.
Offline-only and development builds remain ineligible for deployment.

Heltec WiFi LoRa 32 V4 uses target `hv4` for both base and GNSS assemblies.
Add only verified factory identities. See [HV4 setup](../docs/hv4/build.md).

M-HAT entries use target `mhat` with the verified 64-bit factory device ID.
Use a display alias such as `MH-1`. The Particle serial is a separate identity.
The alias does not change GM priority.

The `devices` object maps each nonzero 16-digit lowercase device ID to `alias`
and `target`. Optional `uuid` is a separately assigned canonical 128-bit UUID;
it does not replace or derive the wire ID. Aliases may repeat. IDs and supplied
UUIDs must be unique. The validator rejects duplicate JSON keys, unknown fields,
unsupported targets, more than 128 entries and aliases outside 1–24 portable
ASCII display characters. This narrower display subset is not a wire-name change.

Device-bound images compile the chosen map into read-only firmware; macOS
generates read-only Swift aliases. W12 and SS3 use
registry aliases, then a bounded hexadecimal fallback; unknown identity stays
unknown. For T096, authenticated,
non-default advertised names take precedence, then the local registry alias,
then the last four ID digits. An unknown identity remains unknown. Registry
entries confer no membership, role, election preference or source validity.
Never select a flashing destination by alias alone.

Run `python3 registry/test_registry.py` for schema and actual T096 UI lookup tests.
W12 and N30 Standard BLE builds require `--name-map`. The builder saves
the registry snapshot alongside the image. [P1 app updates](../docs/firmware-setup.md#w12-and-n30-on-existing-p1-storage)
preserve stored names. Check all aliases against the configuration readback
before and after installation. Renaming a peer requires a separate map update.

## N30 arrival onboarding

The offline N30 target reserves N3-1 and N3-2 without inventing device IDs.
After each factory MAC is verified, the [N30 onboarding tool](../firmware/n30/tools/onboard.py)
atomically merges its `n30` row into the ignored shared map and emits the
matching private device input. [Commands and arrival gates](../docs/n30/build.md).
This file operation neither changes installed maps nor accesses hardware.

T-Watch Ultra device rows use target `twatch`. Add real bindings only after
factory identity verification; the target supports the SX1262 variant only.

HT1 uses the target value `ht1`. Bind each five-character unit name, such as
`HT1-1` or `HT1-2`, only after verifying the factory identity. The HT1 build
uses the selected deployment map for device-bound images and an isolated
synthetic fixture for offline builds.
