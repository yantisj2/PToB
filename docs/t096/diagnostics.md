# T096 sync diagnostics

## HF transmitter watchdog

On T096 builds with `lora-watch`, capture that read-only page and `lora-diag`
before a restart when possible. If the unit already restarted, read both
pages on the new boot. Keep the device identity, exact image, boot identifiers
and capture time with the results. For an authorized bound USB capture,
add `--hf-watch` to `firmware/t096/tools/console_capture.py` to include both
pages at each snapshot. A boot change ends the capture segment.

The blue transmitter symbol reflects recent local completion. Passive
receivers send no acknowledgement. Compare the sender's counters with
receiver packet, acquisition and source state during the same interval.
If SYNC advances while FOLLOW stalls, look for missed deadlines or projection
failures. If both advance while receivers lose all packets, check radio
configuration and the RF path. A GPIO output latch cannot establish radiated power.
See [profile timing and receiver search](lora-profiles.md).

While HF transmission is requested, the main loop samples about once per
second, independently of the radio worker. `last` holds this boot's latest
sample or first terminal observation. `previous` holds the last valid sample
from an earlier boot. `incident` holds the most recent snapshot taken before
a radio recovery attempt. Check each record's `boot` and uptime `ms` separately.
`recoveries` counts attempts on the current boot. These two rolling RAM slots
can survive a warm reset on the same device and build. Power loss, bootloader
activity or interrupted writes can lose them. Missing records or failed
identity, image or CRC checks give `null`. Sampling writes no flash and
never restores a timing grant. The existing fault journal remains separate.

| Field | Meaning in `hf_watch` version 1 |
| --- | --- |
| `reason` | 0 periodic, 1 no complete pair, 2 sync word or power latch mismatch, 3 terminal fault |
| `flags` | Service bits include 1 allowed, 2 RC, 8 requested, 32 source present, 256 restart pending and 512 restart held |
| `generation`, `stream`, `cursor`, `serial` | Radio generation, timing stream, pair cursor and META serial |
| `pair_age_ms` | Age of the last published pair, with 4294967295 for unknown or saturated age |
| `sent` | Local META, SYNC and FOLLOW completions, in order |
| `owner` | Stage, packet kind, pending state, late count, refusal count, charged airtime in µs, missing maps, deferred projections, source revision and source room in µs |
| `radio` | Phase, stage and opcode, IRQ status, TxDone count, SPI errors, cutoffs, launch aborts, BUSY aborts, settings word, closure bits, worker heartbeat and stage start in 32-bit uptime ms, maximum preparation time in µs |
| `fault` | Last available 16 raw LoRa fault words, zero when absent. Check the recorded time against the sample |

In `radio[8]`, bit 16 marks a valid sync word in bits 0–15 (expected
`0x1424`). Bits 17–19 report the power, CTX and cutoff GPIO output latches.
The sync word is checked in standby before each scheduled HF META, normally
once per minute. The driver also reapplies antenna switching, frequency and
modulation at that point. A corrected frequency alone leaves no readback
evidence of its earlier value.

After 10 seconds without a completed pair during eligible HF operation, or
on a settings mismatch, the worker attempts one radio restart. It waits for
physical closure, preserves airtime charges and replay position, and requires
fresh META. A confirmed FOLLOW arms recovery again. A second mismatch before
then escalates to the terminal watchdog. Persistent eligible stalls retain
the 300-second limit and a frozen worker retains the 30-second limit.
Source withdrawal and airtime holds suspend the progress test.

## USB state and reset-retained observations

The normal System screen shows uptime, reset, satellite, receive/authentication
counts and BLE state, with the ordinary screensaver policy. Raw USB register
rows are removed from the display. The read-only UHW1 USB request and
`tools/usb_debug_decode.py` retain the diagnostic words: F health flags,
P worker/DMA progress, G EP0 generation, N frame counter, C EVENTCAUSE, I INTEN,
H HFCLKSTAT and V USBREGSTATUS. Keep the exact image, factory and observed boot
with every capture. Inaccessible low-power registers can read zero; these words
are observations, not a fault diagnosis. Live reads require working USB access.
Observation layout V13 (also used by driver patch revision V14) additionally
reports USBD NVIC pending in F bit22;
F bit13 reports NVIC enable, while I is the peripheral interrupt mask. Older
layout V12 images do not capture pending state. A pending bit alone does not
establish an interrupt stall or explain its cause.
F bit9 also reports an unfinished host-activity PHY wake. During that transition,
I can temporarily contain only USBEVENT; endpoint events remain latched until
readiness is confirmed. A transition lasting 30 seconds uses the existing USB
health failure path. A single sampled transition is not itself a stall.

The UI performs no raw USB sampling. The watchdog samples the same read-only
state at its existing 125 ms cadence. This sends no USB traffic and neither
wakes nor resets the peripheral.

GM/RC durable diagnostics also retain the last sampled USB lifecycle observation
in the existing 136 B capsule. Capture starts after attachment/readiness and
updates for physical-state, interrupt-mask, clock or regulator changes. Frame,
request, DMA-progress and pending-IRQ changes alone do not trigger a rewrite.
The record includes all eight words, sampled uptime, originating boot, factory,
exact build binding and CRC. Short transitions between samples may be missed.
It is explicitly **USB_OBSERVATION**, not proof of a stall or its cause: a
legitimate host suspend can produce it. Existing watchdog context takes priority,
including a nonterminal NO_SYNC request, which stops later USB observations.

Common T096 and HT1 images keep routine USB observations in retained RAM
so maintenance restarts do not consume diagnostic slots. Genuine USB watchdog
faults remain eligible for the flash journal. Earlier device-bound T096 images
can append a retained observation through the startup-only journal writer. There is no runtime flash write, automatic erase or new
reset trigger. Power loss, bootloader RAM changes or a different image layout
before that startup commit can lose the observation. A normal same-image restart gives retained
bytes a chance to reach the journal before a later power cycle or update.

Offline snapshot and display checks:

```sh
python3 firmware/t096/tools/usb_debug_tests.py --deps artifacts/deps --out artifacts/usb-debug-check
```

## Fault-only reset retention and durable readout

Native GM/RC images stage watchdog136B and CPU512B fault records in
reset-surviving RAM. The fatal hook never writes flash. At the next startup,
before LoRa/platform/Bluetooth starts, a dedicated owner can append pending
evidence to the historical diagnostic area0xe1000..0xe3000. Operational clocks,
maps, admissions, profiles, trains and airtime remain RAM-only; fault records
never restore timing or a runtime role.

The journal has sixteen512B slots. Only a completely erased slot is eligible.
Occupied, foreign and torn records remain untouched. There is no automatic
erase, cleanup or runtime writer. CPU schema7/8 retains original source, exact
build binding, factory and crashed boot. Distinct watchdog context never
invents a CPU exception frame:

- Software capsules preserve terminal decisions or nonterminal context.
  NO_SYNC is a recovery request, so its cause remains UNKNOWN.
- USB_OBSERVATION records the prior boot’s sampled USB state without assigning
  a reset cause. It can consume a journal slot after an ordinary reset.
  HT1 keeps these routine observations in RAM. A genuine USB watchdog fault
  can still be written to the HT1 crash journal at startup.
- BARE_HARDWARE_RESET observes the new boot and raw watchdog/CPU-lockup flags.
  Prior fault boot, source, PC and software cause remain UNKNOWN. Mixed flags
  stay ambiguous. Recognized UF2 maintenance does not create this observation.

The existing previous-copy136B allocation becomes the distinct pending
watchdog record. First pending CPU and watchdog evidence is protected until
durable acknowledgement; later faults can be omitted while it remains pending.
A pending USB observation is lower priority: a later valid terminal watchdog
record or hardware-reset witness may replace it before persistence. Existing
genuine pending watchdog/hardware evidence is never replaced by a USB observation.
Immediate reset classification stays separate: older context is never the
current reset's cause.

One shared500ms startup budget covers both attempts. The owner writes508B,
verifies every payload byte, writes the4B commit last and verifies it before
acknowledging RAM. Full-record deduplication avoids repeating a committed
record. Invalid data, IO failure, timeout or full storage keeps RAM pending.
The write window is then permanently sealed. An already initialized controller
ticker refuses the operation. The stock direct NVMC driver still has
hardware-ready polling:500ms is checked around calls, not enforced by
interrupting a blocked syscall. The existing hardware watchdog is the final
bound for a stuck peripheral or CPU.

Existing readouts retain their meanings: diag 0100–0107 exports CPU RAM;
diag 0000–0007 exports the current-boot RAM event. The additive diag 0200–027f
range reads exactly12864B journal chunks. Slot s, chunk c uses
0x0200+8*s+c. Reads never clear evidence or accept arbitrary addresses.
Replies expose crash_persist_result, fault_watchdog_result, fault_cpu_slot and
fault_watchdog_slot. ENOENT means none pending, ENOSPC means no erased slot,
and slot16 means none saved. Check capacity before claiming durable collection
is available. Capacity recovery needs separately reviewed archival and exact-page
erase; this firmware never removes old records to make room.

Use tools/crash_decode.py with the exact original ELF for CPU data and
tools/fault_context_decode.py for watchdog/reset context. Its --first-chunk
selects the first exported slot chunk. The old136B capsule lacks a source SHA:
source stays UNKNOWN until an exact build receipt identifies its binding.
A bare observation's binding identifies the observing image, not an unknown
earlier fault image. Current USB identity stays separate from stored evidence.

RAM staging survives only while bytes remain at their expected address. Power
loss, bootloader behavior or a changed image's RAM layout can destroy it before
startup. CRC/schema/factory admission does not guarantee physical cross-image
SRAM survival; offload pending evidence before an image change. Once a complete
flash record is verified, later power loss does not depend on SRAM retention.
A CPU that never reaches the fatal hook can have no CPU dump while its next
boot still records the hardware reset with UNKNOWN detailed cause.

Offline checks use the pinned dependency environment:

    artifacts/deps/venv/bin/python firmware/t096/tools/fault_durable_tests.py --out artifacts/fault-host-01
    artifacts/deps/venv/bin/python firmware/t096/tools/fault_boot_driver_tests.py --deps artifacts/deps --build artifacts/build-rc-01 --out artifacts/fault-driver-01

Synthetic checks do not qualify physical NVMC timing, SRAM survival, fault
reproduction, sustained operation or UTC accuracy.

Copyright (c) 2026 Jonathan Yantis. MIT.

GM7 schema7 `gm 00` through `gm 08` includes source/physical-boot binding.
Local HOT/PPS/ACTIVE durations belong to their owner; peer ROLE durations are sender-reported values at the original
sample, with current/history/unknown scope labels. Ordinary RC diagnostics and
legacy GS/GD meanings remain supported. See the
[GM7 implementation guide](gm7-implementation.md) for current scope and limits.
[Current passive LoRa diagnostics](lora-protocol.md#diagnostic-fields) have separate scope.
Versioned records below retain historical meanings.

On GM7, `clock.pps_hold` reports continuous fitted pulses carrying a previously
bound UTC mapping through loss of the navigation fix. This cannot establish
time at startup. The fix stays false until navigation requalifies. A missing
pulse, capture discontinuity, contradictory UTC or invalid map blocks this
path. HT1 also requires verified positioned PPS configuration. Pulse continuity
does not independently establish satellite lock or UTC accuracy.

In `gm 00`, `status_tx` lists queued STATUS jobs, validated completions,
unsuccessful retirements, last completed sequence (low 32 bits) and flags.
`nominee_rx` lists the selected standby's last accepted STATUS sequence (low
32 bits), flags, age in ms (UINT32_MAX if unavailable) and cumulative rejected
authenticated nominee STATUS messages since service start. Compare sequences
within a boot. An expired observation confers no authority.

## On-demand display and shadow PPS diagnostics

The status field `ui_logic:[age_ms,flags]` describes the current display
snapshot. Add the applicable flag values to interpret a combination.

| Value | Meaning |
| ---: | --- |
| 1 | Valid time |
| 2 | Current BLE permission |
| 4 | LoRa primary |
| 8 | Visual loss grace |
| 16 | Fresh snapshot |
| 32 | Local GM |
| 64 | RC local HOLD |
| 128 | Maintained clock |

`ui_input[0]` timestamps the last completed whole-page model.
`ui_close_result` reports display shutdown separately from the last drawing
error in `ui[5]`. Neither a completed page nor a cached source label establishes
live timing. USB page indices 0–5 select Clock, RF, Precision, System, Shadow
PPS and optional LoRa, respectively.

The `clock` reply includes `ui_critical` and `shadow_pps` in ordinary GM/RC
images. These snapshots are serialized on request. They add no log stream or
runtime flash writes.

In `ui_critical` v1, `normal` and `saver` each report eligible on/off events,
on/off commits, on/off misses, unknown edges, and on/off cancellations, in that
order. `seconds` reports eligible, committed, missed and cancelled digital
seconds, then maximum submit and retirement delays in milliseconds. `scope`
contains generation, context, page, population and pending bits (on 1, off 2,
second 4). Keep pending, cancelled and unknown events separate from misses.
Use same-boot counter deltas and retain source/page transitions. Delay maxima
are cumulative; `late_gt100_ms` counts normal on/off, saver on/off and digital
retirements over 100 ms. A region commit measures completed SPI work, not an
optical observation, a whole-frame update or a timing accuracy bound.

In `shadow_pps` v1, `window` identifies the session, initial sequence, cursor,
sample count and context/hint/control revisions; `ticks` gives the initial
capture tick and epoch. `counts` keeps session, samples, skipped, missing,
P95/P99/max/RMS in nanoseconds, then warmup count, skips, missing, resets and
settling milliseconds. `view` gives state, active, valid, approximate, elapsed
milliseconds, signed mean in tenths of a nanosecond and current-scope flag.
Collect the raw `shadow` cursor alongside the summary. Late reference
association can leave the exact accepted set ambiguous even with matching
window metadata. No local PPS or an unavailable independent reference means no
precision result. A serving GM cannot compare its own clock against itself.

`diag 030f` compares one- and two-original recovery on an established
relay train. It is a shadow observation. Current timing permission, the live
child demand, the signed path and the original transport deadline still govern
the scope. Each hypothetical recovery requires a new accepted physical parent
original, followed by a qualified physical TX. A second distinct accepted
original is required for the two-original result. Failed scope, contradictory
or expired time and train drain clear the episode. The eight-window production
qualification, discovery, READY and transmitted corrections use their existing
checks.

