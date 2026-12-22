# Multi-master PToB with local GM pairs

Engineering proposal · 15 December 2026 · Copyright © 2026 Jonathan Yantis. MIT.

**Give each piconet its own election. Give each client one clock.** A piconet
here means a PToB service area. Its ACTIVE and HOT must hear each other
directly. Different areas may overlap without merging. An ordinary relay
clock (RC) follows one admitted path. A bridge with enough receive capacity
can combine two independent inputs and publish one explicitly identified
derived clock. Only that bridge needs a second timing engine.

Start with two areas, two grandmaster (GM) pairs, one border RC and one
downstream RC.
Prove selection and recovery on the existing nRF52 first. Prove the blend on
a bridge with two real receive paths before enabling it for clients. Keep the
ordinary 16 Hz transmission rate throughout. No new election service, global
roster, routing flood or second standby timing train is needed.

```text
Area A     GNSS → HOT A ← ACTIVE A ← GNSS
                             \              ┌→ precision clients
                              +→ bridge X ──┤
                             /              └→ RC Y → further coverage trial
Area B     GNSS → HOT B ← ACTIVE B ← GNSS
```

A qualified external PTP ingress can later replace the source in either
area. A single such ingress has no HOT until there is an independently
qualified successor in that area. X is a single point of failure for
receivers that can hear only X. GM redundancy cannot repair a missing bridge.

| What happens in B | What X and Y do |
| --- | --- |
| Both local sources healthy | A and B each serve their own clients. X selects one, or combines both if the bridge passes qualification. Y sees one publisher. |
| B ACTIVE fails | Only B's nominated, armed HOT gets B's fast takeover. A keeps serving. X may already be using A. Any output dependent on lost B expires on its original deadlines. |
| Both B sources fail | X can serve area B as RC1 from A. Y becomes RC2 from A. A device in B hearing only Y can extend as RC3 if eligible. |
| B still has a radio but loses its reference | After withdrawing and draining GM service it can follow A directly as RC1, or follow X as RC2. Its local source must qualify independently to return. |
| Local service returns | Confirm a stable local source, select it under the normal switch guards, authenticate the new path and rebuild timing. No automatic switch on the first beacon. |
| No valid path remains | Stop timing service. A separately permitted local watch may show HOLD or EST. It cannot serve as a root, relay or USB precision source. |

**Keep service area, source and depth separate.** When B loses its pair,
X serves B, the root is A, and the depth is one. A receiver can display
`Area B · via X · RC1 · root A`. Depth counts transmitting RCs from
the actual live root. Each RC recalculates its own depth on admission.

