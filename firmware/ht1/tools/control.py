#!/usr/bin/env python3
"""Control an exact device-bound HT1 over USB on macOS. No flash writes."""
# Copyright (c) 2026 Jonathan Yantis. SPDX-License-Identifier: MIT
import argparse
from contextlib import contextmanager
import fcntl
import hashlib
import json
import tempfile
import os
from pathlib import Path
import re
import secrets
import select
import subprocess
import sys
import termios
import time
import tty

REPO = Path(__file__).resolve().parents[3]
sys.path.insert(0, str(REPO/'firmware/t096/tools'))
from console_capture import Frames, close_serial, request_cursor, resolve
from ht1_inputs import BOARD, BOUND_MODE, LABEL, OFFLINE_ID, device_config

COMMIT_MARGIN_MS = 1500


def read_binding(build):
    build = build.resolve(strict=True)
    if REPO/'artifacts' not in build.parents:
        raise ValueError('Use an exact native build below the repository artifacts directory')
    image = json.loads((build/'receipt.json').read_text())
    device = json.loads((build/'device.json').read_text())
    label = device['label']
    if (image['artifact_class']!='PTOB_HT1_GMRC' or image['board']!='ht1' or image['source_dirty'] or
        image['enrollment_mode']!=BOUND_MODE or device['board']!=BOARD or
        device['device_id'] in ('0000000000000000', OFFLINE_ID) or
        device!=device_config(device['device_id'], label)):
        raise ValueError('The receipt must be for a clean native, device-bound HT1 image')
    parts = device['device_id'], image['source_sha256'], image['child_commit']
    if any(not re.fullmatch(r'[0-9a-f]{'+str(length)+r'}',part) for part,length in zip(parts,(16,64,40))):
        raise ValueError('Invalid source, revision or factory binding')
    return parts, label


def read_identity(build):
    return read_binding(build)[0]


class Console:
    def __init__(self, fd, port, identity, label=LABEL):
        self.fd, self.port = fd, port
        self.factory, self.source, self.revision = identity
        self.label = label
        self.usb_serial = f'{label}-{self.factory.upper()}'
        self.frames = Frames()
        self.cursor = int(time.time()*1000)&0xffffffff
        self.boot = 0
        self.buffer = b''

    def owner(self):
        if resolve(self.usb_serial, os.getpid()) != self.port:
            raise RuntimeError('HT1 USB mapping changed while its console was owned')

    def query(self, op, *, timeout=2.5, reply=True):
        self.cursor += 1
        if self.cursor>0xffffffff:
            raise OverflowError('HT1 console request cursor exhausted')
        command = f'r2 {self.cursor:08x} {self.factory} {self.source} {self.boot:016x} {op}\n'.encode()
        if os.write(self.fd, command)!=len(command):
            raise OSError('HT1 console command write was incomplete')
        if not reply:
            return
        end = time.monotonic()+timeout
        while time.monotonic()<end:
            if not select.select([self.fd],[],[],max(0,end-time.monotonic()))[0]:
                break
            data = os.read(self.fd,8192)
            if not data:
                raise OSError('HT1 console disconnected')
            self.buffer += data
            while b'\n' in self.buffer:
                line,self.buffer = self.buffer.split(b'\n',1)
                frame = self.frames.feed(line.decode('ascii',errors='replace'))
                if not frame or frame[0]!=self.cursor:
                    continue
                value = frame[1]
                boot = int(value['boot'],16)
                if not boot or (self.boot and boot!=self.boot) or value['source']!=self.source:
                    raise RuntimeError('HT1 returned a different source or boot session')
                if op=='status':
                    if (value['silicon'],value['commit'],value['unit'])!=(self.factory,self.revision,self.label):
                        raise RuntimeError('HT1 runtime identity does not match the build')
                    self.cursor=request_cursor(value,self.cursor)
                self.boot=boot
                return value
            if len(self.buffer)>8192:
                raise ValueError('Unterminated HT1 console frame')
        raise TimeoutError('HT1 timed out waiting for '+op.split()[0])


