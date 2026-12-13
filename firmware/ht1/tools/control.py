#!/usr/bin/env python3
"""Control an exact device-bound HT1 over USB on macOS. No flash writes."""
# Copyright (c) 2026 Jonathan Yantis. SPDX-License-Identifier: MIT
import argparse
from contextlib import contextmanager
import fcntl
import json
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


def arm_dfu(console):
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
    console.query(f'commit {nonce}',reply=False)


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
    parser.add_argument('operation',choices=('status','events','gm','rc','enter-dfu','leave-dfu'))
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
                            print(f'{label} returned to its verified application.')
                            return
            raise TimeoutError(f'Bootloader ejected, but verified {label} app did not return')
        with connect(identity,label) as console:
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
