"""Bounded, read-only companion to live.py. Invoked behind the same Pi guard.

Copyright (c) 2026 Jonathan Yantis. MIT. No HWTSTAMP configuration or clock writes.
"""
import socket
import struct
import select

MAX_READER_S=3600
MAX_OBSERVER_S=MAX_READER_S+180+24
PTP_GROUP=bytes.fromhex('011b19000000')


def ptp_membership():
    return [fields for fields in map(str.split,read('/proc/net/dev_mcast').splitlines())
            if len(fields)>=5 and fields[1]=='eth0' and fields[4].lower()==PTP_GROUP.hex()]


def join_ptp(sock):
    """One Linux packet_mreq on this socket only. Closing it releases the reference."""
    request=struct.pack('=iHH8s',socket.if_nametoindex('eth0'),0,len(PTP_GROUP),PTP_GROUP)
    # SOL_PACKET / PACKET_ADD_MEMBERSHIP, PACKET_MR_MULTICAST. No promiscuous mode.
    sock.setsockopt(263,1,request)


def tail_lines(path, offset):
    """Yield only complete lines. A cursor always points just after a newline."""
    if not path.exists():
        return
    with path.open('rb') as f:
        if offset < 0 or offset > path.stat().st_size:
            raise ValueError('invalid cursor')
        if offset:
            f.seek(offset-1)
            if f.read(1) != b'\n':
                raise ValueError('partial cursor')
        while True:
            line = f.readline(65536)
            if not line.endswith(b'\n'):
                break
            yield f.tell(), line.decode()


def ptp_packet(frame, ancillary, peer, domain=24):
    if (len(frame)<58 or frame[6:12] != peer or frame[12:14]!=b'\x88\xf7'
            or frame[15]&15!=2 or frame[18]!=domain
            or not 44<=int.from_bytes(frame[16:18],'big')<=len(frame)-14):
        return
    kind = frame[14]&15
    if kind not in (0,8):
        return
    rx = None
    for level,typ,data in ancillary:
        if level == socket.SOL_SOCKET and typ==37 and len(data)>=48:
            sec,ns=struct.unpack_from('=qq',data,32)
            if sec and 0<=ns<1_000_000_000:
                rx=sec*1_000_000_000+ns
    return dict(t='sync' if not kind else 'follow',domain=domain,source=frame[34:44].hex(),
                seq=int.from_bytes(frame[44:46],'big'),two_step=bool(frame[20]&2),
                correction_scaled_ns=int.from_bytes(frame[22:30],'big',signed=True),rx_ns=rx,
                origin_ns=int.from_bytes(frame[48:54],'big')*1_000_000_000+int.from_bytes(frame[54:58],'big'))


