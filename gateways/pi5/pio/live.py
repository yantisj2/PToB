"""On-target PIO shadow capture, executed through the enrolled Pi guard.

Copyright (c) 2026 Jonathan Yantis. MIT.
Input-only on the header: no GPIO, clock, IRQ, PPS-driver, chrony-configuration,
firmware or kernel-module change, and no reboot. The reader claims two RP1 PIO
state machines and releases them when it exits. With direct markers it also
maps the PIO FIFO register window through /dev/mem and stores marker tokens
into the query machine's TX FIFO; it touches no other register. A long run is one transient systemd
unit with a fixed lifetime. Samples reach chrony only through a SOCK refclock
the operator already configured; this module never creates or edits one.
"""
import base64
import fcntl
import hashlib
import json
import os
from pathlib import Path
import platform
import re
import selectors
import shutil
import signal
import subprocess
import sys
import time

if globals().get('__package__'):
    from .chrony_sock import Feed,sender

LOCK=Path('/run/lock/ptob-stability.lock')
PROFILES={
    'ble': (16,'ptob-pps','/dev/pps-ptob','6.18.50+rpt-rpi-2712',Path('/var/lib/ptob/pi5/pio-shadow')),
    'gps': (6,'ptob-gnss-pps','/dev/pps-gnss','6.18.65+rpt-rpi-2712',Path('/var/lib/ptob/pi5-gnss/pio-shadow')),
}
NAME=re.compile(r'[a-z0-9][a-z0-9-]{0,40}')
BYTES_PER_SECOND=700   # edges, markers at 2 Hz, kernel assertions and status
PILOT_LIMIT_S=900
CHUNK_LIMIT=8<<20


def read(path):return Path(path).read_text().strip()


def cmd(argv,timeout=25):
    r=subprocess.run(argv,capture_output=True,text=True,timeout=timeout)
    return dict(rc=r.returncode,out=r.stdout,err=r.stderr)


def raw_ns():return time.clock_gettime_ns(time.CLOCK_MONOTONIC_RAW)


def collector():return json.loads(read('/run/ptob-dashboard/status.json'))


def eligible(s):
    """Fresh complete admitted receiver/PPS/chrony path, as the earlier PIO experiments required."""
    d=s.get('receiver',{}).get('data') or {};age=time.clock_gettime(time.CLOCK_BOOTTIME)-s.get('observed_boottime_s',-999)
    return bool(0<=age<=3 and s.get('chain',{}).get('complete') and s.get('receiver',{}).get('fresh')
        and not s.get('receiver',{}).get('error') and s.get('pps',{}).get('fresh') and s.get('source_status',{}).get('current')
        and all(d.get(k) for k in ('following','clock_valid','offer_valid'))
        and all(type(d.get(k)) is int and d[k]==0 for k in ('error','receiver_error','capture_error','uart_error')))


def cohort(s):
    """Source identity as an opaque digest: a change is visible, the identity is not copied."""
    token=[s.get('source_status',{}).get(k) for k in ('boot','root','root_boot','epoch','parent','context')]
    return hashlib.sha256(json.dumps(token).encode()).hexdigest()[:16]


def status_reader(target):
    gnss=None
    if target=='gps':
        sys.path.insert(0,'/opt/ptob/pi5-gnss')
        try:
            from gnss_status import GnssStatus
            gnss=GnssStatus()
        finally:
            sys.path.pop(0)

    def sample():
        record=dict(t='status',raw_ns=raw_ns(),eligible=False)
        try:
            if gnss is None:
                s=collector();record.update(eligible=eligible(s),cohort=cohort(s))
            else:
                reason=gnss.reason()
                token=[read('/proc/sys/kernel/random/boot_id'),gnss.device]
                record.update(eligible=reason is None,reason=reason,
                              cohort=hashlib.sha256(json.dumps(token).encode()).hexdigest()[:16])
            record['temp_mC']=int(read('/sys/class/thermal/thermal_zone0/temp'))
        except Exception as e:record['error']=type(e).__name__
        return record
    return sample


