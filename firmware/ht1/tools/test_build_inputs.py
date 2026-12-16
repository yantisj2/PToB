"""Synthetic tests for the HT1 fixture and exact-device review build inputs."""
# Copyright (c) 2026 Jonathan Yantis. SPDX-License-Identifier: MIT

import unittest
from unittest.mock import patch

import build
from ht1_inputs import BOUND_MODE, FIXTURE, FIXTURE_MODE, enrollment_mode


class BuildInputs(unittest.TestCase):
    local = '1111222233334444'
    emitter = '5555666677778888'
    trust = dict(group_id='0000000000000020', psk='02' * 32, key_epoch=1)
    existing = dict(schema=1, devices={emitter: dict(target='t096', alias='test emitter')})

    def test_candidate_registry_keeps_existing_map(self):
        candidate = build.review_registry(self.existing, self.local)
        self.assertEqual(self.existing['devices'], {self.emitter: dict(target='t096', alias='test emitter')})
        self.assertEqual(candidate['devices'][self.local], dict(target='ht1', alias='HT1-1'))
        self.assertEqual(build.review_registry(candidate, self.local), candidate)
        self.assertEqual(enrollment_mode(build.device_config(self.local), self.trust, candidate, self.emitter), BOUND_MODE)

    def test_binding_and_name_collisions_rejected(self):
        for identity in (self.emitter, build.OFFLINE_ID, '0000000000000000', 'HT1-1', 'DEADBEEFDEADBEEF'):
            with self.subTest(identity=identity), self.assertRaises(ValueError):
                build.review_registry(self.existing, identity)
        candidate = build.review_registry(self.existing, self.local)
        with self.assertRaises(ValueError):
            build.review_registry(candidate, '1111222233334445')
        with self.assertRaises(ValueError):
            enrollment_mode(build.device_config(self.local), self.trust, self.existing, self.emitter)

    def test_second_unit_has_its_own_binding(self):
        first = build.review_registry(self.existing, self.local)
        second_id = '1111222233334445'
        both = build.review_registry(first, second_id, 'HT1-2')
        self.assertEqual(both['devices'][self.local], first['devices'][self.local])
        self.assertEqual(both['devices'][second_id], dict(target='ht1', alias='HT1-2'))
        second = build.device_config(second_id, 'HT1-2')
        self.assertEqual(enrollment_mode(second, self.trust, both, self.emitter), BOUND_MODE)
        for identity, label in ((self.local, 'HT1-2'), (second_id, 'HT1-1'), (second_id, 'TC-02')):
            with self.subTest(identity=identity, label=label), self.assertRaises(ValueError):
                build.review_registry(both, identity, label)

    def test_fixture_and_real_enrollment_cannot_mix(self):
        sentinel = build.OFFLINE_ID
        offline = dict(schema=1, devices={sentinel: dict(target='ht1', alias='HT1-1')})
        self.assertEqual(enrollment_mode(build.device_config(sentinel), FIXTURE, offline, sentinel), FIXTURE_MODE)
        candidate = build.review_registry(self.existing, self.local)
        with self.assertRaises(ValueError):
            enrollment_mode(build.device_config(sentinel), self.trust, offline, sentinel)
        with self.assertRaises(ValueError):
            enrollment_mode(build.device_config(self.local), FIXTURE, candidate, self.emitter)
        with self.assertRaises(ValueError):
            enrollment_mode(build.device_config(sentinel), FIXTURE, offline, self.emitter)
        renamed = dict(schema=1, devices={sentinel: dict(target='ht1', alias='HT1-2')})
        with self.assertRaises(ValueError):
            enrollment_mode(build.device_config(sentinel, 'HT1-2'), FIXTURE, renamed, sentinel)

    def test_fixed500_receive_delay_reaches_shared_builder(self):
        args = ['build.py', '--deps', 'deps', '--out', 'artifacts/test', '--profile', 'RC',
                '--fixed500-rx']
        for override, expected in [(None, '102932382'), ('0', '0'), ('-123456789', '-123456789')]:
            extra = [] if override is None else ['--fixed500-rx-event-delay-ns', override]
            with self.subTest(override=override), patch('sys.argv', args + extra), patch.object(build.subprocess, 'run') as run:
                build.main()
                command = run.call_args.args[0]
                self.assertIn('--lora-fixed500-experiment', command)
                option = command.index('--lora-fixed500-event-delay-ns')
                self.assertEqual(command[option + 1], expected)

    def test_normal_rx_has_no_fixed500_delay(self):
        args = ['build.py', '--deps', 'deps', '--out', 'artifacts/test', '--profile', 'RC']
        with patch('sys.argv', args), patch.object(build.subprocess, 'run') as run:
            build.main()
        self.assertNotIn('--lora-fixed500-event-delay-ns', run.call_args.args[0])


if __name__ == '__main__':
    unittest.main()
