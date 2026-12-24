"""Compare browser records with Python encoders using synthetic data only.
Copyright (c) 2026 Jonathan Yantis. SPDX-License-Identifier: MIT
"""
import json
from pathlib import Path
import subprocess
import sys
import unittest

HERE = Path(__file__).resolve().parent
sys.path.insert(0, str(HERE.parents[1]/'firmware/common/provisioning'))
from node_config import stage, Target


class Browser(unittest.TestCase):
    def test_all_targets(self):
        cases = []
        for target in Target:
            for generation in (1, 2**53+3, 2**64-1):
                config = 'name = "Béta"'
                if target == Target.N30:
                    config += '\nscreen_rotation = "counterclockwise"'
                if target == Target.T096:
                    config += '\nbattery_installed = false'
                if target in (Target.T096, Target.HT1):
                    config += '\nboot_mode = "GM"\nlora = "tx"'
                if target in (Target.HV4, Target.N30, Target.W12, Target.TWATCH):
                    config += '\nlora = "rx"'
                profiles = ('lr', 'mr', 'sr') if target in (Target.T096, Target.HT1, Target.HV4, Target.N30, Target.W12, Target.TWATCH) else ('lr',)
                for profile in profiles:
                    text = config + (f'\nlora_profile = "{profile}"' if profile != 'lr' else '')
                    pages = stage(text, target, device=7, generation=generation, group_id=13,
                                  epoch=2**32-1, psk=bytes(range(32)), names={10:'Zone 1',5:'Test'},
                                  map_generation=generation, prefs_generation=generation)
                    cases.append(dict(profile=profile, target=target.name.lower(), generation=str(generation),
                                      expected={'EMP'[k-1]:v.hex() for k,v in pages.items()}))
        subprocess.run(['node','--input-type=module','-e', """
import {records} from './browser.mjs'
import assert from 'node:assert/strict'
import fs from 'node:fs'
for (const {target,generation,profile,expected} of JSON.parse(fs.readFileSync(0))) {
  const n = BigInt(generation)
  const pages = records({target, loraProfile:profile, generation:n, mapGeneration:n, prefsGeneration:n,
    silicon:'0000000000000007', group:'000000000000000d', name:'Béta', epoch:4294967295,
    key:Uint8Array.from({length:32},(_,i)=>i), role:['t096','ht1'].includes(target)?'GM':'RC',
    lora:['t096','ht1'].includes(target)?2:Number(['hv4','n30','w12','twatch'].includes(target)), rotation:Number(target==='n30'), battery:Number(target==='t096'),
    names:new Map([['000000000000000a','Zone 1'],['0000000000000005','Test']])})
  assert.deepEqual(Object.keys(pages),Object.keys(expected))
  for (const op in pages) assert.ok(Buffer.from(pages[op]).toString('hex')===expected[op], target+op)
}
"""], cwd=HERE, input=json.dumps(cases), text=True, check=True, timeout=15)
