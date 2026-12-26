"""Generate public, synthetic plan cases and firmware-side P1 page digests.
Copyright (c) 2026 Jonathan Yantis. SPDX-License-Identifier: MIT
"""
import base64
import hashlib
import json
from pathlib import Path
import sys

sys.path.insert(0, str(Path(__file__).resolve().parents[2]/'firmware/common/provisioning'))
from node_config import stage
from codec import Target, Kind


def vectors():
    # Independent Python projection. No device files, user plans or USB.
    for board in Target:
        for role in ('GM', 'RC') if board in (Target.T096, Target.HT1, Target.HV4) else ('RC',):
            for choice in ('lr', 'mr', 'sr', 'hf', 'legacy', 'off', 'default', 'opt-out'):
                node = dict(id='clock', target=board.name.lower(), role=role,
                            name='Café', alias='Desk', silicon='0000000000000010')
                second = dict(id='peer', target='ht1', role='RC',
                              name='West', silicon='0000000000000003')
                plan = dict(nodes=[node, second])
                cfg = ['name = "Café"', f'boot_mode = "{role}"']
                if board == Target.N30:
                    node['screenRotation'] = 'counterclockwise'
                    cfg.append('screen_rotation = "counterclockwise"')
                if board == Target.T096:
                    node['batteryInstalled'] = choice != 'off'
                    cfg.append('battery_installed = ' + json.dumps(node['batteryInstalled']))
                if choice != 'default':
                    plan['dual'] = choice != 'off'
                if choice == 'opt-out':
                    node['rx'] = False
                if choice in ('lr', 'mr', 'sr', 'hf'):
                    plan['loraProfile'] = choice
                if board not in (Target.SS3, Target.CORESE) and choice != 'default':
                    if choice in ('off', 'opt-out'):
                        cfg.append('lora = "off"')
                    elif role == 'GM' and board in (Target.T096, Target.HT1):
                        plan['tx'] = 'clock'
                        cfg.extend(['lora = "tx"', 'lora_profile = "' + plan.get('loraProfile', 'lr') + '"'])
                    else:
                        cfg.append('lora = "rx"')
                # Distinct uint64 counters beyond JS safe integers. Key is the
                # public interoperability fixture, not private enrollment.
                pages = stage('\n'.join(cfg), board, device=16, generation=2**54+1,
                              map_generation=2**54+3, prefs_generation=2**54+5,
                              group_id=0x254f0edf987d14b9, epoch=2,
                              psk=base64.b64decode('aSYS7TdjKCFmTFP8PAXwRMmmqpb/dAzplQhZTuJiGvw='),
                              names={16: 'Desk', 3: 'West'})
                names = {Kind.ENROLL: 'E', Kind.MAP: 'M', Kind.PREFS: 'P'}
                yield dict(plan=plan, choice=choice, pages={
                    names[k]: hashlib.sha256(v).hexdigest() for k, v in pages.items()})


if __name__ == '__main__':
    print(json.dumps(list(vectors())))
