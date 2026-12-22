# HV4 GM7 BLE phase against two HT1 PPS references

On 16 December 2026 a single HV4-1 boot served both HT1s directly.
The +4,090 ns GM residual moved the published correction by an average
+63.98 ns relative to replaying +4,026 ns on 30,946 controller observations
across the longer capture. That comparison checks the correction on the
wire. It does not measure an improvement in RF timing.

## Fixed 1,800-second observation window

| Population | Seconds | Coverage | Median ns | RMS ns | Absolute P95 / P99 ns | Worst absolute ns |
| --- | ---: | ---: | ---: | ---: | ---: | ---: |
| HT1-1 | 972 | 54.0% | +2.5 | 71.9 | 125 / 261 | 313 |
| HT1-2 | 1,718 | 95.4% | −37.5 | 54.9 | 103 / 127 | 165 |
| Paired midpoint | 921 | 51.2% | −21 | 52.8 | 100.5 / 128 | 153.5 |
| HT1-1 minus HT1-2 | 921 | 51.2% | +36 | 82.1 | 170 / 288 | 341 |

HT1-1 repeatedly lost GNSS and its USB capture ended early. The six
five-minute blocks yielded 292, 154, 191, 227, 57 and 0 pairs. HT1-1 RMS
reached 168.9 ns in the fifth block. A single offset cannot explain the
receiver disagreement. No receiver or transmitter reboot was used to improve
coverage during the window.

The [derived CSV](phase.csv) begins at the first whole second after both
status streams started. A blank means no admissible observation. Positive
phase means the receiver's delivered BLE clock read ahead of the GNSS second
at its own PPS edge. Both used BLE_LOCAL_HOLD with a +10,543 ns receiver
correction. The [selection code](../../../firmware/hv4/tools/paired_shadow.py)
requires direct root and boot, associated non-held whole-second PPS with
a fix, a valid advancing map no older than 250 ms and matching BLE mode,
epochs and train for pairs. No interpolation or phase clipping was used.

Over the **full captures**, including edges outside the window, HT1-1
recorded 1,100 edges (67 reason-2 rejects, 60 unassociated, one stale map).
HT1-2 recorded 1,919 (81 reason-2 rejects, two stale maps). These counts
cannot substitute for the scheduled-second denominators above.

Run `python3 evidence/hv4/2026-12-16/check.py` from the repository root.
It checks the CSV digest and recomputes signed medians, RMS about zero
and nearest-rank absolute percentiles for the window and each block.
The midpoint includes receiver bias and common errors. This run does not
qualify absolute UTC, radio delay, availability, restart repeatability or LoRa.

## Provenance and separate election observations

HV4 build 37 used source `dc39bc91`, 32-event controller phase averaging,
and a commissioned GM-only residual. Application SHA-256 was
`272a06e11fef976c2642485b894fd27212483caa073d570b8b16b5d8e819ccde`.
Both HT1 receivers ran 0.15.469. Private edge stream SHA-256 digests in
receiver order were
`7c3a95c5f20152095f04156b96745ce86abfd332a4a9525d8dd6ba3c7105c276`
and `f9ece9277f8771a7b5fa385fb73d0683f62b5b487bf58666f3040508753632d6`.

After the measurement, HV4 intermittently missed TC-02 HOT reports.
HV4 stopped at publication 39,867 with resource withdrawal and failure 15.
TC-02 recorded withdrawal, took over and subsequently nominated HV4 HOT.
This demonstrated failover. A scheduled YIELD remains unverified by this run.

### Slow return to a preferred GM

In a separate controlled run, build 38 (source `674e65c4`) was HOT when
TC-02 temporarily switched to RC. HV4 took over. TC-02 returned to GM
and first showed HOT about 72 s later. HV4 lost the nomination twice
while awaiting fresh HOT confirmations. It first sampled HOT flags at
+165 s and retained its preference across a gap longer than 30 s.
HV4 event 5 recorded the serving-to-idle transition with reason 7
(YIELD), failure 0 and 3,286 publications. TC-02 first reported serving at
+210.5 s with zero missed deadlines. HV4 reported TX off and returned
to HOT at +271.4 s without any further publications.

The [USB observations](handoff.csv) use device-reported microseconds
relative to the first TC-02 GM sample after RC. Negative times cover the initial transfer to HV4. Blank fields are unavailable
on that device. Flags 19 indicate a prepared candidate, 23 include HOT.
A retained nomination with an expired STATUS does not confirm HOT.
These are asynchronous polls. They cannot establish interruption duration,
overlap or a worst-case handoff bound. The HV4 transition reason comes
from its event history, separate from the periodic status samples.

**Open issue** · Measure successful STATUS reception between nomination and
the first HOT report, then reduce missed reports without extending their
authority. Repeat across boots and RF conditions. Keep HV4 priority 192.

© 2026 Jonathan Yantis. Derived CSV files under [CC BY 4.0](https://creativecommons.org/licenses/by/4.0/).
Documentation and analysis code under [MIT](../../../LICENSE).
