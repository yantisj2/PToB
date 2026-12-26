# LoRa LR, MR, SR and HF on T096 and HT1

<a id="lr62-trial"></a>

## Standard LR62

LR selects schedule 12 in T096 and HT1 common images from 0.15.524
and in standard device-bound builds from 0.15.534. MR, SR and HF retain
their existing schedules. The stored LR selector stays in slot 8 for
enrollment compatibility. The old schedule 8 is unavailable on air.
Rollback requires matched earlier images. The Fixed500 calibration
commands below apply only to those earlier images.

| Packet | PHY | Payload | Calculated airtime |
| --- | --- | ---: | ---: |
| META | 922.4 MHz, BW500, SF11, CR 4/8 | 112 B | 787.456 ms |
| SYNC | Hopped BW62.5, SF8, CR 4/5 | 24 B | 242.688 ms |
| FOLLOW | Next hop, BW62.5, SF8, CR 4/5 | 32 B | 283.648 ms |

All packets retain explicit headers, CRC, a 12-symbol preamble and wire 3
authentication. The authenticated META carries a public seed, an even cursor
and delay 622. SYNC targets 7 s after META launch. FOLLOW targets 2.5 s
after physical SYNC completion and labels that SYNC. Each 30 s slot consumes
two positions, including skipped slots. The radio uses the
[64-channel permutation](lora-protocol.md#wire-format-and-authentication)
on 902.4 MHz + 0.4 MHz × channel. Nominal reservations total 81.50944 s/h,
including 10 ms per packet. The rolling engineering cap remains 90 s/h.

Automatic search listens for LR META for 187 s. Every sixth slot normally
carries META. The receiver predicts the hop from the last authenticated
META capture and elapsed slots, even when an entire pair is lost. The physical pair timeout is 120 s. Through 0.15.526 the receiver
also requires META within 420 s, even with continuous pairs. Automatic
search resumes after four misses. A profile change needs fresh admission.

For an authorized bench comparison, verify schedule 12, SF8, coding
denominator 5 and zero event delay in `lora-diag`. Use the independent
positioned PPS witness starting with the first delivered map. Preserve
signed raw bias, missing pulses, invalid references and map gaps. The old
Fixed500 receive delay and accuracy estimates do not apply. Range, phase
and hardware reliability remain unqualified.

### Receiver display and shadow comparison

From 0.15.525, the Nordic RX page shows the current frequency in MHz,
spreading factor, coding rate and bandwidth. LR alternates between META
and CH00 through CH63. The transmitter profile menu remains available
while a GM with TX enabled waits for its source.

The 0.15.526 candidate labels scheduled META launch instead of FIFO
preparation, which can precede launch by four seconds. Use matching
transmitter and receiver builds. After fresh authenticated META, the
digital display can advance an approximate time during acquisition.
Launch jitter and the nominal header delay limit accuracy. A complete
pair replaces this estimate and its expiry cannot be extended by a
missed pair. Orange indicates acquisition. A fault remains red.

Since 0.15.531, opening Shadow PPS starts an independent comparison after
a one-second dwell and ten seconds of eligible PPS edges. The shadow adds
a nominal 102.5 ms HeaderValid offset. The raw event delay stays zero.
Neither PPS nor the coarse face trains the estimate. This map has no time
export authority and does not establish absolute UTC accuracy.

To compare a zero-delay 0.15.525 recording offline, supply one receiver's
interleaved `lora-diag` and `shadow` JSON lines including acquisition.
Choose the scoring window before examining the errors.

```sh
python3 tools/lora_lr62_replay.py receiver.jsonl --tx-boot "$TX_BOOT" --start "$FIRST_PPS_SECOND" --seconds 600
```

The replay uses each pulse's already active map generation. It omits
the on-device one-second slew and integer rate rounding. Compare its
paired sample count with expected and positioned pulses. A live
candidate run is required to measure the delivered shadow phase.

For 0.15.526 and later corrected shadow captures, add `--live`.
`live_shadow` measures delivered phase relative to the positioned PPS.
`live_minus_replay` compares the device projection with the five-anchor
calculation at those same ticks. The latter includes implementation
differences such as slew. Neither test establishes absolute UTC.

### Continuing after META loss

From 0.15.527 an admitted LR receiver can follow the same stream beyond
420 s without another META. Once META expires, it predicts the hop from
the last complete pair's captured SYNC and cursor. Only another
authenticated pair in the same capture epoch can advance that anchor.
A lone SYNC, a failed FOLLOW or a predicted channel buys no extra time.
The original `meta_until_us` remains visible for diagnosing META loss.
Timezone observations and source grants still expire independently.

If both META and the 120 s physical deadline have expired, the receiver
needs fresh authenticated META. Automatic search resumes after four
missed pairs. A new context also requires fresh admission. A data gap
can restart clock training while the coarse display continues within
its original physical deadline.

### Early LR clock display

The 0.15.528 Nordic candidate starts with the coarse digital estimate.
After four complete pairs the receiver can enable the local dial and
the PPS shadow. It first projects the preceding anchors to the newest
SYNC. Early acquisition requires an absolute prediction error below
10 µs. If the check fails it retries with more pairs. From seven
anchors the normal fit limits apply. The receiver uses at most five
anchors in the delivered fit. The dial grants no source or export
authority. The LR progress count shows accepted pairs up to 255,
independent of the filter's 16-entry history.

On 0.15.529 the Nordic LR dial shows **PRED RMS** in ns or µs.
Each sample compares the previous clock projection with the next
authenticated SYNC label, before incorporating that pair. The dial
uses up to eight recent errors and shows `--` until the first
prediction is measured. Withdrawing the map resets this window.
PPS remains an independent check.

## Receiver discovery after a profile change

From 0.15.540, a USB receiver profile sets the first listening interval
and its delay correction. If the transmitter disappears, T096 and HT1
resume automatic discovery. A retune restores the board correction for
the new profile. It clears the old clock and keeps replay protection.
The transmitter keeps its own selected profile.

On earlier builds a USB calibration command can leave a receiver on one
profile. Reboot with LoRa RX enabled or turn RX off and on from the
LoRa menu to restore automatic discovery.

| Profile | On-air schedule | Pair interval | META period | Initial listen without traffic |
| --- | ---: | ---: | ---: | ---: |
| HF | 11 | 1 s | 60 s | 1.89 s |
| SR | 10 | 5 s | 180 s | 8.51 s |
| MR | 9 | 15 s | 360 s | 27.41 s |
| LR62 | 12 | 30 s | 180 s | 187 s |

A silent search goes from HF to SR to MR to LR62 and repeats. On a
fixed profile, matching SYNC and FOLLOW can hold the receiver on that
profile until the next META. **WAIT META** means the receiver has a
candidate. It still needs fresh authenticated META and enough accepted
pairs to train. A profile change just after a scan can cost a full
search and a further META interval. Leave the transmitter stable while
checking recovery.

## Nordic receiver standby

T096 and HT1 standard images from 0.15.537 use SX1262 standby between
expected packets on SR, MR and LR62. HF, acquisition and recovery keep
receiving. Standby requires authenticated META, at least four completed
pairs and a trained clock. Training can take longer than four pairs.

When an expected META, SYNC or FOLLOW does not arrive, the receiver
stops scheduling gaps. Fresh authenticated META, four new pairs and a
valid fit reopen standby. A still-valid clock alone cannot reopen it.
This power policy does not change clock validity, replay checks or the
ordinary LR62 hop and discovery rules.

Use the exact-device R2 console operation **`lora-power`**. Pair the
reply with `lora-diag` and the BLE setting for the same boot. Keep separate
runs for BLE off and BLE on.

| Field | Interpretation |
| --- | --- |
| `generation`, `schedule` | One hardware start and its current on-air schedule. Read before a stop or retune. |
| `elapsed_ms` | Time since receiver start, including acquisition. |
| `tracking_ms` | Time tracking expected packets, including guards and awake intervals. |
| `standby_ms` | Time parked in the radio driver, including any current gap. This excludes the wake and retune work. |
| `seen`, `missed` | Arrays in META, SYNC, FOLLOW order. Seen counts admitted controls, accepted SYNC and completed FOLLOW. Missed counts expected events abandoned on timeout, sequence change or loss of confidence. A transmitter restart can replace a predicted SYNC with META. |
| `unknown` | Received packets lacking a usable second capture. Included in seen. Exclude from any claim of full coverage. |
| `losses` | Exits from tracking. Equals the sum of missed expectations. |
| `entries`, `parked` | Successful standby entries and the sampled driver state (1 while parked). |
| `late` | Wake attempts started more than 50 ms past the scheduled wake. Does not measure RF readiness. |
| `next` | 0 for no forecast, 2 for META, 3 for SYNC, 4 for FOLLOW. |

Use `100 × standby_ms / tracking_ms` for tracking duty and
`100 × standby_ms / elapsed_ms` for session duty. A zero tracking
denominator means no tracking sample. HF stays awake throughout.
Store one decoded JSON reply per line from one receiver and generation.
Before a counter wraps, start a new capture with a fresh session.

```sh
python3 -B tools/lora_power.py samples.jsonl
python3 -B tools/lora_power.py --delta samples.jsonl
```

The default summarizes the last cumulative snapshot. The second command
subtracts the first snapshot. Select comparable cycle boundaries. The
reader flags short samples where a new published packet changes a
previously projected interval. Use whole intervals for energy estimates.
Compare transmitter sent and receiver accepted counts, rejection counters,
errors and stream changes against a simultaneous continuous receiver.
A sleeping radio cannot observe an unexpected preamble. A missed
expectation alone does not establish that a packet was transmitted.

The reader also accepts 0.15.536 shadow logs. Those have no `entries`
field. Their standby time is hypothetical and their missed counts describe
received packets whose estimated preambles overlap a proposed gap.
Never mix the two formats in one capture.

### Wake schedule and recovery

A valid META anchors its renewal independently of the SYNC grid.
The control beat uses META completion plus the SYNC offset. Later beats
use the original grid or the previous SYNC. The receiver estimates the
preamble from RX completion and rounded packet airtime. It wakes a
control pad plus 250 ms before META, and 350 ms (SR), 1.25 s (MR)
or 1.5 s (LR62) before the predicted SYNC. MR can park again until
1.75 s after SYNC completion. SR and LR62 stay awake through FOLLOW.

The worker parks only after a completed single receive. It leaves the
radio in its configured RC standby fallback, isolates DIO and disables
the T096 receive amplifier. The driver rearms with the normal capture,
gain and frequency setup. The MCU, GNSS and Bluetooth have separate
power policies. Duty counters alone cannot establish battery current.

For a planned `lora restart` on a matching transmitter, the next control
replaces the expected META or SYNC. When replacing a hopped LR62 SYNC,
the transmitter waits for the old receive window to retire and allows
another 500 ms to return to the control frequency. This may increase
command-to-META latency. A cold boot or older transmitter can start
off-grid. An early META during standby may then be lost, and acquisition
can take until a later renewal. Test both paths separately.

## Fixed500 reference

The schedule 8 details and calibration commands below are historical.
Use the schedule 12 settings above for current LR receivers.

Choose one transmitter profile for the mesh. The four profiles share the
[Standard LoRa record layout](../../protocol/standard-lora/contract.md)
and authenticate the schedule. Legacy settings select LR. T096 and HT1
receivers on 0.15.516 search all four profiles unless pinned over USB.

| Timing | LR | MR | SR | HF |
| --- | ---: | ---: | ---: | ---: |
| Schedule / spreading factor | 8 / SF11 | 9 / SF10 | 10 / SF8 | 11 / SF5 |
| Timing cadence | 30 s | 15 s | 5 s | 1 Hz |
| META period | 360 s | 360 s | 180 s | 60 s |
| Minimum training span | 180 s | 90 s | 30 s | 6 s |
| Initial search dwell | 42.41 s | 27.41 s | 8.51 s | 1.89 s |
| Normal cadence upper bound | 35.41 s | 20.41 s | 6.51 s | 1.29 s |

## Choose the profile on a transmitter

The transmitter starts on the profile stored in its mesh configuration.
A legacy configuration starts on LR.

On 0.15.516, open **LoRa** on an active GM transmitter. Hold
**PROFILE >** to see **LR 30S**, **MR 15S**, **SR 5S** and **HF 1Hz**.
The selection starts on the current profile, marked **ON**. Tap to
move and hold to apply. **BACK** returns without changing the radio.
Selecting the active profile leaves the stream running.

On 0.15.507 and 0.15.508, hold the profile row to advance one step
in the order LR → MR → SR → LR.

The radio finishes its reserved
pair, closes, retunes and starts a fresh stream with META once source and
airtime gates permit. This leaves the role, enrollment and accumulated
airtime charges intact. A menu change lasts for this boot.

## Find the profile on a receiver

At startup or when entering RX from the menu, the receiver listens for HF, then SR,
then MR, then LR. **SCANNING** means it has yet to find a profile. A
CRC-valid SYNC and FOLLOW with the same schedule, cursor and capture epoch
are a tuning hint. The clock shows the profile beside GM or RC and reads
**WAIT META**. Only fresh authenticated META can admit the source. META
can also arrive first. Hints cannot set time or renew an existing clock.

A candidate gets one META interval plus cadence tolerance while pairs keep
arriving. Two missed pairs release the candidate. After authentication,
0.15.507 resumes the search at SR after two misses. From 0.15.508 the
clock shows HOLD after two misses and stays tuned through three misses.
It searches again after four misses, 4.89 s for HF, 23.51 s for SR, 72.41 s for MR or
132.41 s for LR after the last accepted SYNC. The 120 s clock expiry
still applies during the longer LR wait. A repeat META alone cannot
extend the deadline once a pair has been received. A change can take a full META period after discovery.
For faster acquisition, issue the USB restart below once the receivers
show the new profile. A restart invalidates prior training.

**On 0.15.539 and earlier, restore automatic discovery after USB calibration.**
Selecting a profile over USB can pin the receiver
even if the transmitter disappears. Cycling `lora 00` and `lora 01` keeps
the pin. Use the LoRa menu to turn RX off and back on, or reboot. This
clears the temporary delay and restores the board estimate. With the
transmitter silent, check for **SCANNING** and a change from HF to SR
after about two seconds.

When changing TX from HF to SR, prior airtime still counts against the
lower SR limit. If `tx_gate & 0x100` is nonzero, check `charged_us` and wait
for enough room for META, SYNC and FOLLOW. A receiver can scan repeatedly
during this interval.

Receiver discovery leaves the TX profile unchanged. The **LoRa** page
shows the profile during acquisition and tracking. In USB diagnostics,
`schedule` reports the tuned radio and `scanning` distinguishes search
from a candidate or an admitted source. Check `meta_until_us` against `at_us` for the META lease.

## Read the clock

From 0.15.476 the dial and acquisition page show the selected pair period.
The HOLD indication waits for two missed pairs. Age begins at the last
accepted SYNC. Including launch tolerance and the FOLLOW window,
the deadlines are 72.41 s for LR, 42.41 s for MR and 13.51 s for SR. Only a completed
pair refreshes this age. Radio faults, physical expiry, source withdrawal
and context changes remain independent.

From 0.15.477 an admitted, calibrated receiver can show the dial during
training when its measured pre-update prediction RMS is below 10 µs.
A missing prediction or a value of exactly 10 µs does not qualify. The
watch continues training in the background. Early display grants no
authority to publish time and does not count as trained delivery.

### Read the clock estimate

**EST RMS** on T096 and HT1 from 0.15.516 estimates the current receiver
clock error relative to the radio timing model. It needs no PPS input.
All four profiles use the history of accepted SYNC observations. SR and
HF also incorporate the FOLLOW edge when its transmit slot can be inferred
reliably. LR and MR still use FOLLOW to complete the timing pair.

The receiver projects phase, rate and drift uncertainty to the display
time. For each possible capture offset it adds the squared difference
between the predicted time and the clock actually being displayed,
including any unfinished correction. It weights these values by their
probabilities and takes the square root. The estimate can increase between
pairs. It cannot reveal shared source error or an unknown propagation
delay and gives no absolute UTC bound.

On 0.15.517 the estimate includes a provisional allowance for error
that the receiver model missed in short trials. The clock combines it
in quadrature with the model RMS. The allowance is 200 ns on T096 LR,
1,200 ns on HT1 LR and 375 ns on HT1 MR. It has no effect on clock
phase or rate. T096 MR, SR and HF retain the previous calculation.

USB `lora-diag` reports the same estimate in `clock_rms_ns` with
`4294967295` for unavailable. The previous **PRED RMS** remains at
`watch[5]`. It measures up to eight packet forecast errors and includes
the noise of each new capture. The receiver still uses that separate
measurement for early display during training.

From 0.15.508 the rolling RMS starts with the first prediction made
after two phase observations, normally at pair three. The first prediction
uses only one phase observation. Its error remains in the raw diagnostics
and lifetime RMS. Later errors count regardless of size.

The clock uses a one-second slew, a 120 s physical hold ceiling and a META observation lease of 420 s for LR and MR, 240 s for SR or 75 s for HF. Source authority and BLE expiry are unchanged. Automatic discovery can withdraw the clock sooner to search for a new profile.

On Nordic 0.15.481, an SR transmitter that misses the FOLLOW launch
deadline keeps the airtime charge. It waits for physical radio closure
and the original pending window before resuming on the grid. A missed
pair remains a loss. Source withdrawal and changes still require the
normal return hold and fresh admission.

From 0.15.482, a recoverable SR SYNC or FOLLOW launch abort also retires
the pair after confirmed radio closure. If SYNC delivery is uncertain,
the two-second receiver window starts at closure. For FOLLOW, it starts
at the recorded SYNC completion. An abort never permits an immediate
retransmission. Hardware faults still inhibit transmission.

For an active SR transmitter, add `--fail-fast-sr` to a
`tools/lora_trial.py --capture` command. The first detected interruption
ends collection and records source, cursor and launch evidence. On T096
0.15.483 and later, `lora-diag` includes `sr_stage_us`. Both values are elapsed
microseconds from physical SYNC completion. The first measures time to
projection, the second time to FOLLOW FIFO readiness. A zero second value
can indicate preparation in progress. These samples can cross poll
boundaries and do not determine whether a packet was transmitted.

T096 0.15.485 adds `sr_busy`. The first counter records SR BUSY aborts
after SetTx commit. The second counts delayed reads resolved by a hardware
BUSY falling edge from the current launch within the 30 ms budget. Both
counters saturate at 65535. A resolved read still requires independent TX
completion. Use the full `lora` hardware counters to include earlier aborts.

On T096 0.15.487, an active SR transmitter uses priority 9 for reservations,
META, SYNC and FOLLOW, alongside ordinary UI and GM work. Precision and GNSS
remain higher priority. Drain uses 10 and idle work uses 11. The 750 ms
META limit, 1.8 s FOLLOW deadline and 2 s receiver window remain unchanged.

## Restart timing over USB

Use the exact-device R2 console on the authorized, already enabled LoRa transmitter. These are the operation fields inside a framed request. Check the command result, boot and source identity. Do not send unframed text.

1. Read `lora-diag` and record the transmitter's stream, serial, sent counts, gate and current profile.
2. Send **`lora restart` once**. The owner finishes reserved work and schedules a new train with fresh META. The receivers can stay on. No MCU reset, role change or provisioning is required.
3. Observe a new stream, confirmed META and advancing FOLLOW. Confirm matching emitter, boot and stream at each receiver. Acceptance of the command alone does not prove RF delivery.

The command requires a requested GM-role transmitter with service allowed. It cannot enable an off transmitter. A pending restart coalesces additional requests. Original source checks, airtime debt, faults, pending transactions, quiet time and the 30 s source restart hold still apply. Check `source_gate`, `tx_gate`, `restart_hold_ms` and `charged_us` if progress stalls. A new stream discards receiver training. Use restart at acquisition or between trials, never to improve a scored window.

The [macOS trial helper](../../tools/lora_trial.py) uses the [private console configuration](lora-soak.md). With both receivers listening, run this from the repository root using the verified unit and current boot. Use a fresh output directory on each invocation.

```sh
python3 -B tools/lora_trial.py --config "$config" --unit "$tx" \
  --expected-boot "$boot" --restart --out artifacts/local/restart-01
```

The helper sends one request, waits up to 75 s for advancing stream, serial, META and FOLLOW counters, and records the replies. It never resends a request after a timeout. Elapsed times include host polling. Verify receiver admission independently. Only one process can own a device console at a time.

## Switch profiles without flashing

For a temporary session, stop the transmitter first. On each clock send `lora 00` and wait for `lora` to show closed and inactive. Then issue one of the following commands while off.

| USB operation | Effect |
| --- | --- |
| `lora lr` | Select LR with the existing board correction. |
| `lora mr` or `lora sr` | Select MR or SR for transmission or raw receiver calibration. No corrected local clock is selected on an uncalibrated receiver. |
| `lora mr HHHHHHHH` or `lora sr HHHHHHHH` | Select the profile with the receiver's measured positive delay in ns, eight lowercase hex digits, at most 1,000,000,000. |

Poll `lora-diag` for the applied schedule, SF and event delay before enabling reception. Verify `transmitter` is false on listeners. `lora 01` resumes the previously selected radio role. Enable only the authorized transmitter last. Switching clears the old capture, observer, context and fits. A fresh META is required. The radio role and the profile selection are separate. To roll back, follow the same sequence with LR.

For persistent startup configuration, use the local plan editor with `mesh timing FILE --dual on --lora-profile mr` and the intended `--tx NODE` when applicable. Inspect the existing TX field first. Omission can preserve an existing selection. Review each `mesh plan FILE --node NODE` and apply full enrollment only through the authorized setup workflow. Unsupported receivers must have LoRa disabled. Plan edits alone do not control hardware.

The common Nordic enrollment uses byte 101 for the schedule extension (0 for legacy LR, 9 for MR, 10 for SR). The radio mode remains in byte 43. The CLI requires compatible 0.15.475 through 0.15.485 firmware for MR and 0.15.478 through 0.15.485 for SR. A names-only update does not change the radio. Restore LR enrollment before downgrading to older software. Starting with 0.15.484, Nordic MR and SR receivers boot with a board estimate. Earlier builds require a USB correction after boot. An explicit USB override still lasts only for the selected session. The mesh file contains no calibration or runtime mesh binding.

| Receiver | MR estimate (ns) | SR estimate (ns) |
|---|---:|---:|
| T096 | 51,363,754 | 12,815,634 |
| HT1 | 51,363,846 | 12,815,636 |
| HV4 V4.3 P1 from 0.1.9 | 51,364,102 | 12,815,984 |
| N30, W12, T-Watch | 49,664,000 | 12,416,000 |

These estimates enable the local display. They carry no precision qualification. The last row uses nominal radio timing and needs board-specific measurement. Verify a stable independent PPS reference before relying on any correction. The USB switch tool uses board estimates for Nordic 0.15.484 when the device configuration omits an override. Direct zero-delay commands still select raw capture.

## Switch a USB bench without rebooting

On macOS, stop the serial loggers and use [lora_switch.py](../../tools/lora_switch.py) with a private JSON file under ignored local artifacts. Install pyserial for ESP receivers. The file contains a `devices` array. Each entry has `unit`, `target`, `factory`, `source` and `role` (`rx` or `tx`). Use at most one existing transmitter.

* For `t096` and `ht1`, use the 16-digit lowercase silicon ID, source SHA-256, `commit` and current hexadecimal `boot`. Provide each receiver's own positive integer nanoseconds in `delay_ns` under `mr` and `sr` as available.
* For `hv4`, `n30`, `w12` and `twatch` receivers, use the colon-separated MAC, source revision, `build`, `session` and explicit `port` from the USB session. The firmware supplies the delay.

```sh
python3 tools/lora_switch.py sr --config artifacts/local/bench.json --raw
python3 tools/lora_switch.py lr --config artifacts/local/bench.json
python3 tools/lora_switch.py mr --config artifacts/local/bench.json
```

Use `--raw` only for Nordic MR or SR receiver calibration. The tool checks identities before stopping the transmitter, drains the radios, starts listeners first and waits for a fresh META and FOLLOW on the transmitter. Confirm accepted pairs in the receiver diagnostics. A failure can leave a partial switch. Inspect the radios before retrying. A reboot restores enrollment settings.

## Calibrate a receiver

Keep the geometry fixed. Use the receiver's own positioned GNSS PPS strictly as a witness. With the receiver in RC mode, enable the manual witness using `witness 00000001`. Preserve its previous request. Collect `shadow XXXXXXXX` using the last sequence as the hexadecimal cursor, and `lora-diag` every two seconds. Drain shadow records fast enough to retain every edge. Keep raw JSON lines under ignored local artifacts, one file per receiver, boot, stream and profile. Each line may be a reply object, a payload wrapper or a command and reply array.

The trial helper can drain each receiver while the transmitter console is free for restart. Run one process per receiver. The example captures 12 minutes. Allow extra time for a slow start or lost pairs.

```sh
python3 -B tools/lora_trial.py --config "$config" --unit "$rx" \
  --capture 720 --out "artifacts/local/$rx-raw-01"
capture="artifacts/local/$rx-raw-01/commands.jsonl"
```

Start MR or SR raw at zero correction. Collect at least 40 distinct PPS-bracketed pairs per path. Run the offline analysis from the repository root.

```sh
python3 -B tools/lora_calibration.py "$capture" --relative-pps
```

The current Nordic GNSS adapter reports association 0. The source clock uses
[nearest-second translation](../../firmware/t096/src/precision.c) to label the
physical PPS clock. This does not independently verify which UTC second a
particular pulse denotes. Use `--relative-pps` for phase comparisons on these
boards. It wraps signed differences into [−0.5 s, +0.5 s), so a whole-second
error is invisible. It retains the fix, PPS, hold, RMC and interpolation checks.
Without this option, the tool requires association 1. For cross-receiver windows,
confirm that the reported RMC labels cover the same interval using the captured
stream and pair cursors.

The `timer_vs_pps` summary measures the raw 16 MHz timer against positioned PPS over nonoverlapping intervals of 5 s for SR, 15 s for MR or 30 s for LR. Positive ppb means the timer runs fast. A gap breaks the interval and the adjacent rate comparison. This summary covers the capture epoch, including training, even when filtering radio events by stream. Compare the rate changes with delivered phase and coverage for each receiver separately.

If capture began before the restart, pass `--stream NUMBER` to select the new stream for calibration. The first 20 eligible pairs estimate the median receive correction. All later pairs are held out. Review invalid brackets, dropped records, phase tails and physical conditions. The candidate command is printed only for a raw MR or SR run with at least 20 held-out samples. The tool never sends a command. Apply the measured correction with the receiver off. Re-enable the receiver, request a fresh train and collect an independent validation run. Confirm delivery using shadow records with valid maps, input LORA and the intended delay. Retain NO_MAP, unpositioned and missing populations separately. Event calibration and delivered-clock error are distinct measurements.

## Score a fixed window

Record one stream per receiver in a fresh capture spanning training and the complete 30-minute scoring window. Choose the UTC start second in advance. Allow time for the last PPS label to arrive. Use the same start on both receivers.

```sh
python3 -B tools/lora_calibration.py "$capture" --relative-pps --start-utc-s "$start"
```

Use `window.delivered_minus_pps` for uncentered delivered-clock error. It compares the selected LoRa map with positioned PPS, checks the emitter, boot, epoch and correction, and counts coverage against 1,800 expected seconds. Other inputs and missing maps stay separate. Event-phase statistics cover the capture and are diagnostic only. Reconcile with transmitter counts and gaps in the raw log. Relative phase alone cannot establish absolute UTC accuracy.

## Offline checks

Use the [pinned SDK](build.md#prerequisites-and-dependencies), fresh output paths and the [common builds](../../firmware/common/provisioning/README.md#one-image-per-nordic-board). Run the following with the SDK's Python environment.

```sh
python3 -B protocol/standard-lora/check_vectors.py --deps artifacts/deps
python3 -B firmware/t096/tools/lora_fixed500_tests.py --deps artifacts/deps --out artifacts/lr-mr
python3 -B firmware/t096/tools/lora_diagnostics_tests.py --deps artifacts/deps --out artifacts/lr-mr-usb
python3 -B firmware/t096/tools/lora_soak_tests.py
python3 -B firmware/t096/tests/lora_holdover_analyze_test.py
python3 -B -m unittest discover -s tools -p 'test_lora*.py'
```

A development build is for offline review only. Follow the [HT1 maintenance instructions](../ht1/build.md) or [T096 build and maintenance guide](build.md) before any separately authorized hardware work.

Copyright (c) 2026 Jonathan Yantis. MIT.
