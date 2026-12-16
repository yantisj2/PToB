#!/usr/bin/env python3
"""Build a Raspberry Pi 5 GNSS SD-card image from a verified Raspberry Pi OS base. MIT."""

import argparse
import base64
import hashlib
import ipaddress
import json
import os
from pathlib import Path
import re
import shutil
import struct
import subprocess
import tempfile
import uuid
from zoneinfo import ZoneInfo, ZoneInfoNotFoundError

HERE = Path(__file__).resolve().parent
PI5 = HERE.parent
BASE_URL = ('https://downloads.raspberrypi.com/raspios_lite_arm64/images/'
            'raspios_lite_arm64-2026-12-11/2026-12-11-raspios-trixie-arm64-lite.img.xz')
BASE_SHA256 = '90ecad90745ae6eaaed5d3ae1641496ad076d77a9117a752ed98afbbd6ad92d4'
INSTALL = '/opt/ptob/pi5-gnss'
SETUP_UNIT = 'ptob-gnss-install.service'


def digest(path, offset=0):
    with path.open('rb') as file:
        file.seek(offset)
        return hashlib.file_digest(file, 'sha256').hexdigest()


def partition_offsets(image):
    with image.open('rb') as file:
        mbr = file.read(512)
        boot_start, boot_count = struct.unpack_from('<II', mbr, 454)
        root_start, root_count = struct.unpack_from('<II', mbr, 470)
        if (mbr[510:] != b'\x55\xaa' or mbr[450] != 0x0c or mbr[466] != 0x83
                or not 0 < boot_start < boot_start + boot_count <= root_start
                or not 0 < root_count or (root_start + root_count) * 512 > image.stat().st_size):
            raise ValueError('unexpected Raspberry Pi OS partition layout')
        file.seek(root_start * 512 + 1024 + 56)
        if file.read(2) != b'\x53\xef':
            raise ValueError('base root filesystem is not ext4')
    return boot_start * 512, root_start * 512


def boot_read(image_arg, filename):
    return subprocess.check_output(['mtype', '-i', image_arg, '::' + filename])


def boot_files(image_arg, payload, network):
    config = boot_read(image_arg, 'config.txt').decode().rstrip()
    cmdline = boot_read(image_arg, 'cmdline.txt').decode().split()
    cmdline = [arg for arg in cmdline if not re.match(r'^console=(?:serial0|ttyAMA0)(?:,|$)', arg)]
    return {
        'config.txt': (config + '\n\n[pi5]\n# Hacker Gadgets Raspberry Pi AIO GNSS\n'
                       'dtoverlay=uart0-pi5\ndtoverlay=ptob-gnss-pps\n\n[all]\n').encode(),
        'cmdline.txt': (' '.join(cmdline) + '\n').encode(),
        'user-data': ('#cloud-config\n' + json.dumps(payload, indent=2) + '\n').encode(),
        'network-config': (json.dumps(network, indent=2) + '\n').encode(),
        'meta-data': f'dsmode: local\ninstance-id: ptob-pi5-gnss-{uuid.uuid4()}\n'.encode(),
    }


