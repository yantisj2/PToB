#!/usr/bin/env python3
"""Check a retained HV4 bundle offline. MIT, Jonathan Yantis, 2026."""
import argparse
import json
from pathlib import Path
import re
import subprocess

import build
from firmware_artifacts import verify_bundle
from stack_budget import measure, measure_host_control, RESERVE_BYTES


def check_gm_stack(target, config, primary):
    # Selected static frames on the additional management paths.
    size, = re.findall(r'^CONFIG_BT_NIMBLE_HOST_TASK_STACK_SIZE=(\d+)$', config, re.M)
    def frame(unit, function):
        path, = target.rglob(unit + '.su')
        row, = [line.split('\t') for line in path.read_text().splitlines()
                if line.split('\t')[0].endswith(':' + function)]
        if row[2] != 'static':
            raise ValueError('Unbounded GM host frame ' + function)
        return int(row[1])
    base = (frame('native_transport.cpp', 'void v12::{anonymous}::poll(ble_npl_event*)') +
            frame('native_g1.cpp', 'void v12::r2_host_poll()') +
            frame('native_g1.cpp', 'void v12::{anonymous}::active_poll(uint64_t)'))
    receive = (frame('gm7_monitor.cpp', 'void hv4::gm::receive(const uint8_t*, size_t, const uint8_t*, uint64_t)') +
               frame('gm7_owner.c', 'gm7_owner_receive') + frame('gm7_codec.c', 'gm7_tz_ad_decode') +
               frame('gm7_codec.c', 'gm7_tz_decode') + frame('group_auth.c', 'r2_group_verify') +
               frame('group_auth.c', 'r2_group_mac'))
    update = frame('gm7_monitor.cpp', 'void hv4::gm::poll()') + frame('gm7_owner.c', 'gm7_owner_update')
    send = (frame('native_g1.cpp', 'void v12::{anonymous}::gm_air_poll(uint64_t)') +
            frame('gm7_monitor.cpp', 'size_t hv4::gm::cold_status(uint8_t*, size_t, uint64_t, uint64_t)') +
            frame('gm7_owner.c', 'gm7_owner_control') + frame('gm7_owner.c', 'control') +
            frame('gm7_codec.c', 'gm7_tz_ad_encode') + frame('gm7_codec.c', 'gm7_tz_encode') +
            frame('group_auth.c', 'r2_group_mac'))
    root = 0
    if primary:
        def worker(name):
            return frame('native_g1.cpp', name.replace('@', 'v12::{anonymous}::'))
        base += worker('bool @gm_primary_poll()')
        receive += worker('void @primary::listen()')
        root = worker('bool @primary::pump(uint64_t)') + max(
            worker('void @primary::reply(uint64_t)'),
            worker('bool @primary::publish(const v12::periodic_tx::EstimateRecord*)'))
        root += frame('group_auth.c', 'r2_group_verify') + frame('group_auth.c', 'r2_group_mac')
    if base + max(receive, update, send, root) + RESERVE_BYTES > int(size):
        raise ValueError('Insufficient GM host stack reserve')
    return {'status': 'PASS_GM_SELECTED_STATIC_FRAMES'}


