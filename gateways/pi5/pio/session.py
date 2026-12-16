"""Run a bounded mailbox-only shadow trial with passive observers on both Pis.

Copyright (c) 2026 Jonathan Yantis. MIT.
Requires exact-device hardware authorization. Does not change serving roles.
"""
import argparse
from collections import Counter
from concurrent.futures import ThreadPoolExecutor
import hashlib
import json
import os
from pathlib import Path
import shutil
import subprocess
import sys
import threading
import time
from . import shadow
from .diagnostics import Diagnostics
from .observer import MAX_READER_S
from ..tools.remote import execute,guarded_command


def checked_pair(profiles):
    source=shadow.payload()+"""
target=PARAMS['target']
print(json.dumps(dict(boot=read('/proc/sys/kernel/random/boot_id'),mac=read('/sys/class/net/eth0/address'),
                      phc=observer_phc(target),eligible=status_reader(target)()['eligible'],
                      carrier=read('/sys/class/net/eth0/carrier'))))
"""
    info={k:execute(v,source,dict(target=k),root=True,target=k) for k,v in profiles.items()}
    if info['gps']['mac']==info['ble']['mac'] or info['gps']['boot']==info['ble']['boot']:
        raise ValueError('require two distinct enrolled devices')
    if any(not r['eligible'] or r['carrier']!='1' for r in info.values()):
        raise ValueError('source unavailable or Ethernet disconnected')
    return info


def observer_ready(r):
    return bool(r['t']=='health' and r['server']['ready'] and r['server']['running']
                and r['transfer']['running'] and r['carrier']=='1'
                and 0<=r['server']['age']<=3 and 0<=r['transfer']['age']<=3
                and r['info'].get('eligible',True))


def collect(profile,params,source,base,ready,failed,cancel):
    side=params['target']
    cmd,data=guarded_command(profile,source,params,root=True,target=side)
    d=Diagnostics()
    counts=Counter()
    first=previous=None
    with Path(str(base)+'.jsonl').open('xb') as out,Path(str(base)+'.err').open('xb') as err:
        with subprocess.Popen(cmd,stdin=subprocess.PIPE,stdout=subprocess.PIPE,stderr=err) as proc:
            proc.stdin.write(data)
            proc.stdin.close()
            try:
                for raw in proc.stdout:
                    if cancel.is_set():
                        break
                    r=json.loads(raw)
                    r.update(arrived_ns=time.monotonic_ns(),utc_ns=time.time_ns())
                    kind=r['t']
                    if first is None:
                        if kind!='hello' or r['source_sha256']!=hashlib.sha256(source.encode()).hexdigest():
                            raise ValueError('observer identity mismatch')
                        first=r['raw_ns']
                    out.write(json.dumps(r,separators=(',',':')).encode()+b'\n')
                    out.flush()
                    counts[kind]+=1
                    if kind=='sync' and r.get('rx_ns'):
                        counts['rx']+=1
                    if kind in ('health','health_error'):
                        if observer_ready(r):
                            ready.set()
                        else:
                            ready.clear()
                    n=len(d.incidents)
                    if kind=='line':
                        d.feed(r['line'])
                    elif d.start:
                        d.advance(r['raw_ns'])
                    for event in d.incidents[n:]:
                        print(side,'incident',event,flush=True)
                    age=(r['raw_ns']-first)//10**9
                    if (previous!=age and age%30==0) or kind=='bye':
                        print(side,age,dict(counts),dict(d.count),flush=True)
                        previous=age
            finally:
                if not counts['bye']:
                    failed.set()
                    proc.terminate()
            if proc.wait() or not counts['bye']:
                raise RuntimeError(side+' observer ended early')
        with Path(str(base)+'.live.json').open('x') as f:
            json.dump(dict(stream=counts,diagnosis=d.summary()),f,indent=2)


