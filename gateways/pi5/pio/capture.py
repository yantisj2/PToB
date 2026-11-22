"""Parse reader JSON lines into extended, paired observations.

Copyright (c) 2026 Jonathan Yantis. MIT. Pure parsing; opens no hardware.
Every record is kept. Gaps, late reads, unanswered markers and kernel
sequence skips become counted issues, never silent repairs.
"""
import json

if globals().get('__package__'):
    from .program import Discontinuity,Unwrap,event_cycle

EDGE_LATENCY_NS=1_000_000_000   # an edge read later than this is flagged late
STALL_NS=100_000_000_000        # a silent reader this long cannot place FIFO edges
PAIR_NS=200_000_000             # PIO edge / kernel assertion receipt pairing
DIRECT_REJECT_NS=10_000_000_000 # a direct reply this soon after an anchor cannot have lost its wrap count


def assert_ns(text):
    """Kernel `seconds.nanoseconds#sequence` as exact integers."""
    stamp,sequence=text.split('#');seconds,_,fraction=stamp.partition('.')
    if len(fraction)!=9 or not (seconds+fraction+sequence).isdigit():raise ValueError('unexpected PPS assertion')
    return int(seconds)*1_000_000_000+int(fraction),int(sequence)


class Parser:
    """Incremental reader-line parser. `feed` returns (kind, record) or None.

    With `keep=False` nothing accumulates, for a live consumer that must run
    for days; counted issues are still kept.
    """
    def __init__(self,keep=True):
        self.keep=keep;self.unwrap=None;self.segment=0;self.last_host=None
        self.out=dict(start=None,end=None,edges=[],marks=[],misses=[],orphans=[],kernel=[],status=[],errors=[],
                      direct_probe=[],issues=[],
                      counts=dict(lines=0,malformed=0,floods=0,late_edges=0,unplaced_edges=0,segments=0,
                                  edges=0,marks=0,direct_marks=0,direct_late=0,direct_rejected=0,issues=0))

    def issue(self,kind,**detail):
        self.out['counts']['issues']+=1
        if self.keep or len(self.out['issues'])<256:self.out['issues'].append(dict(kind=kind,**detail))

    def _store(self,name,kind,record):
        if self.keep:self.out[name].append(record)
        return kind,record

    def feed(self,line):
        out=self.out;counts=out['counts'];line=line.strip()
        if not line:return None
        counts['lines']+=1;number=counts['lines']
        try:r=json.loads(line);kind=r['t']
        except (ValueError,KeyError,TypeError):
            # A killed reader can leave one partial final line.
            counts['malformed']+=1;self.issue('malformed_line',line=number);return None
        if kind=='start':
            if out['start'] is not None:self.issue('second_start',line=number);return None
            out['start']=r;self.unwrap=Unwrap((r['enable_raw0_ns']+r['enable_raw1_ns'])//2)
            self.last_host=r['enable_raw1_ns'];counts['segments']=1;return 'start',r
        if kind=='end':out['end']=r;return 'end',r
        if kind=='status':return self._store('status','status',r)
        if kind=='error':return self._store('errors','error',r)
        if kind=='kpps_error':self.issue('kernel_assert_unreadable',raw_ns=r['raw_ns']);return None
        if kind=='direct_probe':
            if not r.get('direct_ok'):self.issue('direct_markers_unavailable')
            return self._store('direct_probe','direct_probe',r)
        if self.unwrap is None:self.issue('record_before_start',line=number);return None
        if kind=='mark':
            # Records from before direct markers existed carry no `via`.
            via=r.get('via','mailbox');late=via=='direct' and not r.get('popped',True)
            try:value=self.unwrap.extend(r['x'],r['raw0'],anchor=True)
            except Discontinuity as e:
                if via=='direct' and 0<=r['raw0']-self.unwrap.raw<DIRECT_REJECT_NS:
                    # A direct load is unchecked data: a value that disagrees
                    # with host time is dropped and must not move the anchor.
                    counts['direct_rejected']+=1;self.issue('direct_mark_rejected',line=number);self.last_host=r['raw1']
                    return None
                self.segment+=1;counts['segments']+=1;value=self.unwrap.rebase(r['x'],r['raw0'])
                self.issue('segment_break',line=number,reason=str(e))
            self.last_host=r['raw1'];counts['marks']+=1
            if via=='direct':counts['direct_marks']+=1
            if late:counts['direct_late']+=1;self.issue('direct_reply_late',line=number)
            # A late reply was fetched through the firmware: its label is good
            # but its bracket no longer encloses a read-back, so maps skip it.
            return self._store('marks','mark',dict(r,via=via,usable=not late,tick=value,cycle=event_cycle(value),segment=self.segment))
        if kind=='edge':
            edge=dict(r,tick=None,cycle=None,segment=self.segment,late=False,index=counts['edges']);counts['edges']+=1
            if r['raw_ns']-self.last_host>STALL_NS:
                counts['unplaced_edges']+=1;self.issue('edge_after_reader_stall',line=number)
            else:
                try:
                    try:value=self.unwrap.extend(r['x'],r['raw_ns'],latency_ns=EDGE_LATENCY_NS)
                    except Discontinuity:
                        value=self.unwrap.extend(r['x'],r['raw_ns'],latency_ns=STALL_NS);edge['late']=True
                        counts['late_edges']+=1;self.issue('late_edge',line=number)
                    edge.update(tick=value,cycle=event_cycle(value))
                except Discontinuity as e:
                    counts['unplaced_edges']+=1;self.issue('unplaced_edge',line=number,reason=str(e))
            self.last_host=r['raw_ns'];return self._store('edges','edge',edge)
        if kind=='kpps':
            try:ns,sequence=assert_ns(r['assert'])
            except ValueError:self.issue('kernel_assert_unparsed',line=number);return None
            self.last_host=r['raw_ns']
            return self._store('kernel','kpps',dict(ns=ns,sequence=sequence,raw_ns=r['raw_ns'],seed=bool(r.get('seed'))))
        if kind=='miss':self.last_host=r['raw_timeout'];return self._store('misses','miss',r)
        if kind=='orphan':self.last_host=r['raw_ns'];return self._store('orphans','orphan',r)
        if kind=='flood':counts['floods']+=1;self.issue('fifo_flood',raw_ns=r['raw_ns']);return None
        self.issue('unknown_record',line=number,kind=str(kind)[:32]);return None


def load(lines):
    parser=Parser()
    for line in lines:parser.feed(line)
    if parser.out['start'] is None:parser.issue('no_start_record')
    if parser.out['end'] is None:parser.issue('no_end_record')
    pair(parser.out)
    return parser.out


def pair(capture):
    """Pair each PIO edge with the kernel assertion the reader saw next to it."""
    kernel=[k for k in capture['kernel'] if not k['seed']];j=0;claimed={}
    for a,b in zip(kernel,kernel[1:]):
        if b['sequence']!=a['sequence']+1:
            capture['counts']['issues']+=1;capture['issues'].append(dict(kind='kernel_sequence_gap',after=a['sequence'],skipped=b['sequence']-a['sequence']-1))
    for edge in capture['edges']:
        edge['kernel']=None
        while j+1<len(kernel) and abs(kernel[j+1]['raw_ns']-edge['raw_ns'])<=abs(kernel[j]['raw_ns']-edge['raw_ns']):j+=1
        if j<len(kernel) and abs(kernel[j]['raw_ns']-edge['raw_ns'])<=PAIR_NS:claimed.setdefault(j,[]).append(edge)
    for j,edges in claimed.items():
        if len(edges)==1:edges[0]['kernel']=kernel[j]
        else:capture['counts']['issues']+=1;capture['issues'].append(dict(kind='ambiguous_kernel_pair',sequence=kernel[j]['sequence'],edges=len(edges)))
    capture['counts']['kernel_new']=len(kernel)
    capture['counts']['paired']=sum(e['kernel'] is not None for e in capture['edges'])