def rp1_l1():
    paths=[p/'link/l1_aspm' for p in Path('/sys/bus/pci/devices').iterdir()
           if (p/'vendor').exists() and read(p/'vendor')=='0x1de4' and read(p/'device')=='0x0001']
    if len(paths)!=1:raise ValueError('unique RP1 endpoint not found')
    return paths[0]


def pio_clocks():
    return [x for x in read('/sys/kernel/debug/clk/clk_summary').splitlines() if re.match(r'\s+(pll_sys|clk_sys)\s',x)]


def fifo_window():
    """Host address of the PIO FIFO register window, from the kernel's own resource list."""
    rows=[re.match(r'\s*([0-9a-f]+)-([0-9a-f]+) : \S*\.pio\b',l) for l in read('/proc/iomem').splitlines()]
    rows=[m for m in rows if m]
    if len(rows)!=1:raise ValueError('unique PIO FIFO resource not found')
    start,end=int(rows[0][1],16),int(rows[0][2],16)
    if end-start!=0x1f:raise ValueError('unexpected PIO FIFO window size')
    return start


def pps_irq(pin,driver):
    pattern=rf'\bpinctrl-rp1\s+{pin}\s+Edge\s+{re.escape(driver)}(?:\.|\s|$)'
    rows=[l for l in read('/proc/interrupts').splitlines() if re.search(pattern,l)]
    if len(rows)!=1:raise ValueError('exact PPS IRQ unavailable')
    return int(rows[0].split(':')[0])


def observe(target):
    """Configuration the capture must leave unchanged; compared before and after."""
    pin,driver,_,_,_=PROFILES[target]
    irq=pps_irq(pin,driver)
    gpio=cmd(['pinctrl','get',str(pin)])
    # Ignore instantaneous pin level when comparing the configuration.
    gpio['out']=gpio['out'].split('|',1)[0].strip()
    return dict(clocks=pio_clocks(),l1=read(rp1_l1()),
                governor=read('/sys/devices/system/cpu/cpufreq/policy0/scaling_governor'),
                pps_irq=irq,pps_irq_cpu=read('/proc/irq/%d/effective_affinity_list'%irq),
                chrony_config_sha256=hashlib.sha256(Path('/etc/chrony/chrony.conf').read_bytes()).hexdigest(),
                pio_holders=cmd(['fuser','/dev/pio0'])['rc']==0,**{f'gpio{pin}':gpio})


def observer_phc(target):
    net=Path('/sys/class/net/eth0')
    clocks={p.name for base in (net,net/'device/ptp',net/'phydev/ptp')
            for p in base.glob('ptp*') if p.name[3:].isdigit() and
            p.resolve()==(Path('/sys/class/ptp')/p.name).resolve()}
    root=Path('/run/ptob-gnss-clocks' if target=='gps' else '/run/ptob-clocks')
    owner=json.loads(read(root/'transfer.json'))
    age=time.clock_gettime(time.CLOCK_BOOTTIME)-owner['observed_boottime_s']
    if len(clocks)!=1 or not owner['running'] or not 0<=age<5:
        raise ValueError('no unique Ethernet PHC with fresh transfer guard')
    device='/dev/'+next(iter(clocks))
    if device!=owner['destination'] or not Path(device).is_char_device():
        raise ValueError('transfer destination differs from Ethernet PHC')
    return device


