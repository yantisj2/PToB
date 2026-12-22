"""Build live and replay views from two observed streams. No hardware imports.

Copyright (c) 2026 Jonathan Yantis. MIT.
"""
import bisect
from collections import Counter
import json
from .capture import assert_ns
from .diagnostics import Diagnostics, NS, context
from .packets import Pairs
from .observer import MAX_OBSERVER_S
from .prediction import Predictor
from .program import CYCLE_NS


def phase(ns):
    return (ns+NS//2)%NS-NS//2


def health_reason(r, target):
    if r['server']['age']>3 or r['transfer']['age']>3:
        return 'stale guard'
    if not r['transfer']['running']:
        return 'transfer inactive'
    if not r['server']['running'] or not r['server']['ready']:
        return r['server']['reason'] or 'server inactive'
    if r['carrier']!='1':
        return 'carrier down'
    if target=='ble':
        if not r['info'].get('eligible'):
            return 'receiver ineligible'
    else:
        fix=r.get('fix')
        if not fix:
            return 'waiting for UTC'
        if (r['raw_ns']-fix['raw_ns']>2*NS or not fix.get('time') or (fix.get('mode') or 0)<2):
            return 'stale UTC'
        if not any(row.startswith('#,*,GPPS,') for row in r['chrony']):
            return 'GPPS unselected'
    return 'ready'


def load_percent(a,b):
    if a is None:
        return
    delta=[int(y)-int(x) for x,y in zip(a.split()[1:9],b.split()[1:9])]
    if sum(delta)>0:
        return round(100*(1-(delta[3]+delta[4])/sum(delta)),2)


class Trace:
    """One sender clock axis. Use peer packet IDs for pairing.

    Project TX timestamps onto the sender chart with nearby local clock
    anchors only. Display alignment is approximate, never a wire-delay bound.
    """
    def __init__(self, target):
        self.target=target
        self.d=Diagnostics()
        self.p=Predictor()
        self.wire=Pairs()
        self.generation=None
        self.first=self.last=self.health=self.edge=self.started=None
        self.prev_cpu=None
        self.latest={}
        self.bins=[]
        self.changed=set()
        self.cursor=0
        self.anchors=[]
        self.waiting=[]
        self.samples=[]
        self.pulses=[]
        self.owners=None
        self.ended=set()
        self.count=Counter()
        self.last_sync={}
        self.peer_incidents=[]
        self.side_first={}
        self.last_gpio={}
        self.previous_health={}
        self.common={}
        self.open={}

    def condition(self,side,kind,raw,bad):
        key=(side,kind)
        if bad and key not in self.open:
            self.open[key]=dict(kind=side+' · '+kind,axis=side+' elapsed',opened=raw,closed=None)
            self.peer_incidents.append(self.open[key])
        if not bad and key in self.open:
            self.open.pop(key)['closed']=raw

    def common_event(self,side,r):
        """Independent per-board expiry timers. No wall-clock or cross-boot join."""
        raw=r['raw_ns']
        first=self.side_first.setdefault(side,raw)
        k=r['t']
        second=(raw-first)//NS
        self.changed.add(second)
        item=self.common.setdefault(second,{}).setdefault(side,{})
        if k=='hello':
            self.last_sync[side]=raw
        self.condition(side,'peer Sync gap',raw,raw-self.last_sync.get(side,raw)>500_000_000)
        if k=='sync':
            self.last_sync[side]=raw
            self.condition(side,'peer Sync gap',raw,False)
            item['rx_sync']=item.get('rx_sync',0)+1
            item['rx_stamped']=item.get('rx_stamped',0)+int(bool(r.get('rx_ns')))
        self.condition(side,'GPIO overdue',raw,raw-self.last_gpio.get(side,first)>=1_650_000_000)
        if k=='gpio':
            self.last_gpio[side]=raw
            self.condition(side,'GPIO overdue',raw,False)
            item.setdefault('gpio',[]).append([raw,r['value']])
        if k=='health':
            state=r['server']
            item.update(raw_ns=raw,reason=state['reason'],running=state['running'],owners=r['owners'],
                        transfer=r['transfer']['running'],drops=r['packet_stats'][1],carrier=r['carrier'],
                        ptp_multicast=r.get('ptp_multicast'))
            self.condition(side,'PTP withdrawn',raw,not state['running'])
            self.condition(side,'socket drops',raw,bool(item['drops']))
            if side=='ble':
                dev=r['info'].get('receiver') or {}
                for key in ('uptime_ms','pps_emitted','pps_rejected','pps_plan','pps_loss','pps_trace','age_policy',
                            'following','clock_valid','offer_valid'):
                    item[key]=dev.get(key)
                item['eligible']=r['info'].get('eligible')
                prev=self.previous_health.get(side)
                stalled=bool(prev and prev.get('boot')==dev.get('boot') and
                    850<=dev.get('uptime_ms',0)-prev.get('uptime_ms',0)<=1150 and
                    dev.get('pps_emitted')==prev.get('pps_emitted'))
                self.condition(side,'same timer count on fresh reports',raw,stalled)
                self.previous_health[side]=dev

    def bucket(self,raw):
        index=max(0,(raw-self.first)//NS)
        if index>MAX_OBSERVER_S+5:
            raise ValueError('run outside bound')
        while len(self.bins)<=index:
            self.bins.append(dict(i=len(self.bins),events=[],packets=[],edges=0,irq=0,marks=0))
        self.changed.add(index)
        return self.bins[index]

    def consume(self,side,r):
        kind=r['t']
        raw=r['raw_ns']
        self.latest[side]=r['utc_ns']
        self.common_event(side,r)
        if kind=='bye':
            self.ended.add(side)
        if side!=self.target:
            before=len(self.wire.unmatched)
            pkt=self.wire.feed(r)
            if pkt:
                self.waiting.append(pkt)
            if kind=='bye':
                self.wire.expire(raw,True)
            for orphan in self.wire.unmatched[before:]:
                self.peer_incidents.append(dict(kind='unmatched '+orphan['t'],opened=orphan['raw_ns'],closed=raw))
            if kind in ('health','bye'):
                self.count['peer_drops']+=r['packet_stats'][1]
            return
        if self.first is None:
            if kind!='hello':
                raise ValueError('missing hello')
            self.first=raw
            self.started=r['rt_ns']
        self.last=raw
        b=self.bucket(raw)
        if kind=='line':
            self.reader(r)
            return
        self.d.advance(raw)
        if kind in ('health','bye'):
            self.count['drops']+=r['packet_stats'][1]
        if kind=='health':
            reason=health_reason(r,self.target)
            generation=r['server']['generation']
            b.update(guard=reason,source='unknown',temp=r['temp']/1000,irq_cpu=r['irq_cpu'],l1=r['l1'],
                     free_gb=round(r['free']/1e9,2),cpu=load_percent(self.prev_cpu,r['cpu']),
                     loss=r['packet_stats'][1],tai=r['transfer']['tai_offset_s'])
            self.prev_cpu=r['cpu']
            report=r['transfer'].get('capture') or {}
            b.update(offset=report.get('offset_ns'),bracket=report.get('bracket_ns'))
            for row in r['chrony']:
                c=row.split(',')
                if len(c)==10 and c[1]=='*':
                    b.update(source=c[2],age=c[6])
                if len(c)==10 and c[2]=='NMEA':
                    b['nmea']=c[6]
                if len(c)==14:
                    b['leap']=c[-1]
            if r['fix']:
                b['fix']=r['fix']
            if self.target=='ble':
                info=r['info']
                dev=info.get('receiver') or {}
                status=info.get('source_status') or {}
                b.update(admitted=status.get('admitted'),eligible=info.get('eligible'),
                         epoch=status.get('epoch'),cohort=info.get('cohort'),expires=status.get('last_valid_age_s'),
                         emitted=dev.get('pps_emitted'),rejected=dev.get('pps_rejected'),boot=dev.get('boot'),
                         plan=dev.get('pps_plan'),fit=dev.get('fit'),parent=status.get('parent'),root=status.get('root'),
                         loss=dev.get('pps_loss'),planner=dev.get('pps_trace'),age_policy=dev.get('age_policy'))
            self.d.flag('guard or source',reason not in ('ready','waiting for UTC') or
                        (reason=='waiting for UTC' and raw-self.first>2*NS))
            self.d.flag('owner change',self.owners is not None and
                        (r['owners']!=self.owners or generation!=self.generation))
            self.d.flag('local packet loss',r['packet_stats'][1]>0)
            self.owners=r['owners']
            self.generation=generation
            self.health=r
            if type(b['tai'])==int:
                # Coarse alignment, for display before PHC sampling starts.
                self.anchors.append((r['rt_ns']+b['tai']*NS,raw,generation,'system'))
            b['events'].append(dict(t='health',raw_ns=raw,chrony=r['chrony'],owners=r['owners'],
                                    guard=r['server'],transfer=r['transfer'],net=r['net']))
        elif kind=='gpio':
            ns,seq=assert_ns(r['value'])
            if not r['seed']:
                b.update(phase=phase(ns),seq=seq)
                self.count['gpio']+=1
            b['events'].append(dict(t=kind,raw_ns=raw,value=r['value'],seed=r['seed']))
        elif kind=='health_error':
            self.count['health_error']+=1
            b['events'].append(r)
            self.d.flag('health read',True)
        if kind=='health':
            self.d.flag('health read',False)

    def reader(self,row):
        line=row['line']
        self.cursor+=len(line.encode())
        if self.cursor!=row['cursor']:
            raise ValueError('gap or duplicate in reader byte stream')
        item=self.d.feed(line)
        if not item:
            return
        k,r=item
        when=r.get('raw_ns',r.get('raw1',r.get('enable_raw1_ns',row['raw_ns'])))
        b=self.bucket(when)
        b['events'].append(dict(r,t=k,tail_ns=row['raw_ns']-when,cursor=self.cursor))
        if k=='mark':
            s=self.p.sample(r)
            b['marks']+=1
            b['events'][-1]['prediction']=s
            self.samples.append((when,s))
            b.update(model=s.get('reason') or 'predicting',direct=s.get('direct_ns'),
                     via=s.get('host_ns'),width=s.get('short_ns'),wide=s.get('wide_ns'),
                     outside=s.get('direct_outside_ns'),lag=round((row['raw_ns']-when)/1e6,1))
            if s.get('short_ns') and r['phc1'][3]==0:
                a=r['phc1']
                self.anchors.append((a[1],(a[0]+a[2])//2,self.generation,'PHC'))
            self.d.flag('prediction outside short bracket', any(s.get(key,0)>0 for key in
                        ('direct_outside_ns','host_outside_ns')))
            self.d.flag('short bracket over 20 µs',s.get('short_ns',0)>20_000)
            self.d.flag('recorder backlog',row['raw_ns']-when>500_000_000)
        elif k=='edge':
            b['edges']+=1
            b['tick']=r['tick']
            if self.edge and r['cycle'] is not None and self.edge['cycle'] is not None and r['segment']==self.edge['segment']:
                b['period']=(r['cycle']-self.edge['cycle'])*CYCLE_NS-NS
            self.edge=r
            self.pulses.append(r)
        elif k=='kpps' and not r['seed']:
            b['irq']+=1
        elif k=='status':
            b['eligible']=r.get('eligible')

    def align(self,final=False):
        """Drain complete peer pairs once the sender timeline catches up."""
        if not self.anchors:
            return
        anchors=sorted(self.anchors)
        times=[v[0] for v in anchors]
        deferred=[]
        for packet in self.waiting:
            tx=packet['origin_ns']
            if not final and tx>times[-1]:
                deferred.append(packet)
                continue
            idx=bisect.bisect_right(times,tx)
            near=anchors[max(0,idx-4):idx+3]
            a=min(near,key=lambda a:(abs(a[0]-tx)>NS,a[3]!='PHC',abs(a[0]-tx)))
            if abs(tx-a[0])>2*NS:
                self.count['unaligned']+=1
                continue
            raw=a[1]+tx-a[0]
            if raw<self.first or (final and raw>self.last):
                self.count['outside_view']+=1
                continue
            b=self.bucket(raw)
            b['packets'].append(dict(packet,generation=a[2],alignment=a[3],sender_raw_estimate=raw))
        self.waiting=deferred

    def view(self):
        self.align(len(self.ended)==2)
        start=(self.d.start-self.first)/NS if self.d.start is not None else None
        incidents=[dict(row,at=(row['opened']-self.first)/NS,**context(row,self.first,self.last))
                   for row in self.d.incidents]
        for row in self.peer_incidents:
            side=row['axis'].split()[0] if 'axis' in row else ('gps' if self.target=='ble' else 'ble')
            origin=self.side_first[side]
            incidents.append(dict(row,at=(row['opened']-origin)/NS,
                **context(row,origin,origin+self.last-self.first)))
        incidents.sort(key=lambda row:row['at'])
        for b in self.bins:
            b['local_elapsed']=self.common.get(b['i'],{})
        return dict(target=self.target,start=start,started=str(self.started),bins=self.bins,
                    complete=len(self.ended)==2,reader_complete=self.d.done,model=self.p.version,
                    cursor=self.cursor,incidents=incidents,counts=dict(self.count),reader=dict(self.d.count),
                    wire=dict(self.wire.count),latest=self.latest)
