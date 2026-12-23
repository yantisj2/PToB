# LoRa LR and MR on T096 and HT1

The [Standard LoRa candidate](../../protocol/standard-lora/contract.md) adds MR to the shared Nordic Fixed500 firmware. Legacy settings select LR. The two profiles use identical record layouts and different authenticated schedules. Select one profile throughout the mesh. No receiver automatically switches spreading factors.

| Timing | LR | MR |
| --- | ---: | ---: |
| Schedule / spreading factor | 8 / SF11 | 9 / SF10 |
| Precision period | 30 s | 15 s |
| Minimum spacing for fit samples | 20 s | 10 s |
| Training and short rate fit | 180 s | 90 s |
| History and long rate fit | 300 s | 150 s |
| Minimum slope separation | 60 s | 30 s |
| Adaptive fit gap limits | 25–35 s | 12.5–17.5 s |
| Four-pair span at nominal cadence | 90 s | 45 s |
| Normal cadence upper bound | 35.41 s | 20.41 s |

From 0.15.476 the dial and acquisition page show the selected pair period.
The HOLD indication waits for two missed pairs. Age begins at the last
accepted SYNC. The deadline includes 5.41 s of launch tolerance and the
7 s FOLLOW window, giving 42.41 s on MR or 72.41 s on LR. Only a completed
pair refreshes this age. Radio faults, physical expiry, source withdrawal
and context changes remain independent.

From 0.15.477 an admitted, calibrated receiver can show the dial during
training when its measured pre-update prediction RMS is below 10 µs.
A missing prediction or a value of exactly 10 µs does not qualify. The
watch continues training in the background. Early display grants no
authority to publish time and does not count as trained delivery.

Each profile trains after at least the required elapsed time, nominally seven pairs. Both retain 16 history entries. The clock still uses a one-second slew, a 120 s physical hold and a 420 s META observation lease. Source authority and BLE expiry are unchanged. Relative performance on drifting clocks remains to be measured.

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
| `lora mr` | Select MR for transmission or raw receiver calibration. No corrected local clock is selected on an uncalibrated MR receiver. |
| `lora mr HHHHHHHH` | Select MR with the receiver's measured positive delay in ns, eight lowercase hex digits, at most 1,000,000,000. |

Poll `lora-diag` for the applied schedule, SF and event delay before enabling reception. Verify `transmitter` is false on listeners. `lora 01` resumes the previously selected radio role. Enable only the authorized transmitter last. Switching clears the old capture, observer, context and fits. A fresh META is required. The radio role and the LR/MR selection are separate. To roll back, follow the same sequence with LR.

For persistent startup configuration, use the local plan editor with `mesh timing FILE --dual on --lora-profile mr` and the intended `--tx NODE` when applicable. Inspect the existing TX field first. Omission can preserve an existing selection. Review each `mesh plan FILE --node NODE` and apply full enrollment only through the authorized setup workflow. Unsupported receivers must have LoRa disabled. Plan edits alone do not control hardware.

The common Nordic enrollment uses byte 101 for the schedule extension (0 for legacy LR, 9 for MR). The radio mode remains in byte 43. The CLI requires compatible 0.15.475 through 0.15.477 firmware for MR. A names-only update does not change the radio. Restore LR enrollment before downgrading to older software. The experimental MR correction is volatile. Reapply it after a restart or profile switch. The mesh file contains no calibration or runtime mesh binding.

## Calibrate a receiver

Keep the geometry fixed. Use the receiver's own positioned GNSS PPS strictly as a witness. With the receiver in RC mode, enable the manual witness using `witness 00000001`. Preserve its previous request. Collect `shadow XXXXXXXX` using the last sequence as the hexadecimal cursor, and `lora-diag` every two seconds. Drain shadow records fast enough to retain every edge. Keep raw JSON lines under ignored local artifacts, one file per receiver, boot, stream and profile. Each line may be a reply object, a payload wrapper or a command and reply array.

The trial helper can drain each receiver while the transmitter console is free for restart. Run one process per receiver. The example captures 12 minutes. Allow extra time for a slow start or lost pairs.

```sh
python3 -B tools/lora_trial.py --config "$config" --unit "$rx" \
  --capture 720 --out "artifacts/local/$rx-raw-01"
capture="artifacts/local/$rx-raw-01/commands.jsonl"
```

Start MR raw at zero correction. Collect at least 40 distinct PPS-bracketed pairs per path. Run the offline analysis from the repository root.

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

The `timer_vs_pps` summary measures the raw 16 MHz timer against positioned PPS over nonoverlapping intervals of 15 s for MR or 30 s for LR. Positive ppb means the timer runs fast. A gap breaks the interval and the adjacent rate comparison. This summary covers the capture epoch, including training, even when filtering radio events by stream. Compare the rate changes with delivered phase and coverage for each receiver separately.

If capture began before the restart, pass `--stream NUMBER` to select the new stream for calibration. The first 20 eligible pairs estimate the median receive correction. All later pairs are held out. Review invalid brackets, dropped records, phase tails and physical conditions. The candidate command is printed only for a raw MR run with at least 20 held-out samples. The tool never sends a command. Apply the measured correction with the receiver off. Re-enable the receiver, request a fresh train and collect an independent validation run. Confirm delivery using shadow records with valid maps, input LORA and the intended delay. Retain NO_MAP, unpositioned and missing populations separately. Event calibration and delivered-clock error are distinct measurements.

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