def preflight(params):
    """Refuse anything but the reviewed, quiet, complete installation."""
    name=params['name'];seconds=params['seconds'];release=platform.release()
    target=params.get('target','ble')
    pin,driver,device_name,kernel,state_dir=PROFILES[target]
    markers=params.get('markers','mailbox' if target=='gps' else 'direct')
    if target=='gps' and (markers!='mailbox' or params.get('chrony_sock')):
        raise ValueError('GPS PIO capture requires firmware markers and no chrony feed')
    if not NAME.fullmatch(name):raise ValueError('capture name must be lowercase letters, digits and hyphens')
    if release!=kernel:raise ValueError('unreviewed kernel '+release)
    before=observe(target)
    if before['l1']!=params.get('l1','1' if target=='gps' else '0'):
        raise ValueError('RP1 L1 state differs from the requested population')
    if before['pio_holders']:raise ValueError('PIO already held')
    if Path('/sys/module/ptob_pps_direct').exists() or read('/sys/kernel/tracing/kprobe_events'):
        raise ValueError('diagnostic probes still active')
    if target=='ble' and before['pps_irq_cpu']!='3':raise ValueError('PPS IRQ placement changed')
    gpio=before[f'gpio{pin}']
    if gpio['rc'] or not gpio['out'].startswith(f'{pin}: ip'):
        raise ValueError(f'GPIO{pin} is not already an input')
    if len(before['clocks'])!=2 or any(l.split()[4]!='200000000' for l in before['clocks']):
        raise ValueError('unexpected PIO source clock')
    device=Path(device_name).resolve(strict=True);edge=Path('/sys/class/pps')/device.name/'assert'
    if not read(edge.parent/'name').startswith(driver):raise ValueError('wrong PPS device')
    first=status_reader(target)()
    if not first['eligible']:raise ValueError('PPS source unavailable: '+(first.get('reason') or first.get('error') or 'ineligible'))
    headers=Path('/usr/src/linux-headers-'+re.sub(r'-rpi-\w+$','-common-rpi',release))/'include/uapi'
    if not (headers/'misc/rp1_pio_if.h').is_file():raise ValueError('RP1 PIO user header not installed')
    base=state_dir/name
    if base.exists():raise ValueError('capture name already used; choose a new one')
    state_dir.mkdir(mode=0o700,parents=True,exist_ok=True)
    if shutil.disk_usage(state_dir).free<3*seconds*BYTES_PER_SECOND+(64<<20):raise ValueError('insufficient free space')
    sock=params.get('chrony_sock')
    if sock and not Path(sock).is_socket():raise ValueError('chrony SOCK refclock is not configured at that path')
    fifo=None
    if markers=='direct':
        if not Path('/dev/mem').exists():raise ValueError('/dev/mem is required for direct markers')
        fifo='%x'%fifo_window()
    phc=None
    if params.get('observe_phc'):
        if markers!='mailbox' or sock:raise ValueError('PHC observation requires mailbox and no feed')
        phc=observer_phc(target)
        if shutil.disk_usage(state_dir).free<seconds*12000+(64<<20):raise ValueError('insufficient PHC capture space')
    return dict(target=target,gpio=pin,kernel=release,before=before,assert_path=str(edge),headers=str(headers),base=str(base),fifo_address=fifo,phc=phc,
                # A kernel that does not reboot on panic needs a person if a register access ever faults.
                panic_sysctl=read('/proc/sys/kernel/panic'),
                start_cohort=first['cohort'],kernel_log_tail=cmd(['dmesg'])['out'].splitlines()[-1:])


def build(base,source,headers):
    base=Path(base);base.mkdir(mode=0o700);(base/'reader.c').write_text(source)
    # The kernel tree's raw uapi directory is searched last: it supplies only
    # misc/rp1_pio_if.h, and libc keeps its own sanitized linux/ headers.
    result=cmd(['cc','-O2','-Wall','-Wextra','-Werror','-idirafter',headers,str(base/'reader.c'),'-o',str(base/'reader')],timeout=60)
    if result['rc']:raise RuntimeError('reader compile failed: '+result['err'][-2000:])
    return dict(source_sha256=hashlib.sha256(source.encode()).hexdigest(),
                binary_sha256=hashlib.sha256((base/'reader').read_bytes()).hexdigest())


