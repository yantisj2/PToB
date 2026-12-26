# Operate the PToB Time Card

The HT1 uses the T096 timing core. Use the shared guides for group setup, GM7
roles, admission, LoRa timing, and source expiry. [Set up a group](../GETTING_STARTED.md) ·
[GM7 operations](../t096/gm-operations.md) · [GM7 implementation](../t096/gm7-implementation.md) ·
[Passive LoRa](../t096/lora-protocol.md)

## Controls and screens

Tap either front button to advance or wake the saver. Hold for 3 seconds to
open the menu. In the menu, tap to advance and hold for 1.5 seconds to select.
When the menu says **RELEASE**, let go before starting another hold.
On BLE / System, release after at least 1.5 seconds and before 3 seconds to show the LED key.
After System OFF, use the dedicated hardware power/reset button. Leave both side buttons released to avoid entering the bootloader.

Open **Settings** to adjust the following controls. Tap to advance and
hold to confirm. **Back** leaves a list without applying its highlighted row.

- **Timezone** starts with **Auto ON**. Auto uses the existing local or
  authenticated network timezone. Hold Auto to turn it off and resume the last
  manual choice. The initial manual zone is Chicago.
- **Timezone → Select Zone** groups 119 cities alphabetically. Choose a range, then a
  city. Named zones follow the built-in calendar from 2026 through 2031.
  The display falls back to UTC outside that window.
- **Timezone → UTC Offset** offers UTC−12 through UTC+12 in one-hour steps, including
  UTC+0. A fixed offset never changes for daylight saving time. Choosing a
  city or offset disables Auto. These overrides affect the clock and saver
  only. Timing exports and automatic timezone learning continue separately.
- **GNSS ON/OFF** controls receiver power. Off withdraws local timing and
  position, leaving the radio clocks available. On requires fresh acquisition.
- **LED GNSS/SYNC** selects the white lamp's timing source. GNSS follows
  positioned local PPS. SYNC prefers fresh BLE time, then fresh LoRa time.
  With no eligible source the lamp stays dark. The clock's on-screen PPS
  indicator continues to report local PPS.
- **Screensaver** and **Display Off** set the two inactivity timers.

Tap to scroll through 30 seconds, 2, 5, 15 or 30 minutes, Never and Back.
The dot marks the current choice. Hold to apply or choose Back to cancel.
Both timers count from the last interaction. If Display Off expires first,
the display goes dark directly. Never disables only the selected timer.
The common image uses the enrolled role until you save a GM/RC choice
from the button menu. This requires a successful switch on a switchable
card. USB role changes last until restart. The card saves Settings choices, BLE RX, minimum hop
and LoRa mode. Explicit LoRa enrollment settings take priority at startup.
Let **SAVING** finish before removing power.
**NOT SAVED** means the change is in effect for this session but could not
be verified in flash. The previous verified record is the fallback.
With GM LoRa TX enabled, open **LoRa → Profile** to select LR, MR, SR or HF
even while waiting for a source. The selection lasts until restart. The RX
page shows the tuned frequency in MHz, spreading factor, coding rate and
bandwidth. In LR, META marks discovery and CH00 through CH63 identify
precision hops. A dash indicates no current tuning snapshot.

For portrait, hold the card upright with USB on the right or left for one
second. Keep the upper short edge within about 18° of straight up. For
landscape, hold either long edge up within 30° for half a second. The card
must be fairly still. A brief turn, diagonal pose or flat rest retains the
last orientation. The saver follows the same rules and moves vertically in
portrait. The low-power accelerometer
monitors movement on every page, in the saver and while the panel is off.
Only the LoRa map and GNSS / IMU page request compass samples.
Movement alone leaves the panel asleep. System OFF ends monitoring.

| Screen | What to read |
| --- | --- |
| Clock | Local time and source, analog dial and beat badge, local PPS lamp, RMS, PLL lock, and reception bars. The bars prefer recent selected-parent BLE delivery and fall back to fresh LoRa RSSI. |
| BLE / System | Packet and system lights, each input’s UTC, their same-tick offset in ns, and drift in ppb. Amber `HOLD` retains the last readings briefly. Expired comparisons show dashes. |
| Precision | Source, servo, RMS, GNSS fix dimension, satellites used, physical PPS or qualified hold, and ACTIVE or HOT time. Active GM shows `HOT PEER` with `SELECTED` or `NONE`. Local GNSS and PPS stay visible during LoRa fallback. |
| Shadow PPS | Local GNSS PPS compared with the received BLE or LoRa clock. The screen reports session state, elapsed time, signed mean, RMS, P95, P99, maximum, and sample counts. |
| LoRa | RX timing and inferred quality, or TX permission, status, and airtime. |
| Stability | Current timing, the last primary timing loss with its age and duration, and loss counters for this boot. |
| BLE Proximity / Minimap | View your current GM, relay depth, or receive-only role. In RC, see the BLE timing path and nearby devices. In LoRa, see position relative to the configured TX site, signal or last RX age, and RMS. [Set up a minimap](minimap.md) |
| GNSS / IMU | Read tilt and magnetic direction beside the positioning and movement data in landscape or above it in portrait. Tap again to return to Clock. |

