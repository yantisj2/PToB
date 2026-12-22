"""Synthetic offline checks for resource accounting. MIT, Jonathan Yantis."""
import hashlib
import json
from pathlib import Path
import struct
import tempfile
import unittest

from firmware_resources import audit, check_hex, partitions, span, t096


class Resources(unittest.TestCase):
    def test_partial_sector(self):
        result = span(0x10000, 0x110000, 1036432)
        self.assertEqual(result['whole_pages_free'], 2)
        self.assertEqual(result['slack_bytes'], 12144)
        self.assertEqual(span(0, 4096, 4096)['whole_pages_free'], 0)
        for size in (0, -1, 4097):
            with self.assertRaises(ValueError):
                span(0, 4096, size)

    def test_table(self):
        entry = struct.pack('<HBBII16sI', 0x50aa, 0, 0, 65536, 1048576, b'factory', 0)
        trailer = b'\xeb\xeb' + b'\xff'*14 + hashlib.md5(entry).digest()
        table = entry + trailer
        self.assertEqual(partitions(table)[0]['size'], 1048576)
        for invalid in (entry, table[:-1], table + b'x', entry + table,
                        table[:10] + b'0' + table[11:]):
            with self.assertRaises(ValueError):
                partitions(invalid)

    def test_integrity(self):
        with tempfile.TemporaryDirectory() as root:
            path = Path(root)
            (path/'target').mkdir()
            (path/'target/sdkconfig').write_bytes(b'changed')
            (path/'receipt.json').write_text(json.dumps({
                'artifact_class': 'PTOB_W12_RC', 'status': 'DEVELOPMENT_NOT_FLASHABLE',
                'artifacts': {'target/sdkconfig': hashlib.sha256(b'original').hexdigest()}}))
            with self.assertRaisesRegex(ValueError, 'Receipt mismatch'):
                audit(path)

    def test_sparse_hex(self):
        def line(kind, pos, data):
            row = struct.pack('>BHB',len(data),pos,kind) + data
            return b':' + (row + bytes([-sum(row) % 256])).hex().encode() + b'\n'
        address = line(4,0,bytes([0,2]))
        first = line(0,0x6000,b'A')
        last = line(0,0x6002,b'B')
        end = line(1,0,b'')
        data = address + first + last + end
        check_hex(data,0x26000,b'A\xffB')
        for bad in [data[:-4],data+first,address+first+first+last+end,
                    address+first+line(0,0x6003,b'B')+end, data.replace(b'41',b'42')]:
            with self.assertRaises(ValueError):
                check_hex(bad,0x26000,b'A\xffB')
        with self.assertRaises(ValueError):
            check_hex(data,0x26000,b'A_B')

    def test_uf2(self):
        block = bytearray(512)
        struct.pack_into('<8I', block, 0, 0x0a324655, 0x9e5d5157, 0x2000,
                         0x26000, 256, 0, 1, 0xada52840)
        struct.pack_into('<I', block, 508, 0x0ab16f30)
        block[32] = 1
        data = {
            'target/zephyr/.config': b'''CONFIG_FLASH_LOAD_OFFSET=0x26000
CONFIG_FLASH_LOAD_SIZE=0xbf000
CONFIG_ROM_END_OFFSET=0x6000
CONFIG_SRAM_SIZE=248
CONFIG_MAIN_STACK_SIZE=8192
CONFIG_SYSTEM_WORKQUEUE_STACK_SIZE=5120
CONFIG_HEAP_MEM_POOL_SIZE=0''',
            'target/zephyr/zephyr.bin': b'\x01',
            'inspection.json': json.dumps(dict(status='PASS', executable_end_exclusive=0xdf000,
                 flash_load_end=0x26001, ram_allocated_end=0x2003f000, static_unallocated_bytes=4096)),
            't096.uf2': block}
        self.assertEqual(t096(data.__getitem__)['uf2_payload_bytes'], 256)
        for pos in (12, 32, 200, 508):
            block[pos] ^= 1
            with self.assertRaisesRegex(ValueError, 'UF2'):
                t096(data.__getitem__)
            block[pos] ^= 1


if __name__ == '__main__':
    unittest.main()
