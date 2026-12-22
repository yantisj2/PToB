"""Offline checks for the Standard BLE campaign target sets."""
# Copyright (c) 2026 Jonathan Yantis. SPDX-License-Identifier: MIT
import hashlib
import json
from pathlib import Path
import tempfile
import unittest

from check_v1_candidate import campaign_profile, check_matrix


class CandidateTest(unittest.TestCase):
    def setUp(self):
        temp = tempfile.TemporaryDirectory()
        self.addCleanup(temp.cleanup)
        self.root = Path(temp.name)

    def fixture(self, names):
        builds, images = [], []
        for name in names:
            folder = self.root / name
            (folder / "target").mkdir(parents=True, exist_ok=True)
            (folder / "target/compile_commands.json").write_text("[]")
            receipt = dict(runtime_modes=["GM", "RC"], relay=False, rc7_max_depth=4,
                           listening_percent=100, estimated_relay=False, registry_sha256="shared")
            data = json.dumps(receipt).encode()
            (folder / "receipt.json").write_bytes(data)
            builds.append(folder)
            images.append(dict(target=name, commit="current", problems=[],
                               receipt_sha256=hashlib.sha256(data).hexdigest()))
        return images, builds

    def test_target_sets(self):
        original = ["ss3", "corese", "ht1", "t096"]
        pair = ["w12", "n30"]
        for matrix, names in (("all", original + pair), ("original", original), ("p1", pair)):
            profile = campaign_profile(matrix)
            self.assertEqual(set(profile["max_receive_depth"]), set(names))
            images, builds = self.fixture(names)
            check_matrix(images, builds, profile["roles"], "current")
            images[-1]["target"] = names[0]
            with self.assertRaisesRegex(ValueError, "exactly one"):
                check_matrix(images, builds, profile["roles"], "current")

    def test_pair_provenance(self):
        roles = campaign_profile("p1")["roles"]
        images, builds = self.fixture(roles)
        images[0]["commit"] = "old"
        with self.assertRaisesRegex(ValueError, "stale"):
            check_matrix(images, builds, roles, "current")
        images[0]["commit"] = "current"
        data = b'{"registry_sha256":"different"}'
        (builds[0] / "receipt.json").write_bytes(data)
        with self.assertRaisesRegex(ValueError, "receipt changed"):
            check_matrix(images, builds, roles, "current")
        images[0]["receipt_sha256"] = hashlib.sha256(data).hexdigest()
        with self.assertRaisesRegex(ValueError, "snapshots differ"):
            check_matrix(images, builds, roles, "current")


if __name__ == "__main__":
    unittest.main()
