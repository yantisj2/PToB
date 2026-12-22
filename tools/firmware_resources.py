#!/usr/bin/env python3
"""Read-only resource audit of retained native bundles. MIT, Jonathan Yantis.

Uses Python 3.9+ and esp_idf_size from the activated ESP-IDF environment
for S3 bundles. Reports build layouts only. Never infer installed partitions,
runtime free heap, stack watermarks or safe write ranges from this output.

Run after the normal native checks, for example
    python3 tools/firmware_resources.py artifacts/build-rc-01 artifacts/w12-rc-01
Use --size-python to select a separate ESP-IDF Python interpreter.
"""
import argparse
import hashlib
import json
from pathlib import Path
import struct
import subprocess
import sys


def require(condition, message):
    if not condition:
        raise ValueError(message)


def span(start, limit, size):
    require(start % 4096 == 0 and limit % 4096 == 0 and 0 < size <= limit - start,
            'Invalid or oversized application')
    end = start + size
    return dict(start=start, limit_exclusive=limit, image_bytes=size,
                end_exclusive=end, slack_bytes=limit-end,
                whole_pages_free=(limit-end)//4096)


def partitions(raw):
    """Read the MD5-terminated ESP-IDF build table, retaining labels and flags."""
    entries = []
    end = 0x9000
    for pos in range(0, len(raw)-31, 32):
        row = raw[pos:pos+32]
        if row[:16] == b'\xeb\xeb' + b'\xff'*14:
            require(hashlib.md5(raw[:pos]).digest() == row[16:], 'Bad partition checksum')
            require(all(b == 255 for b in raw[pos+32:]), 'Unexpected partition trailer')
            return entries
        magic, kind, sub, base, size, label, flags = struct.unpack('<HBBII16sI', row)
        require(magic == 0x50aa and base >= end and size > 0, 'Bad partition layout')
        end = base + size
        entries.append(dict(label=label.rstrip(b'\0').decode('ascii'), type=kind,
                            subtype=sub, start=base, size=size, flags=flags))
    raise ValueError('Missing partition checksum')


def config(raw):
    return dict(line.split('=', 1) for line in raw.decode().splitlines()
                if line.startswith('CONFIG_') and '=' in line)


def esp(read, target, size_python):
    cfg = config(read('target/sdkconfig'))
    require(int(cfg['CONFIG_PARTITION_TABLE_OFFSET'], 0) == 0x8000,
            'Review different ESP partition offset')
    table = partitions(read('target/partition_table/partition-table.bin'))
    factory, = [p for p in table if p['type'] == 0 and p['subtype'] == 0]
    base = factory['start']
    require((base, factory['size']) == (0x10000, 1048576), 'Unexpected factory slot')
    app = 'target/ptob_' + target
    flash = span(base, base + factory['size'], len(read(app + '.bin')))
    map_file = read(app + '.map', path_only=True)
    sizes = json.loads(subprocess.check_output(
        [size_python, '-m', 'esp_idf_size', '--format', 'json', str(map_file)]))
    ram = {k: sizes[k] for k in ('diram_total', 'used_diram', 'diram_remain',
                                 'iram_total', 'used_iram', 'iram_remain')}
    require(ram['used_diram'] + ram['diram_remain'] == ram['diram_total'],
            'Inconsistent IDF memory summary')
    return dict(flash=flash, partitions=table, ram=ram,
                partition_table_start=0x8000,
                bootloader_bytes=len(read('target/bootloader/bootloader.bin')),
                capacity=cfg['CONFIG_ESPTOOLPY_FLASHSIZE'].strip('"'),
                psram_enabled=cfg.get('CONFIG_SPIRAM') == 'y',
                main_stack=int(cfg['CONFIG_ESP_MAIN_TASK_STACK_SIZE']),
                host_stack=int(cfg['CONFIG_BT_NIMBLE_HOST_TASK_STACK_SIZE']))


def check_hex(raw, base, image):
    """Check the generated Intel HEX, including its extended address records."""
    upper = 0
    eof = False
    seen = bytearray(len(image))
    for line in raw.splitlines():
        require(not eof and line.startswith(b':'), 'Malformed HEX record')
        row = bytes.fromhex(line[1:].decode('ascii'))
        require(len(row) >= 5 and row[0]+5 == len(row) and not sum(row) % 256,
                'Bad HEX length or checksum')
        n, offset, kind = struct.unpack_from('>BHB', row)
        data = row[4:-1]
        if kind == 0:
            pos = upper + offset - base
            require(n and 0 <= pos <= len(image)-n and not any(seen[pos:pos+n])
                    and image[pos:pos+n] == data, 'HEX outside application or different from BIN')
            seen[pos:pos+n] = bytes([1])*n
        elif kind == 1:
            require(not n and not offset, 'Invalid HEX end')
            eof = True
        elif kind in (2,4):
            require(n == 2 and not offset, 'Invalid HEX address')
            upper = int.from_bytes(data, 'big') << (4 if kind == 2 else 16)
        else:
            require(kind in (3,5) and n == 4 and not offset, 'Unexpected HEX record')
    require(eof and seen and seen[0] and seen[-1] and
            all(flag or b == 255 for flag,b in zip(seen,image)), 'Incomplete HEX application')


def check_uf2(read, base, limit, image):
    uf2 = read('t096.uf2')
    blocks = (len(image)+255)//256
    require(len(uf2) == blocks*512 and base+blocks*256 <= limit, 'UF2 span mismatch')
    for i in range(blocks):
        block = uf2[512*i:512*i+512]
        require(struct.unpack_from('<8I', block) ==
                (0x0a324655, 0x9e5d5157, 0x2000, base+i*256, 256, i, blocks, 0xada52840)
                and block[32:288] == image[i*256:i*256+256].ljust(256, b'\0')
                and struct.unpack_from('<I', block, 508)[0] == 0x0ab16f30,
                'UF2 does not match image')
    return blocks*256


def t096(read, card=False, fit=False, chart=False):
    cfg = config(read('target/zephyr/.config'))
    base = int(cfg['CONFIG_FLASH_LOAD_OFFSET'], 0)
    limit = base + int(cfg['CONFIG_FLASH_LOAD_SIZE'], 0) - int(cfg['CONFIG_ROM_END_OFFSET'], 0)
    allowed = (0xd5000,) if chart else (0xd7000,) if card else (0xd5000,) if fit else (0xd7000, 0xdf000)
    require(base == 0x26000 and limit in allowed, 'Unexpected Nordic layout')
    image = read('target/zephyr/zephyr.bin')
    flash = span(base, limit, len(image))
    check = json.loads(read('inspection.json'))
    require(check['status'] == 'PASS' and check['executable_end_exclusive'] == limit
            and check['flash_load_end'] == base + len(image), 'T096 inspection mismatch')
    if chart:
        require(card and fit and check['setup_storage']['chart_banks'] == [0xd5000,0xd7000],
                'Unexpected HT1 chart layout')
    if fit:
        check_hex(read('target/zephyr/zephyr.hex'), base, image)
    payload = None if card else check_uf2(read, base, limit, image)
    total = int(cfg['CONFIG_SRAM_SIZE']) * 1024
    free = 0x20040000 - check['ram_allocated_end']
    require(0 <= free <= total == 248*1024 and free == check['static_unallocated_bytes'],
            'T096 SRAM mismatch')
    return dict(flash=flash, uf2_payload_bytes=payload,
                ram=dict(total=total, linked_span=total-free, unallocated=free),
                main_stack=int(cfg['CONFIG_MAIN_STACK_SIZE']),
                workqueue_stack=int(cfg['CONFIG_SYSTEM_WORKQUEUE_STACK_SIZE']),
                heap_pool=int(cfg['CONFIG_HEAP_MEM_POOL_SIZE']))


def audit(root, size_python=sys.executable):
    raw = (root/'receipt.json').read_bytes()
    receipt = json.loads(raw)
    kind = receipt['artifact_class']
    require(receipt['status'] in ('DEVELOPMENT_NOT_FLASHABLE', 'OFFLINE_NOT_FLASHABLE',
                                  'BUILD_COMPLETE_PHYSICAL_UNKNOWN',
                                  'COMMISSIONING_CANDIDATE_PHYSICAL_UNKNOWN'),
            'Unfinished or unrecognized build')
    require(kind in ('PTOB_HT1_GMRC', 'PTOB_T096_RC7', 'PTOB_W12_RC', 'PTOB_N30_RC',
                     'PTOB_HV4_RC', 'PTOB_HV4_GM'), 'Unsupported native bundle')
    target = kind.split('_')[1].lower()

    def read(name, path_only=False):
        path = root/name
        data = path.read_bytes()
        require(hashlib.sha256(data).hexdigest() == receipt['artifacts'][name],
                'Receipt mismatch for ' + name)
        return path if path_only else data

    if target in ('t096', 'ht1'):
        fit = receipt.get('provisioning_fit', False) or receipt.get('common_image', False)
        if fit and receipt['status'] != 'DEVELOPMENT_NOT_FLASHABLE':
            require(receipt.get('common_image') is True and not receipt.get('provisioning_fit')
                    and receipt['status']=='BUILD_COMPLETE_PHYSICAL_UNKNOWN'
                    and receipt.get('source_dirty') is False and receipt['profile']=='MESH'
                    and receipt.get('storage_access')=='USB_SETUP_V1'
                    and receipt.get('enrollment_mode')=='RUNTIME_STORAGE_V1', 'Unsafe fit classification')
        chart = receipt.get('flash_layout') == 'HT1_CHART_TEST'
        if chart:
            require(target == 'ht1' and receipt.get('common_image') is True and
                    receipt['status'] == 'DEVELOPMENT_NOT_FLASHABLE', 'Unsafe chart classification')
        result = t096(read, card=target == 'ht1', fit=fit, chart=chart)
    else:
        result = esp(read, target, size_python)
        require(receipt['application_bytes'] == result['flash']['image_bytes'],
                'Receipt size mismatch')
    result.update(target=target, profile=receipt['profile'], version=receipt.get('version'),
                  build_status=receipt['status'], receipt_sha256=hashlib.sha256(raw).hexdigest(),
                  source_dirty=receipt.get('source_dirty'), commit=receipt.get('public_commit'))
    result['features'] = {key: receipt[key] for key in (
        'lora_passive_slow', 'lora_passive_fast', 'lora_rx', 'lora_enabled',
        'estimated_relay', 'listening_percent', 'fine_clock', 'gm7_serving',
        'fault_journal', 'provisioning_fit', 'common_image') if key in receipt}
    budget = receipt.get('main_stack_budget', {})
    if 'headroom_after_reserve_bytes' in budget:
        result['main_selected_margin'] = budget['headroom_after_reserve_bytes']
    host = budget.get('host_control_paths', {}).get('paths', {})
    if host:
        result['host_selected_margin'] = min(path['headroom_after_reserve_bytes']
                                             for path in host.values())
    return result


if __name__ == '__main__':
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('bundles', type=Path, nargs='+')
    parser.add_argument('--size-python', default=sys.executable)
    args = parser.parse_args()
    print(json.dumps([audit(p, args.size_python) for p in args.bundles], indent=2))
