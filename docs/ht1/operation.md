# Operate the PToB Time Card

The HT1 uses the T096 timing core. Use the shared guides for group setup, GM7
roles, admission, LoRa timing, and source expiry. [Set up a group](../GETTING_STARTED.md) ·
[GM7 operations](../t096/gm-operations.md) · [GM7 implementation](../t096/gm7-implementation.md) ·
[Passive LoRa](../t096/lora-protocol.md)

## Controls and screens

Tap either front button to advance or wake the saver. Hold for two seconds to
open the menu. In the menu, tap to advance and hold to select. On BLE / System,
release after at least 1.5 seconds and before two seconds to show the LED key.
Use the primary button to wake from System OFF.

| Screen | What to read |
| --- | --- |
| Clock | Local time and source, analog dial and beat badge, local PPS lamp, RMS, PLL lock, and reception bars. The bars prefer recent selected-parent BLE delivery and fall back to fresh LoRa RSSI. |
| BLE / System | Packet and system lights, each input’s UTC, their same-tick offset in ns, and drift in ppb. Amber `HOLD` retains the last readings briefly. Expired comparisons show dashes. |
| Precision | Source, servo, RMS, GNSS fix dimension, satellites used, physical PPS or qualified hold, ACTIVE or HOT time, and the current qualification reason. Local GNSS and PPS stay visible during LoRa fallback. |
| Shadow PPS | Local GNSS PPS compared with the received BLE clock. The screen reports session state, elapsed time, signed mean, RMS, P95, P99, maximum, and sample counts. |
| LoRa | RX timing and inferred quality, or TX permission, status, and airtime. |
| Minimap | Position relative to the configured TX site, LoRa signal or last RX age, and RMS. [Set up a minimap](minimap.md) |

LoRa starts in RX. GM can request TX manually under the configured transmitter
binding and source gates. The RC LoRa submenu offers RX and Back.

The clock’s PPS lamp and white LED follow fresh physical edges after positioning.
After qualification, `PPS HOLD` can retain the established mapping while the PPS
stream remains continuous. The GNSS field reports the fix independently. A
missing edge, capture restart, or phase step withdraws hold. BLE and LoRa can
supply the display while local GNSS acquires.

In RC mode, a running BLE Shadow PPS window can span up to three seconds
between eligible PPS samples when the same authenticated timing stream resumes.
The window skips stale BLE projections and temporary LoRa fallback samples.
Loss of qualified PPS, a capture epoch or timing stream change, or a longer
BLE gap ends the window. The next window starts after its normal settle period.

During BLE acquisition, the clock can show the authenticated time zone and amber
`COARSE` time from an authenticated GM JOIN or a fresh relay original. The dial
and PLL continue to show acquisition state.

The analog saver starts after ten minutes idle with usable timing. It moves the
dial and dims the backlight. After thirty minutes in the saver, live local PPS
wakes the clock and starts a new idle interval. Loss of usable timing wakes the
clock at any point.

The BLE / System lights redraw at a target of 4 Hz. Blue shows RX, green TX,
white a current state, and red a fault. The lower row tracks BLE enablement,
authorization, recent renewal, a usable map, PLL lock, physical PPS, GNSS fix
(`FX`), HOT, current time-zone metadata, and owner or queue faults. During a
brief gap the readout can hold for up to three seconds. The lights continue to
show current reception and timing state.

## Mobile RC selection

HT1 collects three seconds of automatic discovery when the scanner is available.
After 750 ms without usable timing from a previously locked parent, it looks for
a freshly heard, authenticated relay. Signal strength and delivery history can
put a stronger idle relay ahead of a weak publisher. An empty path earns no RC1
preference. An HT1 following a verified RC4 stays a receive-only leaf.

Early searches start after 12 s without admission, 35 s in PENDING, 12 s without
periodic sync after admission, or 8 s without usable time after sync. During an
unstable episode, brief usable samples leave scan collection running. A restarted
periodic sync clears the episode after the quality window settles. After eight
seconds of sustained degradation, HT1 can hand off during a brief usable sample
if another relay has a clear quality advantage. A healthy path keeps its parent,
and the current trial continues if no alternate qualifies. The controller drains
its current periodic sync before admitting a replacement.

Failed relay trials can be retried after five, ten, then twenty seconds. After
cooldown, a fresh signal can outweigh past failures. RC1 preference weighs in
alongside signal strength and delivery history. Every new parent requires fresh
admission and a usable timing map. Unadmitted relays use acquisition retries and
more frequent initiation windows within the connection deadline and start
budget. The USB event journal records early handoffs as RC retry detail 6.

An established relay renews in the background while periodic timing continues.
After three minutes the receiver starts renewal, allowing up to twelve seconds
to connect and up to two seconds after connection for authenticated exchange.
The original lease expiry caps both windows. Retries use the rolling start budget.

Copyright (c) 2026 Jonathan Yantis. [MIT](../../LICENSE).
