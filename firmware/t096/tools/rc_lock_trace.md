# RC7 relay lock traces

Copyright (c) 2026 Jonathan Yantis. MIT.

Use the decoder on T096 and HT1 GM/RC images in RC mode. Ordinary event 28 records a change in advertising or lock state. Bit 3 of its detail field reports local precision lock. Repeated advertising changes do not count as additional losses. Events 19, 20 and 30 record holdover and delivery evidence. The 29-record ring can wrap in one loss and recovery burst. A gap invalidates any open lock interval. Missing events and unavailable stamps must stay unknown.

## Collect and decode

Use a separate reader per port with an already verified and exclusively owned console. The caller supplies a connected console implementing the boot-checked HT1 control query interface. The reader does not change a parent, enroll a device or operate a bootloader.

```python
from rc_lock_trace import record

with open(output_path, "x", encoding="utf-8") as output:
    record(console, output, 300)
```

Store raw captures under ignored local artifacts. Each JSON line holds monotonic host request time, host response time, record kind and data. The initial cursor excludes earlier journal history. A final end row confirms the tail was drained. Keep a separate verified record of source, factory, boot, root, parent, train and role per run. Separate recordings when a path changes. The decoder accepts additional status and audit rows and does not infer a path from them.

```sh
python3 -B firmware/t096/tools/rc_lock_trace_tests.py
python3 -B firmware/t096/tools/rc_lock_trace.py --limit-us 250000 capture.jsonl > decoded.jsonl
```

Use 300000 only on a verified HT1 path through exactly one admitted relay. This argument only labels evidence. It cannot change admission. Device uptime is local to one boot. Never subtract timestamps across devices.

## Optional bench builds

Use a clean, isolated source snapshot. Apply `rc_lock_trace.patch` with `git apply`, review its diff and commit it in that isolated build tree for the native builder. Follow the board build guides, common image checks, firmware retention and exact-device maintenance requirements.

The patch adds three observation types to the shared RC owner. It uses the existing event ring without adding a queue or changing the radio schedule. Diagnostic CPU time and USB traffic can affect a measurement. Compare with an ordinary build.

## Interpreting recovery

On an established train, a gap clears sent history. Once two distinct fresh parent observations arrive, a poll waiting for a physical transmission leaves the cutoff in place. The captured transmission still has to follow the latest commit, and the clock and source permissions must still be valid. A new gap restarts recovery. Run `python3 -B firmware/t096/tools/rc_advertising_tests.py --out DIR` with a fresh directory to exercise delayed capture on the ordinary build.

When checking recovery, look for a retained transmission followed by a correction in the next physical event on the same train. Skip comparisons across missing records. The retained transmission itself can carry zero corrections. Check downstream lock and expiry separately.

Event 43 reports either an unmatched packet or a matched original and follow-up. Estimated age adds inherited age, physical follow-up delay and the delay from follow-up reception to owner availability. Original processing runs within the follow-up interval. Queue values at the encoding ceiling are unknown. Fit RMS measures relative residuals only.

Event 44 records the transmitted packet's correction count, the physical event number, the cutoff comparison and whether this TX was retained for a future correction. Match an original by publication and physical event within a verified path and train, checking uniqueness and inherited age. A cutoff hit precedes the clock check. It does not establish that the later checks would pass.

Event 45 records a transition in upstream usability with the previous eight-slot window immediately before accounting for the new observation. Its cursor identifies the next slot. Window total is in percentage points summed over complete samples. Usability, authority, phase admission and local service lock are separate observations.
