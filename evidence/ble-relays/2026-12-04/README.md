# W12 and T096 relay timing observations

Six four-board attempts covered the route GM → C-1 → C-2 → TC-02 → TC-04. TC-02 served RC3 and TC-04 served RC4. The interval was 62.5 ms and the deep correction hold was 750 ms. Comparison counters include expiries between host polls. Each device has its own elapsed time. The BLE availability numerator counts valid polls. Two attempts ended before a measurement interval and have null results.

A separate W12 relay-only run on C-2 used C-4 as its BLE parent. Of 210 clock observations, 21 preceded first acquisition, 186 selected BLE and three selected HOLD. The relay renewed during the 370.85-second observation. No sample selected RC9 or live LoRa. Relative fit, sampled availability and absolute PPS accuracy are distinct measurements. RC4 watch PPS remains open.

[Observations](observations.json) retains selected aggregate fields from the comparison and setup receipts and the C-2 selection summary. The SHA-256 fields identify the private input receipts or frame stream. Raw captures, device bindings and enrollment are excluded. The [RC7 depth specification](../../../protocol/rc7-depth/README.md) describes the wire and phase rules.

Observations © 2026 Jonathan Yantis, licensed under CC BY 4.0. Documentation licensed under MIT.