The top-right battery meter shows one to four voltage bands. One amber
segment means low battery. A dash means the reading is unavailable. On USB,
the meter shows a plug while the hardware charger LED reports active charging.
On the portrait clock, the meter moves to the bottom right. It stays in the
header on menus and help screens.
[Battery sensing and preview](build.md#battery-sensing)

LoRa defaults to RX. RX, TX and Off are mutually exclusive. A saved TX
request remains subject to the GM role, configured transmitter binding,
source and airtime gates. RC cannot transmit. Its submenu offers RX and Back.

The **BLE** submenu puts the RX toggle above **Auto RC** and **Min Hop 1**
through **Min Hop 3**. Auto RC can use a GM or an eligible relay. Min Hop
requires an authenticated upstream path at that depth or deeper. The hop
choices are dimmed and skipped while BLE RX is off or the card is in GM mode.
Changing the minimum in RC starts fresh admission. Auto RC is the default.
A saved minimum applies when BLE RX is on in RC. The card restores preferences
without restoring a mesh, parent or authenticated session.

### GNSS / IMU

Hold the display upright for a level horizon. The amber aircraft stays
centered as the horizon moves with tilt. The dial shows all brown when flat
with the glass up and all blue with the glass down. Read the rotating
compass at the amber index. Cyan N marks magnetic north. The letters disappear
when heading is unavailable. The compass uses 16 directions and depends on
[per-card offsets](build.md#motion-checks). The accelerometer estimates tilt
from gravity. Acceleration can disturb the reading.

The two rows show local latitude and longitude in decimal degrees. A lost or
expired position clears both. SV counts satellites used. The bars and adjacent
number show recent peak satellite signal strength in dB-Hz, independent of
position availability. Bars light at 20, 27, 34 and 41 dB-Hz.

IMU shows WAIT while gathering samples, MOVED after sustained motion,
and STILL after ten quiet seconds. A single button press or brief bump
should leave the timer running. Repeated vibration can still trigger MOVED.
The green timer includes those first ten seconds. It shows minutes and seconds,
then hours and minutes, then days and hours. Movement resets it. A gap
over 750 ms restarts observation. Dashes mean no current reading. Smooth travel
can look still.

After 90 seconds of continuous quiet, including the first ten seconds, HT1
requests the receiver’s Static navigation model. Confirmed movement or stale
IMU data requests Portable and restarts the full wait. The same rule runs
on every screen, in the saver and with the panel asleep. STILL reports the
accelerometer estimate. Check [receiver readback](build.md#receiver-motion-model)
for the actual model. Static does not establish a surveyed position or a
timing accuracy bound.

### BLE Proximity and minimap

BLE Proximity uses the shared display aliases. A diamond marks a grandmaster,
a filled square marks a publishing relay, and a hollow square marks an idle
relay. Stronger signals plot closer to the receiver. The cyan link identifies
the selected parent. The chart tracks up to four devices from the existing
passive scan, including peers below the configured minimum hop. Each peer
keeps its quadrant while observed. Its signal is smoothed, and the marker
dims after about eight seconds without a report and expires after about 16.
The footer shows the current parent's timing-packet RSSI and estimated packet
loss. Loss uses smoothed delivery during eligible listening and stays unknown
until a sample completes on the new parent.

The page stays on BLE Proximity during a roam, with the time source shown
in the right panel. After 90 continuous seconds without usable BLE timing,
the page shows the LoRa minimap if LoRa supplies time. Turning BLE RX off
selects the minimap immediately on that page. Fresh BLE timing restores
proximity. Clock selection and expiry operate independently of the page timer.

The clock’s PPS lamp follows fresh physical edges after positioning.
In GNSS mode the white LED starts from the same hardware event used to
timestamp local PPS. In SYNC mode it uses projected UTC second boundaries.
Both modes use a 125 ms pulse. SYNC is a visual indicator with no qualified
output accuracy.
After qualification, `PPS HOLD` can retain the established mapping while the PPS
stream remains continuous. The GNSS field reports the fix independently. A
missing edge, capture restart, or phase step withdraws hold. BLE and LoRa can
supply the display while local GNSS acquires.

For LoRa, Shadow PPS waits for ten seconds of continuous usable PPS and
then shows `WAIT PAIRS` until the clock accepts two more SYNC/FOLLOW pairs.
The PPS confirming the second pair ends warmup. Statistics start on the
next eligible PPS. Warmup does not change the clock or raw PPS records.

In RC mode, a running BLE Shadow PPS window can span up to three seconds
between eligible PPS samples when the same authenticated timing stream resumes.
The window skips stale BLE projections and temporary LoRa fallback samples.
Loss of qualified PPS, a capture epoch or timing stream change, or a longer
BLE gap ends the window. The next window starts after its normal settle period.

During BLE acquisition, the clock can show the authenticated time zone and amber
`COARSE` time from an authenticated GM JOIN or a fresh relay original. The dial
and PLL continue to show acquisition state.

Shadow PPS stays at full brightness while selected, even while waiting for
a signal. The saver and automatic panel sleep stay off. Leaving the page
restarts the idle timer. The usual PPS and source checks still apply.

On other pages the analog saver starts by default after five minutes idle with usable
timing. It moves the
dial and dims the backlight. Its reception bars move with the dial and follow
the clock's BLE delivery and LoRa RSSI rules. By default the panel powers off
after 15 minutes of inactivity. The white LED follows the selected timing source
even when the display is off.
An outage must last at least 250 ms to wake the clock. Either front button can
also wake it.

The BLE / System lights redraw at a target of 4 Hz. Blue shows RX, green TX,
white a current state, and red a fault. During a brief gap the readout can hold
for up to three seconds. The lights continue to show current reception and
timing state.

| Lower-row position | Active GM | Following or acquiring |
| --- | --- | --- |
| 2 | `GM` · serving as active GM | `AU` · timing authorized |
| 3 | `SR` · local timing source qualified | `RN` · recent correction on live BLE timing |
| 4 | `LR` · fresh LoRa comparison input | `MP` · usable timing map |
| 5 | `RT` · current local PPS rate | `PL` · BLE PLL locked |
| 8 | `HOT` · the active GM has selected a successor | `HOT` · this card is qualified as HOT standby |

`BLE`, `PPS`, `FX`, `TZ`, and `FL` show BLE enablement, physical PPS, GNSS fix,
current time-zone metadata, and owner or queue faults in either role. A HOT
selection can persist while the peer's readiness report is missing. See the
[GM7 operations guide](../t096/gm-operations.md#2-establish-active-and-confirm-hot).

## Stability timing history

Tap from LoRa to reach Stability, then tap again for BLE Proximity or the map.
The first line shows UTC, the selected source alias and the BLE relay level
when reported. Local GNSS, LoRa fallback and held time are labeled in the
same row.
The loss row shows the observed cause, elapsed time since the loss started,
and its duration once primary timing returns. Relative time stays useful while
UTC is unavailable.

`LOSSES` counts transitions out of usable primary timing. `INPUT` includes
correction-map expiry, a switch away from a usable parent, and loss of BLE
sync, timing permission, or local GNSS timing. It measures the observed
timing path, which can fail while BLE sync remains active. `DEVICE` counts
losses with a reported internal fault. `UNKNOWN` counts losses without a
matched event or source transition. The loss row can show where correction
delivery stalled, such as a missing follow-up or an unaccepted pair.

`PARENT ROAM` identifies a loss associated with leaving a usable parent.
The amber `ROAM` marker also records a parent change when the last loss has a
different cause. A card can start looking for a new parent after a loss has
already begun. USB events retain the old and new parent identities.

The live counters reset at boot. Export the USB event stream to retain field
evidence across reboots. [USB event and counter format](build.md#stability-timing-events)

## Relay timing limits

HT1 starts serving once eight complete one-second samples average at least
90% usable time, with a live authenticated parent, a valid fit and continuous
PLL tracking. An established RC3 can retain qualification through a short
gap if its last 16 samples average at least 90% and its last eight average
at least 75%. All live output checks still apply.

| Path | Maximum correction age, including upstream time |
| --- | --- |
| Direct acquisition | 250 ms |
| Qualified direct path | 375 ms |
| One relay upstream (RC2) | 500 ms |
| Two relays upstream (RC3) | 625 ms |

Missing packets cannot extend source or session deadlines. An empty relay
packet withdraws precision service. With two or more upstream relays,
**EST** can remain on screen below 750 ms with a continuous clock map and
current source and parent permissions. Its UTC error is unknown. Neither
the display nor an active packet train guarantees BLE or USB output.

## Mobile RC selection

HT1 and T096 share [GM change recovery](../t096/build.md#recovery-after-a-gm-change).
In automatic selection a previously timed path that loses service can
move to a newly announced GM before the ordinary relay timeout. The hop
floor and forced parent still apply.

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

Failed admission exchanges retry the selected relay within its acquisition
trial and the rolling start budget. If HT1 leaves that relay, it can select it
again after a cooldown of 20, 40 or 80 seconds for a relay that never supplied
usable timing in that trial, or 5, 10 or 20 seconds for one that did. After
cooldown, fresh signal can outweigh past failures. RC1 preference weighs in
alongside signal strength and delivery history. Every new parent requires fresh
admission and a usable timing map. The USB event journal records early handoffs
as RC retry detail 6.

Cold relay setup has one extra start per minute when the ordinary start budget
is full, with at least ten seconds since the last start. The extra start
requires fresh admission. The USB event journal records its use as RC retry
detail 7.

Cold relay admission allows four seconds to connect and two seconds for the
authenticated exchange. After three minutes an established relay starts renewal
in the background while periodic timing continues. Renewal allows up to twelve
seconds to connect and two seconds to exchange, both capped by the original
lease. An established publisher can wait up to 625 ms for fresh source permission
before replying, with time reserved for the reply on the current connection.
Retries use the rolling start budget.

Copyright (c) 2026 Jonathan Yantis. [MIT](../../LICENSE).
