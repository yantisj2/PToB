"""Stop-and-wait P4 client. No serial access, logging or automatic retries."""
# Copyright (c) 2026 Jonathan Yantis. SPDX-License-Identifier: MIT
import hashlib
import json
import re
import struct
import time
import zlib


class Refused(ValueError):
    pass


def frame(device, boot, sequence, op, body=b''):
    if not 1 <= sequence <= 65535 or len(body) > 64 or op not in tuple('EMPRCDWKABU'):
        raise Refused('Invalid request size, operation or sequence')
    raw = struct.pack('<QQHBB', device, boot, sequence, ord(op), len(body)) + body
    return b'P4' + (raw + struct.pack('<I', zlib.crc32(raw))).hex().encode() + b'\n'


class Client:
    def __init__(self, exchange, target, silicon, source):
        self.exchange = exchange
        self.target, self.silicon, self.source = target, silicon, source
        self.boot = None
        self.status()

    def status(self):
        try:
            row = json.loads(self.exchange(b'identify\n', 3))
            if (row['target'] != self.target or row['silicon'] != self.silicon or
                    row['source'] != self.source or row['setup'] is not True or
                    not re.fullmatch('[0-9a-f]{16}',row['boot']) or not int(row['boot'],16) or
                    any(type(row[k]) is not int or not 0 <= row[k] < 2**64 for k in
                        ('generation','map_generation','storage','map_state','next','p4')) or
                    self.boot is not None and self.boot != row['boot']):
                raise ValueError
        except (ValueError, KeyError, TypeError):
            raise Refused('Unexpected setup response, identity, boot or firmware') from None
        self.boot = row['boot']
        self.fields = {k:row[k] for k in ('target','silicon','boot','p4','generation','storage',
                                           'map_generation','map_state','next')}
        if isinstance(row.get('version'),str) and re.fullmatch(r'[0-9]+\.[0-9]+\.[0-9]+',row['version']):
            self.fields['version'] = row['version']
        if self.target == 'n30':
            for name in ('prefs_generation', 'prefs_state'):
                if type(row.get(name)) is not int or not 0 <= row[name] < 2**64:
                    raise Refused('Invalid preference status')
                self.fields[name] = row[name]
        self.chart_supported = (self.target == 'ht1' and type(row.get('chart_format')) is int
                                and row['chart_format'] == 1)
        self.sequence = row['next']
        return self.fields

    def send(self, op, body=b'', timeout=2):
        data = frame(int(self.silicon,16),int(self.boot,16),self.sequence,op,body)
        result = self.exchange(data,timeout)
        self.sequence += 1
        expected = {'K':b'SAVED','A':b'ABORT','B':b'REBOOT','U':b'DFU'}.get(op,b'OK')
        if result != b'P4 %d %s\n' % (self.sequence,expected):
            reason = result.split()[-1:] if isinstance(result,bytes) else []
            safe = {b'FRAME',b'CRC',b'BIND',b'STATE',b'EXPIRED',b'INVALID',b'ORDER',
                    b'UNCERTAIN',b'CANCEL',b'BEGIN',b'LAYOUT'}
            code = reason[0].decode() if reason and reason[0] in safe else 'UNKNOWN'
            raise Refused(f'Setup refused ({code}). Recheck status before any new write.')

    def write(self, op, expected, payload=b''):
        """After an ambiguous commit the caller must reconnect and inspect the store."""
        key = 'map_generation' if op in ('M','D') else 'generation'
        state = 'map_state' if key=='map_generation' else 'storage'
        if op == 'P':
            if self.target != 'n30':
                raise Refused('Preferences require N30')
            key, state = 'prefs_generation', 'prefs_state'
        cleanup = op in ('C','D')
        if (op not in ('E','M','P','R','C','D') or self.fields['p4'] != 1 or
                (cleanup and self.target in ('n30','w12','hv4','ss3','corese','twatch')) or
                expected != self.fields[key] or self.fields[state] == 0 or
                cleanup != (self.fields[state]==2) or
                (self.target=='ht1' and key=='map_generation' and
                 (not self.chart_supported or (op=='M' and not payload.startswith(b'PTOBCH01')))) or
                (op in ('M','P') and self.fields['storage']!=3)):
            raise Refused('Storage unavailable or unexpected generation')
        short = self.target in ('t096','n30','w12','hv4','ss3','corese','twatch') and op in ('E','R')
        length = 0 if cleanup else 128 if short else 4092
        if len(payload)!=length:
            raise Refused('Wrong payload length')
        end = time.monotonic()+60
        self.send(op,struct.pack('<Q',expected)+(b'' if cleanup else hashlib.sha256(payload).digest()))
        for i in range(0,length,64):
            if time.monotonic()>=end:
                raise TimeoutError
            self.send('W',payload[i:i+64])
        if time.monotonic()>=end:
            raise TimeoutError
        self.send('K',op.encode('ascii'),timeout=end-time.monotonic()+2)
        after = self.status()
        if (after[key]!=expected+int(not cleanup) or after[state] not in
                ((1,3,4) if cleanup else (1,) if op=='R' else (3,))):
            raise Refused('Commit unverified. Stop and inspect after reboot.')
        return after
