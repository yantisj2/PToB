"""PToB USB setup for T096 and HT1. macOS, Python 3.11+. No firmware installation."""
# Copyright (c) 2026 Jonathan Yantis. SPDX-License-Identifier: MIT
import argparse
import base64
from contextlib import contextmanager
import fcntl
import json
import os
from pathlib import Path
import re
import select
import stat
import sys
import subprocess
import termios
import time
import tty

ROOT = Path(__file__).resolve().parents[2]
sys.path[:0] = [str(ROOT/'firmware/common/provisioning'), str(ROOT/'firmware/t096/tools'),
                str(ROOT/'tools')]
from codec import Kind, Target, Record, enrollment, display, load_registry
from node_config import parse, stage
from console_capture import resolve, close_serial, OwnershipError
from firmware_artifacts import verify_bundle
from firmware_resources import audit
from protocol import Client, Refused


def credentials(path):
    fd = os.open(path,os.O_RDONLY|os.O_NOFOLLOW|os.O_NONBLOCK)
    with os.fdopen(fd,'rb') as stream:
        info = os.fstat(fd)
        if (not stat.S_ISREG(info.st_mode) or info.st_uid!=os.getuid() or
                info.st_mode & 0o077 or info.st_size>4096):
            raise Refused('Use a private, owner-only enrollment file')
        try:
            values = json.loads(stream.read(4097))
            if (set(values) != {'group_id','key_epoch','psk'} or
                    not re.fullmatch('[0-9a-f]{16}',values['group_id']) or
                    not re.fullmatch('[0-9a-fA-F]{64}',values['psk'])):
                raise ValueError
            return dict(group_id=int(values['group_id'],16),epoch=values['key_epoch'],
                        psk=bytes.fromhex(values['psk']))
        except (ValueError,TypeError,KeyError):
            raise Refused('Invalid enrollment file') from None


@contextmanager
def connect(target,silicon):
    serial = ('TC-' if target=='t096' else 'HT1')+silicon[-2:]+'-'+silicon.upper()
    port = resolve(serial)
    fd = os.open(port,os.O_RDWR|os.O_NOCTTY|os.O_NONBLOCK)
    try:
        fcntl.ioctl(fd,termios.TIOCEXCL)
        tty.setraw(fd,termios.TCSANOW)
        params=termios.tcgetattr(fd)
        params[4]=params[5]=termios.B115200
        termios.tcsetattr(fd,termios.TCSANOW,params)
        if resolve(serial,os.getpid())!=port:
            raise Refused('USB mapping changed')
        def exchange(request,timeout):
            end=time.monotonic()+timeout
            if not select.select([], [fd], [], timeout)[1] or os.write(fd,request)!=len(request):
                raise TimeoutError
            line=bytearray()
            while len(line)<384 and time.monotonic()<end:
                if not select.select([fd],[],[],max(0,end-time.monotonic()))[0]:
                    break
                chunk=os.read(fd,384-len(line))
                if not chunk:
                    break
                line.extend(chunk)
                if b'\n' in line:
                    if line.count(b'\n')!=1 or line[-1]!=10:
                        raise Refused('Unexpected setup traffic')
                    return bytes(line)
            raise TimeoutError
        # Setup samples DTR every 10 ms. Let a new CDC connection settle
        # before the first identify, especially after re-enumeration.
        time.sleep(0.1)
        yield exchange
    finally:
        release,close=close_serial(fd)
        if close or release and Path(port).exists():
            raise Refused('USB close failed. Recheck device ownership.')


def mesh_input(args):
    """Resolve the same v1 file the website uses before opening the serial port."""
    if not args.mesh:
        if args.node or args.revision is not None or args.public or args.replace:
            raise Refused('Mesh options require --mesh')
        return None
    if (args.action not in ('provision', 'map') or not args.node or not args.revision or
            args.config or args.enrollment or args.name_map or args.empty_map or
            (args.action == 'provision' and not args.public)):
        raise Refused('Use --mesh, --node, --revision and explicit --public for public provisioning. Do not mix input formats.')
    cmd = ['node', str(Path(__file__).with_name('mesh-cli.mjs')), 'projection',
           str(args.mesh.resolve()), '--node', args.node, '--revision', str(args.revision)]
    result = subprocess.run(cmd, capture_output=True, timeout=10)
    if result.returncode:
        raise Refused('Check the plan, node binding, revision and Node.js 22 installation.')
    data = json.loads(result.stdout)
    node = data['node']
    if (node['target'], node['silicon'], data['revision']) != (args.target, args.silicon, args.revision):
        raise Refused('Target, silicon or revision does not match this node')
    text = 'name = ' + json.dumps(node['name'], ensure_ascii=False) + '\nboot_mode = "' + node['role'] + '"'
    if data.get('loraProfile') in ('mr', 'sr', 'hf'):
        text += '\nlora_profile = ' + json.dumps(data['loraProfile'])
    if data.get('lora','default') != 'default':
        text += '\nlora = ' + json.dumps(data['lora'])
    if 'batteryInstalled' in node:
        text += '\nbattery_installed = ' + json.dumps(node['batteryInstalled'])
    names = {int(k, 16): v for k, v in data['names'].items()}
    trusted = dict(group_id=int(data['group'], 16), epoch=data['epoch'],
                   psk=base64.b64decode(data['key'], validate=True))
    return text, names, trusted


