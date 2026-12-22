"""Exercise actual boot-only P4 firmware with simulated USB, restart and page calls."""
# Copyright (c) 2026 Jonathan Yantis. SPDX-License-Identifier: MIT
import contextlib
import os
from pathlib import Path
import select
import subprocess
import sys
import tempfile

from codec import Kind, Record, Target, enrollment, ROOT
from node_config import stage

sys.path.insert(0,str(ROOT/'tools/ptobctl'))
from protocol import Client, frame, Refused

HERE=Path(__file__).resolve().parent
DEVICE=0x0123456789abcdef
SECRET=bytes(range(32))
NAMES={i:f'Roof {i}' for i in range(1,129)}


@contextlib.contextmanager
def simulator(binary,board):
    with subprocess.Popen([binary],stdin=subprocess.PIPE,stdout=subprocess.PIPE,bufsize=0) as process:
        def write(data):
            process.stdin.write(data)
        def ask(data,timeout=2):
            write(data)
            if not select.select([process.stdout],[],[],min(timeout,3))[0]:
                raise TimeoutError('Simulated setup owner stalled')
            result=process.stdout.readline()
            assert result and SECRET.hex().encode() not in result
            return result
        try:
            yield Client(ask,board,f'{DEVICE:016x}','test-source'),write,ask
        finally:
            process.stdin.close()
            process.wait(timeout=5)
            assert not process.returncode


def refused(operation):
    try:
        operation()
    except Refused:
        return
    raise AssertionError('Invalid request accepted')


def exercise(binary, board):
    target=Target[board.upper()]
    card=target==Target.HT1
    def records(generation,role):
        return stage(f'name = "Roof"\nboot_mode = "{role}"'+('' if card else '\nbattery_installed = true'),
                     target,device=DEVICE,generation=generation,group_id=7,epoch=generation,
                     psk=SECRET,names=NAMES,map_generation=generation)
    first=records(1,'GM')
    second=records(2,'RC')
    with simulator(binary,board) as (client,write,ask):
        assert client.fields['storage']==1
        for generation,pages,role in ((1,first,1),(2,second,2)):
            client.write('E',generation-1,pages[Kind.ENROLL])
            if not card:
                if generation==2:
                    assert client.fields['map_state']==4
                client.write('M',generation-1,pages[Kind.MAP])
            assert ask(b'!boot\n')==f'3 {role} 128 {-1 if card else 1}\n'.encode()
            refused(client.status)
            client=Client(ask,board,f'{DEVICE:016x}','test-source')
        client.write('R',2,enrollment(target,Record(3,DEVICE)))
        assert ask(b'!boot\n')==b'1 0 0 -1\n'
        assert ask(b'!stats\n').split()[2]==b'0'
    with simulator(binary,board) as (client,write,ask):
        for line in [b'P4xx\n',frame(DEVICE+1,42,1,'K'),frame(DEVICE,41,1,'K'),
                     frame(DEVICE,42,2,'K'),frame(DEVICE,42,1,'K')[:-3]+b'xx\n']:
            assert not ask(line).endswith(b' OK\n')
        assert ask(frame(DEVICE,42,1,'E',bytes(40)))==b'P4 2 OK\n'
        assert ask(frame(DEVICE,42,1,'E',bytes(40)))==b'P4 2 BIND\n'
        client.status()
        client.send('E',bytes(40))
        client.send('W',SECRET)
        client.send('A')
        for fault in (b'!expire\n',b'!disconnect\n'):
            client.send('E',bytes(40))
            client.send('W',SECRET)
            write(fault)
            refused(lambda:client.send('K'))
            client.status()
        bad=bytearray(first[Kind.ENROLL])
        bad[68]^=1
        refused(lambda:client.write('E',0,bad))
        assert ask(b'!stats\n')==b'0 0 0\n'
    with simulator(binary,board) as (client,write,ask):
        for op,mark in [('B',b'warm'),('U',b'dfu')]:
            client.send('E',bytes(40))
            refused(lambda:client.send(op))
            client.status()
            client.send(op)
            assert ask(b'!expire\n')==mark+b'\n'
        assert ask(b'!stats\n')==b'0 0 0\n'
    # Even a complete, valid page needs an explicit action-matched commit.
    with simulator(binary,board) as (client,write,ask):
        import hashlib
        data=first[Kind.ENROLL]
        for body in (b'',b'M',b'R'):
            client.send('E',bytes(8)+hashlib.sha256(data).digest())
            for i in range(0,len(data),64):
                client.send('W',data[i:i+64])
            refused(lambda:client.send('K',body))
            assert client.status()['generation']==0
            assert ask(b'!stats\n')==b'0 0 0\n'
    for mode in (1,2,3,4,5,6,8):
        with simulator(binary,board) as (client,write,ask):
            write(f'!mode {mode}\n'.encode())
            if mode in (2,5):
                # Lost link before committing or immediately after first write.
                data=first[Kind.ENROLL]
                client.send('E',bytes(8)+hashlib.sha256(data).digest())
                for i in range(0,len(data),64):
                    client.send('W',data[i:i+64])
                write(frame(DEVICE,42,client.sequence,'K',b'E'))
            else:
                refused(lambda:client.write('E',0,first[Kind.ENROLL]))
            assert ask(b'!stats\n')==(b'1 0 0\n' if mode in (5,8) else b'0 0 0\n')
            if mode in (5,8):
                assert ask(b'!boot\n')==b'2 0 0 -1\n'
                fresh=Client(ask,board,f'{DEVICE:016x}','test-source')
                fresh.write('C',0)
                assert ask(b'!boot\n')==b'1 0 0 -1\n'
    with simulator(binary,board) as (client,write,ask):
        client.write('E',0,first[Kind.ENROLL])
        write(b'!mode 7\n')
        refused(lambda:client.write('E',1,second[Kind.ENROLL]))
        assert client.status()['p4']==0
        assert ask(b'!boot\n')==b'2 0 0 -1\n'
        fresh=Client(ask,board,f'{DEVICE:016x}','test-source')
        fresh.write('C',2)
        assert ask(b'!boot\n').startswith(b'3 2 ')