def run_reader(argv,path,status=None,feed=None,stop=None,status_period_s=1.0):
    """Tee reader lines to `path`, interleave status lines and optionally feed chrony.

    Hardware-agnostic: the offline tests drive it with the host model reader.
    A feed failure is counted and never interrupts the capture.
    """
    path=Path(path);digest=hashlib.sha256();counts=dict(lines=0,bytes=0,status=0,feed_errors=0,forwarded_stop=False)
    with path.open('xb') as out,path.with_suffix('.stderr').open('xb') as err:
        def emit(line):
            out.write(line);digest.update(line);counts['lines']+=1;counts['bytes']+=len(line)
        child=subprocess.Popen(argv,stdout=subprocess.PIPE,stderr=err)
        pipe=child.stdout.fileno();os.set_blocking(pipe,False)
        selector=selectors.DefaultSelector();selector.register(pipe,selectors.EVENT_READ)
        pending=b'';finished=False;next_status=time.monotonic()
        try:
            while not finished:
                if stop and stop() and not counts['forwarded_stop']:child.terminate();counts['forwarded_stop']=True
                for _ in selector.select(timeout=0.25):
                    chunk=os.read(pipe,65536)
                    if not chunk:finished=True;break
                    pending+=chunk
                    while b'\n' in pending:
                        line,pending=pending.split(b'\n',1);emit(line+b'\n')
                        if feed:
                            try:feed.line(line.decode())
                            except Exception:counts['feed_errors']+=1
                if status and not finished and time.monotonic()>=next_status:
                    emit(json.dumps(status(),separators=(',',':')).encode()+b'\n');counts['status']+=1
                    next_status=max(next_status+status_period_s,time.monotonic())
                out.flush()
        finally:
            if child.poll() is None:
                child.terminate()
                try:child.wait(timeout=10)
                except subprocess.TimeoutExpired:child.kill();child.wait(timeout=5)
            if pending:emit(pending+b'\n')   # keep a partial final line; replay counts it malformed
            selector.close();child.stdout.close()
    counts.update(returncode=child.returncode,sha256=digest.hexdigest())
    if feed:counts['feed']=dict(feed.counts)
    return counts


def finish(base,pre,counts,status):
    """Cleanup audit: what the capture must have left unchanged."""
    after=observe(pre.get('target','ble'));before=pre['before']
    log=cmd(['dmesg'])['out'].splitlines();tail=pre['kernel_log_tail']
    index=max((i for i,l in enumerate(log) if tail and l==tail[0]),default=None)
    done=dict(schema=1,counts=counts,after=after,unchanged={k:after[k]==before[k] for k in before if k!='pio_holders'},
              pio_released=not after['pio_holders'],end_cohort=status().get('cohort'),
              new_kernel_log=(log[index+1:] if index is not None else log[-200:])[-500:],
              kernel_log_continuous=index is not None,ended_utc=time.strftime('%Y-%m-%dT%H:%M:%SZ',time.gmtime()))
    (Path(base)/'done.json').write_text(json.dumps(done,indent=2)+'\n')
    return done


def capture(base,params,pre,stop=None):
    with LOCK.open('a') as lock:
        fcntl.flock(lock,fcntl.LOCK_EX|fcntl.LOCK_NB)
        os.sched_setaffinity(0,{0,1,2})
        status=status_reader(pre.get('target','ble'))
        feed=Feed(sender(params['chrony_sock'])) if params.get('chrony_sock') else None
        argv=[str(Path(base)/'reader'),str(params['seconds']),str(params.get('marker_ms',500)),pre['assert_path']]
        argv.extend((pre.get('fifo_address') or '-',str(pre.get('gpio',16))))
        if pre.get('phc'):
            if pre['phc']!=observer_phc(params['target']):raise ValueError('PHC changed')
            argv=['/usr/bin/env','PTOB_OBSERVE_PHC='+pre['phc']]+argv
        os.sync()
        try:counts=run_reader(argv,Path(base)/'capture.jsonl',status=status,feed=feed,stop=stop)
        except Exception as e:counts=dict(error=type(e).__name__+': '+str(e))
        return finish(base,pre,counts,status)