def execute(args, client):
    status=client.fields
    if args.action=='status':
        return status
    if args.action in ('restart','bootloader'):
        client.send('B' if args.action=='restart' else 'U')
        return dict(requested=args.action,previous_boot=client.boot)
    target=Target[args.target.upper()]
    device=int(args.silicon,16)
    generation=args.generation
    mg=args.map_generation
    if generation!=status['generation']:
        raise Refused('Provide the current --generation from status')
    def save(op,expected,data=b''):
        return client.write(op,expected,data)
    if args.action=='reset':
        return save('R',generation,enrollment(target,Record(generation+1,device)))
    if args.action=='cleanup':
        return save('C',generation)
    if args.action=='cleanup-map':
        return save('D',mg)
    inputs = getattr(args, 'mesh_inputs', None)
    if inputs:
        text, names, trusted = inputs
        prefs = parse(text, target)
        if args.action == 'provision' and not args.replace and (
                generation or status['storage'] != 1 or
                (target == Target.T096 and (mg or status['map_state'] != 1))):
            raise Refused('Public enrollment requires empty banks. Review current membership before --replace.')
    else:
        if not args.config:
            raise Refused('Provide --config')
        text=args.config.read_text(encoding='utf-8')
        prefs=parse(text,target)
        names={}
        if args.name_map:
            devices=load_registry(args.name_map)['devices']
            if devices.get(args.silicon,{}).get('target')!=args.target:
                raise Refused('Name map must include this factory ID and target')
            names={int(k,16):v['alias'] for k,v in devices.items()}
        elif not args.empty_map:
            raise Refused('Supply --name-map or explicitly choose --empty-map')
    if target==Target.T096:
        if mg!=status['map_generation'] or status['map_state'] not in (1,3,4):
            raise Refused('Check --map-generation and map state before provisioning')
        if args.action=='map':
            return save('M',mg,display(target,Kind.MAP,mg+1,device,generation,names=names,
                        battery={None:0,False:1,True:2}[prefs.battery_installed]))
    elif args.action=='map':
        raise Refused('HT1 stores names with enrollment. Use provision with the full map.')
    if not inputs:
        if not args.enrollment:
            raise Refused('Provide --enrollment')
        trusted = credentials(args.enrollment)
    if prefs.lora_profile == 'hf' and status.get('version') not in ('0.15.510', '0.15.511', '0.15.512', '0.15.513', '0.15.514', '0.15.515', '0.15.516', '0.15.517'):
        raise Refused('LoRa HF requires 0.15.510 through 0.15.517')
    if prefs.lora_profile == 'sr' and status.get('version') not in ('0.15.478', '0.15.479', '0.15.480', '0.15.481', '0.15.482', '0.15.483', '0.15.484', '0.15.485', '0.15.486', '0.15.487', '0.15.488', '0.15.489', '0.15.490', '0.15.491', '0.15.492', '0.15.493', '0.15.495', '0.15.498', '0.15.499', '0.15.500', '0.15.501', '0.15.502', '0.15.504', '0.15.505', '0.15.506', '0.15.507', '0.15.508', '0.15.509', '0.15.510', '0.15.511', '0.15.512', '0.15.513', '0.15.514', '0.15.515', '0.15.516', '0.15.517'):
        raise Refused('LoRa SR requires 0.15.478 through 0.15.493, 0.15.495, 0.15.498, 0.15.499, 0.15.500, 0.15.501, 0.15.502, 0.15.504, 0.15.505, 0.15.506, 0.15.507, 0.15.508 or 0.15.509 firmware')
    if prefs.lora_profile == 'mr' and status.get('version') not in ('0.15.475','0.15.476', '0.15.477', '0.15.478', '0.15.479', '0.15.480', '0.15.481', '0.15.482', '0.15.483', '0.15.484', '0.15.485', '0.15.486', '0.15.487', '0.15.488', '0.15.489', '0.15.490', '0.15.491', '0.15.492', '0.15.493', '0.15.495', '0.15.498', '0.15.499', '0.15.500', '0.15.501', '0.15.502', '0.15.504', '0.15.505', '0.15.506', '0.15.507', '0.15.508', '0.15.509', '0.15.510', '0.15.511', '0.15.512', '0.15.513', '0.15.514', '0.15.515', '0.15.516', '0.15.517'):
        raise Refused('LoRa MR requires 0.15.475 through 0.15.493, 0.15.495, 0.15.498, 0.15.499, 0.15.500, 0.15.501, 0.15.502, 0.15.504, 0.15.505, 0.15.506, 0.15.507, 0.15.508 or 0.15.509 firmware')
    if prefs.lora != 'default' and status.get('version') not in ('0.15.471', '0.15.472', '0.15.473', '0.15.474', '0.15.475', '0.15.476', '0.15.477', '0.15.478', '0.15.479', '0.15.480', '0.15.481', '0.15.482', '0.15.483', '0.15.484', '0.15.485', '0.15.486', '0.15.487', '0.15.488', '0.15.489', '0.15.490', '0.15.491', '0.15.492', '0.15.493', '0.15.495', '0.15.498', '0.15.499', '0.15.500', '0.15.501', '0.15.502', '0.15.504', '0.15.505', '0.15.506', '0.15.507', '0.15.508', '0.15.509', '0.15.510', '0.15.511', '0.15.512', '0.15.513', '0.15.514', '0.15.515', '0.15.516', '0.15.517'):
        raise Refused('Persistent LoRa preferences require reviewed 0.15.471 through 0.15.493, 0.15.495, 0.15.498, 0.15.499, 0.15.500, 0.15.501, 0.15.502, 0.15.504, 0.15.505, 0.15.506, 0.15.507, 0.15.508 or 0.15.509 firmware')
    pages=stage(text,target,device=device,generation=generation+1,names=names,
                map_generation=mg+1 if target==Target.T096 else None,**trusted)
    saved=save('E',generation,pages[Kind.ENROLL])
    if target==Target.T096 and (names or prefs.battery_installed is not None or mg):
        saved=save('M',mg,pages[Kind.MAP])
    return saved