def seed(args):
    profile = json.loads(args.wifi_profile.expanduser().read_text()) if args.wifi_profile else {}
    user = args.username or profile.get('username') or 'ptob'
    zone = args.timezone or profile.get('timezone') or 'Etc/UTC'
    if not re.fullmatch(r'[a-z_][a-z0-9_-]{0,30}', user) or user in {'root', 'daemon', 'nobody'}:
        raise ValueError('choose a regular Linux account name')
    if not re.fullmatch(r'[a-z0-9](?:[a-z0-9-]{0,61}[a-z0-9])?', args.hostname):
        raise ValueError('choose a single lowercase DNS hostname')
    try:
        ZoneInfo(zone)
    except (ValueError, ZoneInfoNotFoundError):
        raise ValueError('choose an installed IANA time zone') from None

    public_keys = args.ssh_public_key or [profile.get('ssh_public_key_file')]
    keys = []
    for public_key in public_keys:
        key = Path(public_key).expanduser().read_text().split() if public_key else []
        if (len(key) < 2 or not re.fullmatch(r'(?:ssh-(?:ed25519|rsa)|ecdsa-sha2-nistp(?:256|384|521))', key[0])
                or not re.fullmatch(r'[A-Za-z0-9+/]+={0,2}', key[1])):
            raise ValueError('supply an OpenSSH public key with --ssh-public-key')
        keys.append(' '.join(key[:2]))

    cidrs = [str(ipaddress.ip_network(value, strict=False)) for value in args.ntp_allow]
    configs = ('ptp4l.conf', 'chrony.conf', 'chrony-pps.conf', '61-ptob-gnss-pps.rules', 'ptob-gnss-gpsd.service',
               'ptob-gnss-phc.service', 'ptob-gnss-ptp.service')
    payload = {f'{INSTALL}/{name}': (HERE / 'config' / name).read_bytes() for name in configs}
    payload.update({f'{INSTALL}/{name}': (HERE / name).read_bytes()
                    for name in ('install.sh', 'capture.py', 'gnss_status.py')})
    dashboard = HERE / 'dashboard'
    for name in ('server.py', 'static/index.html', 'static/app.js', 'static/style.css'):
        payload[f'{INSTALL}/dashboard/{name}'] = (dashboard / name).read_bytes()
    dashboard_unit = 'ptob-gnss-dashboard.service'
    payload[f'/etc/systemd/system/{dashboard_unit}'] = (dashboard / dashboard_unit).read_bytes()
    payload.update({f'{INSTALL}/{name}': (PI5 / 'tools' / name).read_bytes()
                    for name in ('clock_chain.py', 'pps_capture.py')})
    payload[f'{INSTALL}/clients.conf'] = ('# Explicit NTP client networks\n' +
                                          ''.join(f'allow {cidr}\n' for cidr in cidrs)).encode()
    payload[f'/etc/systemd/system/{SETUP_UNIT}'] = (HERE / 'config' / SETUP_UNIT).read_bytes()
    user_data = dict(hostname=args.hostname, manage_etc_hosts=True, timezone=zone, enable_ssh=True,
                     ssh_pwauth=False, ssh_deletekeys=True,
                     users=[dict(name=user, groups='adm,dialout,sudo', shell='/bin/bash', lock_passwd=True,
                                 sudo='ALL=(ALL) NOPASSWD:ALL', ssh_authorized_keys=keys)],
                     write_files=[dict(path=path, permissions='0644', encoding='b64',
                                       content=base64.b64encode(content).decode())
                                  for path, content in sorted(payload.items())],
                     runcmd=[['sh', '-c', 'ssh-keygen -lf /etc/ssh/ssh_host_ed25519_key.pub >/dev/console'],
                             ['systemctl', 'daemon-reload'],
                             ['systemctl', 'enable', '--no-block', '--now', SETUP_UNIT]])
    config = dict(version=2, renderer='NetworkManager',
                  ethernets=dict(eth0=dict(dhcp4=True, optional=True)))
    if profile:
        wifi = profile.get('network', {})
        ssid, psk, country = (wifi.get(field, '') for field in ('ssid', 'password', 'country'))
        if (wifi.get('mode') != 'wifi' or not 1 <= len(ssid.encode()) <= 32
                or not re.fullmatch(r'[A-Z]{2}', country)
                or not (8 <= len(psk.encode()) <= 63 or re.fullmatch(r'[0-9a-fA-F]{64}', psk))):
            raise ValueError('Wi-Fi profile needs an SSID, ISO country code and WPA personal key')
        access_point = {'password': psk}
        if wifi.get('hidden'):
            access_point['hidden'] = True
        config['wifis'] = {'wlan0': {'dhcp4': True, 'optional': True, 'regulatory-domain': country,
                                    'access-points': {ssid: access_point}}}
    return user_data, {'network': config}, payload


