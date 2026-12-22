# T096 · GNSS, BLE mesh and USB clock

[Install and configure the firmware](../../docs/firmware-setup.md)

PToB firmware for the **Heltec T096 (HT-n5262G)**. Use it as a GNSS-backed
grandmaster, a BLE receiver/relay with a local clock display, or a dedicated
GNSS-to-USB source for macOS. Optional LoRa supplies a separate fallback timing
path.

[Set up a group](../../docs/GETTING_STARTED.md) ·
[Build firmware](../../docs/t096/build.md) ·
[Troubleshoot](../../docs/t096/diagnostics.md) · [Changelog](CHANGELOG.md)

<a href="../../docs/images/t096-rc-preview.png"><img src="../../docs/images/t096-rc-preview.png" width="160" alt="T096 relay-clock preview with digital time, analog dial and BLE source status"></a>

*Illustrative firmware-rendered RC screen. Displayed values are not measured
performance. [Image provenance](../../docs/images/README.md).*

## Choose a profile

A **grandmaster (GM)** supplies reference time. A **relay clock (RC)** follows
received time and can make it available to downstream clients.

| Profile | What it does |
| --- | --- |
| **GM** | GNSS-backed grandmaster. One serving **ACTIVE** nominates a preferred **HOT** successor; standbys arm locally after independent qualification and physical shadow preparation. |
| **RC** | Receives authenticated BLE time from a GM or relay, displays it and exports it over USB. Supports RC7 relay depths through RC4. A receiver following RC4 stays a leaf. RC3 and RC4 remain bench candidates. |
| **DC** | Dedicated GNSS-to-USB image with Bluetooth disabled and no enrollment. Includes a second GNSS serial/correction bridge. [DC guide](../../docs/t096/direct-connect.md). |

The ordinary mesh image switches between **GM and RC**. DC requires a separate
flash. ACTIVE/HOT/COLD are GM states; RC1 through RC4 describe publisher relay depth. A GM needs
local GNSS fix, live PPS and source qualification, including a **60-second dwell**,
before serving time. COLD can receive BLE timing while qualifying locally.
After a previously qualified GM BLE/local source fails, its old LoRa timing
watch is cleared while LoRa receive observations and replay protection remain
active. The GM precision screen stays on native BLE/GM timing. RC mode keeps
its independent LoRa fallback and HOLD display.

## Get started

1. **Prepare PToB 1.0 Standard BLE.** Build the [common GM/RC image](../../docs/t096/build.md).
   Configure each verified device over [USB](../../tools/ptobctl/README.md).
   Enrollment and [names](../../registry/README.md) have separate generations.
   Discover the mesh locally and authenticate afresh on context changes.
   Keep device-bound alternatives private.
   To rename peers, update the display map using current stored generations.
   Existing valid enrollment survives a routine application update.
2. **Start the source.** Select GM and give GNSS a clear view of the sky. Check
   fix, PPS and source readiness on the precision screen. For several
   GMs, follow the [GM coordination guide](../../docs/t096/gm7-implementation.md)
   and allow the nominated standby to finish local shadow preparation.
3. **Add receivers.** Select RC in range of the source. Check the actual selected
   parent, fresh timing and relative clock lock before adding another hop.
   Automatic parent selection considers delivery as well as signal strength.
   While following a relay, RC keeps listening for a direct serving GM and
   tries fresh admission when that GM is heard consistently.
4. **Connect USB if needed.** Use **GM → BLE → T096 RC → USB → macOS**, or
   **GNSS → T096 DC → USB → macOS**. Follow the
   [macOS guide](../../clients/macos/README.md). Normal RC images include USB
   timing; the normal GM backend does not publish a USB source map.

### When RC can serve time

RC advertises to clients only after eight one-second samples average at
least 90% usable time. Service also requires a live authenticated parent,
a valid fit and a continuously tracking PLL. During acquisition, the
correction must be younger than 250 ms. HT1 allows 300 ms when receiving
through exactly one admitted relay.