@contextmanager
def connect(identity, label=LABEL):
    port = resolve(f'{label}-{identity[0].upper()}')
    fd = os.open(port,os.O_RDWR|os.O_NOCTTY|os.O_NONBLOCK)
    try:
        fcntl.ioctl(fd,termios.TIOCEXCL)
        tty.setraw(fd,termios.TCSANOW)
        settings=termios.tcgetattr(fd)
        settings[4]=settings[5]=termios.B115200
        termios.tcsetattr(fd,termios.TCSANOW,settings)
        console=Console(fd,port,identity,label)
        console.owner()
        yield console
    finally:
        release,close=close_serial(fd)
        if close:
            raise OSError('HT1 serial descriptor close failed: '+str(close))
        if release and Path(port).exists():
            raise OSError('HT1 exclusive console release failed: '+str(release))


def archive_journal(console):
    """Save all slots, even when full or persistence has failed."""
    console.owner()
    first = console.query('status')
    if not first['platform_ready'] or first['maintenance'][0] or first['profile'][1]:
        raise RuntimeError('HT1 journal check requires a ready, stable runtime')
    fields = ('silicon', 'source', 'boot')
    results = ('crash_persist_result', 'fault_watchdog_result')
    data = bytearray()
    states = set()
    for index in range(0x200, 0x280):
        row = console.query(f'diag {index:04x}')
        if (row['result'] != 0 or row['chunk'] != index or
                any(row[key] != first[key] for key in fields) or
                not re.fullmatch(r'[0-9a-fA-F]{128}', row['hex'])):
            raise RuntimeError(f'Invalid HT1 diagnostic chunk {index:04x}')
        states.add(tuple(row[key] for key in results))
        data.extend(bytes.fromhex(row['hex']))
    console.owner()
    raw = bytes(data)
    parent = REPO/'artifacts'/'local'/'ht1-journals'
    parent.mkdir(mode=0o700, parents=True, exist_ok=True)
    directory = Path(tempfile.mkdtemp(dir=parent))
    info = {k: first[k] for k in (*fields, 'unit', 'commit', 'version')}
    info['sha256'] = hashlib.sha256(raw).hexdigest()
    info['free'] = sum(raw[i:i+512] == b'\xff'*512 for i in range(0, 8192, 512))
    info['persistence'] = [dict(zip(results, pair)) for pair in sorted(states)]
    for name, payload in [('journal.bin', raw), ('journal.json', json.dumps(info).encode())]:
        path = directory/name
        with path.open('xb') as stream:
            stream.write(payload)
            stream.flush()
            os.fsync(stream.fileno())
            if hasattr(fcntl, 'F_FULLFSYNC'):
                fcntl.fcntl(stream.fileno(), fcntl.F_FULLFSYNC)
        if path.read_bytes() != payload:
            raise OSError('HT1 journal archive readback failed')
    for folder in (directory, parent, parent.parent):
        fd = os.open(folder, os.O_RDONLY)
        try:
            os.fsync(fd)
        finally:
            os.close(fd)
    print(f"{first['unit']} journal {info['free']}/16 free, archive {directory}", file=sys.stderr)
    if len(states) != 1 or any(type(v) is not int or v not in (-2, 0) for v in next(iter(states))):
        raise RuntimeError('HT1 fault persistence changed or failed. Review the archive.')
    return directory


def require_empty(console):
    directory = archive_journal(console)
    if (directory/'journal.bin').read_bytes() != b'\xff'*8192:
        raise RuntimeError('HT1 has fault records. Stop for reviewed diagnostic maintenance.')
    return directory


def maintenance_binding(build, unit):
    """For common images the reviewed lab binding lives outside the image."""
    if unit is None:
        return read_binding(build)
    factory, label = unit
    if (not re.fullmatch('[0-9a-f]{16}',factory) or factory in ('0'*16,OFFLINE_ID)
            or not re.fullmatch('HT1-[1-9]',label)):
        raise ValueError('Invalid maintenance unit')
    build = build.resolve(strict=True)
    if REPO/'artifacts' not in build.parents:
        raise ValueError('Expected a local build')
    r = json.loads((build/'receipt.json').read_text())
    if not r.get('common_image'):
        identity, alias = read_binding(build)
        if (identity[0],alias) != unit:
            raise ValueError('Installed unit mismatch')
        return identity, alias
    from inspect_build import inspect
    sys.path.insert(0,str(REPO/'tools'))
    from firmware_artifacts import verify_bundle
    verify_bundle(build)
    inspect(build)
    if (r['board']!='ht1' or r['artifact_class']!='PTOB_HT1_GMRC'
            or r['status']!='BUILD_COMPLETE_PHYSICAL_UNKNOWN' or r['source_dirty'] is not False
            or not re.fullmatch('[0-9a-f]{64}',r['source_sha256'])
            or not re.fullmatch('[0-9a-f]{40}',r['child_commit'])):
        raise ValueError('Invalid common HT1 candidate')
    return (factory,r['source_sha256'],r['child_commit']), 'HT1'+factory[-2:]


