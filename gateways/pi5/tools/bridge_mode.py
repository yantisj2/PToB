#!/usr/bin/env python3
"""Local two-role manager for the isolated Pi bench. Jonathan Yantis MIT."""
import argparse
import fcntl
import grp
import hmac
import json
import os
from pathlib import Path
import secrets
import select
import socket
import subprocess
import termios
import threading
import time
from ptp_shadow import message, passive, ROOT

CLIENT = 'ptob-reverse-client'
FEED = 'ptob-reverse-feed'
RX = 'ptob-telemetry'
PPS = 'refclock PPS /dev/pps-ptob refid PTOB poll 2 dpoll 0 prefer'
MODES = ('receive','ptp-shadow')
SOCK = ROOT/'bridge.sock'
STATE = ROOT/'bridge.json'
SWITCHING = threading.Lock()
DIRECTION = Path('/var/lib/ptob-bridge/direction')
PERSIST = False


def saved_mode(path):
    try:
        role = path.read_text().strip()
    except FileNotFoundError:
        return 'ptp-shadow'
    require(role in MODES, 'Invalid saved direction')
    return role


def remember(path, target):
    require(target in MODES, 'Unknown role')
    with path.with_suffix('.next').open('w') as out:
        out.write(target+'\n')
        out.flush()
        os.fsync(out.fileno())
    path.with_suffix('.next').replace(path)
    fd = os.open(path.parent, os.O_DIRECTORY)
    try:
        os.fsync(fd)
    finally:
        os.close(fd)


def require(test, reason):
    if not test:
        raise RuntimeError(reason)


def write(path, data, public=False):
    tmp = path.with_suffix('.next')
    tmp.write_text(data)
    tmp.chmod(0o644 if public else 0o600)
    tmp.replace(path)


def run(*args):
    return subprocess.check_output(args, text=True, timeout=25, stderr=subprocess.PIPE).strip()


def ctl(*args):
    return run('systemctl',*args)


def pid(unit):
    return int(ctl('show','--property=MainPID','--value',unit))


def valid(r, cfg):
    require(all(r.get(k)==cfg[k] for k in ('device_id','particle_id','source','version'))
            and r.get('target')=='mhat-b504e' and r.get('gm') is False
            and not r.get('error') and not r.get('dfu_status'), 'Unexpected M-HAT report')
    require(r['mode'] in (*MODES,'select') and int(r['boot'],16) and int(r['nonce'],16),
            'Invalid role challenge')
    if r['mode']=='ptp-shadow':
        require(passive(r), 'Passive role fence failed')


def transition(fd, cfg, target):
    """Read the current binding, reset once and consume one selector window."""
    deadline = time.monotonic()+22
    buf = b''
    prior = chosen = None
    while time.monotonic()<deadline:
        if not select.select([fd],[],[],.5)[0]:
            continue
        buf += os.read(fd,8192)
        require(len(buf)<24000, 'Unexpected UART frame')
        while b'\n' in buf:
            line,buf=buf.split(b'\n',1)
            try:
                r=json.loads(line)
            except ValueError:
                continue
            valid(r,cfg)
            boot,role=r['boot'],r['mode']
            if boot==prior:
                continue
            if role==target:
                require(not prior or boot!=prior, 'Boot did not change')
                if target=='receive':
                    require(not prior or chosen, 'Missing selector confirmation')
                return r
            if role=='select':
                if target!='receive' or chosen:
                    continue
                chosen=boot
                kind=b'RCV1'
            else:
                require(not prior and not chosen, 'Unexpected role after reset')
                if role=='ptp-shadow' and (r['ready'] or r['count']):
                    continue
                prior=boot
                kind=b'SWP1'
            payload=message(kind,boot,r['nonce'],1,gm=int(cfg['device_id'],16))
            require(os.write(fd,payload)==len(payload),'Incomplete UART request')
    raise RuntimeError('M-HAT did not confirm the requested direction')


