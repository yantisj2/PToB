"""Passive two-step Ethernet pair accounting for bounded paired sessions.

Copyright (c) 2026 Jonathan Yantis. MIT.
"""
from collections import Counter


class Pairs:
    """Only affirms pairs from the same receiver boot, domain and port identity.

    At 8 Hz the sequence cannot advance a full turn during a paired session.
    Prevent a repeated sequence after restart from pairing to an old Sync.
    """
    def __init__(self):
        self.pending={}
        self.last={}
        self.count=Counter()
        self.unmatched=[]

    def expire(self, raw, final=False):
        for key,row in list(self.pending.items()):
            if final or raw-row['raw_ns']>500_000_000:
                self.count['unmatched_sync']+=1
                self.unmatched.append(row)
                del self.pending[key]

    def feed(self, row):
        self.expire(row['raw_ns'])
        kind=row['t']
        if kind not in ('sync','follow'):
            return
        self.count[kind]+=1
        port=row['domain'],row['source']
        seq=row['seq']
        key=port,seq
        if kind=='sync':
            if port in self.last:
                delta=(seq-self.last[port])%65536
                if delta!=1:
                    self.count['sequence_breaks']+=1
                    if 1<delta<32768:
                        self.count['skipped_ids']+=delta-1
            self.last[port]=seq
            if key in self.pending:
                self.unmatched.append(self.pending[key])
                self.count['unmatched_sync']+=1
            self.pending[key]=row
            return
        sync=self.pending.pop(key,None)
        if not sync:
            self.unmatched.append(row)
            self.count['unmatched_follow']+=1
            return
        self.count['matched']+=1
        rx=sync['rx_ns']
        origin=row['origin_ns']
        corr=sync['correction_scaled_ns']+row['correction_scaled_ns']
        delta=None
        if rx and origin and sync['two_step']:
            self.count['timed']+=1
            delta=(rx-origin)-corr/65536
        return dict(seq=seq,domain=port[0],source=port[1],rx_ns=rx,origin_ns=origin,
                    correction_scaled_ns=corr,rx_minus_origin_ns=delta,
                    sync_raw_ns=sync['raw_ns'],follow_raw_ns=row['raw_ns'])
