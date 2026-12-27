# Build HV4 RC and GM7 profiles

[Target and screen guide](../../firmware/hv4/README.md) ·
[W12 public SDK lock](../../firmware/w12/dependencies.lock.json) ·
[Artifact retention](../firmware-storage.md)

For the common BLE100 receiver, use the [P1 review builder](../../firmware/common/provisioning/README.md#esp-public-review).
It requires the HV4 OTA layout with app0 selected and six configuration
sectors after the journal. A W12 factory image is incompatible. The instructions
below cover the separate board-specific builds.

## Dual-role P1 image

This separate common build requires verified S3R2 hardware, L76K on RX39,
PPS41, battery divider, free GPIO16 and the V4.3 KCT8103L front end. It
enables passive LoRa, the fault journal, BLE100 estimated RC relay and
GM7 primary with the +4,090 ns experimental transmit adjustment. The
adjustment is specific to the evaluated hardware. Check journal capacity
before maintenance. Use the existing HV4 P1 app0 layout only.

From a clean checkout with the locked ESP-IDF environment active, run

```sh
python -B firmware/common/provisioning/esp/build.py hv4 --hv4-gm-v43 \
  --public-review --out artifacts/local/hv4-dual
```

This offline build embeds no credentials and grants no installation
approval. The P4 enrollment role selects the boot default. An existing
RC enrollment remains RC. To boot GM, use a GM enrollment and rebind
the map to its new generation. A runtime menu switch drains the old
owners, clears clock context and starts discovery again. GM listens
for local mesh locators first. After 15 seconds without a selection,
it uses the enrolled group as a seed for isolated formation. A locator
does not grant admission or qualify a source. GNSS dwell, GM7 election
and the accuracy limits below still apply. The base RC image rejects GM
records. Set RC before reverting to a base image.

## Board selection

The target supports the 16 MB flash, 2 MB PSRAM ESP32-S3R2 assembly.
The Case C configuration adds a battery and L76K. The listing does
not establish the PCB revision, actual module, power polarity, UART direction
or PPS continuity. Verify these against the board before choosing a profile. R8 has different wiring and is
excluded from this board selection.

| Function | S3R2 route |
| --- | --- |
| OLED | SSD1315, I²C 0x3C, SDA17 / SCL18, reset21, Vext36 low |
| Controls | USER0 active low, EXT0 wake, hardware reset separate |
| GNSS | Enable34 low, UART1 RX39 at 9600 8N1, rising PPS41 on MCPWM0. The other UART pad, wake40 and reset42 stay inputs. |
| Battery option | Divider enable37 high, ADC1 channel 0 on GPIO1, curve fitting and nominal 4.9× divider. Four voltage bands split at 3550, 3770 and 4020 mV. Charging state is unknown. |
| Fine clock option | GPIO16 loopback to MCPWM1 at 80 MHz, only with this pad free. Default GPTimer runs at 20 MHz. |

Compare the [Heltec V4.3.1 pin map](https://s.heltec.cn/download/WiFi_LoRa_32_V4/datasheet/WiFi_LoRa_32_V4.3.1_Datasheet.pdf),
[V4.2 schematic](https://s.heltec.cn/download/WiFi_LoRa_32_V4/Schematic/WiFi_LoRa_32_V4.2.pdf)
and [Meshtastic V4 variant](https://github.com/meshtastic/firmware/blob/develop/variants/esp32s3/heltec_v4/variant.h).
GNSS signal names can refer to different ends of the cable. The RX number
here always names the MCU input. Confirm that Vext is active low on the
actual board before using this definition. No UART commands, time assistance,
PA control or LoRa SPI transactions are enabled by default.

For optional receive-only SX1262 operation select the verified front end
with `--sx1262 v4.2` (GC1109, mode GPIO46) or `--sx1262 v4.3` (KCT8103L,
mode GPIO5). Both require BLE100 and `--fine-clock`. The receiver uses
power GPIO7, enable GPIO2, SPI NSS8 / SCK9 / MOSI10 / MISO11, reset12,
BUSY13 and DIO1 on GPIO14. The mode pin stays low. Compare the
[front-end definitions](https://github.com/meshtastic/firmware/blob/develop/variants/esp32s3/heltec_v4/variant.h)
before choosing. The case and the USB identifier do not select a revision.

## Offline preparation

Run from the repository root. Use Python 3 with Pillow and a C++20 compiler
with AddressSanitizer and UndefinedBehaviorSanitizer for the preview. It
runs the production renderer on synthetic inputs, including loss of timing,
disabled GNSS, long labels and holdover. It also tests lamp updates, NMEA
fields, percentile windows, expiry, scope resets, BLE offsets and simulated
SX1262 header capture, packet rejection and shutdown on both revisions.

```sh
python3 -B firmware/hv4/tests/profiles.py
python3 -B firmware/hv4/tools/preview.py --out artifacts/hv4-proof
for sheet in gm-active clock gm-dwell gm-service gm-menu shadow; do
  cmp "artifacts/hv4-proof/$sheet.png" "docs/hv4/$sheet.png" || exit 1
done
```

Use a fresh public ESP-IDF v5.5.5 checkout at the locked commit and its
ESP32-S3 tools. The builder checks the SDK, submodules and controller hashes.
Use a fresh output directory for each native build.

```sh
git clone --recursive --branch v5.5.5 https://github.com/espressif/esp-idf.git artifacts/hv4-idf
artifacts/hv4-idf/install.sh esp32s3
. artifacts/hv4-idf/export.sh
python -B firmware/hv4/tools/build.py --idf "$IDF_PATH" --offline l76k \
  --fine-clock --estimated-relay --sx1262 v4.3 --out artifacts/hv4-rc
python -B firmware/hv4/tools/check.py artifacts/hv4-rc
python -B firmware/hv4/tools/build.py --idf "$IDF_PATH" --offline base \
  --listening-percent 50 --out artifacts/hv4-base
python -B firmware/hv4/tools/check.py artifacts/hv4-base
python -B firmware/hv4/tools/build.py --idf "$IDF_PATH" --offline l76k \
  --profile GM --fine-clock --out artifacts/hv4-gm
python -B firmware/hv4/tools/check.py artifacts/hv4-gm
python -B firmware/hv4/tools/build.py --idf "$IDF_PATH" --offline l76k \
  --profile GM --fine-clock --estimated-relay --experimental-primary \
  --sx1262 v4.3 --out artifacts/hv4-primary
python -B firmware/hv4/tools/check.py artifacts/hv4-primary
```

Offline images use a zero identity, disposable enrollment and a boot block
before peripheral setup. They must never be installed. The base example
leaves the GNSS and battery controls untouched. BLE100 is the default.
Omit the fine clock, estimated relay and SX1262 options for the standard BLE100 receiver. Selected GCC
stack paths include a 4096-byte reserve. Runtime stack margins, GPIO behavior,
radio performance, accuracy and reliability still require observation.

## GM7 participation

Choose `--profile GM` for a GM-default image with a runtime RC switch.
It requires BLE100, fine capture and an explicit GNSS route. Add
`--estimated-relay` and the verified `--sx1262` selection to retain those
RC features. Omit `--profile` for an RC-only build.

The [one-button menu](../../firmware/hv4/README.md#one-button-controls) is
also the last stop in the page cycle. The preview command runs debounced
gesture tests for both profile configurations before rendering. On a GM
build, the GPS status row reports the active-low USER input as `button=1`
when pressed, the current `menu` item (255 when closed), `hold_pct` and
`min_hop`. These are observations only. Hardware button operation needs
verification on a physical device.

The USER menu and ticket-bound `profile gm` and `profile rc` commands
use the same bounded rebind. Wait for `pending=0` and the requested
`profile` on the GPS row, then verify fresh JOIN and the root boot in
R2 status. Reboot restores GM. The independent source dwell starts over
after re-entry. GNSS time assistance from BLE is disabled in this image.

The T096 GM7 owner receives authenticated SID 14 management frames alongside
the G1 receiver. The dedicated nonconnectable advertiser requests one
STATUS event at a time on primary channel 37 with a 2M secondary PHY. It
requires a live authenticated parent and a matching selected leader and boot
in observer mode.
The GPS row reports the observed leader, publication boot, source dwell,
blockers and accepted control count. `eligible` describes GNSS dwell only.
`status_q` counts local submissions and `status_err` counts submission or
retirement errors. `gm_tx=OFF` refers to root timing. Check remote
`control_fresh`, sender identity, boot and admission result separately.
The observer configuration excludes nomination and timing service.

### Beta primary

Add `--estimated-relay --experimental-primary` to a GNSS GM build.
The image boots in GM and supports the runtime RC switch. The
`--estimated-relay` option supplies the shared BLE transmit estimator.
Only RC mode can advertise or serve an RC7 relay. In GM mode the
`rs7` flags are zero, including while following another GM. Publication
and admission counters may retain prior RC history. GM7 management,
standby reception and active root service remain available.

GM7 compares
`priority1` first, with lower values preferred. Ordinary T096 and HT1
sources use 128, HV4 uses 192 for estimated BLE transmission, and the
commissioned M-HAT bridge uses 254. Dedicated LoRa priorities 1 and 2
retain precedence. These are policy values, independent of local PPS RMS.

A returning preferred source must qualify and become the nominated HOT
standby. The active owner requires 30 seconds of preference and at least
30 seconds of service before issuing a timed YIELD. A STATUS report expires after
4.5 seconds. HV4 normally retains the nomination for 30 seconds after
readiness lapses. If the last report identified a preferred HOT and no
replacement is prepared, it retains the nomination and preference timer
for up to 60 seconds. This does not extend HOT confirmation. A fresh,
authenticated HOT on the same scope is required to yield. Explicit loss of
HOT resets the timer. WAIT indicates an unconfirmed nominee. Inspect
`nominee`, `peer_prio`, `peer_flags`, `peer_age_ms` and `pref_s` on USB.
The GM clock and outgoing metadata use US Central time under the 2007
rules. Check `gm_zone_min` for −360 in winter and −300 in summer.
UTC timing and the RC receiver's zone selection are unchanged. Source,
scope and calendar checks still apply. Priority alone cannot displace
an active leader on first contact.
The primary build selects size optimization for ESP-IDF and retains
assertions. The optional SX1262 remains receive-only.
Check the resulting app size against the installed partition before use.
A BLE-only build omits the optional SX1262 device field and flag.

The GM7 owner matches the direct root, boot, epoch and train to the fitted
G1 clock before reporting SHADOW. After nomination check `hot=1` and
the leader's ordinary HOT confirmation. The worker drains receiver activity
before reserving its first announcement. ESP32 uses a 60 ms submission and
completion envelope with a controller count of one. It lacks RF start/end
captures and does not establish the T096 timing guarantee.

During service `gm_tx=EST` identifies the estimated transmitter. `pubs` counts
periodic payload submissions and `joins` counts submitted JOIN accepts.
Check remote admission and advancing corrections independently. The root
maps the matched descriptor's programmed 1M event to the ADDRESS endpoint
through the local PPS model, adjusts controller phase, adds the configured
GM TX residual and signs
GR3 with unknown uncertainty. Use only receiver shadow rows with BLE input,
matching direct parent and root boots, valid maps, and associated fix and
PPS. Report invalid or missing edges separately. Relative phase includes
receiver calibration and both physical PPS paths.

The primary averages the difference between the controller schedule and
local timer across at most 32 verified events. It retains the existing four
bracket readings for each event. A train change, a gap over four events, an
inconsistent slot increment or a phase step over 500 ns restarts the average.
It cannot synthesize an event. RC, relay, LoRa and GNSS reception do not use
this filter. A constant residual changes bias independently of this filter.

#### Inspect GM transmit timing

On a beta primary, send `v12 txprobe NONCE` with a fresh nonzero
16-digit hexadecimal nonce. Verify the response like a status frame, including
factory, source, build, session, nonce, both CRCs and deadline. The header
reports the residual and latest sequence. Eight rows follow, newest first.
Ignore zero sequences. A row describes a submitted follow-up, not a measured
RF edge. A stopped transmitter may retain old rows. Require advancing
sequences and independent confirmation of active service.

Save unique rows in ascending sequence as integer-valued JSONL. Preserve
gaps. `tick` is the programmed 20 MHz timer estimate, `p0` through `p3`
are signed differences from that estimate in ticks, and `width` is the
narrowest bracket in ticks. `cookie` is the programmed half-slot.
`utc` is the projected ADDRESS time in ns before adjustments. `adjust_ns`
and `samples` describe the phase average. `wire` is the rounded correction
in the GM relative time domain. `pps`, `second` and `gen` identify the
last fitted PPS tick, its UTC second and model generation.

Collect simultaneous `radio-audit` and `shadow` records from two independent
direct receivers. Use one folder per witness with decoded `audit.jsonl`
and `edges.jsonl` from the same receiver boot. Keep one GM boot and train
per trace. Pass the residual from the header.

```sh
python3 firmware/hv4/tools/tx_probe.py "$TRACE" "$RESIDUAL_NS" "$A" "$B" "$ROOT" "$BOOT"
```

This offline analysis joins the publication, event, channel and correction
to receiver MATCH rows, then interpolates ADDRESS between adjacent local
PPS edges. The paired midpoint includes both receivers' calibration and
antenna paths. The unfiltered replay recomputes rounding at the same
residual on the same observations. It estimates the contribution from the
phase average before the receiver servo. Evaluate delivered Shadow PPS
separately, including gaps, restarts and direct-map availability.

To analyze one receiver session, pass a JSONL stream of decoded shadow
records, followed by the observed 16-digit hexadecimal root and boot.
The tool also accepts records wrapped in an `r` field. Keep session data
under ignored local artifacts.

```sh
python3 -B firmware/hv4/tools/shadow.py "$LOG" "$ROOT" "$BOOT"
```

The summary separates BLE servo and BLE_LOCAL_HOLD projections, receiver
offsets and train epochs. Check accepted counters and maximum map age for
fresh corrections. Each phase is the receiver's mapped clock at its own
PPS edge, wrapped to the nearest second. A positive phase means the clock
reads ahead. This is a comparison of the delivered clock. It cannot
isolate the transmitter's RF delay. See [T096 holdover](../t096/holdover.md).

With the [T096 dependencies](../t096/build.md) under `artifacts/deps`, run
`python3 -B firmware/hv4/tests/gm7.py --deps artifacts/deps` for synthetic
source, authentication, replay, STATUS and expiry checks. The preview tool also generates local contact sheets for reviewing acquisition, menus and role changes.

## Timing assumptions

HV4 uses W12's authenticated G1 discovery, parent selection, correction
expiry, holdover, watchdog and RC7 client. BLE50 is client-only. BLE100 can
also run the experimental estimated relay. Its transmit and UTC bounds are
unknown. HV4 starts with the W12 receiver adjustment of +7,671 ns and
estimated relay residual of +4,026 ns above the nominal BLE1M ADDRESS
conversion. Both are provisional. A two-clock comparison includes the receiver bias.

For the [two-receiver beta measurements](../../evidence/hv4/2026-12-16/README.md),
the commissioned HV4 used `--gm-tx-residual-ns 4090` (+64 ns). This setting
is specific to the tested GM. It leaves RC and LoRa calibration unchanged.

The beta primary defaults to the same +4,026 ns. For a commissioned
primary, `--gm-tx-residual-ns N` replaces that value for GM transmission
only (0 through 10,000 ns). The receipt records the value and override flag.
Increasing it advances advertised time, subject to 62.5 ns quantization.
RC reception and relay timing remain unchanged.

Run `python3 firmware/hv4/tools/paired_shadow.py A.jsonl B.jsonl ROOT BOOT`
with independent receiver logs and the expected GM identity and boot strings.
The report matches whole GNSS seconds, requires advancing direct maps at
most 250 ms old, and separates trains, input types, epochs and corrections.
Compare signed medians, absolute tails, minute distributions and exclusions.
Count gaps against the full scheduled interval including acquisition losses.
Use separate validation runs across restarts. Agreement measures relative
timing and can include shared receiver bias.

Passive SX1262 reception uses one profile-specific delay from TX time to
HeaderValid. LR on the P1 receiver uses a 102.5 ms engineering prior.
There is no separate measured HV4 radio bias. RX completion delivers bytes
while the earlier captured header edge supplies the observation. The radio
never transmits. The W12 LR2021 driver is excluded.

GNSS runs independently of BLE. The local UTC display assumes RMC follows PPS.
Shadow PPS uses a prior eligible BLE model and coherent GNSS reference. Phase
is wrapped to the nearest second. Percentiles cover up to 128 recent accepted
samples. Other aggregates start with the first accepted edge of the current
source, clock scope and GNSS epoch. Counts cover callbacks received by the
main task. The signed LR reading expires after 1.5 seconds or on a source
or reference change. A diagnostic capture includes W12_DUAL_PPS records.
Neither comparison adjusts the offsets automatically. These diagnostics cannot certify absolute UTC accuracy.

## Reading the initial test

On Clock, check the selected parent and relative RMS. On Precision, look
for a fix and PPS LIVE. On Shadow PPS, wait for the accepted numerator to
advance. A GNSS packet count alone does not establish PPS continuity.
Keep the parent, source epoch and relay depth with any measurements.
The display reports relative phase and the current offsets remain provisional.

### Passive LoRa reception

The [dual-role P1 image](#dual-role-p1-image) supports four receive-only
wire 3 profiles on the V4.3 SX1262. Automatic discovery scans HF, SR,
MR and LR. Selecting LR now uses schedule 12. Its discovery META stays
on 922.4 MHz at SF11, 500 kHz and 4/8. SYNC and FOLLOW use separate
deterministic hops at SF8, 62.5 kHz and 4/5.

| Profile | Schedule | Data SF | Pair interval | META period |
| --- | ---: | ---: | ---: | ---: |
| LR | 12 | 8 | 30 s | 180 s |
| MR | 9 | 10 | 15 s | 360 s |
| SR | 10 | 8 | 5 s | 180 s |
| HF | 11 | 5 | 1 s | 60 s |

On the dual-role P1 receiver, HF uses a provisional 1,763,830 ns
HeaderValid delay. After each authenticated pair, repeated errors in
the same direction let the filter track a changing oscillator rate
more quickly. The common clock uses the HF phase target and rate
directly, with its usual phase and rate limits. The LoRa link RMS
describes radio fit residuals. Measure delivered phase separately.

For a LoRa-only comparison, first verify RC with `pending=0` and BLE
running. Send the ticketed `ble park` action or turn BLE off in the
USER menu. Check that BLE stops, LoRa stays active on schedule 11,
and the common clock selects LoRa. The global `off` stops both radios.
Use the menu to restart BLE. Reboot restores the enrolled boot role.

During a bounded capture, compare `lora` and, for `mode=2`, `utc`
in each `W12_DUAL_PPS` row against the preceding RMC second plus one
second. Require a positioned, mapped edge, no activation race and a
current nonzero projection from the expected session. Report missing
and excluded seconds separately. The PPS mapping enclosure and receiver
path bias limit this comparison. PPS does not steer the HF clock.

After authenticated admission, four good LR pairs can establish the
initial clock fit. The fit checks how well the earlier pairs predict
the latest SYNC. The 102.5 ms HeaderValid delay is an engineering prior.
Live pairs can maintain tracking through missing META. Without a fresh
pair, the physical clock permission expires at 120 seconds.

To start discovery on a particular profile, use a fresh ticket and
nonce with each framed console action. Request `lora off`, then poll
`lora diag` until `active=0` and
`off_ack=1`. Request `lora hf`, `lora sr`, `lora mr` or `lora lr`, followed by `lora on`
or `lora auto`. Check the action acknowledgements and confirm `schedule`,
`SF` and `RX_ONLY=1` in the diagnostics. A reboot restores the boot policy.

A profile command sets the first listening interval in the standard receiver.
For example, after a confirmed OFF, `lora lr` and `lora scan lr` both
start discovery on LR when followed by `lora on`. If the source disappears,
the receiver resumes searching without a reboot. An empty LR interval
allows a full 180-second META period plus the pending packet allowance.
The search then continues through HF, SR and MR. A matching pair may
extend listening until authenticated META arrives.

After losing an admitted HF or SR source, the receiver tries HF, SR and
MR a second time if the first pass heard no matching pair. This gives
a restarting transmitter another chance to appear before the 187 s
LR62 listen. A silent retry adds about 38 s before LR62. Cold starts
and loss of MR or LR62 keep the usual single pass. Matching pairs can
guide the search. Only fresh authenticated META admits a new stream.

Reception starts without cached metadata. Allow a full metadata cycle
plus a pair for fresh admission. The hardware can count good packets
before accepting a pair. Check CRC, invalid capture and SPI errors
separately. The LoRa dial shows the pair interval. An acquiring clock
can show a provisional prediction below 10 µs RMS. This does not establish
lock or grant permission to relay. The receiver allows two missed pairs
before indicating HOLD.

For a private receiver test, replace `--public-review` in the dual-role
build with `--mr-observer` and choose a fresh output directory. This parks
BLE at boot and selects MR when enrollment leaves LoRa unspecified. The
MR delay starts at an unverified 49,664,000 ns. Only this isolated build
accepts `--hv4-mr-delay-ns N` and `--hv4-sr-delay-ns N` for independent
receiver measurements. SR starts at an unverified 12,416,000 ns. Switching
profiles selects the corresponding delay. Verify `model_delay_ns` in diagnostics.
Keep the calibration data separate from subsequent validation. A delay
fit against a local GNSS witness does not qualify UTC accuracy.

## Private device configuration

Only after verifying the exact unit, replace `--offline` and its argument
with `--device-config FILE --enrollment FILE --registry FILE`. Keep all three
inputs under ignored `artifacts/`. Use [shared group enrollment](../security/psk.md)
and a [schema-1 registry](../../registry/README.md) entry keyed by the verified
device ID with target `hv4`. Aliases never select a board, GNSS route or mesh.

| Device field | Value |
| --- | --- |
| board | `heltec_wifi_lora_32_v4_s3r2` |
| factory_mac | Verified lower-case colon-separated factory MAC |
| device_id | `0000` followed by the twelve factory MAC hex digits |
| label | 1–24 letters, digits, underscores or hyphens |
| legacy_wire_id | Integer 1–254 |
| gnss_profile | Omit for no GNSS. Select `l76k_rx39_pps41_en34` or `l76k_rx38_pps41_en34` only after checking the module TX path. |
| battery | Optional boolean. Enable only after checking the divider and cell. |
| fine_rx_gpio | Integer 16 required only with `--fine-clock`. Omit otherwise. |
| sx1262 | Must match the selected `--sx1262` revision. Omit for BLE only. |

Private builds default to development-only. For a separately authorized
initial installation, `--commissioning-mac` must match the verified
factory MAC to produce a commissioning candidate. Building does not install
the image or establish hardware acceptance. The receiver discovers local mesh context and requires fresh
authenticated admission after a change. Credentials and context stay separate.
Use a separately authorized device review covering ownership, recovery,
bounded drain, application bounds, readback and protected regions before
any installation. This guide performs no hardware operations.

See [GM7 diagnostics and fault journal](diagnostics.md) for the optional commissioning flag, storage checks and USB readout.

Copyright (c) 2026 Jonathan Yantis. MIT.

### Compare received and delivered phase

With GNSS and SX1262 enabled, use one complete diagnostic capture at a time.
Supply the authenticated BLE root as 16 lowercase hex digits and the scheduled
duration in whole seconds. Keep the raw capture private because other records
can include location and device identifiers.

```sh
python3 -B firmware/hv4/tests/dual_pps.py
python3 -B firmware/hv4/tools/dual_pps.py "$LOG" "$ROOT" "$SECONDS_PLANNED"
```

The offline report separates the BLE receiver model from the common clock
while it delivers BLE. It groups signed phase by GNSS epoch and BLE session.
Positive values mean the mapped time leads the associated PPS. The preceding
RMC second must agree with the pulse's whole second before phase is scored.
Missing seconds include internal sequence gaps. Each reported maximum and
P99 uses absolute phase. Holdover and LoRa delivery are excluded from the
common BLE population.

Verify the device, boot, parent, path and capture boundaries separately.
These rows alone cannot establish elapsed lock time or continuous settlement.
Use independent validation after any fixed lab calibration. This tool applies
no adjustments and makes no changes to firmware or device settings.