def update_firmware(installed, candidate, *, clear, install, unit=None):
    """Run reviewed host actions once, with exact-build journal checks around them.

    The caller owns the maintenance job. Actions acquire exclusive USB ownership
    and return only after application and protected-region readback and reboot.
    """
    previous, label = maintenance_binding(installed,unit)
    target, alias = maintenance_binding(candidate,unit)
    if (unit is None and label != alias) or previous[0] != target[0]:
        raise ValueError('HT1 update bindings disagree')

    def capture(identity, clean):
        owner = unit[1] if unit else label
        with Path(f'/tmp/ptob-lab-{owner}.lock').open('a') as lock:
            fcntl.flock(lock, fcntl.LOCK_EX | fcntl.LOCK_NB)
            with connect(identity, alias if identity==target else label) as console:
                path = require_empty(console) if clean else archive_journal(console)
                return path, json.loads((path/'journal.json').read_text())

    path, before = capture(previous, False)
    if before['free'] != 16:
        clear(path)
        path, cleared = capture(previous, True)
        if cleared['boot'] == before['boot']:
            raise RuntimeError('HT1 did not reboot after journal maintenance')
    else:
        cleared = before
    install()
    final, after = capture(target, True)
    if after['boot'] in (cleared['boot'], before['boot']):
        raise RuntimeError('HT1 update did not produce a fresh boot')
    return final


def arm_dfu(console):
    require_empty(console)
    _drain_to_dfu(console)


def _drain_to_dfu(console):
    _drain(console, 'commit')


def enter_setup(console):
    """Request a one-shot setup boot on a verified common image."""
    _drain(console, 'setup')


def _drain(console, operation):
    """Same deadline and owner checks for either reset destination."""
    if operation not in ('commit','setup'):
        raise ValueError('Unknown reset destination')
    first=console.query('status')
    if not first['platform_ready'] or first['maintenance'][0] or first['profile'][1]:
        raise RuntimeError('HT1 requires ready, idle firmware before guarded DFU')
    until=time.monotonic()+10
    network=console.query('network')
    while network['diag_state']==3 and time.monotonic()+2.5<until:
        time.sleep(0.2)
        network=console.query('network')
    if network['diag_state']==3 or network['serving']:
        raise RuntimeError('HT1 is serving the mesh or its diagnostic owner is busy')
    console.owner()
    nonce=f'{secrets.randbits(64) or 1:016x}'
    ready_sent=time.monotonic()
    drained=console.query(f'prepare {nonce}')
    if drained['result']:
        raise RuntimeError('HT1 DFU prepare was refused')
    until=time.monotonic()+42
    while drained['maintenance'][0]==1 and time.monotonic()+2.5<until:
        time.sleep(0.1)
        ready_sent=time.monotonic()
        drained=console.query('status')
    if (drained['maintenance'][0]!=2 or drained['close'][:2]!=[0,True] or
        drained['rf']!='OFF' or drained['ui_close_result']):
        raise RuntimeError('HT1 did not complete its original owner drain')
    network=console.query('network')
    if network['active'] or not network['closed'] or network['error'] or network['diag_state']==3:
        raise RuntimeError('HT1 mesh or diagnostic owner did not drain cleanly')
    console.owner()
    margin=drained['maintenance'][2]-drained['uptime_ms']-(time.monotonic()-ready_sent)*1000
    if margin<COMMIT_MARGIN_MS:
        raise TimeoutError('HT1 original DFU READY deadline is too close')
    console.query(f'{operation} {nonce}',reply=False)
    # A completed write can still be queued in macOS CDC. Keep DTR asserted
    # through delivery of the one-way commit. Never resend or extend READY.
    time.sleep(1)


