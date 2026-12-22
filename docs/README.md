# Design background

[Install and configure the firmware](firmware-setup.md)

GM7 grandmasters include [T096](t096/build.md) and [HT1](ht1/build.md) on
nRF52840 and the experimental [HV4 primary](hv4/build.md) on ESP32-S3.
See [group setup](GETTING_STARTED.md) for role selection and
[HV4 diagnostics](hv4/diagnostics.md) for continuous GNSS qualification.

The experimental [Pi/M-HAT gateway](../gateways/pi5/README.md) has a separate
[setup guide](pi5/setup.md), [monitoring guide with generic screenshots](../gateways/pi5/dashboard/README.md),
[timing/clock documentation](pi5/README.md) and [USB/PTP continuation plan](pi5/bridge-work.md).
The [Pi gateway study](https://ptob.dev/research/pi5-mhat-time-gateway/) describes
the timing path and results. Its [source and reproduction notes](../papers/pi5-mhat-gateway/README.md)
preserve the final fixed-window population and unmeasured output boundaries.

Start with the **30 October 2026 approved public-review
[PToB Viability preprint](https://ptob.dev/research/ble-timing-mesh-viability/)** for the
current research synthesis. Its [LaTeX source](../papers/ptob-viability-preprint.tex),
[source and evidence audit](../papers/editions/viability-2026-10-30-audit.json)
and [publication approval](../papers/editions/viability-2026-10-30-publication.json)
preserve the reviewed edition and its limits.

For the current profile, see the [PToB 1.0 Standard BLE proposal](../papers/ptob-1-standard-ble-proposal.pdf)
and [relay depth rules](../protocol/rc7-depth/README.md). For historical context, see
[V14 research status](V14_RESEARCH_STATUS.md). The
[V14-RC1 specification](V14_CLOCK_SPEC_RC1.md) is a frozen 12 October reference;
paper editions, wire revisions and physical evidence retain separate identities.

Start with [From passive precision to v12 and T096 R2](V12_TO_R2.md): why periodic
advertising became a mesh requirement, how mesh and client services are being
separated, and where the planned phone/OS GATT service fits.

The [research library](https://ptob.dev/research/#paper-library) brings together
paper summaries and related results. The [paper index](../papers/README.md)
records editions and the [evidence index](../evidence/README.md) links claims
to experiments. Design direction, implemented behavior, and measured outcomes
have different scopes.

The [RC round-trip ranging proposal](t096/round-trip-ranging.md) studies a
GM-granted, low-priority T096 exchange, conditional averaging, shadow-PPS
validation and per-link propagation correction. It includes reproducible
synthetic arithmetic; ranging and automatic compensation are not implemented.

The [PToB LR proposal](ble-long-range-proposal.md) examines a 4 Hz LE Coded S=2
timing service, target compatibility and a relay that follows an ordinary
16 Hz grandmaster while serving LR clients.

The [GM7 operations guide](t096/gm-operations.md) covers ACTIVE/HOT/COLD setup
and observation; the [implementation guide](t096/gm7-implementation.md) defines
current source behavior and compatibility.

The [multi-master mesh proposal](multi-master-mesh.md) describes independent
GM pairs in neighboring areas, relay fallback to a parent area and an optional
bridge that combines two or three references. It includes an offline phase check.

The [time zone contract overview](time-zones.md) describes four authenticated
coarse bytes, dynamic updates and three-period leases. T096 .209 supports GM
location/calendar modes and updates after receiver timing lock; the
[auto-TZ guide](t096/auto-time-zone-plan.md) records coverage and finite results.
[W12/N30 ports](esp32-time-zones.md) consume the same metadata.
The [regional design](time-zone-database.md) and
[manual-wire test plan](t096/time-zone-test-plan.md) retain their dated scope;
physical DST, failover and full certification remain open.

The [CoreS3-SE instrument](../firmware/corese/README.md) provides a dedicated
client and five passive diagnostic pages. Its [build guide](corese/build.md) and
[field provenance](corese/diagnostics.md) distinguish cached mesh roles, current
clock validity, GM uptime and locally observed source-epoch duration.