def choose(cfg, target):
    uart=cfg['uart']
    require(Path(uart).resolve()==Path('/dev/ttyAMA0') and
            subprocess.run(['fuser',uart],capture_output=True).returncode==1,'UART is busy')
    fd=os.open(uart,os.O_RDWR|os.O_NOCTTY|os.O_NONBLOCK)
    try:
        fcntl.flock(fd,fcntl.LOCK_EX|fcntl.LOCK_NB)
        fcntl.ioctl(fd,termios.TIOCEXCL)
        a=termios.tcgetattr(fd)
        a[0]=a[1]=a[3]=0
        a[2]=termios.CS8|termios.CREAD|termios.CLOCAL
        a[4]=a[5]=termios.B115200
        a[6][termios.VMIN]=a[6][termios.VTIME]=0
        termios.tcsetattr(fd,termios.TCSAFLUSH,a)
        return transition(fd,cfg,target)
    finally:
        os.close(fd)


def progress(mode, phase, **meta):
    write(STATE,json.dumps(dict(mode=mode,phase=phase,at=time.clock_gettime(time.CLOCK_BOOTTIME),
                                gm_enabled=False,**meta)),True)


def chrony(enable):
    # Only the reviewed runtime bind mount on this Pi may be changed.
    base=Path('/etc/chrony/chrony.conf').read_text()
    require(base.count(PPS)==1 and 'BindReadOnlyPaths=/run/ptob-reverse/chrony.conf:/etc/chrony/chrony.conf'
            in ctl('cat','chrony'), 'Missing clock isolation')
    # Bound realtime-to-PHC drift across the marker read interval. Keep
    # the step detector and the original receive-mode policy intact.
    desired=base if enable else base.replace(PPS,'# GPIO markers are not clock inputs\nmaxslewrate 60')
    current=ROOT/'chrony.conf'
    path=lambda: Path('/proc',str(pid('chrony')),'root/etc/chrony/chrony.conf')
    if current.read_text()!=desired or path().read_text()!=desired:
        write(current,desired,True)
        ctl('restart','chrony')
    require(path().read_text()==desired and ('PTOB' in run('chronyc','-nc','sources'))==enable,
            'Wrong PPS consumer')


def switch(target):
    require(target in MODES, 'Unknown role')
    cfg=json.loads((ROOT/'bridge-binding.json').read_text())
    require(cfg['pi_boot']==Path('/proc/sys/kernel/random/boot_id').read_text().strip()
            and cfg['version'] in ('0.7.0-bridge','0.7.1-bridge','0.7.2-bridge','0.7.3-bridge','0.7.4-bridge','0.7.5-bridge','0.7.6-bridge','0.7.7-bridge'),'Unbound host or image')
    if PERSIST:
        require(not (ROOT/'trial-window.json').exists(), 'End the USB trial before changing direction')
        cfg['client_pid'] = pid(CLIENT)
        require(cfg['client_pid'] > 0 and not pid('ptob-ptp-wifi'), 'Unexpected PTP owner')
    require(not pid('ptob-ptp4l') and not pid('ptob-phc2sys') and
            pid(CLIENT)==cfg['client_pid'] and 'clientOnly 1' in (ROOT/'client.conf').read_text()
            and run('ps','-C','phc2sys,ptp4l','-o','pid=')==str(cfg['client_pid']),
            'Ethernet owner conflict')
    require(subprocess.run(['fuser','/dev/pio0'],capture_output=True).returncode==1,
            'PIO owner conflict')
    progress(target,'Draining')
    ctl('stop',FEED,RX)
    require(not pid(FEED) and not pid(RX),'Timing owner did not drain')
    chrony(False)
    time.sleep(.65)
    progress(target,'Selecting')
    r=choose(cfg,target)
    progress(target,'Starting')
    if target=='receive':
        chrony(True)
        ctl('start',RX)
        require(pid(RX) and not pid(FEED), 'Receiver did not start')
    else:
        require(not r['ready'] and not r['count'],'Old map still live')
        cfg.update(boot=r['boot'],chrony_pid=pid('chrony'))
        write(ROOT/'binding.json',json.dumps(cfg))
        ctl('start',FEED)
        require(pid(FEED) and not pid(RX),'Feed did not start')
    if PERSIST:
        remember(DIRECTION,target)
    progress(target,'Active',boot=r['boot'],version=r['version'])