def exercise_chart(binary):
    import struct
    import zlib
    sys.path.insert(0,str(ROOT/'firmware/t096/tools'))
    from ht1_map_asset import chart_payload

    sample=(ROOT/'firmware/ht1/tools/sample-minimap.json').read_bytes()
    def chart(generation=1, enrollment=1):
        return chart_payload(sample,DEVICE,generation,enrollment,sample=True)

    def enroll(generation):
        return stage('name = "Roof"\nboot_mode = "GM"',Target.HT1,device=DEVICE,
                     generation=generation,group_id=7,epoch=generation,psk=SECRET,
                     names=NAMES,map_generation=generation)[Kind.ENROLL]

    def fresh(ask):
        assert ask(b'!boot\n')==b'3 1 128 -1\n'
        return Client(ask,'ht1',f'{DEVICE:016x}','test-source')

    with simulator(binary,'ht1') as (client,write,ask):
        assert client.chart_supported
        refused(lambda:client.write('M',0,chart()))
        client.write('E',0,enroll(1))
        before=ask(b'!stats\n')
        for index, value in [(8,0),(20,0),(28,0),(44,0),(52,0),(56,9),(56,14),(4088,0)]:
            bad=bytearray(chart())
            struct.pack_into("<I",bad,index,value)
            if index!=4088:
                struct.pack_into('<I',bad,4088,zlib.crc32(bad[:4088]))
            else:
                bad[index]=chart()[index]^1
            refused(lambda:client.write('M',0,bytes(bad)))
            assert client.status()['map_state']==1
            assert ask(b'!stats\n')==before
        client.write('M',0,chart())
        client=fresh(ask)
        assert client.fields['map_state']==3 and client.fields['map_generation']==1
        refused(lambda:client.write('M',1,chart()))
        client.status()
        write(b'!mode 8\n')  # failed readback leaves the pending page for explicit cleanup
        refused(lambda:client.write('M',1,chart(2)))
        client=fresh(ask)
        assert client.fields['map_state']==2 and client.fields['map_generation']==1
        client.write('D',1)
        client.write('M',1,chart(2))
        client=fresh(ask)
        assert client.fields['map_generation']==2
        client.write('E',1,enroll(2))
        assert client.fields['map_state']==4
        refused(lambda:client.write('M',2,chart(3)))
        client.status()
        client.write('M',2,chart(3,2))
        assert fresh(ask).fields['map_state']==3


@contextlib.contextmanager
def setup_binary(app,board,deps,chart=False,*,sanitizers="address,undefined"):
    if not __debug__:
        raise RuntimeError('Assertions must be enabled')
    tiny=deps/'modules/crypto/tinycrypt/lib'
    source=(app/'src/provision.c').read_text()
    with tempfile.TemporaryDirectory() as directory:
        path=Path(directory)
        (path/'setup_under_test.h').write_text(source[source.index('#ifdef R2_HT1'):])
        binary=path/'setup'
        subprocess.run([os.getenv('CC','cc'),'-std=c11','-Wall','-Werror','-O1',
                        f'-fsanitize={sanitizers}','-fno-sanitize-recover=all',
                        *(['-DR2_HT1=1'] if board=='ht1' else []),
                        *(['-DR2_USB_MINIMAP=1'] if chart else []),
                        '-I'+str(path),'-I'+str(HERE),'-I'+str(tiny/'include'),
                        HERE/'test_setup.c',HERE/'store.c',tiny/'source/sha256.c',
                        tiny/'source/utils.c','-o',binary],check=True)
        yield binary


def setup(app,board,deps,chart=False):
    with setup_binary(app,board,deps,chart) as binary:
        if chart:
            exercise_chart(binary)
        else:
            exercise(binary,board)


if __name__=='__main__':
    for name in ('t096','ht1'):
        setup(ROOT/'firmware/t096',name,Path(sys.argv[1]).resolve())
        print(name,'USB setup simulation passed')

    setup(ROOT/'firmware/t096','ht1',Path(sys.argv[1]).resolve(),chart=True)
    print('HT1 chart simulation passed')
