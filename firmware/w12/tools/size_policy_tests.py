#!/usr/bin/env python3
"""Offline effective-flag and assertion preservation checks; no hardware.
Copyright (c) 2026 Jonathan Yantis. SPDX-License-Identifier: MIT
"""
import unittest
from build import validate_size_compilation, runtime_sources


class SizePolicyTests(unittest.TestCase):
    def test_audit_only_files_do_not_change_runtime_source_manifest(self):
        sources = {'main/native_g1.cpp': 'code', 'legacy/display.cpp': 'display',
                   'CMakeLists.txt': 'config', 'dependencies.lock.json': 'sdk',
                   'tests/native_g1_test.cpp': 'test', 'tools/test.py': 'runner',
                   'README.md': 'docs', 'main/r2/r2-g1/README.md': 'wire docs'}
        self.assertEqual(set(runtime_sources(sources)),
                         {'main/native_g1.cpp', 'legacy/display.cpp', 'CMakeLists.txt', 'dependencies.lock.json'})

    def setUp(self):
        self.receipt = {'application_optimization': 'W12_MAIN_OS_SDK_DEBUG_V1'}
        self.config = '\n'.join(('CONFIG_COMPILER_OPTIMIZATION_DEBUG=y',
                                 'CONFIG_COMPILER_OPTIMIZATION_ASSERTIONS_ENABLE=y',
                                 'CONFIG_COMPILER_OPTIMIZATION_ASSERTION_LEVEL=2'))
        self.rows = [{'file': '/app/native_main.cpp', 'command': 'cc -Og -Os -o esp-idf/main/CMakeFiles/__idf_main.dir/native_main.cpp.obj'},
                     {'file': '/sdk/controller.c', 'command': 'cc -Og -o esp-idf/bt/CMakeFiles/__idf_bt.dir/controller.c.obj'}]

    def check_policy(self):
        validate_size_compilation(self.receipt, self.rows, self.config)

    def test_sdk_debug_and_final_app_size_option(self):
        self.check_policy()

    def test_gnss_size_policy_preserves_sdk(self):
        self.receipt['application_optimization'] = 'W12_MAIN_OZ_GNSS_SDK_DEBUG_V1'
        self.rows[0]['command'] = self.rows[0]['command'].replace('-Os', '-Oz')
        self.check_policy()
        self.rows[0]['command'] += ' -Os'
        with self.assertRaisesRegex(ValueError, 'effective -Oz'):
            self.check_policy()

    def test_later_debug_option_is_refused(self):
        self.rows[0]['command'] += ' -Og'
        with self.assertRaisesRegex(ValueError, 'effective -Os'):
            self.check_policy()

    def test_every_main_source_must_use_size_option(self):
        self.rows.append({'file': '/radio/Module.cpp', 'command': 'cc -Og -o esp-idf/main/CMakeFiles/__idf_main.dir/Module.cpp.obj'})
        with self.assertRaisesRegex(ValueError, 'effective -Os'):
            self.check_policy()

    def test_sdk_only_commands_are_refused(self):
        self.rows = self.rows[1:]
        with self.assertRaisesRegex(ValueError, 'compile commands missing'):
            self.check_policy()

    def test_missing_policy_is_refused(self):
        self.receipt.clear()
        with self.assertRaisesRegex(ValueError, 'policy missing'):
            self.check_policy()

    def test_disabled_assertions_are_refused(self):
        self.config = self.config.replace('ASSERTIONS_ENABLE=y', 'ASSERTIONS_DISABLE=y')
        with self.assertRaisesRegex(ValueError, 'assertion policy changed'):
            self.check_policy()

    def test_sdk_optimization_change_is_refused(self):
        self.config = self.config.replace('OPTIMIZATION_DEBUG=y', 'OPTIMIZATION_SIZE=y')
        with self.assertRaisesRegex(ValueError, 'optimization/assertion policy changed'):
            self.check_policy()

    def test_quoted_output_paths(self):
        self.rows[0]['command'] = 'cc -Og -Os -o "esp-idf/main/CMakeFiles/__idf_main.dir/folder with spaces/native_main.cpp.obj"'
        self.check_policy()

    def test_gnss_shared_callees_are_limited_to_main(self):
        self.receipt['main_inlining'] = 'GNSS_MAIN_SHARED_CALLEES_V1'
        with self.assertRaisesRegex(ValueError, 'inlining selection'):
            self.check_policy()
        self.rows[0]['command'] += ' -fno-inline-functions-called-once'
        self.check_policy()
        self.rows.append({'file': '/app/radio.cpp', 'command': 'cc -Os -fno-inline-functions-called-once -o esp-idf/main/CMakeFiles/__idf_main.dir/radio.cpp.obj'})
        with self.assertRaisesRegex(ValueError, 'inlining selection'):
            self.check_policy()

    def test_existing_sdk_flash_inlining_is_preserved(self):
        self.receipt['main_inlining'] = 'DEFAULT'
        self.rows[1]['command'] += ' -fno-inline-functions-called-once'
        self.check_policy()

    def test_default_and_overridden_inlining_are_checked(self):
        self.receipt['main_inlining'] = 'DEFAULT'
        self.check_policy()
        self.rows[0]['command'] += ' -fno-inline-functions-called-once'
        with self.assertRaisesRegex(ValueError, 'inlining selection'):
            self.check_policy()
        self.receipt['main_inlining'] = 'GNSS_MAIN_SHARED_CALLEES_V1'
        self.rows[0]['command'] += ' -finline-functions-called-once'
        with self.assertRaisesRegex(ValueError, 'inlining selection'):
            self.check_policy()

    def compact_profile(self, policy='GNSS_LORA_MAIN_COMPACT_V2'):
        self.receipt.update(application_optimization='W12_DUAL_GNSS_CLOCK_OZ_V1',
                            host_task_allocation_policy='GNSS_STATIC_CHECKED_CONFIGURED_STACK_V1',
                            lora_rx=True, host_instruction_placement=policy)
        self.rows[0]['command'] = self.rows[0]['command'].replace('-Os', '-Oz')
        self.rows += [{'file': '/app/'+name, 'command': 'cc -Os -o esp-idf/main/CMakeFiles/__idf_main.dir/'+name+'.obj'}
                      for name in ('native_g1.cpp', 'w12_fine_clock.cpp')]
        for row in self.rows:
            if '__idf_main.dir/' in row['command'] and (policy.endswith('V2') or row['file'].endswith('/native_g1.cpp')):
                row['command'] += ' -mno-target-align'
            if policy.endswith('V2') and row['file'].endswith('/native_g1.cpp'):
                row['command'] += ' -fno-guess-branch-probability'

    def test_current_full_profile_requires_every_application_source(self):
        self.compact_profile()
        self.receipt['version'] = '0.2.58'
        self.check_policy()
        self.rows[-1]['command'] = self.rows[-1]['command'].replace(' -mno-target-align', '')
        with self.assertRaisesRegex(ValueError, 'instruction placement'):
            self.check_policy()

    def test_compact_placement_cannot_leak_to_sdk_component(self):
        self.compact_profile()
        self.rows[1]['command'] += ' -mno-target-align'
        with self.assertRaisesRegex(ValueError, 'instruction placement'):
            self.check_policy()

    def test_host_branch_policy_is_required_and_cannot_leak(self):
        self.compact_profile()
        self.rows[1]['command'] += ' -fno-guess-branch-probability'
        with self.assertRaisesRegex(ValueError, 'branch-probability policy'):
            self.check_policy()
        self.rows[1]['command'] = self.rows[1]['command'].replace(' -fno-guess-branch-probability', '')
        self.rows[-2]['command'] = self.rows[-2]['command'].replace(' -fno-guess-branch-probability', '')
        with self.assertRaisesRegex(ValueError, 'branch-probability policy'):
            self.check_policy()

    def test_historical_host_only_profile_remains_inspectable(self):
        self.compact_profile('GNSS_LORA_COMPACT_V1')
        self.receipt['version'] = '0.2.57'
        self.check_policy()
        self.receipt['version'] = '0.2.58'
        with self.assertRaisesRegex(ValueError, 'Current W12 instruction placement'):
            self.check_policy()

    def test_current_other_profiles_require_default_placement(self):
        self.receipt.update(version='0.2.58', host_instruction_placement='DEFAULT')
        self.check_policy()
        self.receipt['host_instruction_placement'] = 'GNSS_LORA_MAIN_COMPACT_V2'
        with self.assertRaisesRegex(ValueError, 'Current W12 instruction placement'):
            self.check_policy()


if __name__ == '__main__':
    unittest.main()