def view():
    state=json.loads(STATE.read_text())
    boot=state.pop('boot',None)
    now=time.clock_gettime(time.CLOCK_BOOTTIME)
    state.update(fresh=False,age=None)
    if PERSIST:
        state['restart_mode'] = saved_mode(DIRECTION)
    if state['phase']!='Active':
        return state
    if state['mode']=='receive':
        x=json.loads(Path('/run/ptob-dashboard/status.json').read_text())
        r=x['receiver']['data'] or {}
        age=now-x['observed_boottime_s']+(x['receiver']['age_s'] or 0)
        if r.get('boot')==boot and 0<=age<3 and x['receiver']['fresh']:
            state.update(fresh=True,age=age,pps=x['pps'].get('fresh',False),
                         summary=x['chain']['summary'],selected=x['chain']['complete'],
                         data={k:r.get(k) for k in ('clock_valid','following','pps_emitted',
                               'authenticated','rejected','fit','rx','uptime_ms','error')})
    else:
        x=json.loads((ROOT/'status.json').read_text())
        age=now-x['bt']
        r=x.get('receiver',{})
        state.update(denials=x.get('denials',{}),events=x.get('transitions',[]),
                     reason=x.get('reason'),elapsed=x.get('elapsed'))
        trial=r.get('mode')=='gm-trial' and r.get('ble_tx') is True
        if r.get('boot')==boot and (passive(r) or trial) and 0<=age<.30:
            state.update(trial=trial, gm_enabled=trial and r.get('serving') is True)
            upstream=(x.get('upstream') or {}).get('pmc',{})
            state.update(fresh=True,age=age,ack=x['ack'],gm_phase_ns=x.get('gm_phase_ns'),
                         offset=upstream.get('offsetFromMaster'),
                         path=upstream.get('meanPathDelay'),port=upstream.get('portState'),
                         data={k:r.get(k) for k in ('ready','source_dwell','seq','count','residual_ns',
                               'accepted','rejected','epoch','rate_ppb','uart_skipped','gs_age_ms',
                               'codec_ok','codec_fail','test_joins','gm7_rx','ann_rx','incumbent',
                               'gs_seen','continuous','serving','armed','ble_tx','gm',
                               'unit','leader','leader_boot','hot','hot_refusal','priority1')})
    return state


def apply_mode(target):
    try:
        switch(target)
    except Exception as error:
        progress(target,'Blocked',detail=str(error) if isinstance(error,RuntimeError) else 'Inspect operator journal')
        print('Switch failed',repr(error),flush=True)
    finally:
        SWITCHING.release()


def handle(conn):
    conn.settimeout(2)
    line=conn.makefile('rb').readline(512)
    req=json.loads(line)
    if req=={'status':True}:
        conn.sendall(json.dumps(view(),allow_nan=False).encode()+b'\n')
        return
    target=req.get('mode')
    token=(ROOT/'operator').read_text().strip()
    require(len(token)>=24 and hmac.compare_digest(req.get('token',''),token),'Access denied')
    require(target in MODES,'Role unavailable')
    if STATE.exists():
        try:
            old=view()
            require(not old.get('trial'),'End the finite USB trial before changing direction')
            require(old['mode']!=target or not old['fresh'],'Already active')
        except (OSError,KeyError,ValueError):
            pass
    require(SWITCHING.acquire(blocking=False),'Role change in progress')
    try:
        threading.Thread(target=apply_mode,args=(target,)).start()
    except Exception:
        SWITCHING.release()
        raise
    conn.sendall(b'OK\n')


def main():
    global PERSIST
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('--restore', action='store_true')
    PERSIST = parser.parse_args().restore
    os.umask(0o077)
    lock=(ROOT/'bridge.lock').open('a')
    fcntl.flock(lock,fcntl.LOCK_EX|fcntl.LOCK_NB)
    if PERSIST:
        require((ROOT/'operator').is_file(), 'Missing provisioned operator key')
        require(not (ROOT/'trial-window.json').exists(), 'Trial requires operator review')
        target = saved_mode(DIRECTION)
        SWITCHING.acquire()
        progress(target, 'Starting')
        threading.Thread(target=apply_mode,args=(target,)).start()
    elif not (ROOT/'operator').exists():
        write(ROOT/'operator',secrets.token_hex(16)+'\n')
    if SOCK.is_socket():
        SOCK.unlink()
    with socket.socket(socket.AF_UNIX) as s:
        s.bind(str(SOCK))
        os.chown(SOCK,0,grp.getgrnam('ptob-dashboard').gr_gid)
        SOCK.chmod(0o660)
        s.listen(1)
        while True:
            conn,_=s.accept()
            with conn:
                try:
                    handle(conn)
                except (OSError,RuntimeError,ValueError,AttributeError,TypeError):
                    continue


if __name__=='__main__':
    main()