def mesh_registry():
    """Project the browser plan and retain optional local hardware UUIDs."""
    from registry import loads
    parser = argparse.ArgumentParser(prog='ptobctl mesh registry', allow_abbrev=False)
    parser.add_argument('file', type=Path)
    parser.add_argument('--metadata', type=Path)
    parser.add_argument('--revision', type=int, required=True)
    args = parser.parse_args(sys.argv[3:])
    cmd = ['node', str(Path(__file__).with_name('mesh-cli.mjs')), 'registry',
           str(args.file.resolve()), '--revision', str(args.revision)]
    try:
        projected = loads(subprocess.check_output(cmd, timeout=10))
        if args.metadata:
            old = load_registry(args.metadata)['devices']
            for uid, entry in projected['devices'].items():
                if uid not in old:
                    continue
                if old[uid]['target'] != entry['target']:
                    parser.error('Registry and mesh disagree on the board family.')
                if 'uuid' in old[uid]:
                    entry['uuid'] = old[uid]['uuid']
    except (OSError, ValueError, TypeError, AttributeError, subprocess.SubprocessError):
        parser.error('Check the mesh revision, display aliases, registry and Node.js installation.')
    print(json.dumps(projected, indent=2))


def main():
    if sys.argv[1:3] == ['mesh', 'registry']:
        return mesh_registry()
    if sys.argv[1:2] == ['mesh']:
        try:
            os.execvp('node', ['node', str(Path(__file__).with_name('mesh-cli.mjs')), *sys.argv[2:]])
        except OSError:
            sys.exit('Mesh management requires Node.js 22 or newer.')
    cli=argparse.ArgumentParser(description=__doc__, epilog='Offline mesh management: ptobctl mesh --help')
    cli.add_argument('--mesh', type=Path, help='Public ptob.mesh/v1 JSON plan')
    cli.add_argument('--node')
    cli.add_argument('--revision', type=int)
    cli.add_argument('--public', action='store_true', help='Enroll in the publicly known group')
    cli.add_argument('--replace', action='store_true', help='Permit replacing existing enrollment with the public group')
    cli.add_argument('action',choices=['prepare-update','enter-setup','restart','bootloader','status','provision','map','reset','cleanup','cleanup-map'])
    cli.add_argument('--target',required=True,choices=['t096','ht1'])
    cli.add_argument('--silicon',help='Exact factory ID, 16 lowercase hex digits')
    cli.add_argument('--bundle',type=Path,required=True,help='Reviewed common build directory')
    cli.add_argument('--generation',type=int)
    cli.add_argument('--map-generation',type=int)
    cli.add_argument('--config',type=Path)
    cli.add_argument('--enrollment',type=Path)
    maps=cli.add_mutually_exclusive_group()
    maps.add_argument('--name-map',type=Path)
    maps.add_argument('--empty-map',action='store_true')
    args=cli.parse_args()
    if args.action!='prepare-update' and (not re.fullmatch('[0-9a-f]{16}',args.silicon or '') or not int(args.silicon,16)):
        cli.error('Expected a nonzero factory ID')
    try:
        args.mesh_inputs = mesh_input(args)
        root=args.bundle.resolve()
        review=audit(root)
        receipt=json.loads((root/'receipt.json').read_text())
        verify_bundle(root)
        if (review['target']!=args.target or review['profile']!='MESH' or
                not receipt.get('common_image') or receipt.get('storage_access')!='USB_SETUP_V1'):
            raise Refused('Wrong target or setup protocol')
        setup=json.loads((root/'inspection.json').read_text())['setup_storage']
        if (setup['protocol']!=4 or setup['phase']!='BEFORE_SERVICE' or
                setup['enrollment']!=[0xdf000,0xe1000] or
                setup['name_map']!=([0xd5000,0xd7000] if args.target=='t096' else None)):
            raise Refused('Unexpected provisioning layout')
        if args.action=='prepare-update':
            image='t096.uf2' if args.target=='t096' else receipt['application']
            print(json.dumps(dict(target=args.target,version=receipt['version'],image=image,
                                  sha256=receipt['artifacts'][image],source_dirty=receipt['source_dirty'],
                                  status=receipt['status'],flash=review['flash'],storage=setup,
                                  static_ram_free=review['ram']['unallocated'],hardware_checked=False,
                                  installation_authorized=False),indent=2))
            return
        if args.action!='status' and (receipt.get('source_dirty') is not False or
                receipt['status']!='BUILD_COMPLETE_PHYSICAL_UNKNOWN'):
            raise Refused('Writes require a reviewed clean-source build')
        if args.action=='enter-setup':
            sys.path.insert(0,str(ROOT/'firmware/ht1/tools'))
            import control
            label=('TC-' if args.target=='t096' else 'HT1')+args.silicon[-2:]
            identity=(args.silicon,receipt['source_sha256'],receipt['child_commit'])
            with control.connect(identity,label) as console:
                control.enter_setup(console)
                previous=f'{console.boot:016x}'
            # This reset uses the running 30 s parent watchdog. Only observe
            # USB after commit. Never retry prepare or commit on lost replies.
            deadline=time.monotonic()+48
            time.sleep(34)
            while True:
                try:
                    with connect(args.target,args.silicon) as exchange:
                        status=Client(exchange,args.target,args.silicon,identity[1]).fields
                    break
                except OwnershipError:
                    raise Refused('Exclusive ownership unverified after reset. Check USB owners and status.') from None
                except OSError:
                    if time.monotonic()>=deadline:
                        raise Refused('Fresh setup boot unverified. Inspect runtime and journal before retrying.') from None
                    time.sleep(1)
            if status['boot']==previous or status['p4']!=1:
                raise Refused('No fresh writable setup boot')
            print(json.dumps(dict(requested='setup',previous_boot=previous,setup=status)))
            return
        with connect(args.target,args.silicon) as exchange:
            client=Client(exchange,args.target,args.silicon,receipt['source_sha256'])
            result=execute(args,client)
        print(json.dumps(result,sort_keys=True))
    except Refused as exc:
        cli.error(str(exc))
    except OwnershipError:
        cli.error('Could not verify exclusive USB ownership. Check for another console.')
    except (OSError,ValueError,KeyError,TypeError,RuntimeError,KeyboardInterrupt,subprocess.SubprocessError) as exc:
        if args.action=='enter-setup':
            cli.error(f'Setup transition unverified ({type(exc).__name__}). Inspect status and diagnostics before a new request.')
        cli.error('Setup incomplete. Inspect status after reboot. Do not retry a write automatically.')


if __name__=='__main__':
    main()
