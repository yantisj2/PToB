# Copyright (c) 2026 Jonathan Yantis. SPDX-License-Identifier: MIT
"""Exercise the common image's runtime factory binding without ESP hardware."""
from pathlib import Path
import shutil
import subprocess
import tempfile
import unittest


class RuntimeCapability(unittest.TestCase):
    def test_only_dual_role_v4_has_gnss(self):
        esp = Path(__file__).resolve().parents[1]
        with tempfile.TemporaryDirectory() as directory:
            tmp = Path(directory)
            shutil.copyfile(esp / 'device.h', tmp / 'ptob_device.h')
            (tmp / 'main.cpp').write_text("""
#include "w12_device_profile.hpp"
#include <cassert>
ptob_config ptob_node{};
int main() {
    ptob_node.factory[5] = 9;
    const uint8_t other[6]{};
    assert(!w12_device::find(other));
    const auto* p = w12_device::find(ptob_node.factory);
    assert(p && p->gps_inputs == bool(W12_GNSS_VERIFIED_INPUTS));
    ptob_node.gm = true;
    assert(w12_device::find(ptob_node.factory)->gps_inputs == bool(W12_GNSS_VERIFIED_INPUTS));
}
""")
            for flags, capability in [([], 0), (['-DPTOB_HV4'], 0),
                                      (['-DPTOB_HV4', '-DPTOB_HV4_GM'], 1)]:
                subprocess.run(['c++', '-std=c++17', '-I', tmp, '-I', esp,
                                '-I', esp.parents[2] / 'w12/legacy', '-DPTOB_ESP_P1',
                                f'-DW12_GNSS_VERIFIED_INPUTS={capability}', *flags,
                                tmp / 'main.cpp', '-o', tmp / 'check'], check=True)
                subprocess.run([tmp / 'check'], check=True)


if __name__ == '__main__':
    unittest.main()
