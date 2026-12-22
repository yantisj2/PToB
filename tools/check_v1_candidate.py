#!/usr/bin/env python3
"""Offline Standard BLE candidate validation. No hardware or release sign-off."""
# Copyright (c) 2026 Jonathan Yantis. SPDX-License-Identifier: MIT
import argparse
import hashlib
import json
import os
from pathlib import Path
import subprocess
import sys

ROOT = Path(__file__).resolve().parents[1]
PROFILE = {
    "name": "PToB 1.0 Standard BLE",
    "timing": {"hz": 16, "sid": 12, "transmit_phy": "LE 1M", "endpoint": "ADDRESS",
               "bytes": 190, "phase_ns": 15625000, "encoding": ["GR3", "RC7"]},
    "discovery": "local, autonomous GM election, fresh admission on context change",
    "admission": ["JOIN5", "RQ8", "RQ9 where supported"],
    "diagnostics": "optional, no timing authority",
    "extension": "different cadence or encoding requires a separately qualified shared profile",
    "roles": {"t096": ["GM", "RC"], "ht1": ["GM", "RC"],
              "corese": ["RC"], "ss3": ["RC"]},
    "max_receive_depth": {"t096": 4, "ht1": 4, "corese": 4, "ss3": 2},
    "excluded_claims": ["estimated TX", "SID 15", "RC9", "LoRa", "host outputs", "absolute precision"],
}
# Per tested direction and role. Preserve missing observations and failed trials.
CAMPAIGN = {
    "admissions": 3, "continuous_seconds": 1800, "controlled_loss_rejoins": 3,
    "required": ["correct identity and profile", "fresh authenticated admission",
                 "lease and source expiry enforced", "all planned trials observed and successful"],
    "zero_allowed": ["unauthorized publications", "unexpected resets", "crashes",
                     "unplanned expiry during steady window"],
    "report_separately": ["succession", "independent output timing with calibrated reference"],
}


def git(*args):
    return subprocess.check_output(["git", *args], cwd=ROOT, text=True).strip()


def campaign_profile(matrix):
    roles = {} if matrix == "p1" else PROFILE["roles"].copy()
    depths = {} if matrix == "p1" else PROFILE["max_receive_depth"].copy()
    if matrix in ("p1", "all"):
        for target in ("w12", "n30"):
            roles[target] = ["RC"]
            depths[target] = 4
    return dict(PROFILE, roles=roles, max_receive_depth=depths)