Once the path qualifies, bounded holdover keeps it usable while cumulative
correction age stays below **375 ms**. At 16 Hz this covers six frame
intervals, including time already spent upstream. Each relay forwards the
actual age. A missed packet cannot restart the clock or extend a source or
session deadline. An empty relay packet withdraws precision service. Loss
of tracking or a failed usability window also ends continuity. Fresh
corrections take effect immediately.

A relay must show a rooted path before selection.
An idle relay can start its timing train on demand.

An RC receiving through two or more relays can show an estimated clock labeled
**EST** while its continuous clock map and authenticated source and parent
permission are current. The accumulated correction age must stay below 750 ms.
This display mode has no known UTC accuracy bound. BLE relay and USB timing
continue to use the precision requirements above.

A held clock can still drive the display. During an outage, an existing BLE
train may carry packets with zero corrections while clients wait for recovery.
Neither the display nor the train alone establishes timing authority. A lock
does not establish an absolute UTC error bound.

## Capabilities and specifications

| Area | Current configuration |
| --- | --- |
| Hardware | Heltec T096 / HT-n5262G; Nordic **nRF52840**, **UC6580 GNSS** with PPS, **SX1262 LoRa** radio. |
| Display | **80 × 160** portrait TFT with clock, RF activity, precision, System timing history, Shadow PPS and optional LoRa pages. |
| Display behavior | The screensaver starts after **10 minutes** idle with usable timing, at **50% brightness**. The moving clock stays visible indefinitely. A **250 ms** continuous timing outage or a button press returns to the normal display. System and Shadow PPS stay visible while selected. |
| BLE timing | Authenticated **G1/RC7** precision reception and relay. Current coarse TZ wire uses **GM7 revision 4, JOIN revision 5, RC control/capability revision 8**. |
| GM coordination | Broadcast ANN/STATUS/ROLE, persistent G1 following without GM admission, local HOT readiness and independent GNSS qualification. Client GATT admission remains required. |
| LoRa timing | **Passive wire3** fallback with a designated boot-default transmitter or manually enabled GM transmitter, exporting qualified local GM time or authenticated locked BLE time. |
| USB | Hardware-captured USB frame boundaries; RC exports BLE time, DC exports local GNSS time to the macOS client. |
| Local holdover | BLE-only guarded rate consensus, paired frozen shadow clocks and a 120 s local watch estimate; [policy and verification](../../docs/t096/holdover.md). |
| Time zone | Offline US and EU zone selection on the GM using GNSS and pinned IANA calendars, with manual-zone/fixed-offset overrides. The clock face and analog screensaver show seasonal abbreviations. The display retains its learned zone for the current boot. |
| Development | Pinned Zephyr builds. Common images read stored settings at boot. Device-bound builds contain private inputs. |

Direct clients use JOIN5. Relay publishers use RQ8 at RC1 and RC2,
then [RQ9](../../protocol/rc7-depth/README.md) at RC3 and RC4.
Check receiver depth support before pairing.
[Wire contract](../../protocol/time-zone-v1/README.md) ·
[W12/N30 TZ behavior](../../docs/esp32-time-zones.md) ·
[Automatic time zones and DST](../../docs/t096/auto-time-zone-plan.md).

Clock validity and button/menu handling continue independently of optional rendering.
The PPS lamp stays lit for 250 ms after each captured local pulse. On-demand USB
diagnostics distinguish critical-region SPI completion, event misses and rendered timestamps from a completed whole page or
analog face. SPI retirement does not establish optical scan time or independent
UTC accuracy.

## Passive LoRa fallback

For common images, choose one GM as transmitter in the mesh plan. Dual timing
defaults every other compatible Nordic clock to RX unless explicitly disabled.
Apply the full enrollment on each device to change its boot preference. Updating
only the names leaves the radio setting intact. Disable the old transmitter
before enabling its replacement. TX waits for qualified time and normal
airtime admission. The LoRa report distinguishes requested and active state.