def run_detached(base):
    """Entry point of the transient unit."""
    base=Path(base);params=json.loads((base/'params.json').read_text());pre=json.loads((base/'preflight.json').read_text())
    stopping=[]
    signal.signal(signal.SIGTERM,lambda *_:stopping.append(1))
    capture(base,params,pre,stop=lambda:bool(stopping))


def unit(name):return 'ptob-pio-shadow-'+name


def prepare(params):
    pre=preflight(params);pre['build']=build(pre['base'],params['reader_source'],pre['headers'])
    base=Path(pre['base']);kept={k:v for k,v in params.items() if k not in ('reader_source','modules')}
    (base/'params.json').write_text(json.dumps(kept)+'\n');(base/'preflight.json').write_text(json.dumps(pre)+'\n')
    return pre


def state(name,target):
    if not NAME.fullmatch(name):raise ValueError('invalid capture name')
    base=PROFILES[target][-1]/name
    if not base.is_dir():raise ValueError('no such capture')
    out=dict(name=name,unit=cmd(['systemctl','is-active',unit(name)])['out'].strip(),
             size=(base/'capture.jsonl').stat().st_size if (base/'capture.jsonl').exists() else 0,
             done=json.loads((base/'done.json').read_text()) if (base/'done.json').exists() else None)
    if (base/'capture.stderr').exists():out['stderr']=(base/'capture.stderr').read_text(errors='replace')[-2000:]
    return out


def main(params):
    action=params['action']
    target=params.get('target','ble');name=params['name']
    if target not in PROFILES or not NAME.fullmatch(name):raise ValueError('invalid target or capture name')
    if action=='pilot':
        if not 1<=params['seconds']<=PILOT_LIMIT_S:raise ValueError('an attached pilot is limited to %d seconds'%PILOT_LIMIT_S)
        pre=prepare(params);done=capture(pre['base'],params,pre)
        lines=(Path(pre['base'])/'capture.jsonl').read_text().splitlines() if (Path(pre['base'])/'capture.jsonl').exists() else []
        return dict(action=action,preflight=pre,done=done,lines=lines,source_sha256=globals().get('PTOB_SOURCE_SHA256'))
    if action=='start':
        if not 1<=params['seconds']<=691200:raise ValueError('duration must be 1..691200 seconds')
        pre=prepare(params);base=Path(pre['base'])
        (base/'runner.py').write_text(params['modules']+'\nrun_detached(sys.argv[1])\n')
        launch=cmd(['systemd-run','--unit='+unit(params['name']),'--description=PToB PIO shadow capture '+params['name'],
                    '--collect','--property=CPUAffinity=0-2','--property=RuntimeMaxSec=%d'%(params['seconds']+300),
                    '--property=TimeoutStopSec=30','--property=UMask=0077',
                    sys.executable,str(base/'runner.py'),str(base)])
        return dict(action=action,preflight=pre,launch=launch,unit=unit(params['name']),source_sha256=globals().get('PTOB_SOURCE_SHA256'))
    if action=='status':return dict(action=action,**state(name,target))
    if action=='stop':
        state(name,target)
        stop=cmd(['systemctl','stop',unit(name)],timeout=60)
        return dict(action=action,stop=stop,**state(name,target))
    if action=='fetch':
        current=state(name,target);offset=params['offset'];limit=min(params.get('limit',CHUNK_LIMIT),CHUNK_LIMIT)
        with (PROFILES[target][-1]/name/'capture.jsonl').open('rb') as f:
            f.seek(offset);chunk=f.read(limit)
        return dict(action=action,offset=offset,data=base64.b64encode(chunk).decode(),chunk_sha256=hashlib.sha256(chunk).hexdigest(),**current)
    raise ValueError('unknown action')