def check_matrix(images, builds, roles, revision):
    registries = set()
    if len(builds) != len(roles) or len(images) != len(roles) or {i["target"] for i in images} != set(roles):
        raise ValueError("Supply exactly one image per campaign target")
    for image, folder in zip(images, builds):
        name = image["target"]
        if image["commit"] != revision or image["problems"]:
            raise ValueError(f"Failed or stale {name} audit")
        receipt = json.loads((folder / "receipt.json").read_text())
        if hashlib.sha256((folder / "receipt.json").read_bytes()).hexdigest() != image["receipt_sha256"]:
            raise ValueError("Build receipt changed after image audit")
        if name in ("t096", "ht1"):
            if sorted(receipt["runtime_modes"]) != roles[name]:
                raise ValueError("GM and RC required")
        elif name == "corese":
            if any((folder / "source/firmware/w12/main/r2").glob("precision_codec.*")):
                raise ValueError("Retired ESP fallback in generated CoreSE sources")
            if receipt["relay"] is not False or receipt["rc7_max_depth"] != 4:
                raise ValueError("CoreSE receiver configuration mismatch")
        elif name in ("w12", "n30"):
            # The image auditor checks each P1 manifest and its registry snapshot.
            registries.add(receipt["registry_sha256"])
        else:
            if receipt["estimated_relay"] is not False or receipt["listening_percent"] != 100:
                raise ValueError("SS3 Standard requires a BLE100 receiver without estimated TX")
            commands = json.loads((folder / "target/compile_commands.json").read_text())
            if any("-DV12_R2_RC7_TX_ESTIMATE_LAB" in c["command"] for c in commands):
                raise ValueError("SS3 estimated TX compiled")
    if len(registries) > 1:
        raise ValueError("W12 and N30 registry snapshots differ")


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    for flag in ("sdk", "deps", "out"):
        parser.add_argument("--" + flag, type=Path, required=True)
    parser.add_argument("--nm", default="llvm-nm")
    parser.add_argument("--matrix", choices=("original", "p1", "all"), default="original",
                        help="Original four targets, W12 and N30 P1 pair, or all six at HEAD")
    parser.add_argument("builds", type=Path, nargs="+")
    args = parser.parse_args()
    profile = campaign_profile(args.matrix)
    if len(args.builds) != len(profile["roles"]):
        parser.error("Expected one build each for " + ", ".join(profile["roles"]))
    args.builds = [p.resolve() for p in args.builds]
    args.sdk, args.deps = args.sdk.resolve(), args.deps.resolve()
    revision = git("rev-parse", "HEAD")
    if git("status", "--porcelain"):
        parser.error("A clean candidate is required")
    out = args.out.resolve()
    out.mkdir(parents=True, exist_ok=False)
    record = dict(revision=revision, profile=profile, matrix=args.matrix, campaign=CAMPAIGN,
                  hardware=False, passed=False, checks={})

    def run(name, script, *params):
        log = out / (name + ".log")
        with log.open("wb") as stream:
            result = subprocess.run([sys.executable, "-B", script, *params], cwd=ROOT,
                                    env=dict(os.environ, IDF_PATH=str(args.sdk)),
                                    stdout=stream, stderr=subprocess.STDOUT, timeout=600)
        record["checks"][name] = dict(exit=result.returncode,
                                      sha256=hashlib.sha256(log.read_bytes()).hexdigest())
        if result.returncode:
            raise RuntimeError(f"{name} failed, see {log}")
        print(name, "PASS", flush=True)
        return log

    try:
        audit = run("images", "tools/check_v1_images.py", "--nm", args.nm, *args.builds)
        data = json.loads(audit.read_text())
        if not data["passed"] or data["revision"] != revision:
            raise ValueError("Image audit failed or stale")
        check_matrix(data["images"], args.builds, profile["roles"], revision)
        record["images"] = data["images"]
        by_target = {image["target"]: folder for image, folder in zip(data["images"], args.builds)}
        if args.matrix == "all":
            # The P1 pair shares one receipt-bound registry. Check both other
            # ESP images against its contents, including the compiled tables.
            for target in ("corese", "ss3"):
                run(target + "_map", "tools/check_device_map.py", "--bundle",
                    by_target[target], "--registry", by_target["w12"] / "registry.json")
        if "t096" in by_target:
            for board in ("t096", "ht1"):
                run(board + "_history", "firmware/t096/tools/rc_history_fuzz.py",
                    "--deps", args.deps, "--out", out/(board + "_history"),
                    *(["--ht1"] if board == "ht1" else []))
            run("common", "firmware/common/provisioning/check_common.py",
                "--deps", args.deps, by_target["t096"], by_target["ht1"])
        if "ss3" in profile["roles"]:
            ss3 = by_target["ss3"]
            run("ss3_identity", "firmware/ss3/tools/inspect_build.py", ss3)
        for name in ("group", "relay"):
            run(name, f"tools/check_v1_{name}.py", "--sdk", args.sdk)
        run("mesh", "firmware/t096/tools/rc_mesh_tests.py", "--deps", args.deps, "--out", out/"mesh")
        run("owner", "firmware/t096/tools/gm7_tests.py", "--deps", args.deps, "--out", out/"owner")
        run("reelection", "firmware/t096/tools/gm7_re_election_tests.py",
            "--deps", args.deps, "--out", out/"reelection")
        for label, phases, reconnect in (("solo", "0", 0), ("four", "0,0,0,0", 0),
                                         ("merge", "0,5000", 100)):
            report = out / (label + ".json")
            run(label, "firmware/t096/tools/gm7_cohort_tests.py", "--deps", args.deps,
                "--out", report, "--nodes", str(len(phases.split(","))), "--phases", phases,
                "--duration", "120", "--connect-after", str(reconnect))
            cohort = json.loads(report.read_text())
            if reconnect:
                before = cohort["states_before_reconnect"]
                if not before or len({row[2] for row in before if row[0] and row[2]}) != 2:
                    raise ValueError("Partition did not produce two independent active GMs")
            if not cohort["final_converged"] or cohort["final_hold_us"] < 5000000:
                raise ValueError(f"{label} did not sustain convergence for five simulated seconds")
        if "w12" in profile["roles"]:
            run("permissions", "firmware/w12/tools/rc7_permission_e2e.py",
                "--tz", "--model-only", "--fuzz", "--cc", os.environ.get("CC", "clang"),
                "--sdk", args.sdk, "--out", out/"permissions")
            run("w12", "firmware/w12/tools/g1_host_tests.py", "--out", out/"w12")
        if "ss3" in profile["roles"]:
            run("ss3", "firmware/ss3/tools/test.py", "--out", out/"ss3")
            run("corese", "firmware/corese/tools/precision_tests.py", "--sdk", args.sdk,
                "--address-sanitizer", "--out", out/"corese")
        run("state", "firmware/n30/tools/receiver_state_tests.py", "--idf", args.sdk, "--out", out/"state")
        if git("rev-parse", "HEAD") != revision or git("status", "--porcelain"):
            raise ValueError("Candidate changed during validation")
        record["passed"] = True
    finally:
        (out / "receipt.json").write_text(json.dumps(record, indent=2) + "\n")


if __name__ == "__main__":
    main()