The [current LoRa design](../../docs/t096/lora-protocol.md) defines passive wire3,
separate from historical RC8. Select the slow 30/120/300 s variant and one exact
boot-default transmitter factory at build time. Listeners request RX at boot in both GM and
RC profiles; GM participation does not suppress passive RX. The designated
GM-profile device requests TX unless built with `--lora-boot-rx`, and may export
qualified own-GNSS time or fresh
authenticated qualified BLE time from another GM. Becoming ACTIVE does not enable
LoRa TX on another device. Use **Menu → LoRa → TX ON** to enable a field
GM explicitly, or build its explicit GM `--lora-boot-tx` default without changing
mesh priority. RX and TX are exclusive; **RX ON** stops TX before receiving.
There is no automatic backup emitter. Run only one transmitter on the selected
LoRa channel. Updated receivers authenticate field emitters and retain replay
floors for up to four emitter identities per boot; a fifth is refused. Older
receivers pinned to the designated transmitter need compatible firmware to
follow a field emitter.

The optional `--usb-awake-control` workaround keeps the USB PHY awake during
bus suspend, with higher suspended USB power. Bus suspend reporting, source
expiry and ownership guards remain active. USB availability during sustained
LoRa TX remains under investigation. The
[diagnostic guide](../../docs/t096/diagnostics.md) explains live USB state,
reset-retained observations and their persistence limits. The recovery-path
repairs have offline regression coverage; a confirmed field root-cause fix
and sustained hardware acceptance remain open.

The GM/RC page order is Clock, RF, Precision, System, Shadow PPS and optional
LoRa. The USB page selector uses zero-based indices 0 through 5.

The second (RF) screen shows both BLE and available LoRa time in GM and RC,
including while BLE is the primary source. The active transmitter shows its TX
state instead of a receiver clock. Its LoRa page shows the timing source,
completed local pairs, last-pair age, restart wait and charged airtime per rolling
hour. Sends do not confirm receiver delivery. TX remains requested during source
or restart waits; reboot restores the configured role. During acquisition the display explains
whether it is waiting for META, waiting for a pair, building its fit, or missing
pairs. The RF panel targets a 60 ms refresh interval. Blue marks RX and green
marks TX. A bright center marks a newly sampled BLE packet. The BLE bank shows GM7 management, timing packets, JOIN request,
challenge and proof, carried corrections, admission replies and RC7 control.
The passive LoRa bank shows discovery, META, SYNC, FOLLOW and unrecognized
CRC-valid payloads. Its TX indicator marks a completed FOLLOW. Hold for the RF
key to see the lamp order.

BLE acquisition takes display priority over unqualified LoRa HOLD/EST. The RF
page compares the independent clocks at one hardware capture: DELTA ns is BLE
minus LoRa, and PPB compares their delivered rates. Fresh provisional values are
marked EST; an unmeasured rate or expired clock shows `--`. These on-demand
display comparisons grant no synchronization, relay or source authority.

