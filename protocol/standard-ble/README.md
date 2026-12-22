# PToB v1.0RC1 · Standard BLE

RC1 is the first release candidate for protocol 1.0. The protocol version
remains 1.0 until the wire format changes. Each target versions its firmware
independently. Firmware updates that preserve the wire format keep the
same protocol version.

Implementation contract for firmware `a9375a0f`. [Wire Draft 2](../../papers/ptob-1-standard-ble-proposal.pdf)
describes the byte layouts and authentication inputs at its own reference
revision. This contract defines what peers must agree on for interoperability.
Hardware acceptance and the final freeze remain open.

## Identify the service

The profile selects **16 Hz, LE 1M transmission, SID 12 periodic advertising**
and the **radio ADDRESS event**. The frame is 62.5 ms. Reserve position zero
for the root. Relay phase targets are 15.625, 31.250 and 46.875 ms.
A missed preparation advances by whole frames. Preserve physical event and
train identity across reassembly.

| Exchange | Required encoding | Bytes |
| --- | --- | ---: |
| Root timing | GR3 revision 3 | 190 |
| Relay timing | RC7 revision 7, profile 5 | 190 |
| GM control | G7V4 ANN, STATUS or WITHDRAW, with YIELD as an ANN flag | 186 framed |
| Optional GM observations | G7V4 ROLE or GNSS | 172 or 160 framed |
| Direct client admission | JOIN5 over GATT | 168 |
| Relay locator | RQ8 or RQ9 capability, profile 5 | 148 |
| Connected relay exchange | Matching RQ capability, request or response | 216 |

Lengths are codec records. On SID 13 the [Nordic relay](../../firmware/t096/src/rc_dynamic_transport.inc)
advertises **185 bytes**. Flags take 3 bytes, the service UUID structure 18,
the manufacturer structure 150 including its length and type plus the complete
148-byte locator, and the M1 structure 14. M1 carries a little-endian
64-bit group ID. Use it only to select a candidate authentication context
for that report. Never grant service from a hint. Negotiate an ATT MTU of
at least **226** for Nordic group control (223-byte maximum plus 3).
Check the live connection before exchanging complete records.

Choose by **publisher depth**. RC1 and RC2 use RQ8 with a three-node path
and `RC7PATHS`. RC3 and RC4 use RQ9 with a five-node path and `RC7PATH4`.
The deep locator projects the root and publisher. Check its digest against
the full connected path before admission. Reject loops, invalid phases,
unsupported depths and noncanonical padding. A leaf adds no publisher.
See [depth and path encoding](../rc7-depth/README.md) and
[authenticated time-zone fields](../time-zone-v1/README.md).

## Establish authority

- Discover a local mesh independently of stored credentials and display names.
  Verify exact length, version, kind, reserved fields, group and key epoch,
  authentication domain and tag, peer and boot, sequence and freshness.
  A shared key proves group membership only. First-contact replay and
  compromise recovery remain limitations of this design.
- A GM follows the selected broadcast without client JOIN. Only a qualified
  ACTIVE GM originates mesh time. The Nordic reference requires 60 s of
  continuous GNSS/PPS qualification and 30 s quiet plus up to 500 ms backoff.
  Preserve the [37-channel survey](../../firmware/t096/include/gm7_channel_survey.h)
  alongside acquisition. Each half takes 30–120 s according to coverage.
  Missing readings never count as quiet. Defer the first local reservation
  until completion. Cancel for an incumbent and keep handoff independent.
- A fast successor needs a current HOT designation, independent source,
  same-scope shadow readiness and phase enclosure within 2 ms. Silence
  starts from the last advancing selected contact. The 2.5 s trigger and
  3 s first-completed-root-transmission target refer to that contact.
  Explicit YIELD instead fixes stop-before-start at the original sample
  plus 750 ms. Copies cannot move it. Withdraw on source fault. Without
  usable HOT, return to ordinary election. Preserve mesh birth and founder
  on succession and advance the term. See the [owner](../../firmware/t096/protocol/gm7_owner.c).
- Clients need fresh authenticated admission on changed context. Bind the
  peer, boot, challenge, path and publication floor as applicable. Reject
  stale replies. PENDING permits no timing. A valid demand can start an
  idle relay. Require fresh usable source evidence before serving.

## Keep deadlines independent

Pair each original capture with its matching correction once. Activate a
map only when processing completes. A boundary clock timestamps its own
transmission using the map effective at that event. Preserve original root
identity, boot, epoch, issuance, expiry and uncertainty. Never train from
a coarse admission anchor or backdate a correction.

The Nordic reference limits a source envelope to 1.65 s and a lease to
360 s. For the [dynamic RC service](../../firmware/t096/src/rc_dynamic_service.c),
expire local fit at **500 ms below RC2 and 750 ms at RC2–RC4** since the
last accepted discipline update. Use the extending relay’s own depth or,
for a leaf, its publisher’s depth. Enforce correction age, source expiry,
quality and admission independently. Renewal cannot extend a stale map.
Withdraw affected service on invalidation. Displayed HOLD carries no
forwarding authority. Keep unknown error bounds explicit.

## Scope and compatibility

| Candidate image | Role in the review | Maximum received relay depth |
| --- | --- | ---: |
| T096 and HT1 common | GM or RC, including on-demand relay | 4 |
| CoreS3-SE and W12 Standard BLE | Receiver | 4 |
| N30 Standard BLE | Experimental receiver | 4 |
| StickS3 Standard BLE | Receiver, reject deep admission | 2 |

N30 stays in the offline test matrix for compatibility coverage. Its
hardware qualification is tracked separately from 1.0 release acceptance.
Failures in code shared with other targets still require review.

The [six-image matrix](../../tools/check_v1_candidate.py) excludes estimated
transmission, SID 15, RC9 bridging, LoRa, host outputs and absolute accuracy.
RQ9 is a relay admission revision. Exclude retired lab codecs, selectors
and fallback paths from production images. Keep historical vectors for
negative tests. Packet revision numbers identify formats within this profile.

For 1.1, preserve 1.0 encodings, lengths, authenticated inputs, expiry
semantics and established exchanges. Put extended diagnostics in separately
identified, bounded records that older receivers can ignore. An authenticated
self-ACTIVE ROLE can guide listening and liveness. Observations cannot grant
a map, admission or HOT authority. A different beat rate or timing encoding
needs a distinct shared profile with its own scheduling, capture, deadline
and interoperability tests. Never infer a new profile from packet length.

Run the [offline checks](../../tools/README.md#standard-ble-candidate) with
`--matrix all`. For each claimed direction and role, record three fresh
admissions, 1,800 s of continuous service and three controlled loss/rejoin
trials. Retain all failures and missing observations. Require enforced
expiry and zero crashes, unexpected resets, unauthorized publications or
unplanned steady-state expiries. Report polling gaps. Test selector rebind,
RF loss, succession and calibrated output independently.

Copyright (c) 2026 Jonathan Yantis. MIT.
