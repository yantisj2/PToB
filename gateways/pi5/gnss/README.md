# Raspberry Pi 5 standalone GPS timing reference

Copyright (c) 2026 Jonathan Yantis. MIT.

This profile targets a Raspberry Pi 5 Model B, including the 4 GB model, with
the **Hacker Gadgets RTL-SDR/LoRa/GPS/RTC HAT for Raspberry Pi**. It uses
Raspberry Pi OS Lite, arm64, Debian 13. After package installation it can
discipline the Pi and serve timing without the BLE mesh or an Internet time
source. Independent UTC calibration is pending. Check the HAT silkscreen and
revision against the [manufacturer's instructions](https://hackergadgets.com/pages/rpi-aio-instruction).

| Stage | Reference configuration |
| --- | --- |
| GPS time of day | HAT UART on GPIO14/15, physical pins 8/10, `/dev/ttyAMA0`, 9600 baud. gpsd reads the receiver without reconfiguring it. |
| GPS pulse | SW1-2 to BCM GPIO6, physical pin 31. Linux `pps-gpio` timestamps the rising edge and udev identifies it as `/dev/pps-gnss`. |
| System clock | chrony pairs kernel PPS (`GPPS`) with coarse GPS UTC seconds (`NMEA`). chrony owns `CLOCK_REALTIME`. |
| NTP | chrony on UDP 123. Loopback is allowed by default. Set an explicit lab client CIDR to serve other hosts. |
| Ethernet PTP | `phc2sys` transfers system time to the `eth0` PHC using the kernel TAI offset. Guarded `ptp4l` uses hardware packet timestamps, L2, E2E, domain 24, two-step, server-only, class 248 and unknown accuracy. |

Use the HAT's GPS antenna with sky view. For the documented board revision,
set **SW1-2 ON** and leave SW1-4, SW1-5 and SW1-6 off for this profile. Select
SW1-1 and SW1-3 for the intended backup and constellation behavior using the
board guide. Leave the SDR USB disconnected for the GPS-only bench. The image
configures the UART and PPS overlays. LoRa, SDR, HAT RTC and GPIO/CPU tuning
are outside this setup.

## Build and flash an image

Use Python 3.11+, `mtools`, `dtc`, `xz`, and `curl` on Linux or macOS. Build in
the checkout, with the output under ignored `artifacts/`. The builder verifies
the vendor SHA-256, modifies a regular file, reads back each boot partition
change, verifies the stock root filesystem digest and tests the XZ stream.
Allow about 5 GB of free working space. [Raspberry Pi OS downloads](https://www.raspberrypi.com/software/operating-systems/)

```sh
umask 077
mkdir -p artifacts/pi5-gnss
curl -fL -o artifacts/pi5-gnss/raspios-lite.img.xz \
  https://downloads.raspberrypi.com/raspios_lite_arm64/images/raspios_lite_arm64-2026-12-11/2026-12-11-raspios-trixie-arm64-lite.img.xz
python3 gateways/pi5/gnss/build_image.py \
  --base artifacts/pi5-gnss/raspios-lite.img.xz \
  --ssh-public-key "$HOME/.ssh/id_ed25519.pub" \
  --output artifacts/pi5-gnss/ptob-pi5-gnss.img.xz
```

Set `--hostname` for each Pi. The default login is `ptob`. To provision Wi-Fi,
pass `--wifi-profile /path/to/private-profile.json`. The profile accepts
`username`, `timezone`, and a `network` object containing `mode` (`wifi`),
`ssid`, `country` (two uppercase letters), `password` (WPA personal), and
optional `hidden` (boolean). Keep the profile and resulting image private. The
Wi-Fi passphrase is readable from the boot partition. Supply only OpenSSH public
keys to the image builder. For wired provisioning, keep the Ethernet segment
isolated from production PTP domains. `--ntp-allow CIDR` may be supplied more than
once to admit known NTP clients at build time.

In Raspberry Pi Imager, select **Use custom** and the resulting `.img.xz`.
Select the intended microSD card, skip additional customization and leave
write verification enabled. Flashing erases that selected card. First boot
generates new SSH host keys. Verify the ED25519 fingerprint from the physical
boot console before accepting it by SSH. Connect to `ptob@ptob-pi5-gnss.local`
or use the address assigned by DHCP.

First boot needs access to the Raspberry Pi OS package repositories. Cloud-init
sets up SSH and schedules `ptob-gnss-install.service`, which retries failed
package installation. The setup records package versions under
`/var/lib/ptob/pi5-gnss/`. After packages are installed the timing path works
from local GNSS. Give the receiver a clear sky view for a cold fix.

## Check GPS, PPS and local NTP

```sh
sudo cloud-init status --long
sudo journalctl -b -u ptob-gnss-install --no-pager
systemctl status ptob-gnss-gpsd chrony --no-pager
cgps -s
sudo timeout 12s ppstest /dev/pps-gnss
chronyc -n sources -v
chronyc tracking
ss -lun '( sport = :123 )'
```

Look for a valid UTC fix, advancing PPS assertions, `#* GPPS`, a reachable
`NMEA` row, and normal leap status. NMEA is coarse and is configured as the
PPS lock source. Its single-sample filter lets the guard see the one-second
serial cadence. The guard uses chrony's last accepted sample age and reach
history, so an empty poll can coexist with a fresh observation. It requires
an advancing kernel PPS assertion, a selected GPPS sample at most eight seconds
old and a serial sample at most three seconds old. The GPPS age includes the
time already elapsed since the filtered sample's effective timestamp.
The provisional UART offset is an acquisition setting. Check
whole-second agreement against an independent known UTC reference before
relying on either server. A stuck pulse or an incorrect whole second can look
plausible in phase-only statistics.

### GPS fix with no PPS

GPS position and UTC sentences reach the Pi over the UART. PPS reaches a
different pin through SW1-2. With the board oriented as in the vendor's top
photo, position 2 is the second slider from the top and `ON` is toward the round
battery. The photo identifies separate `PPS GPIO6` and `BIAS-T` LEDs. Follow the
markings on your board revision. [Annotated HAT and switch guide](https://hackergadgets.com/pages/rpi-aio-instruction)

With a steady fix, compare raw GPIO6 levels with the kernel PPS count:

```sh
sudo timeout --signal=INT 12s stdbuf -oL pinctrl poll 6
sudo timeout 12s ppstest /dev/pps-gnss
```

The pin monitor prints the initial level and any transitions. Transitions at
GPIO6 with a static kernel count point to the PPS binding or interrupt path.
If GPIO6 stays flat, check SW1-2 and the HAT header connection. To isolate the
board-level failure, compare the waveform on the GNSS side of SW1-2 with the
waveform at header pin 31, using board ground as the reference. A pulse on the
receiver side alone points to the switch or the path to the header. Receiver
settings and serial timing messages can describe a scheduled pulse. An
electrical observation confirms the pulse reached the pin.

For a LAN NTP client, add `allow YOUR_BENCH_CIDR` to
`/etc/chrony/ptob-gnss.d/clients.conf`, check `sudo chronyd -p`, and restart
chrony outside a capture. Query from an admitted peer to verify wire replies.
On GNSS loss, chrony's ordinary holdover and leap handling governs NTP. It has
no local-stratum override.

## Repeat the BLE HAT PPS experiment

With GNSS locked and Ethernet unplugged, record a fixed 600-second window on the
GNSS Pi using the same phase and tail statistics as the
[BLE HAT experiment](../../../evidence/pi5/2026-11-02/README.md).

```sh
python3 /opt/ptob/pi5-gnss/capture.py --seconds 600 --out "$HOME/gps-pps-600.json"
```

Archive the complete window, GNSS eligibility, missing opportunities, phase RMS,
absolute P99 and maximum, OS/package versions, power and thermal conditions and
workload. Retain failed attempts and loss/recovery windows. Compare the GPIO IRQ
phase populations on their own terms. GPIO phase RMS is the root mean square
distance from each Linux PPS timestamp to the nearest local system-clock
second. The timestamps include interrupt-path variation and the response of
the GPPS-disciplined clock. Chrony's tracking RMS is its separate servo
estimate. Independent UTC or electrical output measurements need their own
witness and uncertainty budget.

On a reviewed kernel with the matching RP1 kernel headers and a C compiler,
run the [input-only RP1 PPS observer](../pio/README.md#capture) from the
checkout with `--target gps`. It records GPIO6 on the RP1 clock with 40 ns
ticks and pairs these edges with Linux PPS assertions. Use within-block period
scatter for the capture comparison. The RP1 oscillator is uncalibrated, and
the firmware markers add a wider bracket when relating its edges to system
time. The GPS profile uses the driver interface and sends no samples to chrony.

## Verify Ethernet timing

```sh
ethtool -T eth0
cat /run/ptob-gnss-clocks/{transfer,server}.json
sudo journalctl -b -u ptob-gnss-phc -u ptob-gnss-ptp --no-pager
```

The PTP child requires Ethernet carrier, fresh GNSS serial and PPS observations,
chrony selecting `GPPS` with normal leap status, a valid kernel TAI offset and a
settled system–PHC check. It withdraws on a failed check. The same conservative
[PHC health fence](../../../docs/pi5/clock-chain.md) is used here. Expect the
server to wait with the cable unplugged. The monitor uses the shortest valid
kernel cross-timestamp bracket when the Ethernet driver supports
`PTP_SYS_OFFSET_EXTENDED`. On older drivers it brackets a userspace PHC read.
Both measurements are local to the Pi. For wired testing, configure the other
Pi as a matching client on an isolated link. The [direct P2P comparison](../../../docs/pi5/clock-chain.md#direct-l2-p2p-comparison)
keeps the local PPS system discipline on both Pis. On the server, once the child
is running, inspect the actual PTP port and announce dataset:

```sh
sudo pmc -u -b 0 -d 24 -s /run/ptob-ptp4lro 'GET PORT_DATA_SET' 'GET TIME_PROPERTIES_DATA_SET'
```

Capture acquisition, GPS loss, cable flap and recovery at both ends. The
Pi's Ethernet PHC timestamps frames. The HAT's PPS enters through GPIO IRQ
capture, and peer packet liveness alone cannot quantify output accuracy.
See the [linuxptp timescale documentation](https://www.linuxptp.org/documentation/phc2sys/).

## Standalone timing monitor

The optional [HTTP monitor](dashboard/) shows serial fix and satellite counts,
kernel PPS phase, chrony selection, system-to-PHC readings and the Ethernet
guard. Choose a 1- or 5-minute chart window. Each newly observed fresh PPS
assertion can contribute one phase point relative to a system-clock second.
The PHC chart shows residual against local system TAI for the current local or
verified-peer source. Missing points leave gaps. Chart counts and RMS describe
the plotted points. The Ethernet panel shows live P2P delay and receiving servo
offset when available alongside the latest completed link test. **Export
observations** downloads up to six minutes of one-second timing data as JSON.
The buffer lives in memory and empties on restart. The server exposes timing
status without position, enrollment or clock controls.

New images include the dashboard files and service. To add them to an existing
image, copy `dashboard/server.py` and `dashboard/static/` under
`/opt/ptob/pi5-gnss/dashboard/`, then install `dashboard/ptob-gnss-dashboard.service`
under `/etc/systemd/system/` and run `sudo systemctl daemon-reload`. The service
requires explicit enablement and defaults to `http://127.0.0.1:8080/`.
For a bench LAN, set `PTOB_DASHBOARD_ARGS` in `/etc/ptob/pi5-gnss/dashboard.env`
to a `--bind` IPv4 address and explicit `--allow` IPv4 client CIDRs. Start with
`sudo systemctl enable --now ptob-gnss-dashboard`. This listener is HTTP on the
selected private interface.

## Offline verification

```sh
python3 -B -m unittest discover -s gateways/pi5/tests -v
bash -n gateways/pi5/gnss/install.sh
```
