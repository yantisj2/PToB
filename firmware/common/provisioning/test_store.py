"""Exercise the portable C implementation on synthetic mapped pages only.
Copyright (c) 2026 Jonathan Yantis. SPDX-License-Identifier: MIT
"""
import ctypes as c
from dataclasses import replace
import os
from pathlib import Path
import struct
import subprocess
import tempfile
import unittest
import zlib

from codec import Target, Kind, enrollment, display, projection, Record, ROOT
from store_model import ERASED, boot, transition

HERE = Path(__file__).resolve().parent
DEVICE = 0x0123456789abcdef
FIRST = Record(1, DEVICE, 9, 1, 1, 2, 'Roof 🕒', bytes(range(32)))
SECOND = replace(FIRST, generation=2, epoch=2, psk=bytes(range(32,64)))
EMPTY, CLEANUP, ACTIVE, STALE = range(1,5)
NAMES = {i: f'Clock {i:03d}'.ljust(24,' ') for i in range(1,129)}
Page = c.c_ubyte * 4096
Pointer = c.POINTER(c.c_ubyte)
U = c.c_uint
Q = c.c_uint64
Source = c.CFUNCTYPE(c.c_bool, c.c_void_p, U, Pointer, U)
Program = c.CFUNCTYPE(c.c_bool, c.c_void_p, U, U, U, Pointer, U)
Erase = c.CFUNCTYPE(c.c_bool, c.c_void_p, U, U)


class Store(c.Structure):
    _fields_ = [('target', U), ('device', Q), ('pages', Pointer*6)]


class Runtime(c.Structure):
    _fields_ = [('rows', Pointer), ('count', c.c_uint8), ('role', c.c_uint8),
                ('battery', c.c_int8), ('clockwise', c.c_bool), ('name', c.c_char*25), ('lora_profile', c.c_uint8), ('lora', c.c_uint8)]


class Keys(c.Structure):
    _fields_ = [('secret', Pointer), ('group', c.POINTER(Q)), ('epoch', c.POINTER(U))]


class View(c.Structure):
    _fields_ = [('state', U), ('generation', Q), ('bank', c.c_int)]


class IO(c.Structure):
    _fields_ = [('ctx', c.c_void_p), ('source', Source), ('program', Program), ('erase', Erase)]


class Fixture:
    def __init__(self, target):
        self.pages = [Page.from_buffer_copy(ERASED) for _ in range(6)]
        self.store = Store(target, DEVICE, (Pointer*6)(*self.pages))
        self.ops = []
        self.payload = b''
        self.cut = self.corrupt = None
        self.io = IO(None, Source(self.source), Program(self.program), Erase(self.erase))

    def source(self, ctx, pos, out, n):
        if pos+n > len(self.payload) or n > 128:
            return False
        c.memmove(out, self.payload[pos:pos+n], n)
        return True

    def program(self, ctx, kind, bank, pos, data, n):
        if bank > 1 or pos+n > 4096 or pos%4 or n%4 or n > 128:
            return False
        page = self.pages[(kind-1)*2+bank]
        if any(b != 255 for b in page[pos:pos+n]):
            return False
        self.ops.append((kind, bank, pos))
        limit = n if self.cut is None else min(n, self.cut)
        page[pos:pos+limit] = data[:limit]
        if self.corrupt == pos:
            page[pos] ^= 1
        if self.cut is not None:
            self.cut -= limit
            return self.cut > 0
        return True

    def erase(self, ctx, kind, bank):
        self.ops.append((kind, bank, 'erase'))
        page = self.pages[(kind-1)*2+bank]
        size = 4096 if self.cut is None else min(4096, self.cut)
        page[:size] = ERASED[:size]
        return self.cut is None or self.cut > size

    def scan(self, k=Kind.ENROLL):
        return lib.ps_scan(self.store, k)

    def write(self, payload, expected=0, k=Kind.ENROLL):
        self.payload = payload
        return lib.ps_replace(self.store, k, expected, self.io)

    def lookup(self, key):
        out = c.create_string_buffer(25)
        ok = lib.ps_lookup(self.store, key, out)
        return out.value.decode() if ok else None