def main():
    os.umask(0o077)
    cli=argparse.ArgumentParser(description=__doc__)
    cli.add_argument('folder',type=Path)
    cli.add_argument('name')
    cli.add_argument('--gps',type=Path,required=True)
    cli.add_argument('--ble',type=Path,required=True)
    cli.add_argument('--target',choices=('gps','ble'),required=True)
    cli.add_argument('--seconds',type=int,required=True)
    cli.add_argument('--marker-ms',type=int,choices=(250,500),default=500,
                     help='interval between mailbox markers with PHC observations (default 500 ms)')
    cli.add_argument('--independent-rx',action='store_true',
                     help='hold the PTP multicast group on the target observer socket until it closes')
    cli.add_argument('--baseline',type=int,default=120)
    args=cli.parse_args()
    folder=args.folder.resolve()
    name=args.name
    if (not folder.is_relative_to((shadow.ROOT/'artifacts').resolve()) or not folder.is_dir()
        or not shadow.NAME.fullmatch(name) or any(folder.glob(name+'.*'))):
        cli.error('choose an unused run in an existing ignored artifacts directory')
    if not 5<=args.baseline<=180 or not 10<=args.seconds<=MAX_READER_S:
        cli.error(f'baseline 5..180 s and reader 10..{MAX_READER_S} s')
    seconds=args.baseline+args.seconds+24
    if shutil.disk_usage(folder).free<(64<<20)+seconds*(128<<10):
        cli.error('insufficient workstation space for paired logs and replay')
    paths={k:getattr(args,k) for k in ('gps','ble')}
    profiles={k:json.loads(v.expanduser().read_text()) for k,v in paths.items()}
    info=checked_pair(profiles)
    source=shadow.payload()+(shadow.HERE/'observer.py').read_text()+'\nobserve_window(PARAMS)\n'
    with (folder/(name+'.observer.py')).open('x') as out:
        out.write(source)
    ready={k:threading.Event() for k in profiles}
    failed=threading.Event()
    cancel=threading.Event()
    def observe(side):
        peer='gps' if side=='ble' else 'ble'
        params=dict(target=side,name=name,seconds=seconds,mac=info[side]['mac'],
                    peer=info[peer]['mac'],boot=info[side]['boot'],tail=args.target==side,
                    independent_rx=args.independent_rx and args.target==side)
        collect(profiles[side],params,source,folder/(name+'.'+side),ready[side],failed,cancel)
    def action(command,suffix,*extras):
        path=folder/(name+suffix)
        argv=[sys.executable,'-B',str(shadow.HERE/'shadow.py'),command,'--target',args.target,
              '--name',name,'--connection',str(paths[args.target]),'--out',str(path),*extras]
        subprocess.run(argv,check=True)
        return path
    with ThreadPoolExecutor(2) as pool:
        futures=[pool.submit(observe,k) for k in profiles]
        # Share a single launch allowance so the observers still cover the
        # reader's last records if a guard settles during the baseline.
        deadline=time.monotonic()+12
        def check_ready(until):
            while not all(e.is_set() for e in ready.values()):
                if failed.wait(.1) or time.monotonic()>=until:
                    raise RuntimeError('observers not ready')
            if failed.is_set() or any(f.done() for f in futures):
                raise RuntimeError('observer stopped before reader launch')
        try:
            check_ready(deadline)
            failed.wait(args.baseline)
            check_ready(deadline+args.baseline)
            path=action('start','.start.json','--seconds',str(args.seconds),'--markers','mailbox',
                        '--marker-ms',str(args.marker_ms),'--observe-phc')
            if json.loads(path.read_text())['result']['launch']['rc']:
                raise RuntimeError('reader refused')
        except BaseException:
            # Do not wait an hour for two empty streams after a refusal.
            cancel.set()
            raise
    if not action('fetch','.jsonl').exists():
        raise RuntimeError('incomplete reader fetch, preserve the partial file')
    for future in futures:
        future.result()


if __name__=='__main__':
    main()