def observe_window(params):
    t=params['target']
    run=params['name']
    if not NAME.fullmatch(run) or not 1<=params['seconds']<=MAX_OBSERVER_S:
        raise ValueError('invalid observer window')
    boot=read('/proc/sys/kernel/random/boot_id')
    if boot!=params['boot'] or read('/sys/class/net/eth0/address')!=params['mac']:
        raise ValueError('inventory changed')
    os.sched_setaffinity(0,{0,1,2})
    path=PROFILES[t][-1]/run/'capture.jsonl'
    root=Path('/run/ptob-gnss-clocks' if t=='gps' else '/run/ptob-clocks')
    assertion=Path('/sys/class/pps')/Path(PROFILES[t][2]).resolve(strict=True).name/'assert'
    irq=pps_irq(*PROFILES[t][:2])
    device=observer_phc(t)
    peer=bytes.fromhex(params['peer'].replace(':',''))
    sock=socket.socket(socket.AF_PACKET,socket.SOCK_RAW,socket.htons(0x88f7))
    sock.bind(('eth0',0x88f7))
    sock.setsockopt(socket.SOL_SOCKET,37,4|64)
    independent=params.get('independent_rx',False)
    before=ptp_membership()
    if independent:
        join_ptp(sock)
        if not ptp_membership():
            raise RuntimeError('PTP multicast membership unavailable')
    sock.setblocking(False)
    cursor=params.get('offset',0)
    def emit(kind, **data):
        print(json.dumps(dict(t=kind,raw_ns=raw_ns(),**data),separators=(',',':')),flush=True)
    gps=None
    buf=b''
    fix=None
    if t=='gps':
        try:
            gps=socket.create_connection(('127.0.0.1',2947),timeout=1)
            gps.sendall(b'?WATCH={"enable":true,"json":true};\n')
            gps.setblocking(False)
        except OSError:
            gps=None
    emit('hello',boot=boot,phc=device,source_sha256=PTOB_SOURCE_SHA256,rt_ns=time.time_ns(),
         run=run,target=t,cursor=cursor,gnss=bool(gps),irq=irq,independent_rx=independent,
         multicast_before=before,ptp_multicast=ptp_membership())
    def supervisor(key):
        v=json.loads(read(root/(key+'.json')))
        result={k:v.get(k) for k in ('generation','running','tai_offset_s','ready','reason','destination','capture','observed_boottime_s')}
        result['age']=time.clock_gettime(time.CLOCK_BOOTTIME)-v['observed_boottime_s']
        result['last_transition']=v.get('transitions',[])[-1:]
        return result
    start=time.monotonic()
    due=check=start
    end=start+params['seconds']
    prev=None
    while time.monotonic()<end:
        now=time.monotonic()
        if now>=check:
            value=read(assertion)
            if value!=prev:
                emit('gpio',value=value,seed=prev is None)
                prev=value
            if params['tail']:
                for cursor,line in tail_lines(path,cursor):
                    emit('line',cursor=cursor,line=line)
            check=now+0.025
        if now>=due:
            due=max(now,due+1)
            try:
                st=supervisor('server')
                tx=supervisor('transfer')
                rc=cmd(['chronyc','-n','-c','-m','sources','tracking'],timeout=0.45)
                chrony=[v for v in rc['out'].splitlines() if v.startswith('#') or len(v.split(','))==14]
                owners=cmd(['ps','-C','chronyd,ptp4l,phc2sys','-o','pid=,comm='],timeout=0.5)['out'].splitlines()
                stats=struct.unpack('=II',sock.getsockopt(263,6,8))
                info={}
                if t=='ble':
                    state=collector()
                    info=dict(eligible=eligible(state),cohort=cohort(state),receiver=state['receiver'].get('data'),
                              source_status=state.get('source_status'))
                multicast=ptp_membership()
                emit('health',rt_ns=time.time_ns(),transfer=tx,server=st,chrony=chrony,owners=owners,
                     ptp_multicast=multicast,
                     packet_stats=stats,fix=fix,info=info,carrier=read('/sys/class/net/eth0/carrier'),
                     cpu=read('/proc/stat').splitlines()[0],free=shutil.disk_usage('/var').free,
                     temp=int(read('/sys/class/thermal/thermal_zone0/temp')),l1=read(rp1_l1()),
                     irq_cpu=read('/proc/irq/%d/effective_affinity_list'%irq),
                     net=[read('/sys/class/net/eth0/statistics/'+key+'_bytes') for key in ('rx','tx')])
            except Exception as exc:
                emit('health_error',error=str(exc)[:200])
        ready=select.select([sock]+([gps] if gps else []),[],[],max(0,min(check,due,end)-time.monotonic()))[0]
        if sock in ready:
            frame,anc,flags,addr=sock.recvmsg(2048,256)
            pkt=ptp_packet(frame,anc,peer)
            if pkt and addr[2]!=4:
                emit(pkt.pop('t'),**pkt)
        if gps and gps in ready:
            data=gps.recv(65536)
            if not data:
                gps.close()
                gps=None
                continue
            buf+=data
            while b'\n' in buf:
                line,buf=buf.split(b'\n',1)
                try:
                    row=json.loads(line)
                    if row.get('class')=='TPV':
                        fix={k:row.get(k) for k in ('mode','time','status','leapseconds','ept')}
                        fix['raw_ns']=raw_ns()
                except ValueError:
                    pass
    stats=struct.unpack('=II',sock.getsockopt(263,6,8))
    sock.close()
    emit('bye',cursor=cursor,packet_stats=stats,multicast_after=ptp_membership())
