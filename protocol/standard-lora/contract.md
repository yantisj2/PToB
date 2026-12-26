# PToB 1.0 · Standard LoRa candidate

Use Standard LoRa alongside [Standard BLE](../standard-ble/README.md) for one-way dual timing. Wire freeze review and hardware qualification are open. Firmware versions advance separately.

## Current firmware

For current images, use the [four-profile guide](../../docs/t096/lora-profiles.md).
HF uses schedule 11 at 1 Hz, SR uses 10 every 5 s and MR uses 9 every 15 s.
LR now uses [LR62](../../docs/t096/lora-profiles.md#standard-lr62), schedule 12
every 30 s. LR62 sends META at 500 kHz bandwidth and hops between 62.5 kHz
channels for SYNC and FOLLOW. Stored selector 8 remains compatible with LR
settings. Never transmit it as the current LR schedule.

## Earlier Fixed500 candidate

The tables and vectors below describe the three original schedules. They
do not test HF or LR62.

| Parameter | LoRa LR | LoRa MR | LoRa SR |
| --- | ---: | ---: | ---: |
| Schedule ID, decimal | 8 | 9 | 10 |
| Spreading factor for every packet | 11 | 10 | 8 |
| Pair period | 30 s | 15 s | 5 s |
| Slots between ordinary META | 12 | 24 | 36 |
| Paired META delay field, 10 ms units | 622 | 658 | 137 |
| META / SYNC / FOLLOW airtime, µs | 787456 / 263168 / 295936 | 426496 / 131584 / 164352 | 131200 / 41088 / 49280 |

All profiles use 922.4 MHz, 500 kHz bandwidth, CR 4/8, LDRO off, 12 preamble symbols, explicit header, payload CRC, normal IQ and SX1262 sync word 0x1424. Match the selected schedule and radio before admission. Reject unknown IDs. Reserve new IDs for future profiles retaining this contract. Version incompatible encodings independently.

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

Send META at train start and again after the profile interval measured from its last confirmed slot. Retry a missed META on the next eligible slot. Time SYNC from the slot start and FOLLOW from physical SYNC completion.

| Timing | LR and MR | SR |
| --- | ---: | ---: |
| META interval | 360 s | 180 s |
| SYNC target | +7 s | +1.5 s |
| FOLLOW target | +2.5 s | +0.3 s |
| Latest FOLLOW launch | +4.5 s | +1.8 s |
| Pending SYNC lifetime | 7 s | 2 s |
| Observation lease | 420 s | 240 s |

Apply the original event map. Use the receiver's hardware HeaderValid edge after CRC and RxDone confirmation. Consume a pending SYNC once. The strict physical hold expires at 120 s. Backdate the observation lease by META airtime from HeaderValid. These bounds remain independent of estimation and display.

The Nordic implementation charges airtime plus 10 ms per packet against a per-boot rolling 90 s/hour budget. Nominal reservations are 77.46704 s/hour for LR, 80.18960 for MR and 82.28896 for SR. No catch-up bursts. See [Nordic controls and calibration](../../docs/t096/lora-profiles.md).

## Conformance

[Reference vectors](vectors.json) list paired META, unpaired valid META, withdrawal, SYNC and FOLLOW in that order for each profile. Each variant is a separate test. The [offline verifier](check_vectors.py) uses public synthetic inputs, checks the production codec on each schedule and rejects cross-profile and altered records.

```sh
python3 -B protocol/standard-lora/check_vectors.py --deps artifacts/deps
```

Copyright (c) 2026 Jonathan Yantis. MIT.
