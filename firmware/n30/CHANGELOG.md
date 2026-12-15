# N30 changelog

## 0.2.97 — Receiver updates since the first 0.2.97 build

- Keep an established same-path admission exchange alive through short
  upstream gaps. Allow capability or timing-free pending replies only
  during the hold. Keep the original session and source deadlines.

- Use the shared W12 300 ms accumulated age ceiling for corrected BLE time
  behind one admitted RC7 relay. Precision and relay publication require
  current corrected time. Functional FOLLOW keeps its existing age budget.

### Offline checks on 2026-12-15

The [recovery and priority suites](../../docs/n30/build.md) passed with
LLVM 22 and the pinned ESP-IDF. In the synthetic hopping test, both drift
directions locked after 19 s and stayed locked for 1,280 of 1,280 observations
after 40 s. Maximum causal errors were 271 ns and 267 ns respectively for
negative and positive drift. These are model results without RF or UTC
measurement.

The previous test expected nine refusals when a follow-up crossed a grant
boundary. The clock accepts all 159 pairs under the earlier signed expiry.
The test now verifies the matched expiry for every pair and rejects an
expired original in a separate case. All 38 priority cases passed.

## 0.2.97 — Bound periodic receive cleanup

Use the existing periodic-advertising drain deadline when a cancelled create
finishes late or the controller reports the train lost before its callback.
Regressions cover a late establishment, a matching loss, and a loss callback
after the original deadline.

## 0.2.96 — Memory reserve and relay recovery

- Omit unused legacy ACL and public observer workers from the N30 image.
  Keep their compatible status rows and report current internal heap, the
  boot minimum and the largest free block.
- Unwind partial peripheral initialization on failure. Reuse the existing
  LoRa driver objects across successful mode changes.
- When an estimated N30 relay receives controller capacity error `0x207`
  on RC7 or RC9 timing advertising, retire the downstream publication and
  retry after one second. Upstream reception and the original child lease
  remain in force. A new publication requires current source data.

## 0.2.95 — RC1 loss journal and RC9 recovery

