# Heltec V4 diagnostics

The dual GM/RC primary image exposes a read-only USB query. Verify the
installed bundle and exclusive console ownership before opening the port.
Use the ESP-IDF Python environment and keep captures under ignored local
artifacts. A read issues a new console ticket, so do not run concurrently
with a pending control command.

```sh
python -B firmware/hv4/tools/faults.py "$BUNDLE" 0
```

The wire request is `v12 faults <fresh-16-hex-nonce> <decimal-page>`.
Check the factory, source, build, session, nonce, both CRCs and deadline.
Compare the boot session and request uptime across reads. DWELL measures
continuous source qualification. It can restart within the same boot.

## Event history

Pages 0 through 7 return 8 events each, newest first. Sequence zero means
empty or unavailable. The ring holds 64 entries in RAM. Compare sequence
numbers across pages, deduplicate overlaps and report gaps when a page
moves or older records expire. Total, dwell resets, service losses and
maximum sample and poll gaps are per boot. Suspension also counts when
it breaks an active observation. Roles can change between status reads.

| Field | Meaning |
| --- | --- |
| at, since | Owner time and previous observation start in boot microseconds |
| before, after | Bit mask with observing 1, eligible 2, armed 4, serving 8, failed 16 |
| cause | Missing fix 1, insufficient coherence 2, epoch mismatch 4, invalid view 8, unready models 16, generation changed 32, stale or missing PPS 64, stale or missing RMC 128, expired source 256, other owner continuity break 512, explicit suspend 1024, failed clock pair 2048, confirmed backward UTC projection 4096 |
| epoch | Most recent GNSS epoch invalidation, which can predate the event |
| pps_us, rmc_us | Ages at sampling, saturated at 4294967295 for missing or very old data |
| sample_us, poll_us, lag_us | Main sample interval, owner interval, and age of the consumed sample |
| reason, failure, blockers | GM7 owner reason, transmitter failure code and preparation mask |

A rejection count or a task delay alone cannot prove a race. Correlate the
epoch change, prior state, ages and cause at the same sequence. The event
stream samples owner transitions. It cannot resolve changes between polls.

## GNSS and task timing

The L76K UART releases batches of eight bytes or times out after two
character periods. The 900 ms RMC association limit still uses actual
parser consumption time. No UART timestamp is backdated. The main task
brackets the 20 MHz counter with monotonic microsecond reads. It retries
a wide bracket up to three times and refuses a failed latch or a final
width above 8 µs. Only the software GM projection uses this midpoint.

- `rmc_lag_us` and `max_rmc_us` report the latest and maximum consumption
  delay for a valid fix with a preceding mapped PPS. `late` counts delays
  above the association limit. `last_late_us`, `late_gap_us` and `buffered`
  retain the last late sentence’s delay, UART poll interval and queued
  byte count. `gap_us` belongs to the latest measured sentence.
- `pair_retries`, `pair_refused`, `pair_max_us` and `accepted_max_us`
  describe latch attempts, including scheduling interruptions.
- `regressions` counts observation losses with confirmed backward UTC.
  `backward_us` retains the most recent regression size.

## Fault journal

Only explicitly commissioned primary builds with `--fault-journal` may
append. Verify that the dedicated, unencrypted coredump partition at
0x3f0000 is 64 KiB and reserved for this use. Never enable a competing
core dump writer. The journal contains 128 slots of 512 bytes. There is no
runtime flash writer, automatic erase or timing recovery from a record.

The main task alternates two CRC-protected RTC RAM checkpoints about every
250 ms. After a panic, hardware watchdog or matched software watchdog reset,
startup attempts to append the retained checkpoint before radio startup.
The record binds original factory, source, image and session, task progress,
watchdog mask and recent owner events. It contains no exception registers
or stack dump. Loss of RTC power, an early crash or repeated resets with a
pending record can leave gaps. A pending record has priority over a new one.

Page 8 through 135 selects slot 0 through 127. Page 136 shows pending RTC
evidence. The crash field is zero when no valid matching record is available.
A foreign or torn slot blocks append. Error 1 means scan failure, 2 means
unsafe or full, 3 means blank recheck failed, 4 means write or readback
failure and 5 means disabled or incompatible storage. Treat capacity as
unknown on I/O errors. Preserve evidence before any separate maintenance.

Copyright (c) 2026 Jonathan Yantis. MIT.

## Primary publication failures

A transition from serving to silent with owner reason 10 is a resource
withdrawal. A timed YIELD has reason 7. Confirm the successor separately.
The failure field retains the last transmitter error during standby.

| Failure | Stage that stopped publication |
| --- | --- |
| 40 | Local reference counter read |
| 41 | GNSS projection at the current tick |
| 42 | Output permission before assembly |
| 43 | Publication limit, time origin or source expiry |
| 44 | Origin signature |
| 45 | Relay packet validation or encoding |
| 46 | Output permission after encoding |
| 47 | Controller estimator payload preparation |
| 48 | Periodic advertising data update |
| 49 | Initial controller estimator start |

Earlier builds reported 15 for a failed periodic publication. That value
alone cannot identify which stage failed. Check the event at the first loss
of service before attributing a later dwell restart to GNSS or a reboot.