The page is 16 little-endian uint32 fields. It reports schema, observations,
established episodes, refused observations, one- and two-original episodes,
one- and two-original physical TX witnesses, the latest corresponding delays
in microseconds, initial instantaneous and history vetoes, hard fences, flags
and two reserved words. Flags bits 0–3 record established train, instantaneous
qualification, one original and two originals. Counter differences require the
same RC owner boot and reset generation.

The RC clock estimates frequency from up to 16 completed pairs. It fits local
and remote time against the same centered sample index, then takes the ratio
of the slopes. A gap between packets contributes its measured elapsed time.
The fit needs four pairs spanning at least 500 ms. Both endpoint and fitted
rates must be within 300 ppm. The RMS remains the unsmoothed, demeaned
relative residual across the window. It does not measure absolute accuracy
or grant permission to relay time.

The read-only `precision` reply includes cumulative `rx_capture` counts in this
order: armed, completed, aborted, no-DONE, no-ADDRESS, bad-CRC, malformed and
overflow. `rx_last` reports the last arm, completion and abort tuples, packed as
event16/channel8/hook8/capture-epoch32. These are controller observation sites,
not physical RF or accuracy proof. Compare their deltas with clock validity,
correction age and original source permission; neither a capture nor an
authenticated packet alone proves a usable timing correction.

Version 0.15.56 adds a production RAM event journal for both GM and RC. Earlier
versions expose `network`, `precision`, `rc-parent`, `clock`, `join`, health and
watchdog snapshots, but do not retain a complete sequence of sync transitions.
Fixture `printk` traces are not the USB console in ordinary builds.

Version 0.15.57 quiets routine output. Health and watchdog records appear at
most once per minute while unchanged; fault/counter/retry changes remain prompt.
Empty fault capsules are omitted; nonempty retained capsules stay available in
the sparse reports. HOT reports keep state/blocker
changes and a one-minute heartbeat. Full host snapshots default to every 30
seconds, with event cursor polling every five seconds and continuous serial
draining. These settings reduce observer load without suppressing transition
or failure records. Health and watchdog output uses the idle-only diagnostic
path, so it cannot enqueue another record behind an outstanding command reply.
The two-slot queue and 3072-byte command capacity are unchanged. Diagnostic
notes allow up to 1536 bytes to retain real fault capsules.

Version 0.15.58 adds passive initiator counters in the exact pinned controller.
They distinguish configured target, native scan preparation, CRC-valid received
PDUs, eligible target advertisements, buffer/window refusals and prepared
connection requests. No hook changes a controller decision, deadline or radio
register. Counters are saturating, copied with IRQ exclusion and exported once
per connection result, rather than printing from an ISR. A prepared request is
not proof of on-air transmission or remote receipt. Match/request/refusal
counters in versions0.15.58–0.15.100 observe legacy initiating advertisements,
as used by the T096 GM. Connections established through AUX_ADV_IND use a
separate native path, so zero legacy request/refusal counts in those versions
cannot diagnose an extended W12 connection attempt, even when it succeeds.

Version0.15.101 observes the exact pinned AUX initiating branch as well. Eligible
target matches, prepared requests, four-node RX reserve refusals, insufficient
windows and active initiating preemptions feed the existing counters. Five new
counters distinguish unavailable AUX context and response outcomes: accepted by
the native checker, radio not DONE, bad CRC, and invalid response. The raw DONE
and CRC observations precede the unchanged native checker. An accepted response
does not prove authentication or usable time; a prepared request does not prove
on-air transmission. Hooks neither change a controller decision nor format USB
output inside a callback.

Version 0.15.59 uses7.5ms cold-admission ACL events. A15ms connection interval
can produce120ms causal proof rounds: with a40ms source bound, the existing
uncertainty calculation exceeds100ms. Faster bootstrap leaves more margin
without relaxing that gate. Same-scope renewal remains50ms.
It also rejects G1 passive-client hints as direct GM candidates and
requires a connectable version1 report. Separately authenticated RC7 relay
capabilities remain available; direct and relay candidates use distinct keys
so a later G1 hint cannot change the type of a retained relay capability.
An initiating cancellation that races the native host timeout may return
EACCES. That return alone no longer becomes a terminal owner fault. The exact
reference stays owned until its real completion callback, with one500ms drain
deadline. A successful connection that races cancellation is disconnected
without entering MTU/JOIN. Missing/late callbacks remain failures, and shutdown
cannot extend a drain already in progress. No authentication, source expiry,
uncertainty or acquisition gate is relaxed.

## Events and interpretation

### System timing history

System is USB UI page `03` in the normal GM/RC image. The top window shows
UTC, the selected source, and its BLE relay level when known. The loss block
shows the age, duration and last evidenced cause. A switch away from a usable
parent can cause `PARENT ROAM`. A later switch adds `ROAM` beside the earlier
loss. The counters group measured losses under Input, Device, and Unknown.
A map expiry or pairing gap counts under Input. These observations describe
where delivery stopped. They can occur with periodic BLE sync still active.

