#!/usr/bin/env python3
"""Prepare the private, per-boot bridge runtime. Copyright 2026 Jonathan Yantis. MIT."""
import hashlib
import json
import os
from pathlib import Path
import re

from ptp_shadow import phase_adjustment
from bridge_mode import ROOT, PPS, require, write

CONFIG = Path('/etc/ptob/pi5/bridge')
HOST = Path('/proc/device-tree/serial-number')
IMAGE = Path('/opt/ptob/pi5/IMAGE_ID')
BASE = Path('/etc/chrony/chrony.conf')
CLIENT = Path(__file__).resolve().with_name('client.conf')
FIELDS = {'device_id', 'particle_id', 'source', 'version', 'uart', 'gps_mac', 'peer'}


def private(path):
    info = path.lstat()
    require(path.is_file() and not path.is_symlink() and info.st_uid == 0 and
            not info.st_mode & 0o077, 'Unsafe bridge configuration')
    return path.read_text()


def prepare(profile, receiver, token, base, client, serial, image):
    require(profile['serial'] == serial and profile['image_id'] == image,
            'Bridge belongs to a different Pi or image')
    binding = profile['binding']
    phase_adjustment(binding)
    require(set(binding) - {'gm_phase_ns'} == FIELDS
            and binding['version'] in ('0.7.0-bridge','0.7.1-bridge','0.7.2-bridge','0.7.3-bridge','0.7.4-bridge','0.7.5-bridge','0.7.6-bridge','0.7.7-bridge')
            and binding['uart'] == '/dev/ttyAMA0' and re.fullmatch('[0-9a-f]{64}',binding['source'])
            and all(receiver[k] == binding[k] for k in ('device_id','particle_id','uart'))
            and receiver['allowed_sources'] == [binding['source']], 'Unbound receiver')
    require(re.fullmatch('[0-9a-f]{32}', token), 'Invalid direction key')
    require(base.count(PPS) == 1 and base.count('refclock PPS') == 1 and
            'maxslewrate' not in base, 'Changed PPS policy')
    require('clientOnly 1' in client and 'serverOnly' not in client and
            hashlib.sha256(client.encode()).hexdigest() == profile['client_sha256'],
            'Changed PTP client')
    return base.replace(PPS, '# GPIO markers are not clock inputs\nmaxslewrate 60')


def main():
    os.umask(0o077)
    profile = json.loads(private(CONFIG/'profile.json'))
    receiver = private(CONFIG/'receiver.json')
    token = private(CONFIG/'operator').strip()
    client = CLIENT.read_text()
    isolated = prepare(profile, json.loads(receiver), token, BASE.read_text(), client,
                       HOST.read_text().rstrip('\0\n'), IMAGE.read_text().strip())
    require(not (ROOT/'trial-window.json').exists() and not (ROOT/'bridge.lock').exists(),
            'Bridge already used this boot')
    write(ROOT/'chrony.conf', isolated, True)
    write(ROOT/'receiver.json', receiver)
    write(ROOT/'client.conf', client)
    write(ROOT/'operator', token+'\n')
    write(ROOT/'bridge-binding.json', json.dumps(dict(
        profile['binding'], pi_boot=Path('/proc/sys/kernel/random/boot_id').read_text().strip())))


if __name__ == '__main__':
    main()