def build(args):
    output = args.output.absolute()
    receipt_path = output.with_name(output.name + '.json')
    if not output.name.endswith('.img.xz') or output.exists() or receipt_path.exists():
        raise ValueError('choose a new .img.xz path and matching unused receipt path')
    for tool in ('mcopy', 'mtype', 'dtc', 'xz'):
        if not shutil.which(tool):
            raise ValueError(f'install {tool} before building the image')
    user_data, network, payload = seed(args)
    if digest(args.base) != BASE_SHA256:
        raise ValueError('Raspberry Pi OS compressed image SHA-256 does not match the pinned base')

    with tempfile.TemporaryDirectory(prefix='.pi5-gnss-', dir=output.parent) as directory:
        work = Path(directory)
        image = work / 'disk.img'
        archive = work / 'disk.img.xz'
        with image.open('wb') as file:
            subprocess.run(['xz', '-dc', '--', str(args.base)], stdout=file, check=True)
        boot_offset, root_offset = partition_offsets(image)
        root_before = digest(image, root_offset)
        image_arg = f'{image}@@{boot_offset}'
        boot_read(image_arg, 'overlays/uart0-pi5.dtbo')
        files = boot_files(image_arg, user_data, network)
        overlay = work / 'ptob-gnss-pps.dtbo'
        subprocess.run(['dtc', '-@', '-I', 'dts', '-O', 'dtb', '-o', str(overlay),
                        str(HERE / 'config/ptob-gnss-pps.dts')], check=True)
        files['overlays/' + overlay.name] = overlay.read_bytes()
        for name, content in files.items():
            local = work / Path(name).name
            local.write_bytes(content)
            subprocess.run(['mcopy', '-o', '-i', image_arg, str(local), '::' + name], check=True)
            if boot_read(image_arg, name) != content:
                raise ValueError(f'boot partition readback mismatch for {name}')
        if partition_offsets(image) != (boot_offset, root_offset) or digest(image, root_offset) != root_before:
            raise ValueError('root partition changed during boot partition provisioning')
        with archive.open('wb') as file:
            subprocess.run(['xz', '-T4', '-1', '-c', '--', str(image)], stdout=file, check=True)
        subprocess.run(['xz', '-t', str(archive)], check=True)
        manifest = dict(schema=1, base_url=BASE_URL, base_sha256=BASE_SHA256,
                        image=output.name, sha256=digest(archive), uncompressed_sha256=digest(image),
                        bytes=archive.stat().st_size, uncompressed_bytes=image.stat().st_size,
                        stock_rootfs_sha256=root_before, hostname=args.hostname,
                        username=user_data['users'][0]['name'], wifi_configured=bool(args.wifi_profile),
                        payload_sha256={name: hashlib.sha256(content).hexdigest()
                                        for name, content in sorted(payload.items())},
                        boot_readback_verified=True, hardware_boot_verified=False)
        receipt = work / 'receipt.json'
        receipt.write_text(json.dumps(manifest, indent=2) + '\n')
        os.link(receipt, receipt_path)
        try:
            os.link(archive, output)
        except OSError:
            receipt_path.unlink()
            raise
    return manifest


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('--base', required=True, type=Path, help='pinned Raspberry Pi OS .img.xz')
    parser.add_argument('--output', required=True, type=Path)
    parser.add_argument('--hostname', default='ptob-pi5-gnss')
    parser.add_argument('--username')
    parser.add_argument('--timezone')
    parser.add_argument('--wifi-profile', type=Path, help='private JSON provisioning profile')
    parser.add_argument('--ssh-public-key', action='append', type=Path)
    parser.add_argument('--ntp-allow', action='append', default=[], metavar='CIDR')
    args = parser.parse_args()
    os.umask(0o077)
    try:
        manifest = build(args)
    except (OSError, ValueError, subprocess.CalledProcessError) as error:
        parser.exit(1, f'Image build failed: {error}\n')
    print(f'Image: {args.output.absolute()}\nSHA-256: {manifest["sha256"]}')


if __name__ == '__main__':
    main()
