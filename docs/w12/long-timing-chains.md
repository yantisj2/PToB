# Open issues in long BLE timing chains

Engineering handoff, 4 December 2026. Copyright © 2026 Jonathan Yantis. MIT.

The four-link test route was GM → C-1 → C-2 → TC-02 (RC3) → TC-04 (RC4).
TW-1 was tested separately as a client of the RC4 publisher. The serving GM
kept its existing configuration. Each test used the existing slot layout, a
62.5 ms periodic advertising interval and the 750 ms RC3/RC4 holdover expiry.
The 250 ms original/follow-up association limit, 500 ms forwarding age and
signed source deadline constrain different stages. A longer endpoint hold
cannot recover a missing pair or authorize an expired grant.

## Reproduced outcomes

| Four-board run | Counter exposure | RC3 expiries | RC4 expiries | Result |
| --- | ---: | ---: | ---: | --- |
| AcquireCross01 | 4 min | 0 | 0 | Passed |
| AcquireCross02 | 4 min | 1 | 3 | Passed |
| AcquireShoulder01 | 5 min | 2 | 1 | Passed |
| AcquireAdverse01 | Setup | — | — | Setup assertion before measurement. |
| AcquireAdverse02 | 10 min acquisition | — | — | RC3 accepted zero corrections. No soak started. |
| AcquireAdverse03 | 239 s after acquisition | 62 | 42 | Failed. BLE was valid in 15/49 RC3 and 14/49 RC4 polls. |

The comparison rates were 0.6635 expiries/min at RC3 and 1.3270/min at RC4,
with BLE availability checked separately. The [public observations](../../evidence/ble-relays/2026-12-04/README.md) retain per-device exposure, poll counts and receipt digests. Timing counters measure sub-poll transitions. The watch uses a
sampled outage count, and its results have a different denominator.

## Failures to resolve

1. **Periodic transmission loses service at either W12 relay.** In
   AcquireAdverse02, C-1 continued accepting corrected GM inputs while its
   controller averaged 2.26 transmit selections or refusals per second in
   sampled active intervals. C-2 received consecutive publication numbers a
   median seven frames apart (437.5 ms). Among 1,010 physically timestamped,
   authenticated originals, no next observed carrier met the 250 ms pairing
   limit. The sampled host queue, overflow and deadline counters recorded zero
   drops. Missing events have no independent RF timestamp.
2. **The two overlaps occur independently.** On the same C-1 boot in
   AcquireAdverse03, service rose from about 2.5 to 15.5 decisions/s as its
   programmed TX moved past roughly +1.8 ms relative to physical GM RX.
   TC-02 acquired at +1.90 ms, 571 s into the attempt. C-2 subsequently
   accepted 1,441 corrections and made 412 transmit decisions across 142 s
   of sampled slow controller intervals. The corresponding 176 s of receiver
   polls contained 59 RC3 and 40 RC4 expiries. Alignments and sampling
   coverage matter when comparing firmware.
3. **Receiver recovery can discard a live train.** The selected-parent trial
   changed a 15 s rebind to a 60 s wait. Nine hardware rebinds occurred within
   5.4 ms of that new cutoff while authenticated publications advanced. An
   offline follow-up retains the same receive owner during valid admission
   and timely publication progress. Silence, lease or replay expiry and owner
   changes release it. Another offline fix drains an unadmitted sync that
   finishes establishing after cancellation, under the original two-second
   deadline. The C-2 fault site matched this failure in simulation. The board
   lacked the callback timestamps needed to identify the exact ordering.
4. **New signed grants reach the watch late.** In AcquireWatch03, all 31
   consecutive physically matched advances arrived 29–404 ms after the
   previous grant expired, despite 488–493 ms of overlap at issuance. In
   AcquireWatch04, TW-1 had 18 observed outage entries in 236 s. All 21
   unavailable snapshots still had original and correction ages under 750 ms.
   The terminal withdrawal trial cut service early when its authenticated
   notice arrived. A second cut missed the notice and depended on normal
   expiry. Explicit withdrawal delivery and positive grant advancement both
   need testing under loss.
5. **TC-02 can reset during BLE teardown.** The retained fault and installed ELF
   identified the controller assertion in `ticker_update_latency_cancel_op_cb`.
   The connection identity and ticker status at teardown remain unknown. Both
   T096 persistent crash journals were full. Their records and the retained
   reset evidence were archived locally.

## Relay-only fallback and reacquisition

On C-2, a LoRa-selected snapshot reported a current authenticated BLE parent
and live permission, with raw relative quality below the BLE selection gate.
A later 70-second capture on the same boot reported 41 of 41 BLE-ready
snapshots through another relay. Four parent withdrawals in the retained
history carried the permission-gap reason. The status polls do not identify
which radio opportunities were lost before each withdrawal.

Two separate controller regressions cover extended fallback. A current RC9
lease previously suppressed the periodic search for normal relays when the
operator excluded the direct GM. The recovery scan now admits fresh relay
locators in that mode. A second regression follows a relay receiving packets
for a full lock trial without reaching relative lock. An unpinned relay-only
client can try another fresh relay when the trial ends. A named parent remains
selected, and a sole incumbent can renew. Both paths still require ordinary
admission and the original clock permissions.

## Verification needed

- Measure both relays through an overlap entry and exit on the same boot.
  Join transmit selections to downstream physical ADDRESS records by train,
  publication, event and channel. Count accepted pairs, expiries and exposure
  separately at each hop. In an ideal single-link model even perfect correction
  choice needs at least 4.57 usable events/s for continuous coverage. A
  controller policy that serves closely spaced existing slots still needs an
  on-air demonstration at both relays.
- Exercise selected-parent silence, lease expiry, source changes, withdrawal
  loss and late sync completion. Check each original deadline and reacquire
  through authenticated admission. Verify displayed packet activity, selected
  clock, relative lock and HOLD independently.
- Repeat the T096 gates before measuring the watch. Compare grant issue,
  ingress and actual transmission at each hop, including healthy standby and
  upstream loss. RC4 watch PPS remains unmeasured.
- Verify LoRa/RC9 last and restore the normal profiles. The concluding fallback
  run acquired after 559.5 s and passed 57/57 observations over two minutes.
  The adverse BLE and watch results kept the timing trials out of production.

See the [W12 transmit reference](tx-reference.md) and the
[RC7 depth profile](../../protocol/rc7-depth/README.md).
