# Fixed500 LoRa receive timing on HT1 and T096 · 11 December 2026

In-room tests used TC-01 as the common transmitter and HT1-1 and TC-04
(T096) as passive receivers. Fixed500 used 922.4 MHz, 500 kHz bandwidth,
SF11, CR 4/8, a 30 s SYNC/FOLLOW schedule and 360 s META. Each receiver's
positioned GNSS PPS provided a local phase reference. Phase is signed as the
LoRa map minus reference PPS. P99 and maximum refer to absolute phase error.

## Delivered LoRa map against local PPS

| Receiver and installed image | Run | Eligible PPS | Median (µs) | RMS (µs) | P99 (µs) | Max (µs) |
| --- | --- | ---: | ---: | ---: | ---: | ---: |
| HT1-1 `0.15.410` | Later baseline with receive delay applied | 245 | +0.571 | 1.382 | 3.240 | 3.318 |
| HT1-1 `0.15.412` | LoRa selected, adaptive servo available | 120 | −1.306 | 1.543 | 2.880 | 2.934 |
| TC-04 `0.15.405` | Short run, BLE selected and LoRa map observed in parallel | 143 | −11.067 | 12.538 | 20.794 | 20.966 |
| TC-04 `0.15.405` | Later run, BLE selected and LoRa map observed in parallel | 359 | −0.511 | 1.420 | 6.032 | 6.224 |

The latest HT1 run saw a PPS counter advance of 665 and retained 663 PPS
witness records. Of those, 538 had no delivered LoRa map and five lacked a
positioned PPS reference, leaving 120 eligible. The later TC-04 run retained
and evaluated all 359 PPS witness records while BLE continued serving the
downstream relay. These are separate runs with different clock states and
sampling windows.

## Receive delay and radio edges

The initial HT1 `0.15.409` run with zero correction was **−102.944 ms**
median over 238 PPS samples. The median of the first four PPS-bracketed
packets gave a **+102.932382 ms** receive correction, installed in
`0.15.410` and carried into `0.15.412`. Immediately after correction, HT1
LoRa was −1.002484 ms median against local PPS (120 samples). BLE was
−1.000019 ms against that PPS (137 samples), and BLE minus LoRa on the same
hardware tick was +3.494 µs median (226 samples). The later HT1 runs in the
table did not show the millisecond-scale PPS disagreement. The installed
receive correction remained +102.932382 ms.

The correction maps the transmitter's hardware launch marker to the
receiver's SX1262 `HeaderValid` event. The receiver latches DIO1 in hardware
on the same 16 MHz timer used for PPS, with 62.5 ns tick spacing. `RxDone`
uses a second DIO1 edge where available. These are digital radio events.
`HeaderValid` supplies the live clock sample, and `RxDone` was recorded as a
witness on HT1.

| Receiver and image | Authenticated pairs | Pairs with both edges | PPS-bracketed pairs | Calibration / held out | `HeaderValid` held-out RMS (µs) | `RxDone` held-out RMS (µs) |
| --- | ---: | ---: | ---: | ---: | ---: | ---: |
| HT1-1 `0.15.411` | 8 | 8 | 7 | 4 / 3 | 0.717 | 0.706 |
| HT1-1 `0.15.412` | 11 | 11 | 10 | 4 / 6 | 0.411 | 0.221 |
| TC-04 `0.15.405`, later run | 13 | 0 | 12 | 4 / 8 | 0.523 | — |

The latest HT1 first-four calibration estimated +102.931952 ms for
`HeaderValid` and +266.844560 ms for `RxDone`. With those estimates, the
respective maximum absolute errors on the six held-out packets were 0.909 µs
and 0.279 µs. TC-04's first-four estimate was +102.931776 ms. Across all 12
bracketed TC-04 packets, its already installed +102.931911 ms correction
left a median residual of −0.0125 µs, 0.384 µs RMS and 0.905 µs P99. On two
packets captured by both boards, TC-04's uncorrected `HeaderValid` delay
was 73 ns and 45 ns shorter than HT1's. The latest captures on both devices
showed zero increments in the monitored radio error counters.

## Holdover replay against recorded PPS

Replay ran the compiled incumbent and adaptive servo on the same authenticated
receive samples and evaluated phase at later captured PPS edges. Both HT1
replay variants removed the same recorded −1 ms reference discrepancy in the
earlier capture. The adaptive fit was selected for all five trained maps in
that replay and for none in the later settled HT1 or TC-04 replays.

| Recorded input | Future PPS | Adaptive maps | Incumbent RMS / P99 (µs) | Adaptive RMS / P99 (µs) |
| --- | ---: | ---: | ---: | ---: |
| HT1-1 earlier `0.15.410` | 120 | 5 / 5 | 2.566 / 3.881 | 0.293 / 0.673 |
| HT1-1 settled `0.15.412` | 120 | 0 / 5 | 1.543 / 2.880 | 1.543 / 2.880 |
| TC-04 later `0.15.405` | 172 | 0 / 6 | 0.356 / 0.572 | 0.356 / 0.572 |

To estimate missed-update error, each trained map was held fixed and scored at
later PPS edges without feeding it subsequent packets. The longest windows
have few observations.

| Time since update | HT1 earlier windows | HT1 incumbent RMS (µs) | HT1 adaptive RMS (µs) | TC-04 later windows | TC-04 RMS, both fits (µs) |
| --- | ---: | ---: | ---: | ---: | ---: |
| 30 s | 4 | 3.080 | 0.405 | 5 | 0.366 |
| 60 s | 3 | 4.519 | 1.489 | 4 | 0.484 |
| 90 s | 2 | 5.834 | 2.921 | 3 | 0.636 |
| 120 s | 1 | 7.487 | 4.447 | 2 | 0.853 |

The HT1 `0.15.412` and TC-04 `0.15.413` candidate builds produced bit-identical
servo results for six trained maps from the 13 recorded TC-04 packets. TC-04
remained on `0.15.405` throughout the tests. On-device `RxDone` and adaptive
holdover on TC-04, RF fades, range, absolute UTC and timing at an electrical
output remain unmeasured in this collection.

## Record provenance

Figures come from the December 11 HT1 calibration, dual-edge and servo
captures, the TC-04 incumbent captures, and the compiled-servo replay of
those observations. The aggregate results are reproduced here. Raw lab
captures, device bindings and enrolled images remain private. See the
[wire3 design](../../../docs/t096/lora-protocol.md) and the
[HT1 receive calibration procedure](../../../docs/ht1/build.md#fixed500-receive-phase).

Evidence © 2026 Jonathan Yantis, [CC BY 4.0](../../LICENSE.md).
