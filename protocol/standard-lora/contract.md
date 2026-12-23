# PToB 1.0 · Standard LoRa candidate

Use Standard LoRa alongside [Standard BLE](../standard-ble/README.md) for one-way dual timing. The candidate preserves the existing Fixed500 LR encoding. MR changes the radio and cadence using the same packet layouts. Wire freeze review and hardware qualification are open. Firmware versions advance separately.

## Profiles

| Parameter | LoRa LR | LoRa MR |
| --- | ---: | ---: |
| Schedule ID, decimal | 8 | 9 |
| Spreading factor for every packet | 11 | 10 |
| Pair period | 30 s | 15 s |
| Slots between ordinary META | 12 | 24 |
| Paired META delay field, 10 ms units | 622 | 658 |
| META / SYNC / FOLLOW airtime, µs | 787456 / 263168 / 295936 | 426496 / 131584 / 164352 |

Both profiles use 922.4 MHz, 500 kHz bandwidth, CR 4/8, LDRO off, 12 preamble symbols, explicit header, payload CRC, normal IQ and SX1262 sync word 0x1424. Match the selected schedule and radio before admission. Reject unknown IDs. Reserve new IDs for future profiles retaining this contract. Version incompatible encodings independently.

Use one designated GM-role emitter. Election does not transfer the radio designation. It may send qualified GNSS time or eligible authenticated BLE time. Listeners select a local context independently of credentials. Require fresh authenticated META on a change. BLE stays preferred. LoRa alone grants no authority to serve BLE, become GM or discipline USB time. Independent UTC error remains unknown.

## Wire 3

Offsets are zero-based. Integers are little-endian. Every packet starts with 0x4c, revision 3, kind and flags, then schedule. The low nibble of byte 2 selects META (2), SYNC (3) or FOLLOW (4). Only META can set bits 7 (pair announced) and 6 (time valid). Other bits are zero. No DISC, ACK or ranging exchange is defined.

| Record | Byte offsets before its final 16-byte tag |
| --- | --- |
| META · 112 bytes | 4, 12, 20, 28, 36, 44 hold six 64-bit values for emitter, emitter boot, root, root boot, parent and parent boot. 52, 56, 60, 64, 68 hold 32-bit source epoch, stream, seed, cursor and serial. 72 holds 64-bit UTC ns. 80 holds a 16-bit zone ID and 82 a signed 16-bit offset in minutes. 84 holds a 16-bit delay. 86 holds source kind. 87–95 are zero. |
| SYNC · 24 bytes | 4 holds the 32-bit pair cursor. |
| FOLLOW · 32 bytes | 4 holds the same 32-bit cursor. 8 holds the nonzero 64-bit UTC ns of the original physical SYNC launch. |

Own GNSS (1) requires root equal to emitter and zero parent fields. BLE (2) requires a different root, a nonzero parent distinct from the emitter and a parent boot. Emitter, boot, root, root boot, epoch, stream, seed, serial and META UTC must be nonzero. Unknown zone is 0 with offset −32768. Other zones follow the [coarse TZ encoding](../time-zone-v1/README.md). A paired META requires valid time and a delay of 1–700 units. Otherwise the delay is zero. Invalid time withdraws the live clock. META time orders observations and does not timestamp a precision event.

Use the [group MAC](../../firmware/t096/protocol/group_auth.c) with the first 16 bytes of HMAC-SHA256 over the eight ASCII domain bytes, group version 1, 64-bit group ID, 32-bit key epoch and body. All lengths include the tag.

- META uses `PTL3MET1` and the first 96 bytes.
- Build the context under `PTL3CTX1` from the four-byte META header with flags cleared, bytes 4–63, source kind and three zero bytes.
- SYNC and FOLLOW use `PTL3SYN1` and `PTL3FOL1` respectively. Prefix the packet body excluding its tag with the 16-byte context tag.

Require exact length, canonical encoding, valid authentication and advancing replay state. Retain per-emitter replay floors across radio changes. Enforce same-boot seed continuity, advancing serial, UTC and stream on context replacement, and cursor progression. Never combine different profiles, streams, boots, capture epochs or cursors. The pair cursor advances by two per completed pair. Require a fresh META beyond the receiver’s 32-cursor recovery window. Preserve first-contact replay limitations.

## Timing

META is due at train start and every 360 s from its last confirmed slot. Retry a missed META on the next eligible slot. SYNC targets slot +7 s. FOLLOW targets 2.5 s after physical SYNC completion and must launch within 4.5 s. Apply the original event map. Use the receiver's hardware HeaderValid edge after CRC and RxDone confirmation. Consume a pending SYNC once, within 7 s. The strict physical hold expires at 120 s. Backdate the 420 s observation lease by META airtime from HeaderValid. These bounds remain independent of estimation and display.

The Nordic implementation charges airtime plus 10 ms per packet against a per-boot rolling 90 s/hour budget. Nominal reservations are 77.46704 s/hour for LR and 80.18960 for MR. No catch-up bursts. See [Nordic controls and calibration](../../docs/t096/lora-profiles.md).

## Conformance

[Reference vectors](vectors.json) list paired META, unpaired valid META, withdrawal, SYNC and FOLLOW in that order for each profile. Each variant is a separate test. The [offline verifier](check_vectors.py) uses public synthetic inputs, checks the production codec on each schedule and rejects cross-profile and altered records.

```sh
python3 -B protocol/standard-lora/check_vectors.py --deps artifacts/deps
```

Copyright (c) 2026 Jonathan Yantis. MIT.