def setUpModule():
    global lib, tmp
    tmp = tempfile.TemporaryDirectory()
    shared = Path(tmp.name)/'store.so'
    subprocess.run([os.getenv('CC','cc'), '-std=c11', '-Wall', '-Wextra', '-Werror',
                    '-O2', '-shared', '-fPIC', str(HERE/'store.c'), '-o', str(shared)], check=True)
    lib = c.CDLL(str(shared))
    for name, result, args in (
        ('ps_boot', U, [c.POINTER(Store), c.POINTER(Runtime), Keys]),
        ('ps_alias', c.c_bool, [c.POINTER(Runtime), Q, c.c_char_p]),
        ('ps_offset', c.c_bool, [U,U,U,c.POINTER(U)]),
        ('ps_scan', View, [c.POINTER(Store),U]),
        ('ps_lookup', c.c_bool, [c.POINTER(Store),Q,c.c_char_p]),
        ('ps_replace', c.c_bool, [c.POINTER(Store),U,Q,c.POINTER(IO)]),
        ('ps_reconcile', c.c_bool, [c.POINTER(Store),U,View,c.POINTER(IO)])):
        fn = getattr(lib,name)
        fn.argtypes, fn.restype = args,result


def tearDownModule():
    tmp.cleanup()


class Transactions(unittest.TestCase):
    def test_radio_profiles(self):
        for target in (Target.T096, Target.HT1, Target.HV4, Target.N30, Target.W12, Target.TWATCH):
            for profile, schedule in [('mr',9), ('sr',10)]:
                f, rt, group, epoch = Fixture(target), Runtime(), Q(), U()
                keys = Keys((c.c_ubyte*32)(), c.pointer(group), c.pointer(epoch))
                self.assertTrue(f.write(enrollment(target,FIRST,lora=1,lora_profile=profile)))
                for _ in range(2):
                    self.assertEqual(lib.ps_boot(f.store,rt,keys),ACTIVE)
                    self.assertEqual((rt.lora,rt.lora_profile),(1,schedule))
                self.assertTrue(f.write(enrollment(target,SECOND,lora=1,lora_profile='lr'),expected=1))
                self.assertEqual(lib.ps_boot(f.store,rt,keys),ACTIVE)
                self.assertEqual((rt.lora,rt.lora_profile),(1,0))

    def test_radio_defaults(self):
        for t in (Target.T096, Target.HT1):
            for role, mode in ((1,2),(1,1),(2,1),(2,3),(1,3)):
                f, rt, group, epoch = Fixture(t), Runtime(), Q(), U()
                keys = Keys((c.c_ubyte*32)(), c.pointer(group), c.pointer(epoch))
                self.assertTrue(f.write(enrollment(t,replace(FIRST,role=role),lora=mode)))
                for _ in range(2):
                    self.assertEqual(lib.ps_boot(f.store,rt,keys),ACTIVE)
                    self.assertEqual((rt.role,rt.lora),(role,mode))
            with self.assertRaises(ValueError):
                enrollment(t,FIRST,lora=2)
        with self.assertRaises(ValueError):
            enrollment(Target.SS3,FIRST,lora=1)
        with self.assertRaises(ValueError):
            enrollment(Target.HV4,replace(FIRST,role=1),lora=2)

    def test_runtime_snapshot(self):
        for t in Target:
            for role in ((1,2) if t in (Target.HT1, Target.T096) else (2,)):
                with self.subTest(target=t, role=role):
                    f = Fixture(t)
                    rt, group, epoch = Runtime(), Q(), U()
                    secret = (c.c_ubyte*32)()
                    keys = Keys(secret,c.pointer(group),c.pointer(epoch))
                    alias = c.create_string_buffer(25)
                    self.assertEqual(lib.ps_boot(f.store,rt,keys),EMPTY)
                    record = replace(FIRST,role=role)
                    self.assertTrue(f.write(enrollment(t,record,names=NAMES if t==Target.HT1 else None)))
                    if t != Target.HT1:
                        self.assertTrue(f.write(display(t,Kind.MAP,1,DEVICE,1,names=NAMES,
                                                       battery=2 if t==Target.T096 else 0),0,Kind.MAP))
                    self.assertEqual(lib.ps_boot(f.store,rt,keys),ACTIVE)
                    self.assertEqual((rt.role,rt.name.decode(),group.value,epoch.value,bytes(secret)),
                                     (role,record.name,record.group_id,record.epoch,record.psk))
                    self.assertEqual(rt.battery,1 if t==Target.T096 else -1)
                    self.assertEqual(rt.count,128)
                    for i in (1,64,128):
                        self.assertTrue(lib.ps_alias(rt,i,alias))
                        self.assertEqual(alias.value.decode(),NAMES[i])
                    self.assertFalse(lib.ps_alias(rt,129,alias))
                    self.assertEqual(alias.value,b'')
                    if t != Target.HT1:
                        f.pages[2][400] ^= 1
                        self.assertEqual(lib.ps_boot(f.store,rt,keys),ACTIVE)
                        self.assertFalse(lib.ps_alias(rt,1,alias))
                        self.assertEqual(rt.battery,-1)
                    for bad in ('binding','cleanup','crc'):
                        self.assertEqual(lib.ps_boot(f.store,rt,keys),ACTIVE)
                        if bad=='binding':
                            f.store.device += 1
                        elif bad=='cleanup':
                            f.pages[1][0] = 0
                        else:
                            f.pages[0][68] ^= 1
                        self.assertEqual(lib.ps_boot(f.store,rt,keys),CLEANUP if bad=='cleanup' else 0)
                        self.assertEqual((rt.name,rt.role,rt.count,group.value,epoch.value,bytes(secret)),
                                         (b'',0,0,0,0,bytes(32)))
                        self.assertFalse(lib.ps_alias(rt,1,alias))
                        f.store.device = DEVICE
                        f.pages[1][:] = ERASED

    def test_t096_every_p1_snapshot(self):
        f = Fixture(Target.T096)
        pages = (ERASED, ERASED)
        states = ['quarantine','unprovisioned','cleanup','active']
        for record in [FIRST,SECOND,Record(3,DEVICE)]:
            for pages in transition(pages,record):
                for i in range(2):
                    f.pages[i][:] = pages[i]
                expected, item = boot(pages,DEVICE)
                v = f.scan()
                self.assertEqual((states[v.state], v.generation),
                                 (expected, item.generation if item else 0))

    def test_geometry(self):
        for t in Target:
            expected = {Kind.ENROLL:0xdf000}
            if t == Target.T096:
                expected[Kind.MAP] = 0xd5000
            elif t != Target.HT1:
                expected = {Kind.ENROLL:0, Kind.PREFS:8192, Kind.MAP:16384}
            for k in Kind:
                for bank in (0,1,2):
                    address = U()
                    ok = lib.ps_offset(t,k,bank,address)
                    self.assertEqual(ok,k in expected and bank < 2)
                    if ok:
                        self.assertEqual(address.value,expected[k]+4096*bank)
        self.assertFalse(lib.ps_offset(0,1,0,U()))

    def test_profiles(self):
        for t in Target:
            f = Fixture(t)
            self.assertEqual(f.scan().state, EMPTY)
            self.assertTrue(f.write(enrollment(t,FIRST,names=NAMES if t==Target.HT1 else None)))
            if t != Target.HT1:
                payload = display(t,Kind.MAP,1,DEVICE,1,names=NAMES,battery=2 if t==Target.T096 else 0)
                self.assertTrue(f.write(payload,0,Kind.MAP))
            for key, value in NAMES.items():
                self.assertEqual(f.lookup(key),value)
            self.assertIsNone(f.lookup(0))
            self.assertIsNone(f.lookup(129))
            if t not in (Target.T096,Target.HT1):
                prefs = display(t,Kind.PREFS,1,DEVICE,1,rotation=int(t==Target.N30))
                self.assertTrue(f.write(prefs,0,Kind.PREFS))
            self.assertTrue(f.write(enrollment(t,SECOND),1))
            self.assertIsNone(f.lookup(1))
            if t != Target.HT1:
                self.assertEqual(f.scan(Kind.MAP).state, STALE)
                self.assertFalse(f.write(display(t,Kind.MAP,2,DEVICE,1),1,Kind.MAP))
                self.assertTrue(f.write(display(t,Kind.MAP,2,DEVICE,2),1,Kind.MAP))
            self.assertTrue(f.write(enrollment(t,Record(3,DEVICE)),2))
            self.assertEqual(f.scan().state, EMPTY)
            self.assertEqual(f.scan().generation, 3)
            self.assertFalse(f.write(enrollment(t,FIRST)))
            self.assertTrue(f.write(enrollment(t,replace(FIRST,generation=4)),3))

    def test_roles_and_preferences(self):
        gm = replace(FIRST,role=1)
        for t in Target:
            if t in (Target.HT1,Target.T096,Target.HV4):
                self.assertTrue(Fixture(t).write(enrollment(t,gm)))
            else:
                with self.assertRaises(ValueError):
                    enrollment(t,gm)
                self.assertFalse(Fixture(t).write(enrollment(Target.T096,gm)))
        with self.assertRaises(ValueError):
            display(Target.HT1,Kind.MAP,1,DEVICE,1)
        with self.assertRaises(ValueError):
            display(Target.W12,Kind.PREFS,1,DEVICE,1,rotation=1)
        with self.assertRaises(ValueError):
            display(Target.N30,Kind.PREFS,1,DEVICE,1,battery=1)

    def test_cuts_and_reconciliation(self):
        for t in Target:
            first,second = enrollment(t,FIRST),enrollment(t,SECOND)
            size = len(second)
            for cut in [0,4,size-4,size,size+1,size+2,size+3,size+4,size+8,size+4100]:
                f = Fixture(t)
                self.assertTrue(f.write(first))
                f.cut = cut
                self.assertFalse(f.write(second,1))
                v = f.scan()
                if v.state == CLEANUP:
                    f.cut = None
                    self.assertTrue(lib.ps_reconcile(f.store,Kind.ENROLL,v,f.io))
                    self.assertFalse(lib.ps_reconcile(f.store,Kind.ENROLL,v,f.io))
                    v = f.scan()
                if v.state == ACTIVE:
                    self.assertEqual(v.generation,1 if cut <= size else 2)
                else:
                    self.assertEqual(v.state,0)
                    self.assertFalse(lib.ps_reconcile(f.store,Kind.ENROLL,v,f.io))

    def test_display_torn_chunks(self):
        for t in Target:
            k = Kind.ENROLL if t==Target.HT1 else Kind.MAP
            if k == Kind.ENROLL:
                first,second = enrollment(t,FIRST,names={1:'Old'}),enrollment(t,SECOND,names=NAMES)
            else:
                first,second = [display(t,k,i,DEVICE,1,names=m) for i,m in [(1,{1:'Old'}),(2,NAMES)]]
            for cut in [*range(0,4092,128),4092,4093,4094,4095,4096,4100,8192]:
                f = Fixture(t)
                if k==Kind.MAP:
                    self.assertTrue(f.write(enrollment(t,FIRST)))
                self.assertTrue(f.write(first,0,k))
                f.cut = cut
                self.assertFalse(f.write(second,1,k))
                if f.scan(k).state == CLEANUP:
                    f.cut = None
                    self.assertTrue(lib.ps_reconcile(f.store,k,f.scan(k),f.io))
                self.assertEqual(f.lookup(1), 'Old' if cut <= 4092 else
                                 None if cut < 4096 or cut == 4100 else NAMES[1])

    def test_corruption_and_stale(self):
        for t in Target:
            f = Fixture(t)
            payload = enrollment(t,FIRST)
            f.corrupt = 0
            self.assertFalse(f.write(payload))
            self.assertEqual(len(f.ops),1)
            self.assertEqual(f.scan().state,CLEANUP)
            f = Fixture(t)
            self.assertTrue(f.write(payload))
            self.assertFalse(f.write(enrollment(t,SECOND),0))
            f.store.device += 1
            self.assertEqual(f.scan().state,0)
            f.store.device = DEVICE
            f.pages[1][:] = f.pages[0][:]
            self.assertEqual(f.scan().state,0)
            f.pages[1][:] = ERASED
            for pos in (0,8,12,20,40,43,69,101,125,300,4091,4095):
                f.pages[0][pos] ^= 1
                self.assertEqual(f.scan().state,0)
                f.pages[0][pos] ^= 1

    def test_recomputed_crc_invalid_map(self):
        f = Fixture(Target.N30)
        self.assertTrue(f.write(enrollment(Target.N30,FIRST)))
        payload = display(Target.N30,Kind.MAP,1,DEVICE,1,names={1:'A',2:'A'})
        for offset,value in [(36,4),(37,3),(38,129),(128,1),(409,1),(388,0),(388,127)]:
            p = bytearray(payload)
            p[offset] = value
            struct.pack_into('<I',p,124,zlib.crc32(p[:124]+p[128:]))
            f.pages[2][:] = p + bytes(4)
            self.assertEqual(f.scan(Kind.MAP).state,0)
            self.assertIsNone(f.lookup(1))
            self.assertEqual(f.scan().state,ACTIVE)

    def test_exhaustion_and_failed_erase(self):
        for t in Target:
            f = Fixture(t)
            payload = enrollment(t,replace(FIRST,generation=2**64-1))
            f.pages[0][:len(payload)] = payload
            f.pages[0][4092:] = bytes(4)
            self.assertEqual(f.scan().generation,2**64-1)
            self.assertFalse(f.write(enrollment(t,FIRST),2**64-1))
            self.assertFalse(f.ops)
            f = Fixture(t)
            self.assertTrue(f.write(enrollment(t,FIRST)))
            # A lying erase callback must never produce a successful rotation.
            f.io.erase = Erase(lambda *args: True)
            self.assertFalse(f.write(enrollment(t,SECOND),1))
            v = f.scan()
            self.assertEqual((v.state,v.generation),(CLEANUP,2))
            self.assertFalse(lib.ps_reconcile(f.store,Kind.ENROLL,v,f.io))
            self.assertFalse(f.write(enrollment(t,Record(3,DEVICE)),2))

    def test_unknown_schema_and_invalid_utf8(self):
        for t in Target:
            f = Fixture(t)
            for pos, bad in [(8,b'\x02'),(44,b'\xc0\x80'),(44,b'\xed\xa0\x80'),
                             (44,b'\xe2\x80\xae'),(44,b'\x7f'),(68,bytes(32))]:
                data = bytearray(enrollment(t,FIRST))
                data[pos:pos+len(bad)] = bad
                struct.pack_into('<I',data,124,zlib.crc32(data[:124]+data[128:]))
                f.pages[0][:len(data)] = data
                f.pages[0][4092:] = bytes(4)
                self.assertEqual(f.scan().state,0)

    def test_ht1_separate_format_and_tombstone(self):
        f = Fixture(Target.HT1)
        self.assertTrue(f.write(enrollment(Target.HT1,FIRST,names=NAMES)))
        f.store.target = Target.T096
        self.assertEqual(f.scan().state,0)
        f.store.target = Target.HT1
        self.assertTrue(f.write(enrollment(Target.HT1,Record(2,DEVICE)),1))
        self.assertIsNone(f.lookup(1))
        self.assertEqual(bytes(f.pages[0]),ERASED)
        self.assertEqual(bytes(f.pages[1])[380:4092],ERASED[380:4092])
        self.assertTrue(all(bytes(p)==ERASED for p in f.pages[2:]))

    def test_projection(self):
        names = projection(ROOT/'registry/example.json')
        f = Fixture(Target.T096)
        self.assertTrue(f.write(enrollment(Target.T096,FIRST)))
        self.assertTrue(f.write(display(Target.T096,Kind.MAP,1,DEVICE,1,names=names),0,Kind.MAP))
        for key,value in names.items():
            self.assertEqual(f.lookup(key),value)
        for bad in [{0:'Test'}, {1:' '}, {1:'a'*25}, {1:'é'}, dict(NAMES, **{'129':'X'})]:
            with self.assertRaises(ValueError):
                display(Target.T096,Kind.MAP,1,DEVICE,1,names=bad)


if __name__ == '__main__':
    unittest.main()