def check(out):
    result = verify_bundle(out)
    receipt = json.loads((out / 'receipt.json').read_text())
    target = out / 'target'
    gm = receipt['profile'] == 'GM'
    if receipt['profile'] not in ('GM', 'RC') or receipt.get('artifact_class') != (
            'PTOB_HV4_' + receipt['profile']) or receipt['sources'] != build.sources():
        raise ValueError('Expected a matching HV4 build from these sources')
    device = json.loads((out / 'local/device.json').read_text())
    header = (out / 'local/ptob_device.h').read_text()
    journal = receipt.get('fault_journal', False)
    if (type(journal) is not bool or f'#define HV4_FAULT_JOURNAL {int(journal)}\n' not in header
            or (journal and (not receipt['gm7_serving'] or receipt['binding'] != 'FACTORY_MAC'))):
        raise ValueError('Invalid diagnostic journal binding')
    if receipt.get('gm7_priority') != (build.PRIMARY_PRIORITY if receipt['gm7_serving'] else None):
        raise ValueError('GM7 priority differs from the HV4 source policy')
    if receipt['gm7_observer'] != gm or (receipt['gm7_serving'] and (not gm or not receipt['estimated_relay'])) or (gm and (
            not receipt['gm7_status'] or not receipt['fine_clock'] or
            receipt['listening_percent'] != 100 or 'gnss_profile' not in device)):
        raise ValueError('Invalid GM capability')
    if receipt['binding'] == 'OFFLINE_BOOT_BLOCKED':
        if device['device_id'] != build.ZERO or '#define HV4_OFFLINE 1\n' not in header:
            raise ValueError('Invalid offline binding')
    else:
        build.validate(device, json.loads((out / 'local/enrollment.json').read_text()),
                       build.w12.load_registry(out / 'local/registry.json'), receipt['fine_clock'], receipt['sx1262'])
    gm_tx = receipt.get('gm_tx_residual_ns')
    override = receipt.get('gm_tx_override')
    expected = [str(gm_tx)] if receipt['gm7_serving'] else []
    if (type(override) is not bool or
            (receipt['gm7_serving'] and (type(gm_tx) is not int or not 0 <= gm_tx <= 10000)) or
            (not receipt['gm7_serving'] and gm_tx is not None) or
            (override and (not receipt['gm7_serving'] or receipt['binding'] != 'FACTORY_MAC')) or
            (not override and receipt['gm7_serving'] and gm_tx != build.BLE['relay_residual_ns']) or
            re.findall(r'^#define HV4_GM_TX_RESIDUAL_NS (.*)$', header, re.MULTILINE) != expected):
        raise ValueError('GM TX residual does not match the commissioned profile')
    if receipt['phase_offsets_ns'] != [7671, 4026] or receipt['lora_event_delay_ns'] != (
            99328000 if receipt['lora_rx'] else None):
        raise ValueError('Unexpected transferred timing profile')
    symbols = subprocess.check_output(['xtensa-esp32s3-elf-nm', '-C', str(target / 'ptob_hv4.elf')],
                                      text=True)
    for name in ('v12::r2_init(', 'display_show(', 'v12::r2_host_poll('):
        if name not in symbols:
            raise ValueError('Missing linked implementation ' + name)
    for symbol in ('gm7_owner_receive', 'gm7_owner_update', 'gm7_owner_control'):
        if (' ' + symbol + '\n' in symbols) != gm:
            raise ValueError('Wrong GM linkage ' + symbol)
    if (' gm7_owner_reservation_commit\n' in symbols) != receipt['gm7_serving']:
        raise ValueError('Wrong GM primary linkage')
    if ('lp_rx_discipline' in symbols) != receipt['lora_rx']:
        raise ValueError('Wrong passive clock selection')
    for name in ('esp_wifi_init', 'esp_wifi_start', 'nvs_flash_init', 'nvs_set_blob', 'nvs_set_u32'):
        if ' ' + name + '\n' in symbols:
            raise ValueError('Unexpected Wi-Fi or persistent storage dependency ' + name)

    def frames(unit):
        path, = target.rglob(unit + '.cpp.su')
        return path.read_text()

    config = (target / 'sdkconfig').read_text()
    main = measure(config, frames('native_main'), frames('gnss_pps') if 'gnss_profile' in device else None, independent_gnss=gm)
    usage = '\n'.join(frames(n) for n in ('native_transport', 'native_g1', 'bounded_log'))
    if gm:
        result.update(gm_stack=check_gm_stack(target, config, receipt['gm7_serving'])['status'])
    host = measure_host_control(config, usage, receipt['estimated_relay'])
    result.update(main=main['status'], host=host['status'], application_bytes=receipt['application_bytes'])
    return result


if __name__ == '__main__':
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('out', type=Path)
    print(json.dumps(check(parser.parse_args().out), indent=2))
