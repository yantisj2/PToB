# T096 browser setup vectors

Copyright © 2026 Jonathan Yantis. MIT, including the synthetic test fixture.

[web_p4.json](web_p4.json) schema 1 exercises the [P4 client](../../../tools/ptobctl/README.md#p4-wire-format)
and T096 common-image setup owner with simulated USB, flash and reset.
All inputs are public test constants. Never use these credentials for enrollment
or replay the transcript on a port. No public group allocation is implied.

Decode the outer JSON first. Requests and replies are complete ASCII lines
including LF. Keep identifiers as 16 hex digits. Parse the JSON inside each
identify reply with lossless integers. Ordinary JavaScript number conversion
can round generations before a reviver sees them.

* Use the TOML config, hex silicon, group and PSK, epoch and hex-keyed names
  to encode the two uncommitted records at generation 1. Compare each byte
  with `records`, then compare every request against `provision` before
  supplying its reply. The last identify represents a separate setup entry
  after reboot. The harness checks RC, two names and battery present at boot.
  The wire response only confirms storage state and generations.
* Each `refused` sequence starts blank. Stop on the last reply. Each
  `interrupted` sequence loses the link after the first simulated flash
  write of E or M. A null reply means unknown outcome. Reconnect on a new
  boot and inspect status without replaying commit. State 2 requires reviewed
  cleanup. The interrupted M case retains active enrollment (state 3).
* `limits` overrides the top-level inputs for each case. Compare the map
  digest for 128 names. Reject invalid inputs before sending any bytes.
  Error strings describe Python behavior and need no UI text match.
* `large_counter` is a separate host-generated identify example. Compare
  the parsed enrollment generation with the decimal string `expected`.
  Encode the next enrollment and its E request using the old generation
  as the precondition. This case has no simulated flash transaction.

From the repository root, replay with Python alone or check every byte
against the C simulator using the [pinned dependencies](../../../docs/t096/build.md#prerequisites-and-dependencies)
and Clang with UndefinedBehaviorSanitizer. Append `--write` to the second
command only for intentional fixture updates and review the diff.

```sh
python3.11 -B firmware/common/provisioning/test_web_p4.py
CC=clang python3.11 -B firmware/common/provisioning/web_p4.py artifacts/deps
```

The simulation begins in setup. Runtime drain, real USB reconnect, effective
settings readback, timing, installation and hardware acceptance remain untested.