def usb_drive(factory, volume):
    tree=subprocess.check_output(['/usr/sbin/ioreg','-r','-c','IOUSBHostDevice','-l','-w','0'],text=True,timeout=5)
    devices=re.split(r'(?m)(?=^\+-o )',tree)
    matches=[d for d in devices if factory in {s.casefold() for s in re.findall(r'"USB Serial Number" = "([^"]+)"',d)}]
    if not matches:
        return None
    if len(matches)!=1 or any(descriptor not in matches[0] for descriptor in (
        '"idVendor" = 9114','"idProduct" = 113','"USB Product Name" = "mesh_node_t1"')):
        raise RuntimeError('HT1 bootloader USB identity is ambiguous')
    mounts=subprocess.check_output(['/sbin/mount'],text=True,timeout=5)
    match=re.search(rf'^/dev/(disk\d+) on {re.escape(str(volume))} \(msdos,',mounts,re.M)
    if not match:
        return None
    if volume.resolve()!=volume or f'"BSD Name" = "{match[1]}"' not in matches[0]:
        raise RuntimeError('The boot drive is not under the verified HT1 USB ancestor')
    info=set((volume/'INFO_UF2.TXT').read_text().splitlines())
    if not {'Model: mesh-node-t1','Board-ID: mesh-node-t1','SoftDevice: S140 6.1.1'}<=info:
        raise RuntimeError('Unexpected HT1 board ID or SoftDevice')
    return '/dev/'+match[1]


def main():
    parser=argparse.ArgumentParser(description=__doc__)
    parser.add_argument('operation',choices=('status','events','gm','rc','check-journal','enter-dfu','leave-dfu'))
    parser.add_argument('--build',type=Path,required=True)
    parser.add_argument('--volume',type=Path,default=Path('/Volumes/mesh-node-t'))
    parser.add_argument('--cursor',type=int,default=0,help='Last received event sequence in this boot')
    args=parser.parse_args()
    if not 0<=args.cursor<=0xffffffff:
        parser.error('The event cursor must be within the unsigned 32-bit range')
    identity,label=read_binding(args.build)
    with Path(f'/tmp/ptob-lab-{label}.lock').open('a') as lock:
        fcntl.flock(lock,fcntl.LOCK_EX|fcntl.LOCK_NB)
        if args.operation=='leave-dfu':
            disk=usb_drive(identity[0],args.volume)
            if not disk:
                raise RuntimeError('The exact HT1 bootloader must be mounted for eject')
            subprocess.run(['/usr/sbin/diskutil','eject',disk],check=True,timeout=15)
            deadline=time.monotonic()+20
            while time.monotonic()<deadline:
                try:
                    port=resolve(f'{label}-{identity[0].upper()}')
                except (OSError,TimeoutError):
                    time.sleep(0.5)
                    continue
                if port:
                    with connect(identity,label) as console:
                        if console.query('status')['platform_ready']:
                            require_empty(console)
                            print(f'{label} returned to its verified application.')
                            return
            raise TimeoutError(f'Bootloader ejected, but verified {label} app did not return')
        with connect(identity,label) as console:
            if args.operation=='check-journal':
                require_empty(console)
                return
            if args.operation=='enter-dfu':
                arm_dfu(console)
            else:
                status=console.query('status')
                if args.operation=='events':
                    event=console.query(f'events {args.cursor:08x}')
                    console.owner()
                    print(json.dumps(event))
                    return
                if args.operation in ('gm','rc') and bool(status['profile'][0])!=(args.operation=='rc'):
                    console.owner()
                    response=console.query('profile '+args.operation)
                    if response['result']:
                        raise RuntimeError('HT1 profile switch refused')
                    deadline=time.monotonic()+42
                    while time.monotonic()+2.5<deadline:
                        status=console.query('status')
                        if not status['profile'][1] and bool(status['profile'][0])==(args.operation=='rc'):
                            break
                        time.sleep(0.2)
                    else:
                        raise TimeoutError('HT1 profile did not reach its requested state')
                print(json.dumps(dict(unit=label,profile='RC' if status['profile'][0] else 'GM',
                    pending=bool(status['profile'][1]),ready=status['platform_ready'],boot=status['boot'])))
                return
        deadline=time.monotonic()+45
        while time.monotonic()<deadline:
            if usb_drive(identity[0],args.volume):
                print(f'{label} entered its verified UF2 bootloader.')
                return
            time.sleep(0.75)
        raise TimeoutError(f'Original commit did not enumerate the exact {label} bootloader')


if __name__=='__main__':
    main()
