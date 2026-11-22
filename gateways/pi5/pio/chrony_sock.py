"""Shadow chrony SOCK samples from causally mapped PIO edges.

Copyright (c) 2026 Jonathan Yantis. MIT. Sending needs an existing chrony
socket; nothing here creates one, edits chrony's configuration or sets a clock.

chrony 4.6 `refclock_sock.c` reads one `struct sock_sample` per datagram. A
non-pulse sample is `true time - system time` and is the form gpsd sends. The
pulse form negates the field (`RCL_AddCookedPulse`: `offset = -second`), so
this feed sends only full samples. The whole second is taken from the system
clock, which NTP already holds within a small fraction of a second; a sample
further than `coarse_ns` from a second is withheld instead of guessed.
"""
import collections
import socket
import struct

if globals().get('__package__'):
    from .capture import Parser
    from .mapping import Map,phase_ns,select

FORMAT='@lldiiii'   # struct timeval tv; double offset; int pulse, leap, _pad, magic
MAGIC=0x534f434b


def pack(system_ns,offset_ns,leap=0):
    """Full sample: at `system_ns` the true time was `system_ns + offset_ns`."""
    return struct.pack(FORMAT,system_ns//1_000_000_000,system_ns%1_000_000_000//1000,offset_ns*1e-9,0,leap,0,MAGIC)


def sender(path):
    """Datagram sender to an existing chrony SOCK refclock path."""
    link=socket.socket(socket.AF_UNIX,socket.SOCK_DGRAM);link.setblocking(False)
    return lambda datagram:link.sendto(datagram,path)


class Feed:
    """Turn reader lines into SOCK samples using only earlier markers."""
    def __init__(self,send,bracket='put',keep=256,coarse_ns=100_000_000,**options):
        self.send=send;self.options=dict(options,bracket=bracket);self.coarse_ns=coarse_ns
        self.parser=Parser(keep=False);self.marks=collections.deque(maxlen=keep);self.via='mailbox'
        self.counts=dict(sent=0,warmup=0,unplaced=0,coarse=0,send_errors=0)

    def line(self,text):
        parsed=self.parser.feed(text)
        if not parsed:return None
        kind,record=parsed
        if kind=='mark':
            if not select([record],record['via']):return None
            # Direct markers replace firmware ones for good once one arrives.
            if record['via']=='direct' and self.via!='direct':self.via='direct';self.marks.clear()
            if record['via']!=self.via:return None
            if self.marks and self.marks[-1]['segment']!=record['segment']:self.marks.clear()
            self.marks.append(record);return None
        if kind!='edge':return None
        if record['cycle'] is None or record['late']:self.counts['unplaced']+=1;return None
        if not self.marks or self.marks[-1]['segment']!=record['segment']:self.counts['warmup']+=1;return None
        estimate=Map(list(self.marks),**self.options).at(record['cycle'],causal=True)
        if estimate is None:self.counts['warmup']+=1;return None
        phase=phase_ns(estimate['rt_reference'],estimate['rt_delta'])
        if abs(phase)>self.coarse_ns:self.counts['coarse']+=1;return None
        system_ns=estimate['rt_reference']+round(estimate['rt_delta'])
        try:self.send(pack(system_ns,-phase));self.counts['sent']+=1
        except OSError:self.counts['send_errors']+=1
        return dict(system_ns=system_ns,phase_ns=phase,half_bracket_ns=estimate['half_bracket_ns'],markers=self.via)