- Record qualified RC1 loss with the refusal mask, original deadlines, route,
  and receive-stage counts. The read-only CRC console pages through the last
  32 events. [RC1 diagnostics](../../docs/n30/build.md#rc1-qualification-loss)
- Share the 90-second RC9 advertising holdoff after BLE timing becomes
  unusable. The existing RC7 recovery window and source-expiry rules still
  apply. [RC9 behavior](../../docs/n30/rc9.md)

## 0.2.94 — Lower idle work and bounded discovery

The estimated relay keeps timing reception active during capability advertising
capacity pressure. After the bounded retries it pauses discovery on the same
advertiser for one second. RC9 retains the existing RC7 acquisition
recovery window and starts periodic fallback advertising on authenticated child
demand.

The idle UART output task waits for work, packet formatting requires an
active capture, and LoRa stack sampling runs once per second. Carrier
tracing and detailed TX refusal collection require an explicit trace build.
Routine reception omits the field-only RC1 loss journal.

## 0.2.93 — RC1 field comparisons

An instrumented receiver logged 37 qualification losses in 340.169 seconds,
with no missing journal sequence. The matched scheduler comparison recorded
37 losses in both windows at 6.598 and 6.535/min. Both exceeded the 2.391/min
target. An isolated receiver image with downstream advertising disabled
recorded one loss in 346.057 seconds and qualified in all 76 polls. The
isolation result applies to that image and route. The subsequent direct-GM
check reported BLE lock in all 24 polls over 120 seconds.
[Field observations and source identities](../../evidence/ble-relays/2026-12-08/observations.json)

An estimated relay can recreate its stopped capability advertiser once after
repeated controller-capacity refusals within the original 500 ms retry budget.
Persistent capacity exhaustion and other controller errors retain the fault path.

## 0.2.92 — Distinguishable standby originals

N30 deep relays refresh the signed publication number after their controller
selects an empty standby packet. The normal correction takes priority if it
becomes ready during the frame. The change preserves the phase layout, 62.5 ms
cadence, signed grant deadlines, 500 ms forwarding-age limit and 750 ms RC3/RC4
holdover. Native replay covered withdrawal, stale selections and the boundary
at which the relay can prepare the next packet.

With C-2 feeding N3-1 and N3-2, TC-04 first acquired the signed RC3 route
486.42 s after the first poll. Across the next 244.865 s it recorded one
holdover expiry (0.2450/min), accepted 2,711 corrections and showed a valid
map in all 39 polls. The W12 RC3 reference is 0.6635 expiries/min.
After restoring the selectors and reacquiring the same route, TC-04 recorded
zero expiries in 249.816 s, accepted 2,787 corrections and showed a valid
map in 39 of 39 polls. Acquisition took 150.09 s in the repeat. Packet
tracing was off throughout both scoring intervals. Their combined observed
rate was 0.1213/min (one expiry in 494.681 s).
The 0.2.91 comparison below used a different first-hop relay.

In one complete paired capture after scoring, N3-1 selected the preceding
original's correction on 134 first carriers. N3-2 physically identified 117
of them and also identified the corresponding original for 102. A separate
receiver capture resolved eight adjacent pairs of distinct same-grant standby
publications. At events 7172 and 7173, N3-2 identified publications 7064 and
7065, then received the signed correction for event 7173 on carrier 7174
with 243.146 ms of inherited age. This establishes delivery of a usable
original and its first follow-up at the receiver. Neither the receiver
association nor the internal correction age measures PPS accuracy.

The repeat included four paired 10 s captures, followed by eight with TC-04
listening alongside N3-2. N3-2 received original 9247 on channel 7. TC-04
received N3-1's first follow-up for it on event 9248, channel 0, with the
same publication and packet CRC as N3-1's controller record. N3-2's
consecutive receive descriptors spanned events 9247 to 9250. Its capture
contained no report of the intervening follow-up. This localizes that gap
to reception or reporting downstream of N3-1's transmission. The T096
audit also reported 57 overwritten records in the eight witness captures,
limiting what can be determined about other events.

The C-1-fed RC3 attempt had no signed exposure in 95 polls spanning
601.78 s. During RC4 setup, neither C-2 nor N3-1 acquired C-1 in 123 polls
over 210.44 s. TC-04 subsequently recorded no signed RC4 route in 57 polls
over 438.39 s. An endpoint expiry rate cannot be calculated for those runs.
C-1 was unavailable. With TC-04 serving upstream on its installed image,
N3-2 subsequently acquired N3-1's signed depth-three path through TC-04
and C-2. The host collector requested a route field from a counters-only
frame and stopped before the deeper paired capture. This establishes
acquisition only.

Both field-test boards retained the 0.2.92 applications whose installed
bytes were read back and verified. At handoff, both showed BLE timing,
automatic parent selection, automatic LoRa policy and inactive packet
traces. TC-04 and C-2 were back on their original profiles. The RC4 endpoint
rate and an end-to-end 0.2.92 RC9 fallback run remain open.

## 0.2.91 — Paired first-follow-up trace

An opt-in N30 trace records the 190 bytes selected by the publisher's
controller or delivered to the receiver. The ordinary 10 s TX capture
command bounds each observation. Pairing uses the signed path and source
epoch, publisher boot and train, publication, event, channel and packet
bytes. A separate T096 can witness emission on sampled events.

On the RC3 route through C-1, N3-1 and N3-2, TC-04 counted 31 local
expiries and accepted 1,887 corrections in 254.63 s after signed acquisition
(7.30 expiries/min). During four subsequent paired captures, 594 consecutive
pairs of N3-1 transmit events had complete controller records. N3-1 selected
the correction for the preceding original on 362 first carriers. N3-2
physically identified 328 of those first carriers, including 293 for which
it also identified the original. Another 22 corrections appeared only on a
later captured carrier. For the other 210 originals no correction appeared
in the available look-ahead of up to four events. Truncated coverage at the
end of a capture limits that last count.

N3-1 reused publication 5624 at events 7000, 7001 and 7002. N3-2
reported the repeated bytes without an event association. It physically
identified carriers 7003 and 7004 with signed corrections for all three
originals. Their inherited ages were 161.862, 224.362 and 286.862 ms.
Replaying the repeated bytes reproduced the receiver's ambiguity refusal.
A distinct signed publication for the second event resolved the synthetic
descriptor pair while retaining the same signed grant.

With TC-04 temporarily listening to N3-1 alongside N3-2, both devices
identified 37 sampled first carriers physically. At event 9760, TC-04
independently received N3-1's correction for event 9759. N3-2 logged the
same signed packet without an event association of its own. A controller
selection alone cannot establish emission for other unobserved events.

The RC4 control attempt produced no signed route in 83 polls spanning
649.75 s. C-2 did not acquire C-1 during those polls. This attempt had
zero post-acquisition exposure.

## 0.2.90 — Repeated parent publication during recovery

An opt-in N30 relay can keep receiving a recently corrected parent through
a repeated authenticated publication on the same periodic sync. Repeated
bytes can establish receiver activity within the existing 15 s progress
watchdog. A repeated bank leaves the last matched correction time intact. The original
lease, replay window, source grant and clock expiry still bound their
respective operations.

In the 0.2.89 RC3 outage, N3-2 recorded three corrected inputs between
422.553 s and 427.998 s on its local clock, then discarded its parent at
430.512 s. A native-owner replay with a repeated signed bank at 7.959 s
since correction reproduced the loss of the receive reservation. The trial
retained it and released it at 15 s. The bench samples did not identify the
publication of every packet before the loss.

With N3-1 on 0.2.89 and N3-2 on 0.2.90, TC-04 first received the signed
RC3 route after 202.26 s. It accepted 1,837 corrections in the following
249.68 s. All 39 polls found a valid map, but the local counter recorded
30 expiries (7.21/min). N3-2 made 1,818 usable selections and refused
2,135. The counters attributed 1,353 to cumulative age, 435 to standby
publications, 169 to withdrawn publications, 135 to local age, 34 to a
suspended map and 9 to snapshot age. It formed 648 deferred estimates
during the same interval. A refused selection can subsequently contribute
to a deferred estimate.

In a separate short RC3 capture, one N3-1 estimate matched an N3-2
receiver record by signed path, train, publication, event, channel and
timestamp. Its inherited age was 210.127 ms. Another 69.172 ms elapsed
between the N3-2 original and correction, leaving about 221 ms of the
forwarding allowance. The capture yielded seven complete upstream estimates
and 32 matched originals among 40 distinct receiver records read. The
16-record receiver ring overwrote 218 entries during capture.

On the RC4 route through C-1, C-2, N3-1 and N3-2, TC-04 acquired in
223.37 s. It accepted 991 corrections and counted 96 local expiries in
246.03 s (23.41/min). Its signed map was valid in 28/32 polls. N3-2
accepted 1,930 corrected inputs, made 964 usable selections and refused
2,950. Of these, 2,008 exceeded cumulative age, 493 selected standby
publications, 248 selected withdrawn publications, 182 exceeded local age,
15 had a suspended map, three exceeded snapshot age and one exceeded the
snapshot grant. Its own corrected map expired 296 times, 155 on inherited
age and 141 on the signed grant. These are separate counters from the
TC-04 holdover score.

In the trailing RC4 trace, 20/44 distinct signed corrections at N3-2 had
exhausted the 500 ms forwarding allowance by the earliest carrier observed
for each. Ten more had less than one 62.5 ms frame left. Eight of the 20
would already have expired on the first possible follow-up carrier. The
trace cannot tell whether an earlier carrier reached the receiver for the
other 12. At N3-1 the corresponding observed counts were 9/46 exhausted
and 7/46 with less than a frame left.

A separate 45.04 s read of TC-04's transition journal covered 14 local
expiries and 207 accepted corrections. Eight expiry records retained the
authenticated packet count since the last discipline. In all eight, TC-04
had received 10–12 packets from N3-2. Of the 13 expiry records with the
last packet's correction count, 12 showed zero and one showed one.
All 14 recovery records showed a packet carrying one or two corrections.
The three retained timer events reported 750.435, 752.959 and 753.319 ms
since local discipline. The reader retained 1,022 journal entries and
missed 502. In the short simultaneous capture, none of the six retained
upstream estimates matched the 29 corrected receiver records read at RC4.
Individual missing carriers have no independent RF timestamp.

In the final fallback check, N3-1 received fresh passive LoRa time. N3-2
displayed RC9 with its own LoRa receiver disabled and accepted 260 updates
over 65.27 s of observation. The server boot, emitter and original source
matched throughout the measured interval. A final readback verified the
normal roles, AUTO selectors and LoRa settings on the bench. Both images
remain commissioning candidates. The BLE expiry rates exceeded the W12
targets of 0.6635/min at RC3 and 1.3270/min at RC4.

## 0.2.89 — Expiring follow-up upload trial

An opt-in N30 relay queues a signed follow-up immediately when its current
map will expire before the next nominal carrier. In an RC3 trace, N3-2
observed a 445,186 µs old selection 3.744 ms after its estimated address.
Offline replay deferred the upload under the previous 37.5 ms rule. Earlier
queuing gives the controller the remaining time in the same frame. The
original's forwarding age, signed deadlines and phase request still apply.

With N3-1 on 0.2.86, TC-04 acquired RC3 in 318.91 s. Over 245.05 s
it accepted 211 corrections and counted 11 expiries (2.69/min). The
signed map was valid in 7/39 polls. N3-2 made 229 usable selections and
refused 636, including 440 for cumulative age and 191 for local age.
Following a source-permission gap, N3-2 reacquired its parent in 1.20 s.
Across seven control samples spanning 156.38 s, it accepted 1,077 new
corrections with zero downstream selections or refusals. TC-04 canceled
105 sync attempts and opened zero new admission connections in that interval.

On RC4 with C-2 ahead of the two N30s, the same firmware combination
acquired the signed route in 472.41 s. TC-04 accepted 506 corrections
and counted 106 expiries in 248.93 s (25.55/min). The map was valid in
18/32 polls. N3-2 made 482 usable selections. Its 3,260 refusals comprised
2,471 cumulative-age, 788 local-age and one suspended-map decision. The
four-projection screen recorded zero failures in both scored runs.

In the trailing trace, 25/42 distinct signed tuples at N3-2 exceeded 500 ms
by their earliest physically identified carrier. Another 10 had less than
one frame left. At N3-1, the corresponding counts were 17/48 and 7/48.
The USB trace missed records. An optional same-parent retry did not run
because its reader requested a publisher field from the short diagnostic
frame. A separate readback verified the original selectors and LoRa modes.

With 0.2.89 on both N30s, TC-04 recorded the following results. Exposure
starts at the first authenticated route at the requested depth and includes
subsequent outages on that boot.

| Route | Acquisition | Exposure | Accepted corrections | Expiries | Expiries/min | Valid map polls |
| --- | ---: | ---: | ---: | ---: | ---: | ---: |
| RC3 | 153.04 s | 249.89 s | 1,279 | 60 | 14.41 | 38/39 |
| RC4 | 464.80 s | 250.47 s | 709 | 107 | 25.63 | 24/32 |

At RC3, cumulative age accounted for 2,054 of 2,362 refusals by N3-2.
At RC4 it accounted for 2,900 of 3,271. Of 57 distinct signed corrections
with an identifiable carrier at N3-2 in the RC4 trace, 19 had exhausted
the 500 ms forwarding allowance by the earliest observed carrier and 13
more had less than one frame left. N3-1's corresponding counts were 4
and 5 out of 56. These are separately sampled populations. Both endpoint
expiry rates exceeded the [W12 comparison rates](../../evidence/ble-relays/2026-12-04/observations.json).

## 0.2.88 — Same-path replay renewal trial

When a fresh authenticated exchange renews the same relay path after UTC
permission expires, the opt-in relay profile dates its replay uncertainty
at the new exchange and clears the expired UTC value. A new matched physical
correction must establish time. Existing capture, source and lease bounds
still apply. The regression covers a 327.2 s old anchor and exchange widths
on both sides of the replay cutoff.

N3-2 passed application readback. With N3-1 on 0.2.86, TC-04 first
acquired RC3 after 201.37 s. It accepted 971 corrections and counted
81 expiries in the following 248.62 s (19.55/min), with a valid signed
map in 33/39 polls. N3-2 made 1,362 usable selections. Of 2,570 refusals,
2,127 exceeded cumulative forwarding age and 415 exceeded local age.

On the same boot and route, with relay USB polling idle, TC-04 accepted
1,038 corrections and counted 72 expiries in 245.11 s (17.62/min). Its
signed map was valid in 13/14 polls. N3-2 received 2,012 corrected inputs
and recorded 2,530 refusals, including 2,061 for cumulative age. Relay
console polling was unnecessary to reproduce the failure.

With C-2 ahead of N3-1 and N3-2, TC-04 acquired RC4 after 296.46 s. It
accepted 52 corrections and recorded 18 expiries in 251.97 s (4.29/min).
Its signed map was valid in 3/32 polls. After a parent train change N3-2
accepted 756 corrected inputs in 201.66 s while its downstream publisher
made zero transmit decisions and admitted zero children. During the later
capture, 10/13 distinct signed tuples with a physically identified carrier
had already exceeded the 500 ms forwarding limit at their earliest observed
carrier. The USB record is incomplete.

## 0.2.87 — Relay capability advertising trial

The opt-in deferred-forwarding profile updates the periodic payload immediately
on a timing withdrawal. When
discovery still describes the same path, publisher, challenge and timezone,
the relay can continue advertising through the withdrawal. A receiver still
needs a current signed response and a matched correction to use relay time.

With 0.2.87 on N3-2 and 0.2.86 on N3-1, TC-04 acquired RC3 after
131.50 s. In the next 244.45 s it accepted 1,270 corrections and counted
61 holdover expiries (14.97/min). Its signed map was valid in 34/39 polls.
N3-2 made 1,636 usable selections. Its 2,235 refusals included 1,519 for
cumulative forwarding age and 576 for local original age.

With C-2 between the two N30s, TC-04 accepted zero RC4 corrections in
652.18 s. It never acquired the signed route. During the trailing capture
N3-2 heard 22 distinct authenticated correction tuples from C-2. After
one, two and three nominal frames, respectively, 5, 12 and all 22 would
exceed the 500 ms forwarding limit, even at the fastest allowed clock rate.
Three authenticated carriers had matching physical capture records. The
logger dropped records, so this sample cannot establish total RF loss.

## 0.2.86 — Main task stack reserve

The N30 main task receives another 1,024 bytes of stack. On N3-1 the first
0.2.85 status response reported a minimum free stack of 2,032 bytes, below
the 2,048-byte installation requirement. The installer stopped before updating
N3-2. A second identity check on the same boot confirmed the watermark.
The diagnostic field `main_stack_free_words` reports bytes on ESP32-S3.

Both N30s passed application readback and basic health on 0.2.86. The final
installation frames reported 3,136 free stack bytes on N3-1 and 3,056 on
N3-2. TC-04 first reported the signed RC3 route after 246.93 s. Over the
following 250.82 s it accepted 745 corrections, recorded 28 expiries
(6.70/min), and showed a valid signed map in 21/39 polls. N3-2 formed 143
deferred corrections. Of its 1,285 refused selections in that interval,
1,025 exceeded cumulative forwarding age and 226 exceeded local age.
After a replay-context reset, N3-2 accepted 1,016 parent corrections over
109.1 s with zero usable transmit selections. The last pre-reset observation
showed 32.8 s left on the lease at the event. The exchange width was unobserved.

On RC4 with C-2 between N3-1 and N3-2, TC-04 first showed the signed
route after 627.16 s. In the next 250.11 s it accepted 55 corrections and
counted 38 expiries (9.12/min), with a valid signed map in 5/32 polls.
N3-2 formed 49 deferred corrections and made 82 usable selections during
that interval. Of its 2,589 refusals, 1,465 were cumulative age and 1,111
were local age. The four-projection checks recorded zero failures.

## 0.2.85 — Deferred forwarding trial

The opt-in fine-clock relay trial retains a queued event across cumulative-age
withdrawal. It can form a follow-up after its parent original is verified if the
original preceded the transmission, a trained rate preceded that original,
and the original signed grant, physical capture window and forwarding age all
still permit delivery. The child receives the correction in an existing wire
field. This applies at relay depths two through four.

## 0.2.84 — Selected relay reception

A full-listening receiver keeps an explicitly selected relay through a physical
correction gap while authenticated publications advance in the admitted epoch.
A signed grant expiry still withdraws time. Silence, replay context expiry,
lease expiry and scheduled renewal retain their existing deadlines.

With N3-1 on 0.2.82 and N3-2 on 0.2.84, TC-04 acquired the C-1 → N3-1 →
N3-2 RC3 route in 279.36 s. During 250.86 s after signed acquisition it
accepted 1,603 corrections and reported a valid signed map in 38/39 polls.
The local counter recorded 44 expiries (10.52/min, target 0.6635/min).

With C-2 between N3-1 and N3-2 in the RC4 route, TC-04 accepted zero
corrections in 653.91 s. N3-2 made 862 usable selections and refused 4,024.
Of those refusals, 2,610 reached the cumulative forwarding-age limit and
1,163 reached the local original-age limit. This run produced no
post-acquisition expiry rate.

## 0.2.83 — Transmit refusal accounting

Each refused N30 controller selection increments one boot-local counter. The diagnostic status row now distinguishes controller-stage failures, packet and snapshot mismatches, and the active forwarding limit. The [counter order](../../docs/n30/build.md) is stable across polls. An offline regression replays the two complete 0.2.82 RC4 refusal reports, including the 1.723 s local-age failure and the 472.864 ms case with insufficient evidence to attribute the original refusal.

On the C-1 → N3-1 → N3-2 RC3 route, N3-2 made 261 usable selections and
976 refusals during the full attempt. Of the refusals, 527 reached the
cumulative forwarding-age limit, 427 reached the local original-age limit,
11 selected standby, 10 occurred during suspension, and one selected a
withdrawn publication. TC-04 first reported the signed route after 416.59 s.
Over the remaining 184.21 s it accepted 56 corrections and counted 11 local
expiries (3.58/min). Its signed map was valid in 5/30 polls in that interval.

With C-2 inserted before N3-2 for RC4, TC-04 never acquired the signed path
in 652.92 s. N3-2 made zero transmit decisions. In one N3-2 receive epoch,
225 authenticated packets arrived over 17.0 s while its corrected count
stayed constant. The receiver subsequently rebound. This run measures an
acquisition failure. N3-1 retained 0.2.82 in both trials.

## 0.2.82 — Paired transmit-clock latch trial

The N30 relay clears and checks the upper capture channel before reading the Bluetooth clock and triggers the upper latch immediately afterward. The paired routine runs in instruction RAM and updates diagnostic counters after the two captures. Each latch retains its 128-poll and 4,096-cycle guards. All four independent projections must pass the original 2 µs consistency check.

### Mixed-target bench observations, 5 December 2026

On the route GM → C-2 → TC-04 → N3-1 → N3-2, N3-2 retained 0.2.79 as the RC3 receiver while N3-1's transmit-clock routine changed. All counts below start at the first observation of the signed RC3 path and include subsequent outages.

| N3-1 image | Exposure | N3-1 usable TX / decisions | Inconsistent four-reading sets | N3-2 corrected observations | N3-2 expiries, age / grant | RC3 displayed |
| --- | ---: | ---: | ---: | ---: | ---: | ---: |
| 0.2.81 | 320.51 s | 3,174 / 5,066 | 1,400 | 2,324 | 101 / 282 | 18 / 41 polls |
| 0.2.82 | 321.90 s | 4,081 / 5,093 | 0 | 2,623 | 77 / 277 | 17 / 42 polls |

Neither run had an incomplete four-reading set at the consistency check. TC-04 had a valid RC1 map in every post-admission poll of both runs and recorded zero local holdover expiries. The edge remained on the Clock page, and its display error counter advanced by one during the second run. The relay rebooted between trials. RC3 remained intermittent in both runs.

A separate path used the external C-1, TC-04, C-2 and N3-1 as successive relays. Over 553.73 s, N3-1 produced 813 usable TX estimates in 5,713 decisions, with zero incomplete or inconsistent four-reading sets. N3-2 never acquired RC4. TC-04 had a valid RC1 map in all 64 polls after route acquisition and recorded 73 local expiries over 489.88 s.

A subsequent 65.00 s read of TC-04 on that route observed 66 successive signed source grants. In 20 of 1,639 polls its valid local map had passed the currently selected grant's signed deadline. These polls covered nine distinct grants and reached 217.55 ms past expiry on the board's own time model. The selected grant advanced monotonically on one boot. TC-04 constructs outgoing packets from this grant and advances it at a matched input correction. This establishes an upstream delivery gap on that route. These figures use the board's clock.

### Comparison with both N30 relays on 0.2.82

Both installed applications passed exact-device readback. The following runs used the 62.5 ms cadence, existing phases, 750 ms deep hold and installed TC-04 firmware. TC-04 was the endpoint for comparison with the [W12 local holdover rates](../../evidence/ble-relays/2026-12-04/observations.json).

- **RC3 via C-2 → N3-1 → N3-2.** C-2 followed the GM in all 105 polls over 649.95 s. N3-1 followed C-2 in four polls. N3-2 never acquired RC2 and TC-04 accepted zero corrections. The RC3 exposure was zero.
- **RC3 via C-1 → N3-1 → N3-2.** TC-04 acquired the signed route in 142.09 s. In the next 249.81 s it accepted 1,934 corrections and recorded 19 local expiries (4.56/min, against 0.6635/min). Its signed RC3 map was valid in 39 of 40 polls.
- **RC4 via C-1 → N3-1 → C-2 → N3-2.** TC-04 first reported the signed RC4 route 186.90 s after the first poll. Over the next 251.10 s it accepted 675 corrections and recorded 99 local expiries (23.66/min, against 1.3270/min). The signed RC4 map was valid in 22 of 33 polls. N3-1 and N3-2 had zero incomplete or inconsistent four-reading sets across 3,976 and 3,955 transmit decisions respectively. N3-2's 835 usable selections and 3,120 refusals show that other limits still affect delivery.
- **Display on the RC4 route.** Starting at N3-2's earlier RC3 acquisition, it accepted 1,710 corrections in 354.59 s. It counted 266 inherited-age and 219 signed-grant expiries. In the 46 polls its Clock page showed RC3 in 31, HOLD in 13 and WAIT in two. It recorded zero new display errors. LoRa was disabled on N3-2 for this BLE comparison. The observations describe the device-reported page and source.

A subsequent 90 s N3-2 console capture on the RC4 route recovered 139 authenticated parent packets. Thirteen had a matching physical receive record, and three later packets carried corrections that could be associated with those originals. All three had positive inherited-age and signed-time margins at receipt. Both complete transmitter diagnostic reports recorded a refusal because the current source map was unusable. In one, the selected transmit event was already 1.723 s after the saved original. The logger dropped 3,355 records during the capture. The cause of the remaining refusals is unresolved.

### LoRa and RC9 fallback

The first 480 s publisher test ended during cold LoRa acquisition. N3-1 observed new authenticated metadata after 306.7 s and its first new accepted pair after 316.7 s from the initial LoRa diagnostic. At the final poll it had six pairs spanning 149.59 s, short of the 180 s needed by the delivered clock model. The warm repeat used N3-1's own LoRa input and disabled local LoRa on N3-2. Over 64.29 s, N3-2's RC9 time advanced 64.30 s and its accepted snapshot counter advanced by 256. All 11 polls showed RC9. The rejection counter also advanced by 635, without a per-reason breakdown. Receiver observations matched the serving N3-1 boot and the LoRa emitter, root and source epoch. The final readback verified the original roles and automatic selection on both N30s, C-2 and TC-04. Both N30s and C-2 reported LoRa AUTO. The capture sessions and consoles were closed. PPS and absolute UTC accuracy remain unmeasured.

## 0.2.81 — Transmit estimate diagnostics

The LoRa diagnostic frame also reports the BLE publisher's boot-local transmit estimates. `tx4` contains successful selections, refusals, incomplete sets of four clock projections, and complete sets whose spread exceeds the 2 µs limit. The last two counts classify stage-three refusals. In `tx4_last` the low nibble identifies successful clock brackets, the middle nibble identifies brackets wider than 20 µs, and the high nibble identifies successful programmed-time projections. The second value is the range of those successful projections in 50 ns ticks. The masks and range describe the most recent stage-three refusal. These observations carry no RF or UTC qualification.

On 5 December the route from the GM through C-2, TC-04 and N3-1 placed N3-2 at RC3. N3-1 ran 0.2.81 and N3-2 ran 0.2.79. In the 320.51 s after N3-2 first reported the signed route, N3-1 selected 3,174 transmissions and refused 1,892. In 1,400 refusals all four projections were available and their range exceeded 2 µs. Zero refusals had an incomplete set at that stage. N3-2 accepted 2,324 corrections and recorded 383 map expiries (101 age, 282 grant). It showed RC3 in 18 of 41 polls and LoRa in 23, with zero new display errors. TC-04 had a valid RC1 map in all 41 polls and recorded zero local holdover expiries.

## 0.2.80 — Relay upload timing trial

After a successful transmit at publisher depth two or greater, a relay can receive a newer parent correction before its next transmission. The N30 now uses the W12 upload policy when the current correction will remain usable through the wait. It releases the upload on a fresh map or at 37.5 ms after the last estimated transmit address, reserving 25 ms of the existing frame for the controller upload. Startup, withdrawal and expiring corrections bypass the wait.

In one mixed-image comparison on 5 December, N3-1 ran 0.2.80 and N3-2 retained 0.2.79. Over 321.13 s on the same RC3 route as the 0.2.79 crossing, N3-2 accepted 2,370 corrections and counted 336 expiries (89 age, 247 grant). It displayed RC3 in nine of 51 polls, LoRa in 41 and WAIT in one. Three new display errors were counted. TC-04 recorded 21 local holdover expiries at RC2 and was valid in 51 of 51 polls. The comparison had fewer age-limited expiries and more grant-limited expiries. The relay reboot between runs leaves the contribution of controller alignment unresolved.

In a separate 599.7 s RC4 acquisition attempt through C-1, N3-1, C-2 and TC-04, N3-1 followed RC1 in 80 of 95 polls and C-2 followed RC2 in 49. TC-04 never bound RC3 and N3-2 never bound RC4. There was no RC4 expiry exposure.

## 0.2.79 — Relay admission and OLED transfer recovery candidate

A due upstream renewal yields an established child connection when an upstream connection is actually attempted. Child exchanges retain their original deadline. The N30 LoRa diagnostic frame adds cumulative RC3/RC4 counters for corrected-map expiry limited by inherited age (`deep_age`) or signed permission (`deep_grant`). A tie counts toward age. These counters cover the same live-to-expired worker transitions as `map_expiries`, restricted to admitted deep routes.

On the Clock page, digital seconds and status keep advancing when the selected local estimate is valid during a loss of lock. The analog panel retains its last dial through the first 250 ms of HOLD.

The OLED driver retains each page after its write succeeds. If a later write fails, the next frame repairs that uncertain page in full and updates changed spans on the other pages. A panel power transition invalidates all eight pages. The host regression exercises an interrupted transfer in both rotations with a different frame arriving before retry.

On 5 December, both N30s ran this candidate with verified application readback. On the route from the GM through C-2, N3-1 and TC-04 to N3-2, N3-2 retained one RC3 parent and receive epoch in all 51 post-admission polls. Across 320.14 s it accepted 2,361 corrections and recorded 438 corrected-map expiries. Inherited age limited 251 and signed permission limited 187. The Clock page reported RC3 in 14 polls and LoRa in 37, with zero new display errors. TC-04, receiving RC2, counted 52 local holdover expiries and had a valid map in 48 polls. The display regression is covered by host pixel tests. The receiver did not establish sustained RC3 availability.

In a forwarding trial with N3-2 publishing RC3, TC-04 accepted 84 corrected observations and counted nine local holdover expiries over the final 24.74 s after acquisition. In another ten-minute trial C-2 bound the external RC1 parent and followed it in six of 98 polls. N3-1 never acquired RC2 and the chain did not reach RC4.

## 0.2.78 — Preserve captured originals and queued transmit packets

N30 freezes the fitted clock prediction at physical receipt so a correction carried by an intervening packet can advance the clock without invalidating the saved original. The publisher keeps each queued packet's correction snapshot in its controller-owned bank. A deep relay can wait for a correction inside an existing admission exchange. The two-second exchange bound, phase positions, 62.5 ms cadence, signed expiry and 750 ms inherited-age limit still apply.

On 5 December, N3-2 ran this image with a W12 direct receiver, N3-1 on 0.2.76 and TC-04 as successive upstream transmitters. Over 324.88 s after RC3 admission, N3-2 accepted 2,727 corrections and counted 547 transitions across its corrected-map deadline. The display reported RC3 in 25 of 58 polls, LoRa in 26, HOLD in six and WAIT in one. N3-2 retained one parent and receive epoch. TC-04 had a valid map in all 58 polls and counted zero local holdover expiries. Its counter measures time since local discipline. N30's corrected-map counter also includes the signed grant and inherited-age limits.

After N3-1 also received 0.2.78, the same route produced 620 N3-2 map expiries and 2,396 accepted corrections over 416.29 s. N3-2 displayed RC3 in 10 of 72 polls, LoRa in 61 and WAIT in one. TC-04 counted 52 local holdover expiries. In a separate 90 s capture, 147 complete packets passed origin and path authentication. The UART logger dropped 3,192 records during capture. Thirteen of those packets could be joined to physical original records, and none of the saved carriers could be paired with those thirteen.

A separate instrumented crossing yielded 138 packets with verified path and origin authentication. Of these, 76 had usable physical original records and 41 carriers matched an earlier captured event and channel. Median inherited age was 460.9 ms and median callback-to-callback pair latency was 62.5 ms. At the carrier callback, one pair had exhausted its inherited age budget and six had insufficient signed lifetime after the receiver's sampled guard. Both budgets were positive for the remaining 34. These are offline comparisons on the captured subset. An interleaved console row ended that run early. Uncaptured packets, worker latency and physical output accuracy remain unknown.

## 0.2.77 — RC3 and RC4 bench candidate

Decode and admit revision 9 relay paths, display RC3 and RC4, and allow BLE100 estimated forwarding through the fourth publisher. The receiver caps corrected-map age at 750 ms on deep inputs, subject to the earlier signed deadline.

### Mixed-target bench observation, 5 December 2026

The N3-2 commissioning image was built from `10cae06`. All 1,047,424 application bytes matched the readback. The protected prefix and final-sector tail matched their pre-write values. The bench used a W12 on 0.2.70, two T096s on 0.15.391 and, for the five-board path, N3-1 on its installed 0.2.76. The verified paths identified the same external GM and boot. The four phase positions repeated every 62.5 ms.

| N3-2 receiver trial | First authenticated admission | Samples from admission to end | N3-2 selected source |
|---|---:|---:|---|
| RC3 via C-2 → TC-02 → TC-04 | 32.9 s | 146 over 321.6 s | 105 RC3, 35 HOLD, 6 WAIT |
| RC4 via C-2 → N3-1 → TC-02 → TC-04 | 155.4 s | 134 over 442.9 s | 11 RC4, 119 LoRa, 4 WAIT |

Both upstream T096s reported valid maps at every post-admission poll in both runs. N3-2 retained the same signed path and boot in each run. RC3 renewed before the run ended. RC4 renewed and remained admitted beyond the first lease deadline. Nine of the eleven RC4 display samples also met the full chain check across the separately polled boards, including three after the original deadline.

Two earlier RC4 receive attempts using C-1 → C-2 as the first two relays produced no valid TC-02 map in 60 polls over 155.3 s with C-2 LoRa automatic, or in 63 polls over 162.9 s with it off. In a separate forwarding trial with C-2 as the leaf, N3-2 gained RC3 admission and displayed RC3 in 37 of 102 post-admission polls. C-2 never bound RC4 in the 329 s observation.

The five-board forwarding test placed N3-2 between TC-02 and TC-04. Both N30s ran with LoRa temporarily off. N3-2 displayed RC3 in 40 of 66 post-admission polls. Its server admission counter advanced from 4 to 8 and its publication counter advanced from 0 to 1,717. TC-04 recorded zero accepted corrections and zero valid maps in 77 polls over 327.3 s. The run did not establish which transmissions TC-04 received over the air.

These figures count console samples. A HOLD or WAIT sample can span more than one timing event. Event-level expiry rates, sustained availability and independently measured output PPS remain open.

## 0.2.76 — Tighten the RC2 transmit clock bracket

Latch the fine counter immediately around the Bluetooth clock read under a
single owner lock. Extend and validate the latched values after the bracket.
The RC2 estimator retains the four-projection consistency check.

## 0.2.75 — Use the W12 RC2 transmit estimator

Average four fresh controller clock projections for each RC2 transmit
estimate. Require all four projections to agree within 2 µs and record them
in sampled TX path diagnostics. Keep the existing N30 endpoint correction
and the unknown RF timing bound.

## 0.2.74 — Start the RC2 grant handoff earlier

Forward a newly observed authenticated RC1 grant on RC2 while the current
corrected map still has permission. Preserve both the map's original expiry
and the downstream physical original/correction requirement.

## 0.2.73 — Recover RC2 correction delivery

Accept authenticated RC1 corrections for saved physical originals when a
correction carrier lacks its own timestamp. If fresh RC1 timing continues
but RC2 produces no valid transmit corrections for three seconds, restart
the downstream train with its existing placement policy and a new train ID.
Rate-limit downstream restarts and preserve original timing limits.

## 0.2.72 — Tolerate short quiet intervals on the RC1 train

Use a three-second receive timeout for an authenticated RC7 train in BLE100.
Keep receiving during a short RF gap within the original corrected-progress,
replay and lease limits. Timing delivery expires at its original deadline.

## 0.2.71 — Keep RC1 reception through timestamp association gaps

Keep the current RC1 receive train while authenticated publications advance
on the same controller epoch and the existing corrected-progress budget
remains open. Clock delivery and downstream timing still require corrected
physical observations and current permission.

## 0.2.70 — Wait for a fresh correction during RC2 admission

An incoming request on an active RC2 train can wait for a usable correction
within the existing two-second ACL deadline. Preserve immediate startup demand
and reserve time to return PENDING if no eligible correction arrives. Keep the
original source permission and lease checks.

## 0.2.69 — Keep RC7 relay ownership through brief RC1 gaps

Retain an established RC7 train and existing child leases during a bounded
gap on the same authenticated upstream acquisition. Timing corrections and
new admissions still require current qualified BLE. Continue polling an
RC7/RC9 profile drain after an asynchronous disconnect so the next profile
can start when all controller owners retire.

## 0.2.68 — Retain a live RC7 acquisition through a timing gap

Keep receiving the same authenticated RC7 train if fresh physical packets
are still arriving within the corrected-progress recovery budget. Timing
permission expires at its original deadline. Reception, replay or progress
expiry still requires fresh admission through the existing owner drain.

## 0.2.67 — Passive LoRa RC9 relay

Allow BLE100 `--estimated-relay --lora-rx` builds to publish RC9 TIME v2 from
their current authenticated LoRa model while qualified normal BLE is absent.
Keep the independent LoRa source deadline, withdraw time and new admission on
loss or expiry, and preserve original child leases while draining. Received
RC9 remains a terminal source and never feeds the publisher.

Retain TIME v1 reception and add v2 reception with a two-second snapshot expiry.
Expose server lease/service diagnostics in the existing framed response and
bind the selected server profile in build receipts and native inspection.
Transport and output uncertainty remain unknown; offline verification does
not establish exact-device installation or precision acceptance.

## 0.2.66 — LoRa owner and publication fences

Retain accepted mode intent across worker delays. Make OFF idempotent during its
original 200 ms drain, withdraw snapshot time immediately, and retire the old
capture/model before a rapid OFF/ON restart. Tag physical and mapping callbacks
with their original core incarnation so a delayed callback cannot acquire a new
session's identity. Preserve failed/late drains and outstanding DMA as faults.
Use 64-bit worker health time across the diagnostic millisecond counter's wrap.

Apply the same tested ownership rules as W12 without changing the SX1262 route,
BLE capture domain, receive PHY, source leases or replay-floor retention. Clean
current setup guidance and retain release narratives here and in Git. Offline
checks remain separate from exact-device installation and hardware acceptance.

## 0.2.65 — 2026-11-16

Discover passive LoRa transmitters from authenticated wire3/schedule8 META,
following the T096 field-emitter policy. Replace the compiled transmitter filter
with four non-evicting per-emitter replay floors that survive RX OFF/ON. Advance
the matching floor after strict or observer physical pairs. A source/context
change clears pending captures, models and training before new physical evidence
can supply time. Self-emission, invalid authentication, replay and a full peer
table are refused. Same-context refresh keeps its existing timing model.

Enable reception with `--lora-rx`; the legacy transmitter argument remains an
enable hint. Trust enrollment remains separate from runtime source discovery.
Offline regressions cover source changes, retired boots, consumed cursors,
observer-only pairs and zero/self legacy hints. Hardware reception and timing
accuracy require their own evidence.

## 0.2.64 — 2026-11-08

Use a current authenticated direct-GM follow-up to correct an already captured
original when the follow-up has no usable RF stamp. Require the exact live PA
owner, capture epochs, preceding publication, event and channel. The follow-up
cannot supply a physical sample of its own. When both corrections in a report
match pending captures, skip an older pair that has exhausted its signed
permission and consider the next pair in the same report. Keep the full
causal guard and the earlier of the original and correction deadlines.

Native-owner regressions use authenticated GR3 packets. They cover missing
follow-up stamps, overlapping grant expiry, stale owners, missing originals,
replay and bad authentication. The remaining field gaps need an installed
same-GM comparison to establish their cause and frequency.

## 0.2.63 — 2026-11-06

Retain the reviewed LoRa receive implementation. Raw packet-status/span probes
from the withdrawn .55/.56 prototypes are excluded. Correct the current build
receipt to declare standard counters/first-fault diagnostics instead of those
unavailable probe fields. Historical receipts and failed observations remain
unchanged.

Pause same-scope qualification across permission-only gaps up to the existing
1.5s rebootstrap bound. The independent observer still expires after250ms;
missing time earns no credit and current output permission never extends.
The expanded388-schedule model reproduces20 failures against the earlier
250ms-pause implementation, including recurring300–374ms gaps.

Preserve a valid direct-GR3 physical pair when its later authenticated correction
carries a newer immutable source envelope. Previously a later envelope expiry
caused a blanket refusal, even when both signed packets and the old RF original
were still valid. Intersect both source deadlines and keep the full age, replay,
coarse guard and scope checks. A new header alone cannot renew an old RF model.

The mandatory coupled gate now authenticates real GR3 packets and checks100
phase/delay/expiry schedules for each target profile, shortened/expired grants,
bad MACs and source/boot/train/capture changes. These are offline regression
results; individual field-gap attribution and endurance remain separate.

## 0.2.62 — 2026-11-06

Catch recurring permission-gap starvation offline with source/UI sequences and
a coupled test of the actual native publisher, expiry reader, eligibility, UI
adapter and selector. The30s return dwell pauses across permission-only gaps
below250ms; denied time earns no credit and BLE output still stops immediately
at expiry. Same-scope current quality must return; longer gaps and hard fences
restart qualification.

Keep a directly authenticated, physically arriving GM train through a source
permission drought up to the existing15s physical-stall supervisor. Fresh
admission is still requested after1.5s, all original grants stay finite, and
replay expiry or absence of fresh associated PA still retires acquisition.
Retained parent reasons distinguish expiry, replay, packet scope and successor
withdrawal; CRC schema2 exposes bounded qualification pauses.

Commissioning requires a passing source-bound coupled receiver gate, including
W12 production holdover/recovery. Synthetic results remain separate from
hardware acceptance; prior installation failures are retained.

## 0.2.61 — 2026-11-06

Observe the BLE return dwell at main-owner cadence, independently of display
publication. Source/UI event schedules reproduced indefinite LoRa selection when
publication gaps repeatedly reset the timer despite qualified source input.
Fresh current permissions and settled display quality remain mandatory.

Preserve acquisition on a physically arriving authenticated direct GM through
the existing bounded1.5s rebootstrap permission gap. Output withdraws immediately;
this scheduling reservation grants no time and cannot keep an expired parent
forever. Native-owner regression covers the gap and exact grace expiry.

Retain source-reset reasons, the first interruption while waiting to return to
BLE, and source/parent journals behind nonconsuming nonce/CRC reads. History
wrap and missing parent events remain explicit. The host suite includes coupled
source/publication/permission/mode/scope sequences and actual diagnostic payload
validation. These regressions address gaps exposed after .60's finite checks;
long-duration hardware reliability remains unqualified.

## 0.2.60 — 2026-11-06

Allow authenticated direct JOIN to establish coarse replay context with less
than200ms uncertainty, while retaining the250ms exchange TTL and full causal
RTT/source-bound/drift subtraction from source permission. Valid delayed
exchanges could exceed the previous100ms coarse budget and be rejected for
repeated startup/recovery attempts. The actual uncertainty remains visible to
all replay checks and shortens the coarse anchor's lifetime. Precision lock
still requires fresh physical corrections; no fitting or accuracy gate changes.
The legacy shared API and W12 admission retain their100ms ceiling. Regressions
cover delayed authenticated startup, source-grant exhaustion, expired exchanges,
bad authentication, full uncertainty and original source expiry.

## 0.2.59 — 2026-11-06

Share the existing five-second unusable-admission cooldown with the parent
chooser. Previously a stronger peer could win every selection during its
transport cooldown, leaving a weaker fresh candidate unattempted. This kept
startup/recovery stalled despite discovery and authenticated exchanges.
The production regression retains the stronger unusable peer, authenticates
its NO_SOURCE reply, then verifies selection of the weaker fresh alternative
after the ordinary failed-exchange backoff. Authentication, source permission,
old-clock expiry and W12 behavior are unchanged.

## 0.2.58 — 2026-11-06

Begin the N30 GM fitting trial after a usable authenticated binding, rather
than the first connection attempt. A failed/no-time initial exchange could
reserve its candidate for60s and suppress fresh alternatives even while that
candidate was cooling down. This affected first boot and reacquisition.
Preserve the ordinary fitting trial after successful binding and all source,
parent, profile and authentication requirements. W12 selection is unchanged.
The production-owner regression authenticates a first NO_SOURCE exchange,
then verifies immediate fresh-alternative admission with no inherited time.

## 0.2.57 — 2026-11-06

Supervise BLE acquisition separately from the independent LoRa clock. Recent
eligible parent observations with15s of no physically matched corrected-pair
progress request the existing BLE-only bounded rebind and fresh admission.
Retire advisory retry history after actual owner closure; retain operator pins,
admission rate gates, terminal authenticated fences, original drain deadlines
and fault evidence. Startup uses the same supervision. Actual faults retain
their existing watchdog; continuing physical progress never resets on RMS alone.
Bounded capture records expose `ACQUISITION_REBIND` and `ble_rebind` counts.

An expired or unqualified LoRa human HOLD no longer imposes the30s return dwell
on already authorized settled BLE. Fresh qualified LoRa retains that dwell.
Host regressions cover stalled first acquisition, a live PA without map progress,
fresh-pair progress, OFF/fault/absence, pins, relay-only policy and failed drains.
These are software recovery changes; field endurance remains a separate check.

## 0.2.56 — 2026-11-04 (withdrawn local prototype)

Move raw receive probes into a separate bounded diagnostic publication. The
ordinary timing/UI view regains its original layout and status call-frame
footprint. Keep the original runtime stack requirement: .55's actual readback
passed, but its startup watermark failed that gate. The receiver model, capture
guards, receive policy and diagnostic fields are unchanged. Precision remains
unqualified; no failed interval observations are removed.

## 0.2.55 — 2026-11-04 (withdrawn local prototype)

Retain raw SX1262 packet-status bytes and separate HeaderValid/RxDone capture
spans for24,32 and112-byte packets. Status, packet RSSI, signed SNR and signal
RSSI remain distinct. A combined interrupt or dropped edge cannot invent a
second timestamp. These packet-length records require an authenticated original
capture join before timing comparison; they grant no authority and never steer
the estimator. The independent counter, frozen .53 model, RF profile, receive
gain and clock UI remain unchanged. Precision remains unqualified.

## 0.2.54 — 2026-11-04

Preserve the original descriptor timestamp in the bounded timing diagnostic and
hand off the accepted production fine timestamp separately, using exact
capture epoch, sequence, event and channel. Corrected-pair diagnostics now join
the coordinate actually consumed by the clock. No capture acceptance, clock
model, source permission or LoRa parameter changes. Both coordinates remain
visible; descriptor-bin uncertainty is not applied to a different fine endpoint.
The16-row diagnostic stays within its original4KiB limit.

The .53 prospective run retained44 physical pairs and six actual60s trials with
no counter/radio fault or reset. Ordinary next-pair RMS was613ns with three
excursions above1us (maximum1300ns); actual60s RMS was973ns with one2177ns
excursion. Those interval targets remain open. This diagnostic revision is not
a precision qualification or a changed LoRa estimator.

## 0.2.53 — 2026-11-04

Restore the Clock page's segmented digital layout and confine acquisition copy
to the analog area. Expose estimated digital UTC from the first authenticated
pair and actual causal prediction error from pair two. Retain authenticated
boot META/TZ descriptions and a separate unqualified same-context observer
through expired live META, missed pairs and long RF absence. Keep live grants,
precision lock, PPS, admission and qualified reacquisition gates separate.
Long human HOLD freezes rate at300s; its source/error ages are never renewed.
Healthy initial LoRa acquisition and ordinary RF absence no longer reboot away
learned boot information; the armed no-time interval is12minutes while actual
fault watchdogs retain their original120s deadline.

Freeze a LoRa-only two-mode30s/120s development estimator against the complete
native .52 population. Retrospective RMS improved, but interval excursions above
1us remain. Prospective hardware accuracy and convergence are unqualified.
Retain explicit causal prediction mode/age, complete errors and immutable finite
HOLD diagnostics. Separate historical operating faults from physical cleanup
readiness during maintenance, with all original owner/drain/expiry checks.

## 0.2.52 — 2026-11-04

Pair each native LoRa CURRENT count with its coarse health witness inside the
existing bounded capture lock. Keep the sample time through clock publication;
actual availability still checks source freshness and original expiry. A delayed
caller cannot substitute a later timestamp for the hardware sample. Stop, rate,
epoch, wrap, capture, training and original source/HOLD limits remain unchanged.
The CRC diagnostics retain the first helper return or counter failure reason,
raw/coarse pair, preceding pair, epoch and actual availability until reboot.

The first .51 hardware trial received META and three authenticated pairs before
LoRa faulted with generic `-EIO`; no prediction or HOLD population was acquired.
The exact cause of that historical failure is unresolved. Delayed-caller host
reproduction identifies a software race, not proof of its hardware attribution.
Prospective fault, convergence and sub-microsecond testing remain required.

## 0.2.51 — 2026-11-04

Prepare an independent native MCPWM group0 clock for LoRa HeaderValid timing.
The same physical event and engineering endpoint-delay input remain. A pinned,
bounded CURRENT-only channel extends the80MHz hardware counter through wraps;
the existing normalized16MHz estimator coordinate has62.5ns quantization.
The original GPTimer mapping still gates physical admission, including preceding
anchors,20us brackets, two-second expiry and capture-generation checks, but its
phase/frequency no longer steers the delivered LoRa model. BLE remains separate.
Counter stop, rate, wrap ambiguity and lifecycle failures withdraw availability;
the new channel participates in the original owner drain and PM clock lifetime.

Precision labels identify the80MHz/12.5ns physical capture counter. This is not
a delivered-resolution, RF-calibration or UTC-accuracy claim. Estimator training,
one-second phase slew, source grants and finite60s HOLD deadlines are unchanged.
The existing string/character/integer console formats use the pinned Newlib
integer-only scanner, as on W12, to retain the original image ceiling.
Offline checks and prospective exact-device testing remain required; no
sub-microsecond qualification is inferred from the counter change.

## 0.2.50 — 2026-11-04

A guarded `lora hold60` diagnostic requests60s without steering the delivered
LoRa model. RX continues solely to preserve physical validation pairs. The
worker admits only a trained current model whose original physical/META grant
outlasts the experiment and whose reference is at most10s old. The immutable
T0 model and grant remain fixed; new RF pairs cannot extend that held output.
Context, source, capture, OFF and expiry fences withdraw it normally. Results
include request/run state, explicit abort classification, original deadline and
separate actual60s prediction counts/tails. Normal reception never arms a hold.

A bounded0–300s decay kernel preserves the fixed120s estimator model while
avoiding a general-domain exponential dependency in the original1MiB slot.
Analytical remainder and independent libm comparisons bound its numerical
error; this is a computation check, not physical precision qualification.

## 0.2.49 — 2026-11-04

An N30-only phase/rate/damped-acceleration model follows XTAL warmup from
authenticated physical LoRa pairs. The shared raw linear fit remains unchanged
and visible. Original180s training, current META, capture incarnation and120s
physical expiry are additional eligibility fences; gaps and context changes
clear the new model. Delivered phase keeps the existing bounded one-second
slew, with gross discontinuities reacquiring. No BLE/PPS training, fixed bias
adjustment, persistent model or new timing authority is introduced.

Diagnostics distinguish the actual delivered model's next-pair prediction
residual, its last-eight RMS and complete current-context counts/tails from raw
linear fit RMS. A separate60s statistic projects an older delivered model frozen
analytically; intermediate reception continues, so this is not an actual HOLD
or independently measured output/UTC result. Clock and Precision label the
delivered statistic PRED RMS and retain the raw fit in the Precision detail.
Physical precision qualification remains open pending prospective trials.

## 0.2.48 — 2026-11-04

An N30 linker fragment places the unchanged pinned SDK MCPWM software-capture
command in RAM beside the mapping helper. Native build and inspection verify
both ELF sections. The physical0.2.47 trial preserved valid mappings but still
observed7.65–14.4us software brackets while that callee remained in FLASH.
No SDK source, GPIO event, clock coordinate, timing acceptance threshold or
source permission changes; task-context placement is not ISR/cache-safe
qualification of SDK error paths. Physical performance remains a separate check.

## 0.2.47 — 2026-11-04

Place the single-lock LoRa mapping helper in IRAM, with an ELF-section check in
both native build and inspection. The previous FLASH implementation produced
21–22.5us brackets in the physical trial, so the unchanged20us acceptance guard
correctly refused many mappings. Preserve that failed trial separately; software
checks alone did not establish performance. No acceptance threshold, authority,
calibration prior or source expiry is relaxed.

## 0.2.46 — 2026-11-04

LoRa mapping brackets use direct latches of the original20MHz XTAL GPTimer
under its existing driver lock around the same public MCPWM software catch.
The pinned private ABI, running-state/clock-source/resolution checks, original
400-tick acceptance limit and causal map/expiry fences remain. This removes
repeated driver/HAL call overhead from those software brackets; it does not
change the captured radio event, engineering symbol-delay prior or BLE backend.
LoRa diagnostics expose the actual software bracket width separately from the
conservative total capture enclosure. Host counter/peripheral checks remain
separate from physical precision and RF/UTC qualification.

## 0.2.45 — 2026-11-04

Independent LoRa receive intent survives a BLE-owner fault. Explicit all-OFF,
maintenance and power-off still drain it; actual LoRa faults and the original
120-second fault watchdog retain their guards. The radio page identifies BLE
faults separately, shows LoRa training progress, and labels continuous AUTO RX
without a countdown. A paused RC7 capability update may retry controller memory
capacity error0x207 twice at100ms spacing; only an actual successful command
publishes the capability. Persistent or other errors retain the BLE fault path.
This N30-only retry does not change W12/SS3 behavior or source authority.
Eight ordinary observer-line slots replace sixteen, reclaiming12,416 bytes for
controller allocations. Priority CRC frame buffers, record sizes, deadlines
and visible overflow/expiry accounting remain unchanged.

## 0.2.44 — 2026-11-04

Clock and saver displays learn signed TZ metadata from authenticated BLE or
LoRa META and retain the latest known offset in boot-session RAM. Source loss,
lease expiry, BLE parking and input selection do not clear this display
preference. Reboot starts unknown; new authenticated metadata can replace it.
Timing leases, authentication, clock models and UTC diagnostics remain separate.
LoRa dials show the30s pair cadence. The receiver page distinguishes waiting
for META, waiting for a pair and training, with the actual fit span toward180s.
Pair ages are shown only for the current known context. A screensaver wake press is consumed from
its raw edge, so debounce cannot turn its release into page navigation.

The independent LoRa APB80/XTAL20 capture mapping intersects causal preceding
software brackets rather than using one midpoint. Original availability,
two-second expiry, modulo-age and hard continuity guards remain. Host tests
exercise asymmetric brackets and counter wraps; physical sub-microsecond
clock discipline and RF/UTC accuracy still require separate measurement.

## 0.2.43 — 2026-11-04

Enable SX1262 boosted receive gain (`RxGain` register `0x08ac = 0x96`) after
each radio reset, and require matching readback before starting reception.
Previously the driver left the chip at its power-saving gain default. A failed
write/readback retains the existing reset, fault and owner-drain behavior.
The radio remains receive-only on the existing schedule8 PHY. Host peripheral
and authenticated interoperability checks cover boost, reset/re-enable,
TCXO/RF-switch commands and refusal on mismatched readback. Physical sensitivity,
antenna performance and indoor range still require measurement.

## 0.2.42 — 2026-11-03

Precision follows the selected clock's own diagnostics. LoRa now shows its
emitter/root, independent XTAL capture coordinate and mapping enclosure,
internal fit RMS/population, committed rate/phase correction, physical pair age,
committed clock-reference age and training/availability state. META age remains
separate. Old RMS values are hidden when the LoRa model is untrained, stale or
unavailable; no BLE lock or quality is substituted. UTC/RF bounds remain UNKNOWN.
The renderer uses size optimization within the existing1MiB slot. Timing
algorithms, source selection, radio scheduling and calibration are unchanged.

## 0.2.41 — 2026-11-03

Precision shows the actual selected clock source separately from its independent
BLE path/root, RMS and lock duration. Page navigation remains presentation only;
clock selection, the30s recovery dwell, timing models and radio policy are
unchanged.

A too-wide software mapping bracket may now retain the last qualified capture
map only when monotonicity, original counter-rate/gap guards and original
freshness agree. The rejected anchor is never installed; the old map still
expires at its original two-second limit. Hard/ambiguous failures clear it.
Diagnostics distinguish soft bracket refusals from hard map resets. This is an
offline-tested recovery of valid captures, not a new precision qualification.

## 0.2.40 — 2026-11-03

Keep the Precision page root label tied to its independent BLE model when
LoRa supplies the displayed clock. The selected clock header continues to name
the LoRa emitter. Timing models, wire format, calibration and permissions are
unchanged.

## 0.2.39 — 2026-11-03

- Receive the T096 passive wire3/schedule8 fixed922.4MHz SF11/BW500/CR4/8
  profile, with fresh authenticated META context, real SYNC/FOLLOW pairs and
  preserved replay/boot/stream/counter/expiry fences; reject older namespaces.
- Capture hardware HeaderValid separately from RxDone. The independent20MHz
  XTAL map explicitly supplies the shared16MHz coordinate. Use a declared
  unverified99.328ms engineering symbol model; board/RF bias and UTC bounds
  remain unknown. No TC02 calibration is transferred.
- Keep passive AUTO/KEEP ON RX and its independent fit warm during BLE operation.
  After LoRa selection, require30continuous seconds of fresh qualified BLE in
  unchanged scope before replacing the actual displayed clock. Manual OFF,
  independent BLE fitting and receiver-only/no-export authority are preserved.
- Offline host/native/portrait preparation and separately scoped hardware
  observations must be recorded independently; this revision has no automatic
  precision or hardware qualification.

## 0.2.38 — single-button watch menu

- Open the menu from any page at exactly 2000 ms; every earlier release is short,
  including release debounce crossing the threshold. Taps cycle enabled rows;
  a separate 2000 ms hold selects once. Consume the opening hold and return to
  the invoking page on Exit or 5000 ms idle, with no timeout while held.
- Preserve RC-only operation and upstream AUTO/relay-only selection. Add bounded
  Power Off, BLE RX OFF/ON, enrolled LoRa RX OFF/ON and Exit. No GM or LoRa TX
  mode is introduced. Requests stay in the menu with owner acceptance/refusal
  feedback and separate pending/activity/fault states.
- BLE-only OFF parks the BLE owner and retains the fine-clock owner. AUTO
  acquires LoRa immediately without replacing explicit KEEP ON/KEEP OFF intent.
  BLE/RC9 clocks and cached BLE pixels are ineligible while parked; the no-time
  restart timer is disabled. Actual fault/maintenance fences remain. ON requires
  fresh admission and ordinary 180 s AUTO recovery. LoRa overrides stay volatile.
  Timing models, source expiry, authenticated admission and original shutdown
  drain/ownership/wake guards are unchanged.
- Validate raw-button boundaries, all pages, row skipping/wrap, boot/wake,
  cancellation, idle/held behavior, actual owner dispatch and both renderer
  rotations offline. Native previews are synthetic; hardware acceptance and
  independent precision qualification remain separate.

## Build validation — shared stack checker

Keep N30's release sequence independent of W12 when selecting stack-evidence
contracts. N30 0.2.37 retains the common compiler-frame checks and 4 KiB reserve;
its version no longer selects W12-only GNSS, fine-owner or LR2021 evidence.
This tooling correction does not change runtime timing or hardware profiles.

## 0.2.37 — real shutdown instead of OLED blanking

- A four-second button hold on any non-clock page requests deep sleep after
  the original two-second radio/capture drain, OLED worker acknowledgement and
  40 ms stable release. A new button press wakes by rebooting the application.
- Retain Clock's one-shot 1.5-second relay toggle and LoRa's 1.5-second cycle;
  a continued LoRa hold now shuts down at four seconds. Consume wake/release,
  cancel page changes and prevent release debounce from crossing a threshold.
- Retain reviewed OLED VEXT/reset/I2C and SX1262 reset off levels through sleep.
  The display worker stops rendering before those pads change ownership.
- Host checks cover actual input, main action dispatch, fine-owner drain and
  display-stop timeout, plus power API error paths. These are offline checks;
  sleep current, battery lifetime and physical wake remain unmeasured.

## 0.2.36 — ordered dynamic TZ updates

- Keep the independent RC9 control service at212 bytes in both client and
  server callbacks while TZ-enabled RC7 uses216 bytes; test both live owners.

- Follow the T096 0.15.206 amendment on the unchanged coarse wire. Accept
  changed pairs and explicit unknown from the fresh authenticated current
  parent; fence metadata on parent/path replacement.
- Order direct ANN by GM sequence and relay capability by its existing
  admission challenge. Refuse older or same-token conflicting snapshots and
  prevent a delayed JOIN from replacing a later ANN.
- Consume current-parent capability metadata during protected following.
  Increment the publisher's existing challenge when its advertised pair changes.
- Preserve the three-period lease, UTC timing, physical fitting, controller
  drains and calibration. Add actual decoder/owner update and withdrawal tests.

## 0.2.35 — coarse TZ and local clock display

- Consume GM7 v4, direct JOIN v5 and RC capability/control v8 using the selected
  T096 TZ codecs. Historical codecs remain explicit offline entry points.
- Learn the authenticated selected parent's fixed mesh pair; renew its 750 ms
  direct / 300 ms relay presence lease independently of precision fitting.
- Forward the current pair in RC coarse advertisements/admission. Keep timing
  payloads, clock fitting, source permission and per-device calibration unchanged.
- Show local digital/analog time and the current zone label; expire to UTC.
  Preserve UTC on LoRa/RC9 and diagnostics. N30's pixel cache respects TZ expiry.
- Add production-codec/vector, native owner and actual-renderer regressions.
  Offline checks do not establish hardware or UTC/output qualification.

## 0.2.34 — continuous clock through direct GM handoff

- Retain the running local clock during the successor's coarse JOIN. Resume
  phase steering with its learned rate only after a newly authenticated,
  matched physical correction; translate between different GM counter origins.
- Bound actuator reuse to30s after the original physical observation. Reset
  fit points, causal quality and source permissions, and retain gross-step,
  expired-carry, counter and invalid-capture fences. Cold start remains ordinary
  acquisition. W12/SS3 keep their existing behavior.
- Add actual-clock signed phase/rate/continuity and actual-owner JOIN/HOLD
  regressions. Software checks do not establish physical failover precision.

## 0.2.33 — announced GM successor recovery

- Consume authenticated GM7 revision-3 announcements bound to the selected root,
  boot, timing epoch and train. Retain the nominated successor's exact boot.
- Honor terminal withdrawal and the original timed-yield boundary; recognize
  the named successor's next-term announcement. Existing sustained source loss
  also carries the nomination into a bounded three-second recovery preference.
- Retire old source/model/queued samples through the existing owner drain.
  Require a fresh locator, G1 authentication and new physical timing. Preserve
  operator pins, relay-only policy, calibration and admission rate bounds.
- Add short passive control-listening windows between associated PA receptions.
  Offline regressions do not qualify physical handoff latency or precision.

## 0.2.32 — exact PA terminate acknowledgement

- Retire only the exact active PA owner after the pinned SDK returns successful
  HCI termination or confirms the handle is absent. Its queued EDONE remains
  a notification; a stale callback cannot close a replacement capture epoch.
- Preserve actual pending-create cancellation, original drain and BLE50 quiet
  deadlines. SDK errors and late returns remain faults.
- Distinguish terminate SDK error, late return and unclosed owner expiry in the
  existing compact fault-site byte; retain bounded call-start/return traces.
- Native regressions cover delayed/inline notifications, reused handles, SDK
  pool pressure, actual RC9-to-direct recovery and subsequent PA admission.
  No hardware acceptance is implied.

## 0.2.31 — replacement RC7 lineage cache fence

- Consume the shared W12 authenticated RC7 path fence: new root, boot, source
  epoch or publisher path clears obsolete advisory trials and retry scheduling.
- Preserve the current authenticated response/ACL, exact PA drain deadline,
  operator pins and per-device calibration. Unchanged-path renewal remains
  separate. Native regression outcomes establish software behavior only.

## 0.2.30 — fallback transition cache fencing

- Clear old normal-source selection/trial history on authenticated RC9 takeover.
- Fence the prior advisory caches even if a newly authenticated direct root
  arrives after the earlier scope was already withdrawn.
- Reset stale fallback retry scheduling; preserve explicit pins, source/lease
  expiry and real controller drain deadlines. Actual native regressions cover
  stale-history takeover and direct admission from an empty scope.

## 0.2.29 — leader recovery

- Fence expired or changed source state and discard old leader selection caches,
  pending fine associations and queued packets before fresh admission.
- Preserve explicit pins, enrollment, continuous counter and per-device offsets.
- Bound recovery admission credits to one per five seconds; keep authenticated
  deadlines and actual controller drain ownership unchanged.
- Handle exact duplicate incoming ACL notifications idempotently and quarantine
  valid capacity overlaps without granting service or faulting normal reception.
- Offline regressions cover loss boundaries, new-leader admission, pins, repeated
  reset throttling and duplicate/overlapping connections. These do not qualify RF
  failover latency, UTC accuracy or precision.

## 0.2.28 — normal BLE recovery from RC9 fallback

Consume the shared W12 AUTO fallback recovery fix. Bounded passive discovery
and fresh normal admission replace the former six-minute selection lockout.
Failed admissions and root hints retain fallback under its original expiry.
Explicit pins, separate clock models, capture calibration, startup and LoRa
policies remain unchanged. Earlier releases are recorded in Git and the target
history below. Original documentation: MIT; copyright 2026 Jonathan Yantis.

## 2026-10-22 — selected fine-receiver observations

Historical results moved from the target README. The
[research draft](../../papers/ptob-esp32s3-timing-preprint.pdf) and
[selected evidence](../../evidence/s3/2026-10-22-fine/README.md) retain exact
edition, source and measurement identities. These observations do not qualify
later images or every operating window.

| Measurement | Result | Population and limits |
| --- | --- | --- |
| N3-2 internal causal SYNC RMS | **49 ns observed** | Rolling prediction quality; three 49 ns readings among 311 finite readings in 313 status snapshots. |
| N3-2 downstream relative shadow PPS | **166.590 ns RMS** | Full 660 s window: 657 eligible + 3 invalid, zero nominal missing; mean −106.811 ns, maximum absolute error 1591 ns. All tails retained. |
| N3-1 same-correction transfer | **150.954 ns RMS** | Separate short check: 48 eligible + 16 invalid, no sequence gaps; mean +115.167 ns, maximum 362 ns; one terminal unread edge. |

The full N3-2 run used a fixed 50909 ns relay correction. N3-1 used a revised
51016 ns total correction derived from that run, with its own publisher and
direct-root scope. The fresh N3-1 check retained a positive mean: the constant
did not transfer zero mean across boards. No refit was made during that check.
Display RMS, counter resolution and calibrated RF/UTC accuracy are distinct;
the sub-100 ns downstream target remained open. The precision preview uses the
recorded internal 49 ns value with otherwise illustrative inputs.