**First build decision.** Put A and B in adjacent physical phases 0 and 1,
X in 2 and Y in 3. Keep the 190-byte precision records and use a 16-bit
area word in control. The first release candidate should demonstrate
two concurrent local pairs and one-source failover. Place precision clients
within range of X. At 16 Hz, another relay can consume most of their
correction-age budget even with perfect delivery. Blending needs a separate
qualification gate. [Radio layout](#2-reuse-the-four-radio-phases) ·
[Wire changes](#3-change-the-context-keep-the-packet-budget) ·
[Blend rules](#5-offer-real-blended-time-at-x) ·
[Test plan](#6-rollout-and-stop-conditions)

## 1. Scope the existing election

Use a small, non-secret sub-ID within the enrolled group and key epoch.
An operator can create an area from locally surveyed free choices or join
an authenticated area seen nearby. Assign its standby to the same area and
radio phase. An RC-only extension can start without a GM and import a
permitted parent until an independent local pair becomes available.
Ordinary receivers discover and select locally by default. Allow a local
area preference and a fallback policy. Keep these choices separate from
[enrollment](security/psk.md), BLE SID, display names and PTP domain numbers.
No mesh, parent or factory ID belongs in a production image as a selection rule.

For the pilot keep choices in RAM. After loss of both GMs, a surviving
area advertisement can guide rediscovery. If nothing identifies the intended
area, require local formation again. For unattended restart, retain a
separately provisioned area preference and pair assignment, rediscover peers
and start with no admission or time grant. Two intentional areas using the
same sub-ID are a configuration error. Reject conflicting GM base assignments
for one ID and require reassignment. A relay importing A into B advertises
A's base without changing B's GM assignment. GMs with the same sub-ID and
base participate in one election, including after a partition.
Do not infer intent from RSSI or invent a new
area just because a peer went silent.

**Apply the area filter before the GM owner changes any state.** Authenticate
first. Only matching area controls can enter the local peer table, update
contact or replay floors, block a cold start, nominate HOT, trigger a merge
or authorize YIELD/WITHDRAW. Cover self-ACTIVE ROLE and advancing direct
timing headers as well as ANN. Bind direct liveness to the selected local
identity, boot and authenticated area context. A foreign GM may inform radio
occupancy or RC selection. It cannot keep a missing local GM alive.

Within an area retain [GM7 lineage and handoff](t096/gm7-implementation.md).
Keep birth, founder, term, identity, boot, source, capture and train fences.
A same-area split resolves by the existing lineage order first. An older
foreign area has no vote. A partition can produce two ACTIVES in one area.
No broadcast-only pair can promise exclusivity while isolated. A bridge
observing the split must count that area at most once, reject its disputed
input for blending and wait for convergence or use a healthy other area.

### Priority without a new election algorithm

Expose three local settings mapped to the existing authenticated
`priority1` byte. Proposed values follow the lower-wins convention also
used by [linuxptp](https://www.linuxptp.org/documentation/ptp4l/).

| Setting | Value | Behavior among eligible local GMs |
| --- | ---: | --- |
| Preferred | 64 | Wins a cold comparison. On return it must shadow, become confirmed HOT and earn a controlled YIELD. |
| Normal | 128 | Default. Existing quality fields and deterministic identity/boot tie-breaks decide a cold tie. A tie does not evict a healthy incumbent. |
| Last resort | 224 | Can be the only HOT. May start positive service only when no better local GM is available. |

The [owner](../firmware/t096/protocol/gm7_owner.c) already ranks candidates,
retains a stable nominee and can yield to a better confirmed HOT. Preserve
the 10 s nominee upgrade dwell, 30 s continuous better-HOT and 30 s incumbent
conditions, immutable 750 ms handoff and actual stop before start. Remove
the [slow LoRa transmitter override](../firmware/t096/src/gm7_service.c)
from priority calculation in the new mode. Radio configuration must not
silently elect a GM. Keep the old behavior explicit for the legacy profile.

**A low ranking alone cannot enforce last resort.** Let the incumbent
nominate a last-resort HOT if no better standby is ready. Forbid elective
YIELD from a healthy higher-priority GM to a last-resort HOT. Recheck at
reservation and first positive transmission. An advancing, current,
eligible and capable better local contender blocks last-resort promotion
even on the HOT path. Exclude the failed or terminal predecessor. Reject
stale, ambiguous, unqualified and replayed contenders. Cancel a blocked
reservation, release the fast path and let the better candidate use its own
legal election path. This may cost the fast recovery target. If only last
resorts remain, rank them normally. A returning better GM recovers through
guarded handoff. Never tear down a serving clock on a mere preference hint.

“Available” is local to the election. A healthy GM in A must not suppress
B's elected pair. If the extension should consume A whenever A is usable,
give its border RC a **parent-first** policy. The RC's choice and the
local GM's right to transmit are separate. A lone GM hearing a remote
advertisement cannot establish usable service at X.

Keep the [actual source dwell](../firmware/t096/protocol/gm7_owner.h)
of 60 s initially and the existing conditional 15 s requalification only
when prior qualification survives the source guards. Ordinary election needs
30 s quiet plus up to 500 ms backoff. Only armed HOT uses the 2.5 s silence
trigger and 3 s first-G1 target. These are GM policy times. They exclude
client discovery, admission, fit and lock. Never stretch a source grant to
cover them.

## 2. Reuse the four radio phases

Keep the [RC7 logical path rules](../protocol/rc7-depth/README.md). The root
is always **logical** zero. Give each area a **physical** base in 0…3.
An RC inherits the base of its actual root, even when serving another area.

```text
physical phase = (root base + logical slot) mod 4
nominal offset = physical phase × 15.625 ms within 62.5 ms
```

**Choose adjacent GM phases for the two-area pilot.** The same bridge and
child positions work from either root. Parentheses show the logical slot.

| Selected path | Phase 0 · 0 ms | Phase 1 · 15.625 ms | Phase 2 · 31.25 ms | Phase 3 · 46.875 ms |
| --- | --- | --- | --- | --- |
| A → X → Y | A GM (0) | B GM (0) | X RC1 (2) | Y RC2 (3) |
| B → X → Y | A GM (0) | B GM (0) | X RC1 (1) | Y RC2 (2) |
| B pair absent | A GM (0) | Free for B's return | X RC1 (2) | Y RC2 (3) |
| B hardware relays A directly | A GM (0) | B RC1 (1) | X RC2 (2) | Y RC3 (3) |

The last row covers X outside A's range, with B still able to hear A. Keep the
shorter working route if X can hear A directly. If B instead follows X,
reject B as X's parent. B must find a free legal phase before transmitting.
The same nominal positions still require a new train and admission when the
path changes. Never send a correction for a capture from the old path.

[Exhaustive enumeration](../tools/mesh_phase_check.c) gives four shared
layouts among 12 choices of two unordered roots and two ordered relays.
All four use adjacent roots. Opposite roots require at least one move.
Three roots leave one physical phase, legal for a new RC1 from two of the
three possible anchors. A further transmitter then needs spatial reuse.
No number of sub-IDs adds airtime.

Use the [existing survey](../firmware/t096/src/rc_slots.c), translated into
physical positions across all observed roots and relays. Choose the base
once at formation, preferably adjacent to an existing root, and give HOT the
same base. Protect a known neighbor's return position during ordinary
fallback where feasible. Prefer fixed positions valid from both parents.
Never choose an occupied mandatory RX or TX window just because its RSSI is
weak. A hidden transmitter can still collide. On a persistent conflict,
report it, use a surviving path or remain receive-only. Reassign one base
under local control with a drained restart. Avoid autonomous retuning loops.

Move the GM's [start target](../firmware/t096/src/gm7_service.c) **and**
[captured phase error reference](../firmware/t096/src/radio_service.c) together.
Otherwise drift correction steers the train back toward zero. Preserve the
ADDRESS reference correction. RCs still use the [matched physical parent
capture](../firmware/t096/src/rc_dynamic_service.c), the full reservation,
late-start rejection and bounded drift correction. Never shift UTC, the signed
origin frame or a correction timestamp to place a packet.

### How far the timing can travel

Check correction freshness separately. Assume next-beat
follow-ups on every link, zero processing delay, no packet loss and ideal
placement. At X's TX the previous A original is already one beat plus two
phases old. B's is one beat plus one phase old. Charge the older age.

| Event on the A/B → X → Y path | Oldest contribution |
| --- | ---: |
| X transmits at phase 2 | 62.5 + 31.25 = 93.75 ms |
| A direct client of X, including Y, receives X's follow-up | 156.25 ms |
| Y transmits at phase 3 | 171.875 ms |
| A client of Y receives Y's follow-up | 234.375 ms |

Under the ordinary [T096 250 ms limit](../firmware/t096/include/rc_boundary.h),
X's client can remain below the limit through the next 62.5 ms update.
Y's client has only 15.625 ms left, one quarter of the interval. This
calculation models age alone. Actual availability is unmeasured. A missed
beat can cost another 62.5 ms. Use Y's own qualified output where practical.
If continuous precision is required beyond Y, put a local GM pair there or
shorten the path. Test faster follow-ups separately. The [isolated 32 Hz
experiment](t096/build.md#isolated-rc-relay-cadence-test) changes the phase
grid. Do not erase inherited age or extend the deadline to make the route fit.

### Reserve management time as well as precision time

Moving only the precision trains leaves both GMs announcing at the same
38 ms offset. The current 43 ms diagnostic window can also overlap the
46.875 ms phase. Test this simple replacement calendar in the scoped profile.
Keep the [250 ms scheduler](../firmware/t096/protocol/gm7_schedule.c) and
its existing job owners. For base `r`, reserve opportunities at

```text
r × 62,500 + j × 15,625 + 5,812 microseconds within 250,000 microseconds
j = 0   ACTIVE primary, including immutable handoff or withdrawal
j = 1   ACTIVE discovery copy or diagnostic
j = 2   standby STATUS
j = 3   standby diagnostic
```

Use only due jobs. Keep STATUS at about one per 2 s with its bounded jitter.
For the pair pilot there is one standby. Before allowing more, test spreading
their STATUS opportunities across the eight frames using the existing hash.
Update the scheduler's discovery-copy offset check for the new 15,625 µs
delta. Retain byte-identical copies, original deadlines, source checks,
250 ms negative-copy spacing and timely cancellation. Recheck takeover,
scanning, controller preparation, ACK-free discovery and ACL renewals across
the entire calendar including wrap. Keep phase acquisition independent of
a coarse arrival timestamp.

With ±3 ms reserved around every precision center, 4 ms control windows and
±250 µs STATUS jitter, the nominal minimum gap is **2,562 µs**. Two independent
±2 ms placement errors can consume 4,000 µs. The existing HOT readiness
threshold therefore cannot clear a multi-input schedule. The ±3 ms is a
screening assumption. Actual RC placement can be wider. Before simultaneous
operation, project the measured RX/TX and full prepare, drift, uncertainty
and release intervals onto one local counter. Require positive clearance
through the next check, including across wrap. Shed optional diagnostics
first, then the extra input or TX. Keep a single valid path where possible.
Unknown or overlapping intervals cannot authorize combined service. For
example, two 1 ms error allowances leave only 562 µs for any additional
unmodeled cost. Test that margin before increasing load.

## 3. Change the context, keep the packet budget

Use **one 16-bit word** in the scoped profile. Proposed bits 15…4 are a
group-local sub-ID (1…4095), 3…2 are the root base (0…3), and 1…0 identify
GNSS, external PTP, derived time or reserved, in that order. Encode the word
most significant byte first in every codec. Full authenticated source
and path identities remain mandatory.

| Surface | Candidate change | Bytes on wire |
| --- | --- | ---: |
| [GM7 management](../firmware/t096/protocol/gm7_codec.c) | Use body bytes 10–11 in every kind including ROLE. A standby advertises its own source kind. Match election on group, key epoch and area, validate the shared base separately. | ANN/STATUS/WITHDRAW stay 186 including AD framing |
| [Serving GM hint](../firmware/t096/protocol/role_announcement.c) | Use GS bytes 97–98. Keep 99 zero. Version the connectable G1 locator discriminator too. Correlate address and ID with fresh authenticated serving evidence. | GS stays 116 |
| [Direct admission](../firmware/t096/protocol/group_join.c) | Echo the selected word in all JOIN legs before the tag. Bind nonces, root, boot, epoch and train as today. Refuse a mismatch or insufficient MTU. | 168 → 170 |
| [Relay discovery and admission](../firmware/t096/protocol/rc_dynamic.c) | Use bytes 26–27 of each occupied 28-byte node. Node zero names the origin area. Other nodes name their service area and repeat the base and kind of the origin. Unused nodes stay zero. | 148 locator, 216 connected |
| [Direct timing](../firmware/t096/protocol/group_precision.c) and [RC timing](../firmware/t096/protocol/rc_dynamic.h) | Keep placements, two correction positions and tag sizes. Authenticate the root word as additional input to origin and packet MACs. Bind all node words in the path MAC. | 190 each |

These are **new revisions and MAC domains**. Today's GM, GS and relay
node decoders require zeros in the proposed fields. Assign new discriminators,
update exact-length filters and generate positive and cross-version
rejection vectors first.
Leave [coarse TZ](../protocol/time-zone-v1/README.md), old profiles and
their vectors intact. Propagate the selected source's TZ on its own lease.
Use unknown/UTC if a blend lacks a single agreed zone.

No extra per-beat payload is available for an ancestry list. The T096
[controller limit](../firmware/t096/prj.conf) is 191 bytes. Extend the
existing connected path exchange for optional provenance. A deep locator
is a hint with a digest. Validate the full path under the same ACL before
READY. A bare locator, STATUS, PENDING or repeated sequence never grants
time. GM-to-GM shadowing keeps its broadcast path, bound to fresh authenticated
local control and actual direct timing. RCs still need nonce-bound admission.

A group MAC proves possession of the shared key. It cannot distinguish a
malicious member impersonating another. The rules below assume cooperating
enrolled equipment. Retain first-contact replay limits, boot quarantine and
terminal floors. Do not present this design as protection against a faulty
majority or a compromised group.

## 4. Switch parents without extending authority

1. **Discover.** Reuse the [eight candidate rows](../firmware/t096/src/rc_dynamic_service.c)
   and [delivery history](../firmware/t096/include/rc_stream_quality.h).
   Filter by profile, local restrictions, rooted path, current serving
   evidence and legal phase. Trial the local area first, then any permitted
   parent area. For parent-first reverse those two preferences. Within
   either set favor sustained usable time, delivery, shorter paths and
   then signal strength. GM election priority never weights clock samples.
2. **Stay or switch.** Keep viable service through ordinary renewals.
   Use the [mobile handoff guards](../firmware/t096/include/rc_gm_failover.h)
   for opportunistic return, including sustained observations, link margin
   and cooldown. Honor original retry budgets. Evaluate local successor
   and foreign fallback hints during loss. Do not wait out a HOT timer
   with expired output or evict a good parent for an untested beacon.
3. **Fence.** On loss of permission, stop new timed replies, corrections and
   USB publication immediately. A live train with zero corrections grants
   no time. For a change of area, base, kind, root, parent, boot, timing epoch,
   path, train or capture domain, close the old owner within its existing
   deadline. Clear pending pairs, fits, time maps and path-bound metadata.
   Preserve replay floors, outstanding negative deadlines and retry history.
   A failed drain leaves TX off.
4. **Admit and settle.** Authenticate the exact new path. Reject self or a
   repeated device anywhere, a repeated area after leaving it, and a fifth
   relay. Consecutive relays in one area are legal. Own depth is parent
   publisher depth plus one. RC4 can feed a leaf. Keep the original source
   envelope through [GM-to-RC translation](../firmware/t096/src/rc_dynamic_transport.inc).
   Each relay adds actual residence age and captures its own TX. No renewal
   restarts source age. Enforce permission, matched correction, fit, lock,
   stream settlement, age and slot clearance at use. T096 currently requires
   eight one-second samples averaging at least 90% usable time for service.
5. **Resume.** Start a new scoped train with no historical corrections.
   A new child must admit it afresh. Same-path renewal may keep the existing
   slot and valid fit without restarting any clock. Only compare deadlines
   after conservative conversion to a common monotonic coordinate.

Use a dedicated X in the first trial. For GM-capable devices add automatic
fallback later via the [GM/RC dispatcher](../firmware/t096/src/rc_profile_service.c).
Disarm and finish GM withdrawal before entering RC. Never demote a healthy
armed HOT just to find another parent. Continue independent reference
observation where supported. When it recovers, drain RC before re-entering
GM discovery, qualification and ordinary election. Never promote a relayed
map to an independent reference. That change can interrupt the only bridge.
Keep DC separate and leave LoRa, local HOLD and display estimates outside
GM election and blended timing.

## 5. Offer real blended time at X

The ordinary [T096](../firmware/t096/prj.conf) and [M-HAT](../firmware/mhat/prj.conf) each configure
**one** periodic advertising receive sync. Four ACL connections on T096
do not provide four periodic streams. One receiver, rate fit and clock
occupy 3,816 + 272 + 296 = **4,384 bytes** in the Cortex-M4 structure
probe. Two extra copies would cost 8,768 bytes before radio buffers,
admission and scheduling. This is a layout estimate with ARM GCC 12.2,
separate from the current [build lock and linked resource checks](t096/build.md).

| Client or bridge | Required work |
| --- | --- |
| Ordinary T096 or HT1 | One live sync, one matcher, one fit and one output. Add compact area hints to existing rows, one selected context and a four-bit occupancy mask. Target ≤128 bytes extra static data for selection, subject to the actual link. |
| W12, N30, CoreS3-SE, T-Watch, StickS3 and M-HAT | Port admission and decoding by supported target. A leaf consumes one train. Retain client-only modes and estimated-TX limits. Test StickS3 separately. |
| Two-input X | First qualify two receivers on a common capture clock, or hardware-cross-timestamp their counters with a measured error and expiry. One output owner schedules TX. A single controller qualifies only after demonstrating two concurrent periodic syncs plus TX and renewals. |
| Three-input X | Same bounded interface with a third admitted map, independent matcher and measured airtime. No new per-client sampling requirement. |
| USB, PPS and host clients | Pass source change, expiry, provenance and unknown quality through the output adapter. Withhold derived service on any interface unable to express its semantics. |

Inspect RAM, flash, stacks, controller queues and CPU deadlines on every
affected build. Keep the 1,024-byte free RAM floor and USB, fault and
controller reserves. Do not fund a second fitter by shrinking capture
histories. Never time-slice the only precision receiver between GMs and
call the stale results concurrent.

For the first shadow prototype, put two existing RC receivers at X. Let
one keep its ordinary downstream train. Capture a common physical edge on
both counters and associate successive edge numbers, maps and deadlines
offline. Vary the alignment and drop edges deliberately. For live use the
second receiver would pass its authenticated map and original expiry to
the output owner over a trusted local link. Message arrival cannot timestamp
an edge. Reject a missing, stale or ambiguous counter association. This
separates the estimator experiment from new controller concurrency work.

### One decision per output update

Follow the general [chrony selection and combination principle](https://chrony-project.org/doc/4.6/chrony.conf.html#combinelimit).
Keep a primary for continuity and compare other clocks before allowing
them to contribute. The following is a proposed, deliberately small
estimator for shadow testing.

1. Independently admit, fit and qualify each path. Project immutable maps
   to the **same hardware tick**, convert each to the same full UTC epoch,
   and compare phase and rate using only past evidence. Never average BLE
   arrival times, raw ticks, display offsets or fractional seconds alone.
2. Count one contribution per independent source. Reject duplicates from
   the same root, HOT pair, shared PTP grandmaster or known common feed.
   Distinct sub-IDs cannot prove independence. Suppress unknown ancestry,
   shared relay paths, self-dependence and nested blends. Different GNSS
   receivers can still share a common bias.
3. Predeclare phase and rate limits from separate calibration and the
   intended client budget. Include capture, path bias, projection age,
   slew and cross-counter errors. Verify agreement over a sustained window
   of fresh pairs, then recheck at every output. Without validated limits
   run in shadow only. Low residual RMS gives no absolute UTC bound.
4. With two agreeing inputs target `A + (B − A)/2` at the common tick and
   use the mean rate. With three agreeing inputs use the median
   phase and median rate. If exactly one independent pair agrees, quarantine
   the outlier and requalify the pair. A chain where A agrees with B and
   B agrees with C but A disagrees with C is ambiguous. With two conflicting
   inputs or ambiguous evidence, stop the blend. Permit ordinary single-source
   service only if a separately established authority policy resolves the
   conflict. Otherwise withhold time. A missing input is different from
   observed disagreement. Keep the conflict latched across simple timeouts.
   Clear it on sustained renewed agreement or an independently verified
   resolution of the bad source.
5. Use checked, centered arithmetic and the [causal clock discipline](../firmware/t096/src/rc_boundary.c).
   Slew small differences. A discontinuity outside the existing 1 µs
   continuity gate fences output and requires reacquisition. A contributor
   change always retires the old composite, even if the phase difference
   is zero. Keep an uncontaminated single-source map for fallback.
6. At commit and actual TX, use the **earliest** contributor deadline
   across original source, admission, map, capture association and correction
   age. Charge the **oldest** accumulated input age plus bridge residence.
   A stale input cannot acquire life from the fresh one. Discard pending
   corrections when their authorizing set expires. Preserve UNKNOWN if
   any required bound is unknown. Otherwise cover each input's bound plus
   its distance to the output and all new transfer and slew errors.

For example, at a shared tick A predicts +80 ns and B +120 ns relative
to the same second. If both pass the gates, the midpoint target is +100 ns.
If their remaining permissions are 40 and 180 ms, the derived map has at
most 40 ms, possibly less. That is too short for a new 62.5 ms follow-up.
Skip that original unless advancing evidence first establishes enough
remaining time. A 1 s error can look perfect on a PPS phase plot and must
fail the full-time comparison.

### What the downstream receiver authenticates

A [current RC7 packet](../firmware/t096/protocol/rc_dynamic.c) names one
root and one attested path. **Never put an average under A's or B's proof.**
Use a separate derived profile with a bridge-issued, group-authenticated
envelope. X stays an RC. It never sends a GM announcement or wins an
election from the blend.

Start with two directly received GMs. During connected admission supply a
bounded, canonical list of contributors, their area words, full root and
path identities, boots, epochs, trains, reference origins, RF anchor and
algorithm revision. Bind its digest to READY, the downstream path and every
derived packet MAC. Use X's identity, boot and derived epoch for the output
envelope. The selected input anchors RF placement only. Keep the 190-byte
timing layout as a design target. The digest authenticates the bridge's
statement. It does not independently prove each upstream measurement.

Forward that descriptor unchanged through derived-aware RCs, appending the
downstream path. Reject a node appearing in any upstream branch. X counts
as RC1 with direct inputs. For relayed inputs later require full disjoint
ancestry, depth `1 + max(input depths)` and legal placement for every
receive window. Refuse overflow or a missing branch. Change of contributor
set, anchor, scope or mode requires a new epoch, train and downstream
admission. Ordinary advancing grants within one set update only the
intersection of still-valid permissions. A minimal leaf can stream-check the
bounded descriptor at admission and retain the digest. A forwarding RC
must retain enough to supply and validate it.

### PTP ingress

Let the wired PTP domain choose its GM. One ingress adapter represents that
reference locally. Require a fresh hardware association between its PHC
and the BLE capture clock. Bind domain, grandmaster identity, timescale,
valid current UTC offset, leap state, measured transfer uncertainty and
expiry. A PTP GM change, step, stale mapping or ambiguous leap fences service.
See [linuxptp time scales](https://www.linuxptp.org/documentation/phc2sys/).
Never use a fixed TAI offset in production. Keep the adapter input-only
on the originating path. Prohibit feeding PToB time back into any upstream
clock or domain, including indirectly through a host servo.

The [Pi forward gateway](pi5/clock-chain.md) and a receive-only
[M-HAT](../firmware/mhat/README.md) do not establish
live PTP-to-BLE service. Qualify [reverse ingress](pi5/bridge-work.md)
separately. A bridge can carry PTP time as an ordinary selected source
before enabling a PTP/GNSS blend.

## 6. Rollout and stop conditions

**Baseline gate.** Cover both orders of signed and physical expiry before
altering failover. In the working tree the [recovery fixture](../firmware/t096/tests/gm7_pt_recovery_test.c)
ends its 900-packet stream with physical expiry 74 ms before data expiry.
Case 29 expects the reverse, and case 31 tries renewal after the physical
window. Both fail. The [host runner](../firmware/t096/tools/gm7_pt_recovery_tests.py)
stops at 29. Run its generated `radio 31` separately. In an isolated
904-packet variant both assertions passed. This is sensitive to the ending
beat. Keep the 900-packet case, add the other deadline order and equality,
and require the earlier deadline to win. A valid grant without a current
physical map cannot restore output.

Build in this order. Each stage has a useful result even if the next one fails.

| Stage | Deliverable | Test that decides progression |
| --- | --- | --- |
| 1 | Local priority on one existing GM7 pair. No wire change. | Preferred arrives late, loses PPS and returns. Last resort alone starts. Inject a better qualified contender during HOT reservation. Verify every path obeys the policy and no LoRa setting changes the result. |
| 2 | Two independent scoped pairs, switching X and Y, one leaf. | Partition and reunite each pair, then overlap both. Lose ANN alone, lose all of B, restore B, reboot a GM, repeat during renewal and with a full peer table. Verify X and Y retain the actual ancestry and A never merges with B. |
| 3 | Derived time in shadow on a two-input X. | Test shared ancestry, ±1 s faults, slowly drifting bias, stale captures, asymmetric loss and phase crossings. Compare each single input and the blend on the same unseen observations. No derived transmission. |
| 4 | Opt-in derived output, then external PTP, relayed inputs and a third source as separate gates. | Demonstrate dependency expiry at a leaf and a forwarding RC, no feedback, no hidden clock step and an improvement over the best single path under a predeclared client budget. Otherwise ship selection only. |

**Mixed versions.** Keep legacy operation selectable as a complete profile.
Upgrade an isolated cohort including both GMs, bridge and clients together.
Unknown versions, wrong scopes and downgrade attempts fail closed. An old
GM that cannot hear the new election may still transmit, so separate the
radio trials. Roll back by draining the whole cohort, restoring the former
profile and admitting afresh. Never translate a composite into a legacy GM.

**Acceptance.** Require zero outputs after expiry, unauthorized starts,
loop admissions, cross-scope corrections, hidden steps and simultaneous
owners on one device. Measure actual same-area split duration, time to one
ACTIVE, HOT readiness, last valid output to first valid output per client,
usable-time fraction, outage tails, lease failures, matched pairs per
opportunity and capture drops. Retain every failed setup and zero-delivery
interval. Exercise cold boot, at least two lease renewals, control loss,
hidden nodes and sustained interference at each placement. Record CPU,
queue and stack high-water marks alongside RF captures. Log the area,
origin, ACTIVE/HOT confirmation, parent, depth, logical and physical phase,
input ages, disagreement, mode, earliest expiry and reason for each switch.

The [December relay trials](w12/long-timing-chains.md) explain why. One
adverse acquisition accepted zero RC3 corrections in ten minutes. A
separate adverse run had valid BLE in only 15/49 RC3 and 14/49 RC4 polls.
Two of six attempts never reached a measurement window. Those results
motivate keeping the first path short. They cannot predict this new profile.

Freeze the application limits for maximum outage, worst phase step, availability,
RMS, absolute P99 and maximum before trials. Compare against the same
single-root placements and workload. Score all scheduled opportunities as
well as the common valid subset. Use independent physical edge observations
for accuracy claims. A model, a local PLL reading and mutually agreeing GMs
cannot establish absolute UTC or delivered output accuracy.

### Reproduce the layout check

From the repository root, with a C11 compiler and no enrollment, run

```sh
out=$(mktemp -d)
cc -std=c11 -Wall -Wextra -Werror tools/mesh_phase_check.c -o "$out/check"
"$out/check"
```

The check uses the current RC7 phase predicates, enumerates the two-root
layouts and three-root anchors, computes ideal inherited age and screens
the proposed cyclic control windows. It reports structure sizes for the
compiling ABI. It tests no BLE controller, admission exchange, simultaneous
capture, blend or physical clock.
For the existing owner and receiver baselines use the [GM7 host tests](t096/gm7-implementation.md)
and [T096 build guide](t096/build.md). The scoped codecs, calendar and
derived service remain proposed work.