The slow profile sends precision every 30 s, discovery every 120 s and full META
every 300 s. Matched schedule-3 receivers are required; the 7 s SYNC offset and
packet-level source/capture guards remain mandatory. GNSS and BLE timing retain priority. Internal precision/META retries
retain owed work after proven closure; clients send no ACK or retransmission.
See the [build guide](../../docs/t096/build.md#optional-lora-configuration) for
selection and the [soak guide](../../docs/t096/lora-soak.md) for measured checks.

The matched fixed500 setup uses schedule 8 on one 922.4 MHz channel
(SF11, 500 kHz bandwidth, CR 4/8). It sends precision pairs every 30 s and
META every 360 s, with no DISC. Missed META remains due on
the next eligible precision slot. Nominal guarded airtime is 77.467040 s/h under
a 90 s/h engineering cap. LoRa RX is on by default and stays continuous while
BLE supplies time. In RC, an authenticated usable BLE clock immediately takes
over from LoRa. The clock can show BLE HOLD through brief correction gaps on
the same admitted stream. Loss of reception or expiry of this display allowance
lets LoRa supply the watch again.
The fixed500 30-second BLE return dwell applies in GM mode only. Fallback and
held LoRa time grant no BLE relay, USB timing or GM authority. See the build
guide for the fixed500 configuration, calibration and watchdog limits.

In GM mode, loss of a previously qualified BLE or local-GM clock discards the
LoRa timing and display maps. Decoded reception, authenticated META/TZ and
replay protection remain available. Fresh normal timing or an explicit RC
switch releases this restriction. Existing GM cold-start behavior before the
first qualified normal clock is unchanged. The GM precision page always shows
native BLE/GNSS status; the separate RF page continues to observe both radios.
Passive LoRa reception currently does not inhibit GM7 elections or provide
protection against every competing active GM.

Runtime state is RAM-only: boot resets airtime, cooldown/session state, fits,
faults and replay history. Profile/source changes within a boot retain airtime.
Historical LoRa ledger bytes remain unused and untouched. Fault-only evidence can
append to a separate 16-slot diagnostic journal before radio startup, with no
erase or runtime writes. Full storage retains RAM and reports failure; see
[durable fault readout and limits](../../docs/t096/diagnostics.md#fault-only-reset-retention-and-durable-readout). The 108 s per
rolling-hour engineering cap has no cross-boot enforcement and establishes no
FCC compliance. The [design](../../docs/t096/lora-protocol.md#range-and-fcc-compliance-considerations)
records RF/antenna considerations and future slow-profile range goals; field
coverage, power and emissions remain unmeasured.

LoRa can drive the watch when BLE is unavailable. The fixed500 receiver shows
digital time after its first authenticated physical pair, with **ERR UNKNOWN**
until a second pair measures the previous clock's prediction error. **PRED RMS**
is the RMS of the latest eight known pre-update errors; it is retained with its
actual age through loss. It is a relative packet-clock measurement, not an
independent UTC bound. Source identity, RX strength and the **30 s** badge use
their original observations. UTC remains the internal coordinate. The qualified
fit still requires at least 180 s of physical observations; early display does not
wait for it or grant its permissions. Other passive profiles retain **FIT RMS**.
LoRa grants no GM service/election, HOT, BLE relay or USB timing authority.
Passive wire3 has no RTT/ToF exchange.

Console `pair_prediction` separately reports the previous delivered clock's
signed error at the next accepted physical pair, with explicit unknown and
clipped states. Use the retained physical interval and context when assessing
prediction or HOLD performance.

Fixed500 acquisition shows amber **ACQ / EST** in the analog area while the
digital clock advances. Missing pairs show **HOLD / EST** and pair/error ages;
expired META shows **META STALE**. The digital watch and error history survive
long RF gaps while local capture remains continuous. Learned authenticated META
and TZ stay in boot RAM. Same-context packets can update this human observer
after the META lease expires; they cannot renew live grants, shadow PPS or
export authority. A same-context META refresh preserves its history. OFF,
context/capture changes, authenticated TIME_INVALID and faults fence timing;
fresh authenticated admission is required to resume. Descriptive cache alone
cannot readmit it. Acquisition/held display blocks the screensaver and has
unknown uncertainty. Other slow profiles retain their original frozen display
reference and age limits.

Authenticated selected TZ can teach a boot-local display cache before UTC.
Valid changed metadata replaces it; unknown metadata and timing loss do not
erase it. Known geographic zones follow pinned calendars at displayed UTC;
calendar failure hides conversion while retaining identity. Reboot clears the
cache. It grants no timing authority.

For one bounded lab META/pair, use the boot-bound
[`lora-utc` diagnostic](../../docs/t096/lora-utc-diagnostic.md). Its explicit
per-job cap override applies only to that request, never to ordinary
qualification. It does not bypass source/capture, channel or physical RF guards
or replace180 s training. The finite fast variant and historical RC8 controls
are described in the build guide; check the selected image before using them.

Presentation source/time and hold histories use the main loop's current owned
snapshots independently of display jobs. The status reply includes
`ui_logic:[age_ms,flags]`: bits1 time valid,2 BLE permission current,4 LoRa primary,
8 visual loss grace,16 snapshot fresh,32 local GM,64 RC local HOLD and128 maintained.
These are presentation states, not precision qualification. `ui_input[0]` is the
last completed whole-page model timestamp; it does not measure current logic or
critical-region freshness.

Source labels are descriptive caches keyed to actual factory identities. Within
this display's boot, names survive the selected source's reboot/epoch changes,
short timing gaps and deferred frames; fresh trusted metadata replaces them.
A different selected factory gets its own alias/name. Labels never grant time or
extend an owner deadline. `ui_close_result` reports actual UI release completion
independently of the last draw error in `ui[5]`, which may retain a recovered error.

The on-demand USB `clock` reply exposes `clock.ui_critical` and `clock.shadow_pps`.
`ui_critical` reports eligible/committed/missed/canceled/unknown event populations,
pending work, late counters, source fences and per-region render/submit/retire
stamps. Compare counter deltas only within a compatible source/page population;
use actual captured PPS edges, not query samples, as the input denominator.
A partial tile never acknowledges a whole page or analog face.
`shadow_pps` reports independent lab session/window/cursor and summary evidence;
the status reply also retains `shadow_ui`, and raw `shadow` readout remains
available under its existing eligibility and RAM-retention rules. Late reference
association can prevent reconstruction of the exact UI accepted set, even with
cursor bounds. These queries add no periodic stream, timing authority or
independent UTC/optical accuracy claim.

## Button controls

| Action | Result |
| --- | --- |
| Short press outside the menu | Next page. A short press from the screensaver only wakes the display. |
| Hold **2.5 s** on any ordinary page | Open the menu. Release before selecting an item. |
| Hold **1.5 s** on the RF page | Show RF help. Release to keep it visible, then tap to return. Continuing to **2.5 s** opens the menu. |
| Short press in the menu | Next enabled item; wrap after Exit. |
| Hold **2.5 s** in the menu | Select the highlighted item once. A continued hold cannot select again. |
| Select **Exit**, or leave the button alone for **5 s** | Close the menu and return to the invoking page. Each press restarts the idle interval; a held button cannot time out. |

Except for the RF help gesture, releases before **2.5 s** are short presses. The hold duration uses the
observed button edges so release debounce cannot turn it into a selection.
When the menu says **RELEASE**, let go before starting another hold.

The ordinary GM/RC menu contains **GM Mode / RC Mode**, **Power Off**, **BLE**,
**LoRa**, and **Exit**. Action rows name the next action. The
header shows the current mode. Changes keep the menu open and show a brief
result. Power Off requires its own selection hold and uses orderly shutdown.
The separate DC/PC images retain their own controls.

The **BLE** submenu puts **BLE RX OFF / ON** first. Below the divider,
**Auto RC** lets the RC select a GM or an eligible relay. **Min Hop 1**,
**Min Hop 2**, and **Min Hop 3** require an authenticated upstream path with
at least that many relay hops. For example, **Min Hop 2** accepts RC2 and
deeper parents. The depth choices are dimmed and skipped while BLE RX is off
or the device is in GM mode. The RC drains and authenticates a fresh parent
when the minimum changes. The setting returns to **Auto RC** at reboot.

The **LoRa** submenu contains **RX OFF / ON**, **TX OFF / ON**, and **Back**.
Rows describe the next action. TX is available only in GM mode and still needs
an eligible GNSS or authenticated BLE source. Switching roles closes the radio,
fences old time maps and preserves per-boot TX airtime/cooldowns and RX replay
floors. The dial TX mast stays orange while enabled and waiting, and blue only
with current permission and a recent completed timing pair.

Boot retains the configured defaults: the designated device requests TX unless
`--lora-boot-rx` selects RX; other devices request RX unless an explicit
`--lora-boot-tx` GM image selects local TX. This option preserves mesh priority,
enrollment and all source/airtime gates. Manual role and on/off choices are RAM-only. Reboot restores
those defaults. No role selection changes mesh enrollment or grants timing authority.

BLE RX OFF drains and parks the BLE owner in either GM or RC mode. It does
not restart either profile, elect a GM, or restart the display, GNSS/capture or
LoRa owners. BLE and local-GNSS timing are unavailable to the watch while OFF;
only a fresh independent LoRa receive source can supply its time. Intentional
OFF suppresses automatic BLE recovery and its no-sync watchdog. Core and LoRa
fault protection remain active. Re-enabling BLE uses a fresh locally discovered,
authenticated context. Profile selection while OFF does not start BLE.

Radio requests are volatile; an ON request does not prove RF activity or valid
time. Source, cap or hardware gates may still inhibit LoRa.

The precision page separates stream RMS, local PPS continuity and ACTIVE/HOT
duration. Shadow-PPS compares the selected BLE or LoRa clock with local PPS
when eligible. LoRa records expose raw phase and any explicitly configured
endpoint-delay correction; passive wire3 has no RTT exchange. PPS never trains the LoRa clock.
The independent lab remains available in ordinary GM/RC images when following
an eligible independent source. Serving-GM self-comparison is excluded. UI and
manual USB requests are independent, and neither feeds timing discipline.
Completed raw USB witness retention remains16 RAM records; readers retain invalid,
missing and overwritten counts. Integer mean/RMS/max keep their existing rounding,
and percentiles keep the original bounded histogram and tail semantics. No
runtime PPS flash writes are added.
These are relative timing statistics, not independent UTC accuracy measurements.
Clock calculations, USB timestamps and diagnostics stay UTC.

## Development and limits

Continuous BLE/USB availability, durable multi-GM failover and calibrated
UTC/output accuracy remain unqualified. Current acceptance records retain
passing direct-path windows, failed relay availability and incomplete successor
gates in the [GM acceptance plan](../../docs/t096/gm-standby.md#development-checkpoint-and-remaining-acceptance)
and [TZ validation record](../../docs/t096/time-zone-test-plan.md).
Host tests and previews establish software behavior only. Common images support USB setup. Hardware work needs exact-device scope,
verified recovery and the build guide's update checks.

| Explore further | Guide |
| --- | --- |
| Build and inspect an image | [Build guide](../../docs/t096/build.md) |
| Investigate source selection or faults | [Diagnostics](../../docs/t096/diagnostics.md) · [GM coordination](../../docs/t096/gm7-implementation.md) |
| Use GNSS directly over USB | [Direct Connect](../../docs/t096/direct-connect.md) · [macOS client](../../clients/macos/README.md) |
| Review changes and source origins | [Changelog](CHANGELOG.md) · [Import provenance](imports/README.md) · [Cutover](../../docs/t096/cutover.md) · [Notices](NOTICE.md) |
| Explore the architecture | [Interactive timing schematic](https://ptob.dev/hardware/t096/timing/) · [Papers](../../papers/README.md) · [Evidence](../../evidence/README.md) |
| Explore proposed features | [PC awake timing experiment](../../docs/t096/power-control.md) · [Provisioning design](../../docs/t096/provisioning-design.md) |

Copyright (c) 2026 Jonathan Yantis. Original documentation: [MIT](../../LICENSE).
Preserved dependency notices apply.
