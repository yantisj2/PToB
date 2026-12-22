#!/bin/bash
# Copyright (c) 2026 Jonathan Yantis. SPDX-License-Identifier: MIT
set -euo pipefail

[[ $(uname -m) == aarch64 ]]
[[ $(tr -d '\000' </proc/device-tree/model) == 'Raspberry Pi 5 Model B'* ]]
# Reject accidental use on the existing BLE system or on a different OS image.
[[ ! -e /opt/ptob/pi5/IMAGE_ID && -e /boot/firmware/overlays/ptob-gnss-pps.dtbo ]]

cd /opt/ptob/pi5-gnss
state=/var/lib/ptob/pi5-gnss
install -d -m 0755 "$state"
cp -a /etc/os-release "$state/os-release"

export DEBIAN_FRONTEND=noninteractive
apt-get -o Acquire::Retries=2 update -o APT::Update::Error-Mode=any

# Package defaults must not start an additional servo or own the GPS UART.
systemctl mask gpsdctl@.service ptp4l@.service phc2sys@.service
systemctl mask --now systemd-timesyncd.service chrony.service gpsd.service gpsd.socket \
    timemaster.service serial-getty@ttyAMA0.service
packages=(chrony gpsd gpsd-clients pps-tools linuxptp ethtool tzdata-legacy)
apt-get -o Acquire::Retries=2 install -y --no-install-recommends "${packages[@]}"
test -f /usr/share/zoneinfo/right/UTC

install -d -m 0755 /etc/chrony/ptob-gnss.d /etc/ptob/pi5-gnss /etc/systemd/system/chrony.service.d
install -m 0644 chrony.conf /etc/chrony/chrony.conf
install -m 0644 chrony-pps.conf /etc/systemd/system/chrony.service.d/ptob-gnss-pps.conf
if [[ ! -e /etc/chrony/ptob-gnss.d/clients.conf ]]; then
    install -m 0644 clients.conf /etc/chrony/ptob-gnss.d/clients.conf
fi
install -m 0644 ptp4l.conf /etc/ptob/pi5-gnss/ptp4l.conf
install -m 0644 ptob-gnss-{gpsd,phc,ptp}.service /etc/systemd/system/
install -m 0644 61-ptob-gnss-pps.rules /etc/udev/rules.d/
chronyd -p >/dev/null
udevadm control --reload
udevadm trigger --action=add --subsystem-match=pps
udevadm settle --timeout=10
test -c /dev/pps-gnss
systemctl unmask chrony.service
systemctl daemon-reload
systemd-analyze verify /etc/systemd/system/ptob-gnss-{gpsd,phc,ptp}.service
systemctl enable --now chrony.service
systemctl enable --no-block --now ptob-gnss-{gpsd,phc,ptp}.service
dpkg-query -W -f='${Package}\t${Version}\n' "${packages[@]}" > "$state/package-versions.tsv"
touch "$state/packages-ready"