The framed `events` reply appends the `timing` array. Schema 1 reports the same
ordered values as the [HT1 timing summary](../ht1/build.md#stability-timing-events).
Kind 42 gives the new parent in `peer`, the previous factory ID as low and high
words in `a` and `b`, and prior usable timing in `detail`.

For a T096 with a reviewed, commissioned checkpoint page, the optional
`--timing-checkpoint` passive-slow build enables append-only snapshots at
`0xe3000–0xe4000`. The first eligible snapshot can be written after one minute.
Further changes are coalesced to at most one attempt per 15 minutes after
a write attempt. The work runs at base UI priority through the existing
radio-synchronized flash driver. The separate crash journal keeps its original
startup-only owner and address. USB `events` adds `timing_store` with the latest
storage result and free record count. Read raw records with `diag 0280` through
`diag 02bf`. Each 64-byte record binds a build/config generation and boot ID,
with CRC and a final commit word. Live counters start fresh on boot. A full
page retains its records for USB export and reviewed maintenance. Run
`python3 firmware/t096/tools/timing_checkpoint_decode.py READOUT.bin` to decode
saved raw chunks and identify incomplete or invalid slots.

From0.15.101 the journal holds the newest29 events (1,160 bytes of records),
previously32 events (1,280 bytes). Three40-byte records fund40 bytes of extra
counter/baseline storage and an80-byte sticky last-attempt summary. This trades
9.375% of recent journal depth for evidence retained after journal overwrite;
the controller/precision buffers, stacks and1,024-byte native RAM inspection
minimum are unchanged. Actual native inspection must confirm the resulting
margin. The journal survives
logical owner restarts within one MCU boot. It does not survive a power loss or
hardware reset. Callbacks copy one fixed record; main formats and exports it.
There is no flash logging, allocation, RF operation or recovery action in this
observer. A slow reader can lose history: `overwritten`, per-cursor `missed` and
sequence exhaustion are explicit. Sequence numbers never wrap within a boot.

The read-only, source/silicon/boot-bound command is:

```text
r2 REQUEST8 SILICON16 SOURCE64 BOOT16 events CURSOR8
```

Use cursor `00000000` to read the oldest retained event, then use its `sequence`
for the next request. The ordinary CRC-framed reply includes `found`, `last`,
`overwritten`, `exhausted`, `missed`, `sequence`, 64-bit uptime `ms`, `kind`,
signed `result`, `peer`, `detail`, `a` and `b`. A cursor belongs to one exact
source and MCU boot; start a new segment after either changes. CRC checks
transport integrity, not authenticity or timing accuracy.

| Kind | Meaning | detail / a / b |
| --- | --- | --- |
| 1 / 2 | State transition / 30-second unchanged-state heartbeat | flags / accepted / rejected |
| 3 | Root or selected scope changed | source epoch / root boot low / root boot high |
| 4 | Parent selected | relay flag / signed RSSI encoded as uint32 / reserved |
| 5 | Periodic-sync create result | SID / supervision timeout in 10ms units / reserved |
| 6 | Periodic sync established | SID / acquisition age ms / reserved |
| 7 | Periodic sync terminated; result is HCI reason | was established / cancel count / termination count |
| 8 | Sync cancel result, including deadline failure | was established / acquisition age ms / reserved |
| 9 / 10 | RC create / connected result | transport phase / attempt age ms / attempt count |
| 11 / 12 | RC operation error / local close request | phase or close cause / attempt age ms / attempt count |
| 13 | RC disconnected; result is HCI reason | phase / attempt age ms / server flag |
| 14 | GM admission result | source flags / causal proof round us / coarse uncertainty us |
| 15 | First owner fault | CRC32 of source reason string / reserved / reserved |
| 16 / 17 / 18 | GM connected / disconnected / MTU error | slot and flags / incarnation / reserved |
| 19 / 20 | Held map expired / accepted discipline resumed | count / discipline gap us / reserved |
| 21 | HOT blocker/withdrawal changed; result is withdrawal reason | blockers / hello width us / withdrawal count |
| 22 | Last prepared initiator target; peer remains the selected stable hint | address type plus channel at bit8, saturation bit31 / address bytes0..3 LE / bytes4..5 LE |
| 23 | Per-attempt native initiator reception | prepared scan windows / CRC-valid PDUs / eligible target advertisements |
| 24 | Per-attempt connection request preparation | prepared requests / insufficient window refusals / RX-node refusals |
| 25 | Per-attempt initiating scan preemptions | native abort count / reserved / reserved |
| 26 | RC close completion; result0 confirms callback-observed drain, timeout is a failure | reserved / remaining original drain budget ms / reserved |
| 27 | RC control retry scheduled | reason:0 failed attempt,1 PENDING,2 exhausted batch,3 create API error,7 cold relay reserve used / delay ms / attempt count |
| 28 | RC advertising/gate transition | flags / requested discovery interval in 625 µs units / qualification snapshot |
| 29 | Native RX reserve at a legacy or AUX initiating refusal | required nodes / last free nodes / lowest free nodes seen at a refusal in this MCU boot |
| 32 | Native GM control progress; signed result retains API/protocol error | stage / stage value / stage value |
| 33 | Per-attempt AUX initiation reasons | pair index / first reason count / second reason count |
| 39 | RC7 admission outcome | stage / stage value / stage value |

Cold RC7 setup allows up to four seconds for BLE initiation and a separate
two-second exchange after the connection succeeds. Warm relay renewal can
take up to twelve seconds to connect and two seconds to exchange, both
capped by the original lease. Late connection callbacks drain the old owner.

Kind 39 stage 1 reports a refused capability path and stage 2 reports a
response below the minimum hop. Both carry the offered depth and current
minimum. Stage 3 carries the response depth and publication floor. Result
zero means the receiver bound the offer, `-EAGAIN` means authenticated
PENDING and `-ENODATA` means READY could not establish a binding. Stage 4
reports control decode failure and the transport phase.

Kind32 stages are: 1 create accepted (ACL interval in1.25ms units / local
connect budget ms; zero means no local cap), 2 local connect-deadline cancellation
(connection incarnation / reserved), 3 JOIN begin (server flag / original
lifetime ms), 4 JOIN send accepted (record kind / remaining original lifetime
ms), 5 decoded JOIN receive (record kind / control flag bit0 and server bit1),
6 exchange retirement (last pending kind / expiry bit0, disconnected bit1,
changed peer bit2, close deadline bit3), 7 control promotion (slot / control
flag), 8 MTU exchange callback (cached negotiated MTU / incarnation),
9 characteristic discovery (handle / incarnation), and 10 marker-read callback
(length / incarnation), 11 first native G1 discovery assignment (signed RSSI
encoded as uint32 / passive hint), and 12 disconnected provisional hint retired
(release flag / reserved). Stages13–16 follow native central connection
callbacks and contain cumulative controller counters since the MCU boot:
13 prepared scan windows / CRC-valid PDUs, 14 eligible target advertisements /
prepared connection requests, 15 insufficient-window / RX-buffer refusals,
16 initiating preemptions / native1M scan flags (passive bit0, active bit1,
initiating bit2, periodic-acquisition bit3). These are cumulative, unlike the
per-attempt kinds22–25; saturation and source/boot changes fence subtraction.
These observations grant no authority and do not extend
an exchange or restart a precision train.

Version0.15.105 adds kind32 stage17 for a native GM scan-stop refusal
(fixed retry budget ms / reserved), and stage18 for a duplicate disconnect
response (duplicate-owner slot / remaining original drain budget us).
Neither response proves resource release. Scan-stop failure uses transport
fault operation6. A terminal transport snapshot is saved even when no console
query requested one before the failure; its timestamp remains the original
owner observation.

Kind33 pairs are: detail0 unavailable AUX context / native accepted response;
detail1 radio not DONE / bad CRC; detail2 invalid response / reserved zero.
No-DONE takes precedence over CRC, which takes precedence over response
validation, so each observed response ISR contributes exactly one outcome.

Kind33 detail3 adds four boot-local AUX counters, packed low half first in
each word. Word `a` counts reserved connection pairs and pairs taken by the
response ISR. Word `b` counts pairs released by active abort completion and
CRC-valid AUX receives suppressed below the three-node entry gate during
initiation. Each 16-bit count saturates. Read deltas within the same physical
boot and retain saturation as incomplete evidence. Compare pair totals after
the attempt has drained. The below-gate count includes packets whose target
address could not be checked.

Kinds22–25 carry the same connected/create-error result and per-attempt baseline.
The target in22 is meaningful only if23 reports a prepared scan window; otherwise
it is historical. These counters neither authenticate a discovery hint nor
establish RF timing. Saturation and any event loss must remain in analysis.

The `rc-parent` reply adds `initiation` schema2 from0.15.101. It retains the last
completed attempt independently of the journal and includes a saturating serial,
valid/saturated flags, peer, result, prepared address/type/channel, twelve
per-attempt counts and `rx_reserve` (last free / boot low-water / required nodes).
The count order is prepared primary scan windows, CRC-valid primary PDUs,
eligible target advertisements, prepared requests, window refusals, buffer
refusals, preemptions, unavailable AUX context, accepted AUX response, no-DONE,
bad CRC, invalid response. Address/type/channel are historical unless that
attempt reports a prepared primary scan window. Saturation makes the numerical
delta incomplete; source/MCU-boot changes require a new segment. Serial changes
identify new results, not a timing guarantee; the snapshot contains no
independent RF timestamp. Later ISR activity does not alter this frozen result.
The append uses the existing reply buffer with checked bounds; full-CRC framing,
maximal-width fields,29-record overrun/modulo and sequence exhaustion have host
regressions. `initiator_aux_tests.py --legacy-hooks` and
`rc_relay_renewal_tests.py --legacy-recovery` are expected-failure controls for
the formerly unobserved AUX branch and retry-resetting policy respectively.

State flag bits, starting at zero: active, RC profile, established PA sync,
creating PA sync, map valid, locked, authorized, serving GM, follower, closing,
profile change pending, phase acquisition, HOT ready, source eligible, standby
authorized, takeover pending, GM capable. A locked state is a software
indication. GM health uses source eligibility, publication and capture progress;
the RC lock bit is not a GM health criterion.

RC transport phases: 0 idle, 1 connecting/waiting for callback, 2 MTU, 3 capability
or GM marker, 4 write, 5 reply, 6 GM request, 7 GM proof, 8 close. An ATT callback
error packs its callback kind in the upper 16 bits of `detail`; the lower bits
retain the phase. Close causes: 1 completed/aborted exchange, 2 quiet window,
3 acquisition yield, 4 demand rejection, 5 shutdown drain, 6 original attempt
deadline. A local close request does not prove it caused a later disconnect.
GM admission result codes: 1 codec, 2 exchange, 3 non-root, 4 coarse-time gate,
5 accepted. These diagnostic codes grant no authority.

Main also emits `#R2_TIMING {JSON}` notes when DTR is asserted and the console
queue is idle, at most ten notes per second. Backpressure retains the streaming
cursor until a note is queued; USB reset can still drop a queued note. Use the
framed cursor query to recover retained events. A transmitted note is not proof
of host receipt. Busy sync-create errors are rate limited to one per second.
Continuous collection is necessary: the ring is a recent-history buffer, not a
long-term recorder.

## Console capture

The standalone macOS collector needs Python 3, `ioreg` and `lsof`; it has no
private-checkout dependency. Create an ignored, owner-only configuration with
your actual USB serial, silicon, exact installed source and commit:

```json
{"devices":{"PToB0":{"usb_serial":"YOUR_USB_SERIAL","silicon_id":"0123456789abcdef","source":"REPLACE_WITH_64_LOWERCASE_HEX_DIGITS","commit":"REPLACE_WITH_40_LOWERCASE_HEX_DIGITS"}}}
```

```sh
python3 firmware/t096/tools/console_capture.py \
  --config artifacts/local/console-devices.json --unit PToB0 \
  --duration 3600 --out artifacts/console-run-01
```

Repeat `--unit` to capture a known cohort concurrently. This issues only status,
network, precision, parent-status, clock, join and event queries. It performs a
fresh USB identity/ownership scan on entry and every five seconds while draining
serial on its owning thread. Between scans it retains the same exclusive FD and
verifies every reply's source and boot. It takes the unit lock, refuses
an existing client and ends its segment on disconnect, identity/boot mismatch or
three unanswered queries. It never stops another process. Original maintenance
and update guards remain necessary for flashing.

Raw bytes and timestamped JSONL rotate at 16 MiB by default; `--rotate-bytes`
changes that size. The collector retains host UTC and monotonic receive times,
CRC failures, timeouts, partial tails, event gaps and final closure status.
Capture artifacts stay under ignored `artifacts/`. Protect raw logs and real
identity configurations; do not add them to the repository. Earlier firmware is
sampled through its existing snapshots; it cannot supply the new event history.
Except for `status`, commands require strictly increasing nonzero 32-bit request
IDs within a boot. `status` accepts a lower ID and reports `last_request`, without
advancing that cursor. After validating the exact identity, source and boot, a
new console owner uses that cursor for its next command. This permits reconnect
and software maintenance without weakening replay protection for other commands.
Bindings and original arrival deadlines are checked before consuming any ID.
Request IDs never wrap; exhaustion requires a new boot. Older images require
increasing IDs across console owners: the collector retains its established
millisecond seed when the status reply has no cursor. A randomized lower seed
can be silently rejected by those images even while USB is working.

Host receive times correlate observations; they do not measure RF timing,
independent output accuracy or UTC error. Query load can perturb scheduling.
Retain polling rate, missing intervals and diagnostic drops in any run analysis.

For an explicitly requested background run, `tools/console_background.py` uses
the same arguments and defaults to seven days, with hourly segments. It starts
no timing daemon and never resets hardware. A disconnect ends the current
segment; after proved descriptor closure and a 15-second backoff it starts a new
segment with a fresh USB identity/ownership scan. Gaps, errors and boot changes
remain in the segment journal. `run.json` records the owned PID, and SIGTERM
requests a graceful stop. Unknown closure stops the supervisor. A detached run
does not survive a host reboot; keep the host awake for continuous collection.
If a detached USB device rejects the exclusivity-release ioctl, the logger
retains that error and marks the segment incomplete. Successful descriptor
closure still permits a fresh guarded segment; a failed close remains unknown
and stops the supervisor. No ownership or identity check is waived.

## Recovery changes and acceptance

Version0.15.65 also reads the observer's comparison time after copying the main
heartbeat, then again after a stable mailbox copy. Main has higher priority and
can publish while the observer is preempted; comparing that new timestamp with
the observer's earlier wake time could wrap unsigned elapsed time and falsely
report a core stall or stale health. Production-body preemption tests retain the
exact2s core,1s report and3s owner bounds, including uptime wrap. This second race
is reproduced offline; no particular hardware reset is attributed to it.

Version0.15.64 compares watchdog service timestamps using the same native-tick
microsecond clock as their producer. Previously, flooring watchdog time to a
whole millisecond could put a newly published snapshot in its apparent future,
interrupting the required eight seconds of sustained RC health and eventually
requesting recovery even while accepted corrections advanced. Strict future,
one-second snapshot freshness, original service expiry, source, PLL and
three-second frozen-owner checks remain unchanged. Production-body regressions
cover fractional-millisecond publication, a real future timestamp, exact expiry,
stale/frozen owners and useful observations across a complete five-minute RC
inactivity interval. These offline results do not establish physical durability
or explain every shorter discipline expiry.

The existing sparse `R2_WATCHDOG` report adds `observations` (saturating total,
useful, future-snapshot and stale-snapshot counts) and current `refusal_flags`.
Bits are1 inactive/closing/pending/error,2 future snapshot,4 snapshot at least1s
old,8 no follower clock,16 expired service deadline,32 invalid map,64 unauthorized,
128 absent/stale correction age,256 RC PLL unlocked and512 held/expired RC source.
Follower-specific flags are omitted when fresh associated GM TX already supplies
useful activity. These are best-effort diagnostic snapshots, not output authority.
Event30 (`RC_DELIVERY`) copies bounded records only at actual holdover expiry
(`result=1`) and recovery (`result=2`), following the corresponding event19/20.
Version0.15.66 also records inherited-source expiry (`result=3`) and recovery
(`result=4`) while the original correction/context hold remains live; these
are separate from a500ms correction gap. No healthy-period packet log is added.
`detail` selects:1 `peer=last selected-parent physical RX tick,a=authenticated
selected-parent RX count,b=wire/capture decode rejects`;2 `peer=last accepted
pair completed_at tick,a=accepted,b=pair rejects`;3 `peer=context_until tick,
a=evicted originals,b=pending originals`;4 `peer=current observation capture tick,
a=global capture invalid,b=global capture queue overflow`;5 `peer=source expires
in source nanoseconds,a=map generation,b=local capture epoch`.
Version0.15.66 adds6 `peer=RX tuple at prior successful discipline,a=RX count
at that discipline,b=current RX count`;7 `peer=latest decoded RX tuple,
a=its correction count`;8/9 `peer=latest packet correction0/1 tuple` (zero
when absent);10/11 `peer=latest packet origin issued/expires source nanoseconds`.
Tuples pack publication in bits0–31, event in32–47 and channel in48–55.
These are decoded/authenticated packet fields, not proof of independently
received followups or GM RF transmission. The generic `peer` field carries
the stated numeric value for this diagnostic kind only.
RX counts are decoded records, not RF packet counts; wire/capture rejects and
capture statistics can include local TX. Global capture counters survive logical
owner changes; receiver counters reset with that owner. Use boot/source/scope,
journal sequence and lifecycle records to delimit comparisons. Zero or noncausal
ticks remain unknown; do not infer an elapsed interval by unsigned subtraction.
On the accepting path the receiver has already replaced `reference.completed_at`
before `holdover_poll` runs: detail2 can therefore describe the newly accepted
pair while the holdover event's `a` still measures the gap from the prior
successful discipline. Do not reinterpret that detail2 as the previous pair.
The ring's existing overwritten/exhausted/missed fields retain any missing event
population. These stage snapshots cannot alone establish missing GM RF TX.

<a id="rc7-local-fit-lifetime"></a>

**RC7 local fit lifetime.** On T096, `route.experimental_hold_us` reports
the configured limit for the admitted layout. An extending relay uses its own
depth. A receiver that does not extend the path uses its publisher’s depth.

| Effective depth | Reported limit (µs) | Local fit expires at |
| --- | ---: | ---: |
| Below RC2 | 500000 | 500 ms |
| RC2 through RC4 | 750000 | 750 ms |

An expiry event reports elapsed microseconds since the last accepted
discipline update. The fit must be younger than the limit. A same-path
admission renewal leaves the timer unchanged. Check authenticated admission,
signed source expiry, accumulated correction age and output quality separately.
Any of those checks can stop service while the local fit is still current.
See the [depth policy](../../protocol/rc7-depth/README.md) and the
[layout and validity checks](../../firmware/t096/src/rc_dynamic_service.c).

Version0.15.66 publishes a newly disciplined USB map immediately, before
read-only witness/audit work, GATT/control polling and owner sleep. The offer
uses the same minimum of original map-effective+500ms, discipline+500ms and
context deadline. USB still enforces the original source expiry and chooses
its actual publication lower bound; it never authorizes an earlier SOF or
refreshes an existing generation. This removes avoidable control-work delay
between valid discipline and availability. It does not manufacture a missing
original/followup association or authorize an expired inherited source.
`tools/rc_publication_tests.py` exercises the production commit/publication
bodies against the real USB map bank, with a following control delay and strict
expiry, capture-failure and no-backdating checks. The optional negative fixture
omits immediate publication to reproduce the former loop-end-only behavior.

Version0.15.67 adds loss-only event30 details12–18. The existing32-record ring
holds one18-record loss snapshot, one11-record recovery and both holdover
records (31total); larger bursts can overwrite and retain explicit loss counts.
For12–15, `peer` packs current counter in upper32bits and its prior-successful-
discipline baseline in lower32bits. Detail12 pairs RX arms with `a/b=RX queue
copies current/baseline`;13 pairs RX abort callbacks with `a/b=no-DONE`;
14 pairs bad CRC with `a/b=PDU-filter refusal`;15 pairs RX queue overflow with
`a/b=no-ADDRESS`. Detail16 `peer=last RX abort tuple,a=total capture aborts,
b=their baseline`;17 `peer=last RX arm tuple,a=total completed queue copies,
b=their baseline`;18 `peer=last RX completed tuple,a=last arm owner token,
b=last abort owner token`. Native tuples pack event0–15, channel16–23,
hook-site24–31 and capture epoch32–63; these differ from packet tuples6–9.
Hook sites are0 unknown,1 active-cancel callback,2 prepare-overhead cancellation,
3 TX chaining and4 periodic RX `isr_done`. The site identifies code location;
`isr_done` alone does not prove preemption. Owner tokens are boot-local native
context addresses truncated to32bits, never peer identities or authority.
RX outcomes are passive selected-controller observations. A successful queue
copy precedes payload decoding; no-DONE/no-ADDRESS cannot distinguish absent
sender TX from an inaudible or missed reception. CRC/PDU refusals are separate;
TX totals remain global. Arm/configuration/PPI failures retain existing global
invalid counts and ownership guards; RX categories are not asserted exhaustive.
Counters saturate and survive logical clear, while prior-discipline baselines
reset with the logical owner. Zero, saturated or cross-scope values are unknown.
No new timer capture/task, radio scheduling, validity gate or routine packet
output is introduced.

From 0.15.375, `diag 0300` through `diag 0309` also return boot-local periodic
RX counters by BLE data channel. Each 64-byte response contains four rows in
channel order. Read each row as four little-endian unsigned 32-bit values for
armed, completed, no DONE and bad CRC. The final page covers channel 36 and
three zero rows. Compare deltas within one stable parent and capture scope.
Pages are read independently, so events can land between replies.

On HT1 and T096, `diag 030a` shows the latest periodic RX completions in four
4-byte slots indexed by the low two event bits. The remaining bytes are zero.
Byte 0 is the low event byte. Byte 1 holds the channel in bits 0–5, DONE in
bit 6 and CRC success in bit 7. Byte 2 is the low FREQUENCY register byte.
Byte 3 holds ADDRESS in bit 7 and the RSSI magnitude in bits 0–6 (zero means
unavailable). This samples the existing radio measurement before status reset.
The frequency register reports configuration, not measured carrier frequency.
Ignore unchanged slots and discard the initial snapshot after a parent change.
Events can wrap or be overwritten. Use the cumulative pages for totals.

On HT1 and T096, `diag 030b` returns eight local periodic TX observations,
indexed by event modulo eight. Each row starts with a little-endian 16-bit
event number, followed by channel (bits 0–5), ADDRESS (bit 6) and confirmed
END (bit 7) in byte 2. Bytes 3 and 4 are the low FREQUENCY and TXPOWER
register bytes. Byte 5 is zero for an unused row. Bit 7 marks an abort with
the site in the low seven bits. On other rows bit 4 marks completion handling,
bit 5 marks admission to the local timing queue and bit 6 marks a recognized
RC7 or GR3 layout. Only with bit 6 set, the low two bits give the correction
count and bytes 6–7 give that many low event bytes. These observations do
not attest on-air power, packet reception or time validity. Discard the
initial snapshot and restart comparisons on any train or boot change.

Before creating its local periodic advertising set, an RC relay can ask the
controller to avoid groups of four adjacent data channels. A group needs at
least 12 completed outcomes. The relay excludes a group when more than 25%
of those outcomes are missing DONE or failing CRC. It checks channels 0–35
in order and excludes at most four groups, keeping at least 21 channels.
Channel 36 remains available. The host classification is advisory and also
affects local secondary advertising and central connections. It uses boot-local
observations that may span parents. It cannot change the upstream transmitter's
map or predict a child's reception. A failed read leaves the controller map alone.

For a direct-link comparison, check the selected upstream, root boot and sync
state throughout the interval. Compare the increase in armed windows per second
with the 16 Hz train, then compare completions, bad CRCs and missing DONE.
A completed packet may still need a later follow-up to form a correction.
Fit RMS describes the retained pairs. Check correction age and map validity
separately, including samples where the fit still contains all 16 pairs.

Counter/flag changes alone do not increase the existing one-minute console cadence;
retry/enable/reset transitions keep their existing prompt reports.


Version0.15.63 reserves eight controller RX buffers instead of the default one.
In the pinned controller the shared LLL pool is3+1+configured-buffers: five
nodes previously, twelve now. Legacy initiation with channel-selection2 needs
four free nodes before it prepares CONNECT_IND. Live failed attempts received
eligible GM advertisements but refused every match with ENOBUFS; window
refusals and prepared-request counts were zero. This local resource failure
is independently visible as event24's buffer-refusal count. Enlarging the
reserve retains the stock allocator checks and every controller assertion.
The system workqueue stack is5120bytes (previously8192; observed unused stack
exceeded7KiB). Other stacks, packet sizes, MTU, timing reservations and source
gates are unchanged. Inspection requires at least1KiB static RAM margin;
runtime stack high-water and future buffer refusals remain acceptance evidence.

Version0.15.62 applies each failed-control wait once. Cold recovery waits2–3s
after its first failure,5–7.5s after its second, and one10–15s wait after the
third before starting a fresh batch. Healthy-clock renewal can use30–45s for
that batch wait, capped to reserve10s before its original context expiry;
within that reserve it uses2–3s. This avoids compounded per-attempt/batch delays
and never extends context, source permission or a transaction deadline.

Version0.15.61 samples the physical capture counter again inside the advertising
gate. Processing a received precision capture can install a map newer than the
owner's loop-start timestamp; comparing that fresh map with the stale loop
sample must not look like clock reversal or stop an otherwise healthy train.
The fresh timestamp still enforces discipline age and source expiry.

Event28 and `rc-parent.transport[9]` report bit0 server role, bit1 acquisition
pause, bit2 capability advertising, bit3 usable precision gate, bit4 periodic
train/SyncInfo advertiser running and bit5 UCS1 advertising. These are owner/API
states, not independent RF observations. Snapshots may briefly capture a gate
transition before the same owner iteration finishes stopping its advertisers;
use the subsequent transition and preserve any failed stop.

The RC screen shows an exponential average of valid fit RMS readings.
Each new accepted fit contributes 1/16 of the displayed value after the
first sample. Invalid maps and readings above 200 ns reset the average.
USB precision reports retain the raw 16-pair fit RMS. The display average
does not steer the clock or qualify the receiver.

Starting with 0.15.438, bit 31 of event 28 word `b` marks a qualification
snapshot. Without this bit the field is unavailable. Bits 0–23 hold cumulative
correction age in microseconds, saturated at 0xfffffe. The value 0xffffff
means the clock read was invalid. Bits 24–30 respectively indicate continuous
PLL tracking, a settled eight-second usability window, a count-zero or changed
scope veto, active parent sync, a valid rate fit, a valid clock before origin
expiry, and a relay parent. The snapshot describes the gate transition only.
Other conditions including context expiry can also veto service.

A direct GM may emit an original without a correction when a new signed
origin excludes all prior transmit timestamps. This can close the service
gate while phase tracking continues. A relay can also transmit count-zero
packets after upstream loss. Neither grants timing permission. Compare
consecutive bit 3 transitions within a single boot, retain missed event
counts, and use the route and correction counters to distinguish path changes
from reception gaps. Bit 4 describes a running train, not a client count.

Version0.15.60 requests100ms for the RC's connectable capability advertiser
(SID13, previously30ms) and nonconnectable SyncInfo discovery advertiser
(SID12, previously20ms). These are extended discovery events, separate from
SID12's periodic precision train, which remains62.5ms (16Hz), with unchanged
slot placement, authentication and source/map expiry. These are requested
intervals; controller delay, scheduling and skipped events affect actual RF.
The nominal discovery event rates fall from33.3/s and50/s to10/s each.
The separate UCS1 service discovery remains318.75ms.

Before0.15.97 all RC advertising was held off until an upstream precision capture was usable:
parent PA sync, valid fit and clock map, PLL tracking, unexpired source and
less than500ms since discipline are required. In those revisions capability and UCS1 discovery
withdraw when this gate fails; the periodic train and its SyncInfo discovery
stop together. Upstream scanning/admission remain enabled. Discovery does not
require an existing child demand or an already-running downstream train, so an
idle synchronized relay can still be discovered. Existing UCS1 clients retain
their sessions and explicit validity/withdrawal reporting.

The current RC7 codec defines the 144-byte authenticated capability projection
and a 360-second maximum lease. The discovery interval is local owner policy.
T096 begins relay renewal after 180 seconds and direct-GM renewal after 240 seconds
to leave time for failed exchanges under the rolling two-starts-per-minute
budget and unchanged 20–40-second warm backoff. Starting at 300 seconds could consume
the entire remaining minute after two failures. Earlier renewal does not extend
the original context, the 500ms held-map limit, or source/proof validity; it cannot
repair an unavailable GM source. Production renewal tests exercise failed two-second
transactions, cancellation, minimum/maximum backoff and the actual start limiter
against the unchanged context deadline. `rc_renewal_tests.py --legacy-gm-renewal`
is an expected-failure control restoring the old schedule.
From0.15.101 a repeated same-parent correction-loss poll preserves an already
pending attempt, batch retry or prepared start jitter. It no longer resets the
20–40-second warm retry via the10-second recovery poll. Authenticated changed
scope can still request an immediate challenge, with the same original
transaction, authentication and rolling-start limits. The combined relay
regression executes the production recovery/retry functions with recorded
failure durations and pending-jitter/batch cases; it is not an RF simulation.
From0.15.102 an established relay can defer a new recovery start while a fresh
canonical count-zero original has passed the production admitted-path and
replay matcher. This is a scheduling hint, with a 500 ms age limit, not time
permission. Exact duplicates retain only the original observation time. The
original authentication context must remain live and younger than 180 seconds;
normal renewal and expiry, missing PA, startup and changed authenticated paths
bypass the hint. A pending path change cannot be masked by old-path packets.
In-flight exchanges and the rolling start budget are unchanged. Tests replay
production owner/codec/matcher functions with explicit timing assumptions;
their improvement is not a measured field latency claim.
The historical adoption specification retained the then-existing
advertiser cadence;100ms is an explicit current owner-policy change, not a
historical protocol requirement or a new wire version. Discovery grants no
timing authority. Validate cold joins, child admission, relay path acquisition
and renewal under load after changing this cadence.

Healthy T096 RCs have no per-second context renewal. Version60 introduced
2–3s,5–7.5s and10–15s waits plus30–45s between three-attempt batches; version62
replaces that compounded schedule as described above. Authenticated
PENDING waits 5–7.5 s within the original parent trial. Each schedule is
journaled separately from the steady renewal. The connected exchange has a
two-second deadline. Normal connected teardown
allows its negotiated supervision timeout plus500ms for callback delivery;
create cancellation and explicit profile/update shutdown retain their500ms
budgets. Thus a recoverable peer loss on a one-second-supervision ACL is not
declared fatal after only500ms. Missing callbacks still fail with references
owned; no wait is rearmed. Client-specific replay-anchor and
permission-gap refresh policies must be diagnosed separately; increasing a
lease alone cannot authorize stale output.

Cold RC admission and direct-GM renewal request 7.5 ms ACL events. Warm relay
renewal requests 20 ms. A slower direct-GM renewal can otherwise
exceed the original 250ms reply-age gate across dependent ATT exchanges despite
live periodic timing, leaving too few successful retries before binding expiry.
This gives the dependent JOIN exchanges more opportunities to meet the unchanged
100 ms initial coarse-uncertainty gate through 0.15.106. From 0.15.107 RC uses
the coarse RC7 envelope described below. Each attempt randomizes a finite scan
interval (50–100 ms) and window (10–20 ms). Relay acquisition without active
periodic sync uses a denser non-continuous scan. Both retain the split
controller's cancel-on-preemption path.

From **0.15.107**, initial direct-GM RC admission and renewal use the same RC7
coarse replay envelope (at most 1.2 s wide). The normal GM/control adapter keeps
its strict 100 ms half-width. The RC adapter retains all record validation and
authenticated exchange/boot/root scope checks. Its original <250 ms causal RTT
and ≤50 ms independent source bound cap the admitted half-width at 175,564 µs;
permission still subtracts the full RTT, source bound and drift margin. The
observed 145,246 µs round/40,000 µs source bound yields 112,978 µs half-width and
fits this envelope. This changes coarse admission, never a precision fit,
output accuracy claim or original source/map expiry.

From **0.15.109**, RC passive search reserves 10 ms per 20 ms interval; the
PA-synced/unusable-parent watch remains 5 ms/20 ms. The pinned controller retains
nonzero `ticks_window` for these finite windows and cancels them on preemption.
A continuous scan instead requests a retained resume prepare. A saved kernel
fault after RC-to-GM switching mapped to `lll_prepare_resolve`'s failed prepare
FIFO allocation; queued-context contents were unavailable. The new finite path
must be distinguished from a proved full fault fix and from a transition canary.
Host-owned search exposure remains owner time, not RF listening time; the
original 60 s wall ceiling is unchanged. Preserve any unexpected boot change and
its bound reset/fault capsule rather than treating a recovered current state
as uninterrupted service.

From **0.15.108**, native GM G1 connectable advertising remains stopped while
its single incoming provisional JOIN slot owns a connection, including the
interval between a close request and its real disconnect callback. This lets
another already-initiating receiver await the next available advertisement
within its original attempt instead of being accepted and immediately rejected
as a duplicate. Outgoing bootstrap, existing control links, passive discovery
and the independent periodic train retain their gates. This prevents the
observed admission-slot collision; it cannot guarantee RF reception. A marker
read now retains its original ATT error; only an otherwise successful malformed
marker is labeled generic error 1.

The RC MTU callback records kind 32 stage 21 for a callback error (actual
negotiated MTU / live-state flag). Unlikely Error may advance only if the host
callback observes a connected link and MTU ≥215. Other errors, insufficient MTU
and an unknown/disconnected link remain refused. ATT inspection stays inside
the host callback; the owner does not walk ATT channels. This adds no MTU retries
or transaction lifetime. A refused duplicate or vanished ACL still needs proven
teardown before any later ordinary admission attempt.

An authenticated direct JOIN from a non-root ends that locator's acquisition
trial and defers it for 60 seconds. G1 discovery alone still grants no role or
time authority. Later promotion can be retried after that bounded cooldown.
Source expiry, authentication, replay fences, corrected-capture association,
500ms held-map limit, PA supervision and proven controller drains remain in force.

From 0.15.87 an initial relay capability read may retry ATT unlikely-error or
insufficient-resources up to three times, 50ms apart, on the same connected ACL
and inside its original two-second transaction. This tolerates a capability read
arriving before the server owner is ready. It grants no source authority and
does not retry MTU, authentication, response/write or disconnected-owner errors.

Version 0.15.90 first discovers the relay characteristic declaration, then reads
the 212-byte capability by its value handle. The pinned W12 NimBLE SDK's ATT
Read By Type path uses a 19-byte flat buffer and returns ATT unlikely-error for
that larger value, even with a sufficient MTU. Retrying the same read-by-UUID
operation cannot repair this restriction. Discovery copies metadata only; the
complete authenticated capability, fresh challenge, source/path checks and
original two-second transaction remain required. Handles are cleared on every
new client ACL. Ordinary response reads also use the discovered value handle.

Version 0.15.91 withdraws RC7 mesh admission advertising when the current route
is receive-only, including a client of an RC2 parent. A peripheral connection
racing that withdrawal is drained through the existing bounded close path.
Receiving the RC2 stream, USB source streaming and existing UCS1 client ownership
remain separate. The parent/child slot rules, maximum depth and all timing gates
are unchanged. Independent paths may reuse a slot; occupancy observations remain
advisory and do not prove an RF collision.

### RC parent selection and relay dwell

Version **0.15.110** clears a previously working parent once usable time has
been absent for ten continuous seconds and PA is no longer synchronized. This
bypasses remaining acquisition protection. Before first usable lock, cold
acquisition keeps its existing allowance; an audible PA with an unavailable
source keeps its degraded-recovery allowance. Exhausting either allowance also
retires the selection without waiting for another candidate. Retirement drains actual ACL
and PA owners, clears old timing authority and begins a fresh bounded search.
Failure history and rolling admission starts remain intact, and a returning
identity needs fresh authentication. Explicit parent and relay-only settings
remain configured. Retry journal kind 27 reason 5 records failed-parent retirement;
the arguments retain admission stage and elapsed selection age. Host tests do
not establish field failover latency.

From 0.15.103, an explicit `rc-parent ID` selects one mesh identity through either its
ordinary direct-GM locator or authenticated RC7 relay capability. The receiver
stays in RC mode; it does not promote itself or its parent to GM. Actual GM
JOIN identity/proof, source, coarse-time, expiry and clock-fit gates still apply.
An absent, non-root, wrong-group or unavailable source cannot supply time merely
because its identity was requested. Enrollment that excludes direct GM retains
that exclusion. `rc-parent auto` restores ordinary automatic selection and
healthy-parent retention. A parent command performs the existing bounded RC
owner transition; it is not a hardware reset. Use a separately reviewed finite
measurement window and restore the desired parent afterward.

Version **0.15.99** allows 30 minutes without usable RC timing before requesting
watchdog recovery. Each live, unexpired usable timing observation refreshes the
loss deadline. Thirty seconds of sustained recovery clears retry escalation;
a brief map cannot erase retries. Hardware, CPU, RC-owner and recovery-observer
watchdog failure allowances are at least 30 seconds. These allowances do not
extend source/map permission, precision lock or controller cleanup deadlines.
Normal bounded relay acquisition/recovery and selection act first.

RC1 and RC2 are eligible under the same relay ranking. There is no depth bonus.
An eligible RC2 can replace a degraded RC1 after its recovery interval and scan;
the authenticated RC2 path makes the receiver a leaf. Paths containing the
receiver itself remain refused. A nearby relay's advertised lock is a hint,
while fresh authentication and actual usable-time observations establish its
quality. The production selector/watchdog and path-role tests cover fallback
and both legal RC2 slots. Hardware field durability remains to be observed.

Version **0.15.98** adds a separate 500 ms presentation delay before an already
displayed RC analog face changes to Syncing. A short loss advances the cached
display time while the live timing/lock indicators follow their actual gates.
The cache does not arm during startup or grant USB/relay/precision permission.
Continuous loss has one fixed deadline; changing profiles, withdrawing transport
or observing a stale/backward model cancels it. Diagnostic `display_time` marks
the cached face as coarse, while `ui` analog eligibility and `ui_input` map/role
fields continue reporting current validity.

Version **0.15.106** gives a newly detected authenticated serving-GM report one
direct authentication opportunity before ordinary relay acquisition protection,
quality history or non-root cooldown. The report must match a connectable G1
locator and BLE address observed within two seconds; its own queue residence
must fit the original validity (at most two seconds). Boot/source epoch and
monotonic sequence identify the event. The normal JOIN, source, map and expiry
gates still determine permission. Old connection, PA sync and downstream
publication must drain before the new parent is selected. Explicit parent and
relay-only overrides suppress this automatic preference.

Normal control-start history is preserved. One additional start per receiver per
60 seconds can bypass exhausted ordinary admission/backoff for a new GM event;
that start is also recorded in normal history. Repeated announcements from an
already attempted scope do not rearm the reserve. Age uses host monotonic time,
independently of the precision capture timer. Scanning resumes when the old
parent remains PA-synced but usable time has expired. No periodic healthy-parent
survey is added. Journal kind32 stage19 records the new serving-GM hint; stage20
records the direct attempt (result1 means the additional start reserve was used).
These scheduling changes do not establish timing accuracy or failover durability.

The shared T096 and HT1 RC profile uses the following search and recovery limits.

| Policy | Field candidate |
| --- | --- |
| Automatic collection | 3 seconds host-owned scan exposure with a 12 second elapsed ceiling |
| Locator horizon | 8 seconds with fresh admission required |
| Relay admission | 180 seconds from selection, including PENDING |
| Relay acquisition | 300 seconds from first admission, restarted once at first PA establishment |
| Relay absolute ceiling | 600 seconds from selection |
| Settled relay degraded recovery | 300 seconds; individual lock flickers do not clear an unstable window |
| Exhausted relay probation | 30, 60, then 120 seconds |
| Quality memory | 8 rows, 304 bytes including sampler; five-minute confidence half-life, 30-minute expiry |

Scan exposure excludes known scan stops, PA creation, ACL ownership and local
pauses over 250ms. It is host-owner accounting, not verified controller RF
airtime. A search reaching its wall ceiling may choose from incomplete coverage.
An idle relay can be selected at cold startup. Quality confidence scales with
observed samples and age; usable-time/delivery evidence dominates small RSSI
differences. Locator reception and failed attempts do not refresh quality age.
An authenticated path change discards proven usable-time status and discounts
old delivery confidence; a group/enrollment change clears advisory history.

RC7 capability and UCS1 discovery require synchronized reception, an
authenticated live context and source, and a continuous PLL fit with less
than 250 ms of cumulative correction age to acquire service. HT1 behind
one admitted relay uses 300 ms. Eight complete one-second samples must
average at least 90% usable time. A settled dynamic receiver can continue
tracking below 375 ms of cumulative age. Expiry, withdrawal or loss of
tracking requires normal acquisition again. A valid held map can still
drive the display without qualifying service.
The common T096 and HT1 images add 10,563 ns at each BLE receive hop.
This includes the original 10,543 ns empirical correction and a provisional
20 ns trim. The trim applies once to the delivered map. Raw capture ticks
and the local GNSS witness remain independent. Compare signed `phase_ns`
at matched PPS edges. A constant phase offset in ns differs from a rate
error in ppb. A shadow record with unknown pulse association can show
relative phase but cannot establish absolute UTC accuracy.

Check `precision.locked` and `rc-parent.transport[9]` bit 3 for service
eligibility. A running train (bit 4) can carry zero corrections during
recovery. A transport counter alone cannot establish current service.

Idle rooted relays remain discoverable without child demand. A pathless or
cyclic locator invalidates a cached candidate. Admission checks the path
again on the connection. PENDING grants no time. A changed path needs
fresh admission and a new quality window. Local map retention, retry
budgets and leases never extend the PLL deadline.

After periodic sync establishes, the RC owner retires its acquisition scan
and uses the 5 ms per 20 ms watch for management and slot surveys. A survey
counts only owned listening intervals. When a direct GM supplied usable time
within the last eight seconds, AUTO requires a relay observation less than
one second old before handing off to that relay. Cold discovery keeps its
full collection window. Every new parent still requires fresh admission.

Journal parent-change kind4 now includes collected host-owned scan milliseconds
in its final argument. Retry reason4 records an exhausted parent episode, its
admission stage and elapsed selection age; it is separate from individual errors.

The following records describe preceding policy revisions and their rationale.

T096 0.15.85 retains each automatically chosen parent through a bounded admission
and precision trial. The defaults are deployment policy, not measured convergence
guarantees. Version 0.15.88 extends settled-relay recovery to 120 seconds.
Version 0.15.92 gives relay admission 180 seconds before the separate 120-second
precision trial, with a five-minute absolute ceiling. A publisher can first
return PENDING while demand starts its train; retained control start limits and
failed attempts can otherwise exhaust an earlier one-minute admission trial.
This changes parent retention, not the individual two-second transactions or
the source, map, proof and 500 ms correction-hold gates.

| Interval | Direct GM | Relay |
| --- | --- | --- |
| Admission, measured from selection | 60 seconds | 180 seconds |
| Precision acquisition, from first authenticated admission | 120 seconds | 120 seconds |
| Absolute acquisition ceiling, from selection | 180 seconds | 300 seconds |
| Degraded-time recovery after sustained lock | 60 seconds | 120 seconds |

PENDING replies consume the original admission interval. Same-parent renewals,
repeated admissions and individual lock flickers cannot restart these deadlines.
Sustained lock requires a full eight-second observed window with at least 90%
usable time. Once settled, a parent becomes unstable below 75%; recovery requires
90%. A relay gets the recovery interval even after an eight-second window turns
unstable. Individual lock reports cannot clear that unstable episode. Local
listening pauses remain unknown observations.

The former 30-second settled-relay recovery interval could expire after only one
admission opportunity under the independent two-starts-per-minute control budget.
The 120-second allowance permits more attempts to renew or bind a changed train
without cycling to cold relays. It begins with the degraded episode; repeated
renewals and lock flickers cannot restart it. The control budget, original
transaction deadlines and immediate withdrawal of expired timing remain intact.

From 0.15.90 every automatic search collects locators for three seconds, including
recovery after a rejected or failed parent. Selection/refusal clears that search's
collection timer; advertisements during a protected parent trial cannot start
the next search early. An empty scan also ends its collection. A four-second
advisory locator horizon retains observations from the whole collection, rather
than only the final 200 ms. It grants no timing or source authority; subsequent
live admission retains its original validity gates. Explicit diagnostic overrides
keep their 40 ms collection and 200 ms locator horizon.

Version 0.15.93 extends GM admission, precision acquisition and settled recovery
to the intervals above. Normal HOT/follower participants can also emit G1 discovery.
An authenticated non-root refusal disqualifies that locator; the next collected
search tries a remaining fresh direct locator before a relay. It grants no
authority to the refused participant and does not change HOT/election behavior.
An actual GM that remains unusable still yields after its bounded trial.

Cold startup prefers a fresh GM.
During recovery, a fresh eligible GM with sustained usable-time history and no
recorded failure keeps first preference. Otherwise an eligible relay takes
priority over an unproved or failed GM; hearing GM packets and coarse admission
alone do not establish usable time. Among eligible relays, smoothed RSSI ranks
first; history and publishing status break equal-signal ties, followed by stable
identity. Deferred, expired or rejected candidates remain ineligible. This avoids
choosing a weaker relay merely because its advertisement arrived first or its
publishing/history bonus outweighed signal strength. The candidate table remains
bounded to eight entries; discovery is not proof that every physical neighbor
was heard. GM ranking retains its existing history/signal policy.
After a usable direct correction, short gaps retain the GM for up to eight
seconds. A sustained unstable window allows a better relay to replace it.
During that interval service still closes at each lock or freshness failure.
Each chosen relay gets its own admission, clock acquisition and outage-recovery
intervals. While a relay supplies usable time, an automatic handoff to a GM
requires eight seconds of successive signed serving announcements from the same
address. The GM's smoothed locator RSSI must be at least −70 dBm and at least as
strong as the relay's recent locator. After 30 seconds of persistent instability,
a fresh signed GM with the same dwell can be tried even if the relay never
locked or has stronger RSSI. A GM's failure cooldown still applies. If no
eligible relay is available, a fresh eligible GM can still be tried within its
retry policy.

A relay path rejected during capability read is deferred before clearing the
selected parent. Recovery keeps other relays eligible; it does not fall into a
GM-only search. Loop rejection remains mandatory. A depth-two parent is still
eligible as a time source even when this receiver cannot extend its path.

The parent trial is separate from each periodic-sync establishment attempt.
Each PA attempt still gets 1.5 seconds plus the original final 500 ms for proven
cancellation. Cancellation retries the same parent while its authenticated
binding remains live, without forcing another GATT renewal. A binding that
expires, a changed authenticated path, or an established PA stream with stalled
corrections still requests a fresh challenge. The 120-second precision trial
begins at first authenticated admission; an unadmitted relay is bounded by its
60-second admission interval instead.

Use journal kind 4 to identify actual parent changes. Kind 8 records PA
cancellation and does not by itself mean a parent switch. The RC1/RC2 time-source
label and its loss likewise do not establish which selection deadline expired.
Kinds 9 and 10 record connection starts and completions. For an MTU error,
kind 32 detail 21 retains the observed ATT MTU and whether the connection was
still live. These observations distinguish an MTU refusal on a live link from
an exchange interrupted by connection loss.

A failed admitted timing source is deferred for 300, 600, then 1200 seconds on
repeated failures. Version 0.15.89 uses 60, 120, then 240 seconds for a GM that
previously completed the sustained-lock window before its interruption. A GM
that never settled keeps the longer deferral. Expired deferral only permits a
fresh trial: it does not clear failure history or evict a healthy relay, and each
selected relay still gets its complete admission/precision allowance.
Admission-only failures also use 60, 120, then 240 seconds.
This bounded history is advisory, scoped to stable identity and role,
with failures cleared by sustained observed recovery. Entries expire after 30
minutes or can be evicted from the eight-row table. History restores no locator,
authentication or timing authority. Diagnostic pins and relay-only overrides
retain their explicit role filters.

Parent retention never extends a map, source, lease or replay deadline. Expired
time is withheld throughout acquisition and recovery. Offline selector tests
exercise late relay lock with multiple stronger competitors, failed-GM return,
PENDING and renewal deadlines, recovery, failure history and source expiry.
They run under the normal T096 host suite; hardware relay acquisition and field
durability remain unverified for this change.

Durable-chain acceptance requires extended GM and RC capture together, including
late admission while other clients remain locked; source loss and return; root
promotion and reboot; relay path changes; hours of renewals; event-counter and
host-request limits; console saturation; and unsuccessful recovery attempts.
Separate availability, corrected delivery, fit quality and independent output
metrology. Report failure/recovery durations and denominators, not just final
lock state. Keep a working GM's periodic train running during individual client
recovery; a global GM restart is a last-stage recovery, not the normal cure.

Offline regressions:

T096 0.15.70 adds journal kind **31** for RC RF placement. Result 1 is an
out-of-slot restart, 2 is a successful bounded phase adjustment, 3 is a start
request, 4 is quality withdrawal, and 5 is downstream demand expiry. Negative
results are adjustment API failures. `peer` carries the physical parent anchor
tick and `detail` the local train. For results 1/2/negative, `a` is signed phase
error in ns (decode as int32) and `b` is clearance in ns. Adjustment summaries
are rate limited to ten seconds or a result change. A request is not RF proof;
use actual TX captures and the resulting train/phase progress.

The fractional placement servo moves by at most 8 us per 62.5 ms frame while
the captured phase remains legal and upstream precision is usable. It preserves
the advertised interval, event counter and train. The 250 us deadband, stale
capture guard and original out-of-slot restart remain. This is experimental
placement control, with hardware durability and interoperability still to be
verified. The [Bluetooth Link Layer timing rules](https://www.bluetooth.com/wp-content/uploads/Files/Specification/HTML/Core-54/out/en/low-energy-controller/link-layer-specification.html)
distinguish average clock drift from instantaneous jitter; RF phase is separate
from the numerical time map and its unknown accuracy bounds.

```sh
python3 -m unittest discover -s firmware/t096/tests -p 'test_console_capture.py' -v
CC=clang python3 firmware/t096/tools/rc_selection_tests.py --out artifacts/selection-check-01
CC=clang python3 firmware/t096/tools/health_tests.py --out artifacts/health-check-01
python3 firmware/t096/tools/test.py --deps artifacts/deps
```

Zephyr's [periodic-sync API](https://docs.zephyrproject.org/latest/doxygen/html/group__bt__gap.html)
does not impose an acquisition timeout. The application's bounded acquisition
and [supervision timeout](https://docs.zephyrproject.org/latest/doxygen/html/structbt__le__per__adv__sync__param.html)
are separate controls. A passing host test or build does not qualify long-term
hardware reliability.

Stability is the prerequisite for timing-performance metrology. Before treating
a long run as a metrology candidate, account for every reboot, unintended root
change, HOT withdrawal, admission/renewal failure, held-map expiry, sync outage,
recovery interval and logger gap. Distinguish planned installation interruptions
from spontaneous faults. Retain counts and observation time, outage duration
distributions, recovery outcomes, and periods without a usable HOT alternative.
An unfinished or interrupted soak is not a clean stability pass; an apparently
stable software map does not establish independently measured output precision.


### Shadow PPS collection and display idle

T096 0.15.221 also observes the selected LoRa watch through this existing
history, including with BLE parked and GM selected. Raw schema2 identifies
`input` as `BLE`, `LORA` or `RC_FIELD`; `applied_lora_delay_ns` and
`uncorrected_phase_ns` separate the measured DIO1 completion correction from
the resulting signed PPS phase. A later RTT result cannot rewrite an earlier
PPS record. No PPS observation trains LoRa or grants serving/USB authority.
LoRa uses its original physical12s functional hold, rather than extending the
map through display continuation. BLE and LoRa input changes restart settling.

From 0.15.96, the page first collects ten seconds of consecutive usable local
PPS observations against frozen received maps with the same parent/root identities,
boots and root source epoch. The screen shows `SETTLING 10S`. Missing records,
invalid reference/maps, capture-domain changes or a different timing source
restart startup qualification. The final qualifying PPS edge is the boundary;
statistics then include every later eligible sample, including large errors.
No phase magnitude is used to qualify startup. This is a fixed observation
interval, not proof that the clocks have converged or a guarantee about MAX ABS.

The raw `shadow` cursor remains available throughout startup. The `shadow_ui`
console object adds `startup`: `[records, invalid, missing, restarts, span_ms]`.
These counts are separate from the measured population's `samples`, `skipped`
and `missing`. Keep startup records and missing intervals when comparing runs;
do not compare a warmed population with an unqualified cold-start population
without identifying that difference. A first-sample maximum alone does not
establish a measurement fault or GNSS sawtooth error.

Selecting Shadow PPS (USB page 04 on T096 or 03 on HT1) wakes the display
and prevents idle dimming, the screensaver and automatic panel sleep while
the page is selected. Measurement still requires an eligible source and PPS.
Keeping the screen awake does not extend map, source or output validity. Collect raw signed
`shadow` records and their sequence/counter, map, parent/root and reference
metadata; the displayed mean is phase, not a rate measurement. Unknown PPS/UTC
association and uncalibrated RF timestamp origins remain explicit. Displayed
upper-tail percentiles use approximate histogram bins above 1023 ns; signed
mean and maximum retain the underlying usable session samples.

Version **0.15.100** retains an already running RC periodic train for up to
30 seconds through timing loss. Canonical count-zero packets preserve radio
synchronization while READY, correction, map, USB and output authority remain
withdrawn. Original source/authentication/child-lease deadlines are unchanged.
The RC-serving badge still requires current usable time; activity lamps blink
by design and are separate from precision status. `precision.rejected` now
reports the same wire-plus-timing rejection total as `network.rejected`.
Earlier RC99 precision payloads left this field unpopulated; their zero values
are not evidence of zero rejections. Retain source/version and counter scope.

## Precision page (0.15.118)

In the GM profile, Precision uses the single-line `SHD PPS MEAN` heading
above its value, followed by the separate `RMS` label and value. It displays shadow PPS mean and uncentered RMS from
the same independent BLE-clock-versus-local-PPS observer as the Shadow PPS page.
Remain on either page for the one-second dwell and ten-second contiguous
settling interval. Collection requires local GPS fix/PPS and a valid delivered
BLE map. Switching between these two pages retains the session; leaving them,
source identity changes or becoming a serving GM ends it. From **0.15.120**, an active serving GM instead displays a Bluetooth symbol
and `BEAT RMS` from its captured transmit-beat timing. It shows no shadow-PPS
mean or separate witness RMS in that state. A following/standby GM retains the
shadow-PPS layout. Missing inputs never fall back
to UART age or clock-fit RMS. Values are relative witness diagnostics, not
independently calibrated UTC/output accuracy.

From **0.15.121**, the active GM's Precision role line reads `GRANDMASTER`,
and green `ACTIVE mm:ss` reports consecutive observed time serving as GM.
It continues across navigation and the screensaver, and resets when that role
is lost, a profile transition begins or the UI model becomes stale. It is a
presentation timer and grants no timing authority. `ui_active_since_s` exposes
its monotonic seconds-plus-one start stamp; zero means inactive.

`PPS mm:ss` and `HOT mm:ss` show consecutive observed hold durations, tracked
across page navigation. PPS loss and HOT withdrawal reset their respective
timers. A stale model resets both. The green padlock and `SoftPLL` identify an
eligible locked BLE follower; eligible HOT status preserves its green indication
during short fit-lock changes. HOT retains its reason line throughout acquisition:
GPS/PPS wait, source dwell countdown, peer/source wait, authentication wait,
BLE-map wait, control wait and qualified/active-GM state. These display states do not extend any source,
map, PPS, authentication or HOT deadline.

In RC mode, version **0.15.119** replaces the old correction-age readout with
`BLE RMS`: this receiver's own BLE capture-fit residual RMS, in ns/us/ms. It
uses the local timing owner's precision snapshot, independently of local GPS,
shadow PPS, advertised upstream bounds or the clock-face metric. Missing RMS,
a withdrawn map, expired BLE time, stopped BLE or stale UI input shows `--`.
This is a relative receiver-fit diagnostic, not calibrated UTC/output accuracy.
The old `CORRECTION` label and its age-display path are removed from Precision.

Precision keeps its normal saver policy even when it shares the Shadow PPS
observer in RC mode. Navigating to another page restarts the idle interval.

Active-GM `BEAT RMS` requires the existing live, authorized timing snapshot,
fresh GM source and valid observed transmit-beat RMS. Its sample count is the
local beat window, not PPS or receiver-fit samples. Missing/expired beats show
`--` with `WAIT BEATS`, `SOURCE WAIT`, `BLE OFF` or `STATE STALE`. The Bluetooth
symbol uses the existing badge geometry and is muted while unavailable.

## G5 paged observation

Version0.15.134 adds read-only `gm PP`, where `PP` is exactly two hex digits
`00`..`04`, inside the normal source/factory/physical-boot/request-bound R2
command and CRC-framed reply. Payload formatting is bounded to2,200 bytes and
retains the3,072-byte console frame budget. Queries copy the published owner
snapshot and start no discovery, ACL, precision or flash work. Poll `gm00` with
ordinary status; stagger the other pages. Every page has schema1, source SHA,
physical `boot`, `published_at_us`, `page`, `available`, `gm_protocol:5`,
`control_envelope:19` and `auth_config:5`. AUTH_CONFIG5 alone is not G5 capability.
When `available:false` (including RC/transition), ignore remaining GM facts.

| Page | Fields and interpretation |
| --- | --- |
|00|Local role and logical `incarnation`; physical source eligibility/epoch/permit; coordination inhibition and `bridge_leaf`; ACTIVE/selected full identities/boots; current local `serving`, `local_hot`, confirmed `global_hot` and `global_hot_known`; map/lock/refusal; pair/grant generations; `attempt_phase` and original attempt, stability, grant, issuance, retirement, retry and poll deadlines; root-health creation bound; `output_not_before_us`; last reason and counters.|
|01..03|One remote inventory slot: identity/incarnation; known/fresh; causal G5 JOIN STATUS provenance and local receipt/expiry; separately observed HELLO physical report/permit/freshness; reported physical eligibility/source age/epoch/inhibition, role/ACTIVE/selected identities/boots, pair generation, raw remote grant/attempt deadlines, quality and negative root; local failures/successes/cooldown and last local failure; remote last reason; retained withdrawal creation time/epoch.|
|04|Three most recent local role/appointment transitions, oldest first: `[local_us,peer_full_identity,pair_generation,role,reason]`, with cumulative produced/overwritten counts and `reset_retained:false`.|

Page00 counters are `[attempts,failures,successes,status_tx,status_rx,control_tx,
control_rx]`. Role numbers are COLD0, ACQUIRING1, HOT2, ACTIVE3. Reasons are
NONE0, SELECTED1, SOURCE2, INHIBITED3, TRANSPORT4, MAP5, AUTH6, TIMEOUT7,
RETIRED8, GRANT_EXPIRED9, TAKEOVER10, MERGE11, NO_CANDIDATE12, COMMITTED13,
ROOT_CHANGED14. `hot_refusal` retains the existing native HOT gate bitmask.

`join.gm_radio` reports role-publication state: role sequence, role-update
errors, advertiser enabled, PA started, extended advertiser started and error.
It is not a receive/discovery counter; zeros on a nonpublishing COLD clock do not
establish missing reception. Use `gm_transport` callbacks, disconnect reasons,
local cancellation flags and admitted control records to distinguish contact
attempts from completed authentication.

`precision`, `network`, `join.gm_transport/gm_radio` and `events` supply detailed
map/auth/source/controller and precision-workload evidence. Snapshot timestamps
must match before comparing fields from different commands.

`serving` and `output_not_before_us` are from the **same** owner publication.
The latter is max(original topology fence,pending takeover fence), allowing a
local software-state fence check without combining sequential publications.
Deadline0 means no known current deadline. Every local microsecond value belongs
to this logical incarnation, not UTC; remote raw deadlines and withdrawal creation
time belong to the reported remote boot and are explicitly **unmapped**. Do not
subtract them from the host/local clock. Source eligibility reports are descriptive;
only a fresh original physical permit establishes its separate permission.
Version137 adds `attempt_phase`: CONTACT, ACQUIRE, REPAIR or IDLE. The same
`attempt_started_us`/`attempt_until_us` fields hold the current fixed phase;
CONTACT has no successor authority. Its original start/deadline can later be
reconstructed from CONTACT transition reason15 plus the fixed30s policy, subject
to the explicit ring overwrite/reset limits. ACQUIRE starts once on the first
matching causal reply/final construction, never on repeated STATUS. Attempts
count nominations, including failed CONTACT; failures/successes retain their
existing per-identity meaning. The local issuer waits through old-grant retirement
before nominating a replacement. G5 wire revision, envelope and grant semantics
are unchanged by this private scheduling subphase.
Version141 consumes an actual G5 initiation into the existing `next_poll` policy;
completion cannot move an already scheduled future opportunity. Transient JOIN
and STATUS use the original transport resource expiry, clipped by the current
phase. These changes add no diagnostic state. A scheduled or accepted dispatch
does not prove remote delivery or renew source, READY, management or grant bounds.
A cached remote role/grant is UNKNOWN after `status_until_us`; an expired HELLO
permit is UNKNOWN as current source permission even when the older STATUS is fresh.

Global HOT is known only at ACTIVE after current COMMIT acknowledgement. A local
HOT can know its own valid grant/readiness but cannot prove ACTIVE received its
last acknowledgement (`global_hot_known:false`). A moved/off-host clock remains
identifiable through authenticated identity/incarnation and causal reports at its
connected peers; missing/expired reports must remain UNKNOWN. Reports are not a
proxy USB reader or continuous remote observation.

Transitions also enter the existing29-record RAM `events` journal as kind32,
stage `40+reason`, with generation/role values. This reuses the existing journal
and adds no flash-write cadence. Its existing overwrite and logical-owner restart
semantics remain; neither ring promises power-loss retention. Recover available
records when a moved unit returns, retaining produced/overwritten counts, gaps,
missing readers and physical-boot changes. Count intentional source withdrawals,
unexpected faults, time serving, time without HOT and total observation separately.
A test that intentionally withdraws a source still belongs in the failure/outage
denominator. No diagnostic turns relative fit/RMS into an absolute UTC bound.

See [the G5 contract](gm-standby.md) for timers, compatibility, the requested COLD
LoRa forwarding-leaf exception and separate simulator/native/hardware populations.

## Controller prepare canary

The explicit0.15.144 `--controller-diagnostics` GM/RC variant emits at most one
idle-only `#R2_CONTROLLER` summary per second, with source hash, physical boot,
monotonic milliseconds and cumulative enqueue/dequeue/aborted-retirement/event-done
counts. Missing timestamps reveal skipped observations; there is no queued retry.
Aborted-retirement counts mean entries observed aborted when dequeued, not all
abort callback invocations. Counts are observations, not an assumed one-to-one
prepare/done invariant. Callbacks never format or print these records.

On the first failed prepare enqueue, the existing512B startup scan scratch tail
freezes the requested prepare callback/parameter and the actual seven queued
callback/parameter pairs, resume/aborted flags and failure time. The existing
assertion remains. Callback addresses resolve against the exact image ELF and
identify event types; parameter addresses identify controller owners only within
that boot. No controller capacity, timing priority or reserve is changed.

Fatal capsule schema3 preserves words0..39 (including reason, PC/LR, source and
boot) and word63 CRC. Words40..62 replace schema2 latency and interrupted-thread
stack details. Through source155 this applies **only to the diagnostic variant**;
source156 also uses this schema for the quiet native GM/RC fault capture below:

| Relative word | Meaning |
| --- | --- |
| 0..3 | Successful enqueue, dequeue, aborted dequeue, event-done processed counts |
| 4..5 | Failed prepare callback and owner parameter |
| 6 | Zero: no failure; otherwise one plus number of captured FIFO entries |
| 7..20 | Seven callback/parameter pairs in FIFO order |
| 21 | Failure uptime milliseconds,32-bit |
| 22 | Two bits per entry: resume then aborted |

CRC-valid retained capsules remain conditional on RAM survival through reset.
Schema3 replaces forensic fields; it must not be decoded as schema2. The separate
watchdog capsule binds the diagnostic mode into its existing source/private/config
identity. The health capsule retains its existing source/boot/CRC semantics.
Through source155 normal builds keep schema2. The scratch storage overlaps no
live LoRa fields and the total scratch union remains512B.

The ordinary timing journal adds GM_CONTROL details19 (one actual disconnect
result, incarnation, original retirement deadline in truncated32-bit milliseconds),
20 (disconnect callback, incarnation, TX mask),21 (TX retirement during closure,
incarnation, remaining TX mask),22 (terminal retirement timeout, incarnation, TX
mask). Version145 adds detail23: nonnegative result packs public
connection state in bits16..31 and raw LE supervision in10ms units in bits0..15
(a negative result is the parameter-query error). Raw parameters remain visible
even when the host is already disconnected but the app callback is pending.
a packs interval in its low16 bits and
latency in its high16 bits, b is the native incarnation (zero for a duplicate
owner). Detail19 reports the original negotiated-supervision plus5s retirement
deadline, or5s when no live LL termination is pending. Neither retries nor
callbacks extend that deadline. Existing source/boot/cursor framing and overwrite
reporting apply.

Version146 adds GM_CONTROL detail24 only in the opt-in controller diagnostic
image. It records one inventory opportunity when the policy closes an unconsumed
`due` window (MISSED), or immediately before a public create consumes it
(CONSUMED, including a refused create). The existing due flag bounds emission;
no additional timer, queue or state is allocated. `peer` is the selected identity,
or zero for unappointed COLD. Result bits are:0 CONSUMED,1 group client,
2 client window,3 scanning,4 advertising,5 precision draining,6 sync acquiring,
7 transient connection owned,8 release requested,9 transient TX busy,
10 public GATT pending,11 admission allowed,12 parent filter present,
13 nonzero parent differs from nonzero selected identity,14 candidate collection
has matured40ms; bits15..19 describe the selected candidate: present, fresh,
unconsumed, still in cooldown, already a control member; bit20 means local
identity is lower than selected identity. Four bytes of `a`, low to high, count present candidates,
fresh candidates (age below200ms), fresh unconsumed candidates, and those also
passing cooldown, parent and existing-member filters. `b` is the selected candidate age when a selection exists, otherwise the
minimum candidate age, in microseconds saturated at UINT32_MAX (also used when
the relevant candidate is absent or its observation is in the future). Counts are successive filters. The CONSUMED snapshot follows the
existing candidate consumption, scan-stop and advertising-stop operations.

A MISSED snapshot shows gates at closure, not which gate blocked earlier polls.
These records diagnose the still-unresolved field CONTACT failure; they do not
change discovery or establish its cause. Original source/boot/cursor and journal
overwrite reporting remain necessary when interpreting a missing record.

### Version149 HOT withdrawal causes

The existing HOT transition record retains actual predicate bits:32 means PT
synchronization is invalid,64 means management expiry, and1024 means the ACTIVE
issuer lacks a fresh remote READY. Source bits retain their existing meanings.
Version149 no longer forces PT/source bits merely because a management or READY
window expired. Historical148 reason96 can therefore be64 plus a forced32; it
does not independently establish PT loss. These edge snapshots identify failed
predicates, not the earlier scheduling or radio cause. No new journal storage
or periodic records are introduced.

## CONTROL watchdog detail (source152)

For source152, watchdog reason5 word32 describes the accepted CONTROL
mailbox: low bits1/2/4 mean stale publication / nonzero service error / expired
incomplete close. Multiple bits may be set. Bits16..31 contain the signed16-bit
service errno; bits3..15 are zero. Decode the error by sign-extending the upper16
bits. Earlier source versions use word32 as restart_error, so consult the exact
image binding before interpreting it. Other reset reasons retain their existing
word32 meanings.

The watchdog captures its sequence-validated local detail before capsule CRC and
magic publication; a later producer update cannot replace that accepted detail.
It reuses the existing atomic and capsule word with no additional trace stream,
queue or stored timer. Reset predicates and all source, grant and ownership
deadlines are unchanged. The capsule identifies a failure class, not the HCI or
controller cause. A missing flash record does not imply no fault: diagnostic
quiescence, event limits and asynchronous saving can omit the terminal edge.

Production-body host tests cover predicate combinations, lifecycle phases,
sequence rejection, producer replacement during capsule fill, signed errno and
CRC. Native resource checks and physical reset behavior require separate evidence.

## Disconnect host snapshot (source153)

Source153 retains the same reason5 low-three failure predicates and signed errno
in word32 bits16–31. A normal GM backend's matching first disconnect-retirement
error may also supply these diagnostic fields:

| Bits | Observation |
| --- | --- |
| 3–5 | Host state:0 unavailable,1 CONNECTED,2 DISCONNECTING,3 DISCONNECT_COMPLETE,4 DISCONNECTED,5 other |
| 6–10 | TX-completion work busy mask |
| 11–15 | Deferred work busy mask |

Work mask bits are1 running,2 canceling,4 queued,8 delayed,16 flushing, from the
pinned native SDK. The state and two work masks are separate, nontransactional
samples of the host object still held by the original application reference.
DISCONNECT_COMPLETE shows that priority disconnect delivery reached host state.
DISCONNECTED is written before TX flush and deferred L2CAP cleanup, so it does
not establish callback completion. Deferred work also serves other connection
tasks; a busy flag alone does not identify its branch. DISCONNECTING cannot
separate controller delay from HCI event-buffer backpressure.

Timing kind32/detail25 records raw native state in `result`, application
incarnation in `a`, and handle in `b` bits0–15, TX mask16–20 and deferred mask21–25.
Existing detail19 API return and detail22 terminal record remain unchanged. A
prior first fault makes this snapshot unavailable; it is never replaced by a
later close. The compact fields reuse padding in the existing40-byte fault
record, then follow the service snapshot and accepted watchdog mailbox before
CRC. No controller call, recurring probe, SDK patch, new queue or fault-record
capacity is added. Diagnostic bits never participate in the reset predicate.

Decode against the exact source and build binding: source151 word32 was a
restart error; source152 used only predicates and errno; source153 adds these
observations. A missing snapshot is not evidence that the controller progressed.

## Controller retirement snapshot (source154)

Source154 keeps source153 word32 decoding unchanged. At the same first
disconnect-retirement fault, one native IRQ fence now covers the host state and
handle plus a bounded controller scalar copy. Work getters and journal writes
run after the fence. This native helper rejects SMP, zero-latency IRQs, changed
connection capacity or changed TERMINATE encoding at build time. No controller
state operation, allocator, reference, SDK patch or periodic hook is introduced.

Three additional timing kind32 records share the original peer/incarnation in
`a`, source and boot. Require all records; missing or overwritten data is unknown.

| Detail | `result` | `b` |
| --- | --- | --- |
| 26 | Current controller handle | in-range/matching/head-present/head-done bits0–3; local state8–11, remote state12–15, head procedure16–23, head FSM state24–31 |
| 27 | Final termination reason | Local PRT low16, remote PRT high16 |
| 28 | PRT reload | Supervision expiry low16, connection-establishment expiry high16 |

PRT and expiry values count controller events, not milliseconds. In the pinned
SDK, procedure10 is TERMINATE. Its common FSM uses0 IDLE,1 WAIT_TX,2 WAIT_TX_ACK,
3 WAIT_RX,4 WAIT_NTF_AVAIL; other procedures have their own state decoders.
Local states are0 IDLE,1 ACTIVE,2 DISCONNECT,3 TERMINATE. Remote states are
0 IDLE,1 REJECT,2 UNSUPPORTED,3 ACTIVE,4 DISCONNECT,5 TERMINATE.

A matching handle and TERMINATE/WAIT_TX identify the stored allocation-denial
state; they do not measure pool occupancy or prove continuous exhaustion. The
native equal per-connection/max buffer configuration does not maintain useful
per-connection allocation counts, so those counters are omitted. An inactive
slot is not followed through its procedure pointer, and its scalar bytes may
be stale. With host DISCONNECTING it narrows teardown/event delivery, but cannot
distinguish mayfly/queue delay from HCI event-buffer allocation. Host references
do not retain controller slots; matching is current-handle evidence, without a
controller generation claim. These records classify failures, not correct them.


## Controller failure snapshot (source155)

Source155 preserves watchdog word32 and source154 details25–28. Normal native
GM/RC builds add a separate hash-pinned patch to generated controller copies,
after the unchanged upstream backport and precision policy. DC/PC exclude this
patch. It adds one failure-only callback hook before the original peripheral
latency-cancel SUCCESS assertion, plus a bounded ticker scalar getter used only
by the existing first-disconnect-fault capture. Assertions, timers, scheduler
policy, pairing and radio behavior remain unchanged.

As of 0.15.465 the native GM/RC controller skips a peripheral latency
cancellation when negotiated latency is zero or the handle has retired.
The Nordic lower layer includes missed events in `latency_event`, even on
a zero-latency link. Submitting a ticker update for those past misses can
race a stop. A live link with negotiated skips retains the original update,
failure capture and assertion. The dispatcher test forces a stop during
submission. It does not establish the ordering or negotiated latency on a
particular failed device.

The hook reuses the existing PA health-operation lane (three words21–23 in the
64-word fatal capsule). Validate capsule CRC, exact source/build, factory and
failed boot before interpreting it. Operation high byte0xC1 marks this callback:

| Operation bits | Observation |
| --- | --- |
| 0–15 | Current controller handle;0xffff if no pool-address match |
| 16–19 | Pool-address match, update-mark match, disable-mark match, latency-cancel flag |
| 20–23 | Pool slot0–5;15 if unknown |
| 24–31 | Marker0xC1 |

The result preserves the original unsigned32-bit ticker status, including values
that appear negative in a signed console field. The third word retains the
existing operation timestamp semantics. An unrecognized marker is unknown, not
this failure. The hook checks at most six pool addresses before dereferencing its
parameter. Current/reused slots do not establish the original callback generation.
On the pinned UP, non-low-latency Nordic configuration this JOB callback executes
in ULL ISR context; existing PA writers are thread-only and cannot overwrite the
lane before the unchanged assertion/fatal copy. Native configuration checks reject
unsupported IRQ/low-latency assumptions. This lifetime argument is specific to the
pinned source/configuration, not a general-purpose persistent fault lane.

Three additional kind32 records extend the same first-fault journal cut:

| Detail | `result` | `b` |
| --- | --- | --- |
| 29 | Event counter low16, role bit16 | Current access address, little-endian32 |
| 30 | Latency-event count low16, ULL reference count16–23, latency-cancel/update-mark/disable-mark bits24–26 | Ticker request low8, acknowledge8–15, current lazy count16–31 |
| 31 | Ticker valid/context-match bits0–1, job guard8–15, worker trigger16–23 | Periodic ticker ticks32 |

Require the complete seven-record details25–31 set, with matching source, boot,
peer and application incarnation, and unique ordered sequence numbers. Other
journal activity can interleave; adjacency is not required. Missing, overwritten
or ambiguous records are unknown. Seven records occupy the existing bounded
journal, evicting up to three more older records than154; capacity and console
cadence do not increase. Host/controller/ticker scalars share the existing short
IRQ fence; work flags and journal writes remain separate observations.

Ticker and connection values are a current scalar cut. Stale/free slot bytes,
request/acknowledge differences, access-address equality or a matching context
cannot prove uninterrupted progress, original connection generation, elapsed
starvation, RF activity or pool exhaustion. No scheduler queues are traversed.
`tools/controller_fault_decode.py` provides pure `decode_pa`, `decode_capsule`
and `decode_disconnect` helpers; callers must retain the enclosing binding and
complete-journal checks. These diagnostics do not correct the observed failures
or qualify physical HOT durability.


## Prepare FIFO failure-only capture (source156)

Normal native GM/RC images now reuse the existing observer at the failed
`ull_prepare_enqueue` allocation branch. Successful enqueue/dequeue/event-done
paths have no observer counter calls, and this mode enables no periodic controller
or timing stream. The explicit verbose canary remains available separately.
DC/PC exclude the capture. The generated source hash and mode are inspected;
upstream91430, source155's latency-cancel patch and the precision policy stay
unchanged. No FIFO entry, controller operation, retry, timing priority or timer is
added, and the original assertion/reset remains.

One outer native IRQ fence protects the bounded, nondestructive queue copy.
Indices are checked before dereferencing FIFO storage. The same23-word scratch
tail and schema3 fatal words40–62 retain the failed callback/owner and seven queued
callback/owner pairs with resume/aborted flags. PA words21–23, source/boot,
PC/LR/reason and CRC remain available. Callback addresses require the exact
installed ELF; owner addresses are opaque boot-local values, not peer identities
or generation tokens. A full queue does not establish why retirement stopped.

The existing schema3 table applies with these source156 extensions:

| Relative word | Quiet failure-capture interpretation |
| --- | --- |
| 0–3 | Counters disabled; zero does not mean zero successful activity |
| 4–5 | Failed prepare callback and opaque owner |
| 6 | Zero means no captured failure;8 means all seven entries copied |
| 7–20 | Seven queued callback/owner pairs in FIFO order |
| 21 | Original failure capture uptime milliseconds,32-bit |
| 22 | Entry resume/aborted pairs in bits0–13; bit30 means counters disabled; bit31 means UNKNOWN/corrupt/incomplete cut |

Interpret queued owners only for a complete, valid first-failure cut. Missing,
partial, malformed or corrupt-index data is UNKNOWN, never an empty or healthy
queue. Counter-enabled verbose snapshots remain distinct from the quiet mode.
The observer initializes after the startup scanner retires, before diagnostic
phase1 is published and before Bluetooth starts. When diagnostic phase is below1,
failed-capture and fatal-snapshot paths avoid scratch access and report UNKNOWN.
A later diagnostic writer phase error can conservatively make a queue snapshot
unavailable; no additional readiness state is introduced.

Schema3 replaces schema2's IRQ-latency and secondary interrupted-thread-frame
region40–62; it must not be decoded with the schema2 layout. No additional static
or retained storage is allocated. Passing host fixtures and native resource checks
are separate from field queue ownership, physical IRQ latency, calibrated timing
and durable HOT acceptance. This capture supplies missing failure evidence; it is
not a controller workaround.


## Failure-only current LLL context (source163)

The native ordinary GM/RC build retains schema3 and23 prepare words. Relative
words0–3 (fatal40–43), formerly unused successful-operation counters, now hold a
current context cut only when prepare allocation fails. Existing successful
enqueue/dequeue/preempt paths gain no hook. The existing preempt mayfly/link move
from callback-local to file scope one-for-one; no pointer cache, counter, timestamp,
state, buffer or retained capacity is added. DC/PC and explicit verbose builds
keep their previous selection; verbose words0–3 remain counters. Unsupported SMP,
zero-latency controller, low-latency ULL-done, IRQ priority or pointer-width builds
fail the pinned generation/native guard.

| Relative word | Source163 failure-only value |
| --- | --- |
|0|Current `event.curr.param`, opaque owner address|
|1|Current abort callback address; resolve against exact installed ELF|
|2|Preempt ticker lazy low16, request16–23, acknowledge24–31|
|3|Job guard0–7, worker trigger8–15; flags below|

Word3 flags: bit16 ticker index/instance snapshot valid;17 outstanding preempt
start;18 outstanding stop;19 scheduled expiry not acknowledged;20–21 raw specific
preempt mayfly state;22 current abort callback non-NULL;23 current owner non-NULL;
24 last preempt mayfly parameter equals current owner;25 ticker context equals
that parameter;26 `is_done_sync()` (constant true in this configuration);27
LOW_LAT_ULL_DONE (required zero);28–31 format tag13 (`0xD`). Ticker validity is not
list membership or proof of scheduling. Equality of zero or reused addresses is
not connection identity or generation. The request/ack predicates are current
relations, not historical completion totals.

Mayfly state0 means idle/cleaned,1 ready/queued,2 marked run (executing or returned
before dequeue),3 unexpected/intermediate. State2 alone is not a call-stack proof
that `preempt()` is executing. A current absent abort callback is a done/unset
sentinel, not proof that historical progress occurred. No successful progress
counter exists in this mode. The snapshot does not identify the initiating delay.

The ULL failure helper checks readiness and claims the first failure before
reading context. One outer IRQ mask covers current context and all seven FIFO
entries; locked scratch accessors introduce no nested diagnostic mask. Queue
indices are checked before iteration. Original failure timestamp semantics,
assertion, source/boot/CRC, PA/C1 lane and UNKNOWN handling remain. A complete
context cannot upgrade a partial/corrupt queue. Later failures cannot overwrite
the first cut, including after the queue drains.

Use the exact native receipt's `controller_prepare_capture.lll_context` and
failure-only mode to select `decode_prepare_capsule(words, source, failed_boot,
context=True)` from `tools/controller_fault_decode.py`. Require matching failed
source/boot and CRC first. A missing/wrong tag, pointer-presence inconsistency or
unsupported mode is UNKNOWN. A non-prepare fatal can legitimately have no captured
prepare failure/context. Legacy source156–162 failure-only uses the default
`context=False`; schema2 stays unavailable, and explicit `verbose=True` remains
separate. A legacy decoder encountering nonzero quiet words correctly refuses to
interpret them. Do not decode them as successful counters.

The generated LLL input/output/patch hashes and exact single translation-unit
membership are inspected. The diagnostic getter leaves radio hooks, ticker
behavior, queue and assertions unchanged. Source163 separately applies the two public radio runtime
fixes described in the [build guide](build.md). Host extraction tests cover
readiness, all FIFO wraps,
partial/corrupt cuts, first-failure freeze, scalar/configuration/decoder controls
and unchanged healthy bodies. Native resource/stack/instruction checks and field
observations are separate gates; zero additional static RAM is not zero stack cost.

### Optional health-note admission

The health writer now advances its existing60s detail deadline and reported
counter/error snapshot only after `r2_console_note` accepts the note. A busy reply
queue/producer no longer consumes that detail opportunity. The existing1s entry
gate and alternate watchdog opportunity still bound retries; no new timer or
buffer is added. DTRfalse still suppresses formatting. With maximum-width scalar fields and
all 64 retained words, the formatter fixture uses 1,186 bytes of its 1,280-byte
scratch buffer. Watchdog reports reuse this buffer on a separate turn.
The USB note limit remains 1,536 bytes. Successful admission is not USB delivery: a queued note can expire or
be lost on disconnect. Missing HEALTH alone does not prove the retained capsule
is absent, nor that diagnostic scheduling caused a controller fatal.

## LoRa observer initialization lifetime (source164)

The hardware watchdog thread starts before the startup diagnostic scan. That
scan reuses the512B LoRa/controller scratch union. In163 and earlier, the LoRa
observer could interpret a valid record's source-hash words as `beat/monitor`
and its previous pair epoch as `terminal`. A stale-looking, nonterminal record
could therefore trip the real sticky LoRa hardware timeout before LoRa init.
Initialization cleared the scratch fault history while the hardware fault stayed
latched; the first start then failed before SPI, followed by a generic service
EIO and dedicated LoRa watchdog reset. Such a record does not identify a failed
radio transfer or a kernel assertion.

Source164 adds one independent boot-zero atomic readiness word. Init clears it,
initializes scratch and LoRa state, then publishes readiness before creating the
worker. The observer returns before reading scratch until publication. Synthetic
valid-record tests interleave observation at scanner read/CRC and init cuts,
retain original-negative evidence, and preserve monitored29999/30000ms and
terminal-first-cause controls. This establishes the software lifetime defect;
the prior bytes from the observed failed boots were erased and cannot identify
the exact physical triggering scan row. Native RAM/resource and field checks
remain separate, with no hardware fault clearing or watchdog deadline change.
Version175 adds diagnostic-only fault capsule format4 for actual Cortex-M
memory, bus and usage faults. The256byte record retains the existing source,
failed boot, reason, PC/LR and CRC fields. Words40–62 contain supplied integer
registers and provenance flags; the unchanged controller/assertion path retains
format3. `tools/controller_fault_decode.py::decode_register_capsule` requires
the failed source/boot binding. SCB values were read after kernel clearing, so
BFAR validity remains unavailable. These records grant no time or role authority
and do not establish a fix for the unexplained version174 fault. The separate
watchdog record continues to control its existing bound runtime-role restoration.


### Bounded CPU crash record (source0.15.180)

The original256B HEALTH capsule remains unchanged. A separate single512B
schema7 record retains original integer fault context and up to192B of thread
stack plus64B of ISR stack, only from explicit known static allocations with
reserved guard bytes excluded. Unlisted stacks and invalid addresses are
UNKNOWN; a captured address is not proof of stack ownership. Stacking faults
suppress byte windows. The basic-frame producer requires FPU disabled, and
records SCB values as post-kernel-clear rather than claiming original BFAR
validity. No fatal-time flash, locking, USB or stack walking occurs.

After a reset with surviving valid RAM, the existing bank0 journal writer
persists the record before radio startup using payload/CRC followed by commit
and actual readback. Current image identity stays distinct from the crashed
source/build/boot. Latest crash and ordinary event pages are independently
protected; both full protected pages cause ENOSPC and preserve pending RAM.
An optional crash persistence error is exposed as `crash_persist_result` in diag
responses and does not prevent a healthy scanner from admitting normal startup.
No bank1, enrollment or protected-region writes are added. Retention through
bootloader/reset remains conditional; cold power loss before commit can lose it.

Existing `diag 0000`–`diag 00ff` flash exports retain their meaning. Read-only
`diag 0100`–`diag 0107` return eight64B chunks of the retained record, with normal
request/source/factory/boot/CRC framing. There is no dump-clear command. A
persisted512B slot is eight consecutive existing bank0 chunks. Preserve missing,
rejected and mixed-boot replies; do not fill missing bytes. Raw stack records
and enrolled ELFs remain local ignored evidence.

`artifacts/deps/venv/bin/python firmware/t096/tools/crash_decode.py --input RECORD --build EXACT_BUILD --out NEW_JSON`
accepts512B binary or eight saved framed JSON replies; use `--first-chunk` for a
flash slot's first chunk (default256 for retained RAM). It checks whole record
CRC and exact source/config binding, silicon and ELF receipt hash. DWARF CFI
reads only the EXC_RETURN-selected faulted-context window; the other stack stays
separate raw evidence. Missing registers/bytes/rules, hand assembly, corruption
or optimized frames may prevent a complete trace. Pointer-looking words are not
invented callers. A dump can expose a damaged caller slot without proving its
earlier writer or a CPU-fault fix. Hardware operation requires separate scope.


### HOT nomination changes (0.15.194)

`gm 00` separates `preferred_hot` from `ordinary_hot_confirmed`. The preference
survives a transient STATUS/preparation gap for up to30 seconds after the last
ready observation; confirmation retains the original received STATUS lifetime.
`hot_hold_ms` is time since the nominee last passed the readiness check. It is
not a timing bound. Explicit ineligibility, scope change or departure can remove
the nominee sooner. Accuracy/variance fluctuations do not preempt a nominee.

`hot_changes`, `hot_change_cause`, `hot_change_reason`,
`hot_changed_kernel_us`, `previous_hot` and `previous_hot_boot` describe the
last nomination transition; current identity/boot remain `preferred_hot` and
`preferred_hot_boot`. Causes0..8 are NONE, SELECTED, STATUS_TIMEOUT,
UNREADY_TIMEOUT, INELIGIBLE, SCOPE_CHANGED, BETTER_POLICY, DEPARTED,
LEADER_CHANGED. Counts/times are local to this running service and boot.

The timing journal stores adjacent GM_CONTROL stages8 (`0x7800`, old) and9
(`0x7900`, new), with the same reason, peer identity and full boot split across
`a` (low32) and `b` (high32). Stage10 (`0x7a00`) records a local role transition:
`a` is old wire role, `b` is new wire role and result is the owner reason. This
separates nomination churn from a follower's genuine preparation/source loss.
Journal overwrites remain possible; the persistent console counters summarize
observed transitions without claiming a lossless history.

In0.15.195, a temporarily unavailable (zero-birth) association uses the same
bounded preference grace; a positively different scope remains an immediate
removal. Explicit ineligibility is reported before an accompanying empty scope.

### Follower reset diagnostics (.196)

`gm 09` adds `scope_resets`, `scope_reset_bits`, `receiver_stops`, and
`receiver_stop_pc`. Scope-change bits: identity1, boot2, source4, train8,
role/mode16, local capture32; stopped64 and unavailable capture128 describe
the reset context. The caller PC requires the exact installed ELF to decode.
These cumulative counters survive estimator resets, not device reboots.

`gm 09` also reports a `causal` object. `query_kernel_us` is the query's kernel
time; `query_hf_tick` and `query_hf_epoch` are its paired capture coordinates.
The physical and data deadlines are HF ticks in the published PT capture
epoch. `hf_bounds_known` must be true before comparing them with the query.
The physical deadline retains the existing1.5s matched-correction availability
limit; the data deadline is the existing local deadline derived from a matched
authenticated original/correction's signed expiry. Neither is renewed by a query.

`pt_scope_until_kernel_us`, `current_grant_until_kernel_us` and
`effective_until_kernel_us` use kernel microseconds. The effective deadline is
the published bound narrowed by the current control grant. The `causes` array
names current refusals, while `refusal_bits` retains their machine-readable
mask. Fit/output/UTC labels refer to the explicitly timestamped PT publication;
expiry labels use the query capture. A retained fit is not a received permission.

The root/boot/epoch/train/capture fields identify the control owner, current PT
grant and last progressing authenticated header separately from the published
PT scope. Agreement fields are `null` when a binding is unknown. They describe
transitions without assigning RF cause. Control flags are snapshot available1,
failed2, stopped4, input stopped8, input fatal16, resuming32, serving64. All
control/PT fields are copied under the existing service-to-PT lock order and
formatted after unlocking. Raw signed-origin expiry is unavailable in this
snapshot (`signed_origin_expiry_ns: null`); it must not be inferred from an
unmatched UTC offset. LoRa return state remains a separate owner/sample and its
receiver return dwell is distinct from the transmitter restart hold.

The existing top-level `train` is the actual matcher/estimator train and may
be zero during reacquisition. `pt_declared_train` and
`pt_declared_capture_gen` retain the published scope's declared descriptor.
A strict `grant_matches_pt: false` is not by itself a binding refusal: the
existing same-parent identity/boot transition rule is separately reported as
`binding_current`. The diagnostic never changes that rule.

### Crash capture after the one-shot callback repair (.197)

The per-call source register witness is disabled. Normal crash capture remains
active: original registers,192 bytes of bounded thread stack and up to64 bytes
of ISR stack, retained across reset and persisted by the boot writer. Decode
against the exact build ELF with `tools/crash_decode.py`. The offline DWARF
trace is partial when saved registers lie outside the captured window; it never
guesses missing frames. A delayed scheduler failure is a dropped control job,
not a reason to halt or clear the receiver.


### Producer-side direct BLE loss evidence

Normal GM7 images retain bounded direct-follower timing events in RAM without console polling. `gm 0a` reports counters and the immutable first loss since physical boot; `gm 0b` shows the current episode onset, `gm 0c` the latest material cause/context change, and `gm 0d` the latest first acquisition or recovery. Cold ACQUIRING and first acquisition are separate from loss/recovery after usable BLE time. These describe the BLE timing channel; a LoRa watch or other clock source may continue. The separate RC relay owner is not newly instrumented.

Loss follows actual native BLE readability, rather than every nonzero descriptive cause flag. The episode onset survives later fit/UTC/physical cascades and recovery until the next loss; the smaller first-loss summary survives later episodes and logical service restarts. Physical reboot clears both. Counters saturate and report coalescing/incident overwrite. The existing 29-record timing journal remains unchanged.

An atomic replacement of an expired publication with a valid current one
increments `atomic_refreshes`. It is not a loss/recovery episode. Earlier .303
records could report a same-commit loss/recovery pair; that pair alone does not
show a sustained interruption.

Records keep producer sample and detection times separate. HF deadline ages require the same known local counter; signed origin creation/expiry and delivered-model source coordinates remain explicitly separate domains. Latest authenticated header metadata is not a new time grant. Unknown origin/capture/control-reason facts remain null. A full PT/control scope difference may be descriptive under the existing same-parent binding contract and does not automatically mean refusal. Comparable expired data/physical HF bounds identify the earlier crossing; mixed control/HF ordering can remain unknown.

Ordinary images emit sparse best-effort `#R2_BLE_CAUSE` notes through the existing idle-only console queue: burst two, then at most one attempt per five seconds, with repeated observations coalesced. Detection sequence/time remain distinct from emission time. No healthy heartbeat notes are added, and note drains stop during maintenance or poweroff. Full record pages carry readable secondary causes. Notes may be dropped under backpressure; query the sticky records before any firmware reset. Capture and query paths format no serial text under timing-owner locks or ISR.

The recorder is descriptive only, with a native checked 1,024-byte added mutable budget and original stack, reply-buffer, timing, permission and quality floors. It does not establish RF-cause attribution, continuous availability, UTC accuracy or a repaired timing policy.

The fresh sample counter and the original publication counter are recorded separately. Deadline ages and model-source projections are null across a counter change. A known model source coordinate is a pure checked projection of the published delivered map at the sample tick; it is descriptive and grants no permission.
