#!/usr/bin/env python3
"""Tests the test script itself, without hardware (about half a minute).

Good firmware must give PASS, a faulty decoder FAIL and a faulty setup ERROR."""
import concurrent.futures
import json
import pathlib
import subprocess
import sys
import tempfile

import dcc

HERE = pathlib.Path(__file__).resolve().parent

# program, test case, simulated fault, expected result
RUNS = [
    ("vehicle", "smoke", None, "PASS"),
    ("accessory", "smoke", None, "PASS"),
    ("vehicle", "cv_read_ok", "no_ack", "FAIL"),            # ACK missing
    ("vehicle", "cv_read_wrong", "err", "FAIL"),            # a packet was rejected
    ("vehicle", "signal", "bus_bit", "ERROR"),              # D9 has a short circuit
    ("vehicle", "signal", "dead", "ERROR"),                 # chip without 5 V
    ("vehicle", "signal", "loose_wire", "ERROR"),           # no signal on CH1
]


def signal_test():
    timing = {"one": 58, "zero": 100, "preamble": 22}
    signal = dcc.build([("reset", {}, 3, {}), ("verify", {"cv": 1024, "value": 0xA5}, 2, {}),
                        ("raw", [1, 2, 3], 1, {"one": 60, "zero": 1000})], timing)
    got = dcc.decode(signal.edges())
    want = [p.data for p in signal.packets]
    ok = [d for _, d in got] == want and all(abs(t - p.end) < 1e-6 for (t, _), p in zip(got, signal.packets))
    points = signal.points()
    changes = [i for i in range(1, len(points)) if points[i] != points[i - 1]]
    return ok and len(changes) == len(signal.edges()) and points[0] == points[-1] == 1


def run(job):
    program, name, fault, expected = job
    with tempfile.TemporaryDirectory() as tmp:
        out = pathlib.Path(tmp) / "out"
        command = [sys.executable, str(HERE / "run.py"), "--simulate", "--program", program,
                   "--output", str(out), name] + (["--fault", fault] if fault else [])
        r = subprocess.run(command, capture_output=True, text=True)
        try:
            results = json.loads((out / "summary.json").read_text())["results"]
        except OSError:
            return False, r.stderr[-300:]
        ok = set(results.values()) == {expected} and (r.returncode == 0) == (expected == "PASS")
        return ok, r.stdout.splitlines()[0]


failed = not signal_test()
print("ok  " if not failed else "BAD ", "signal: build and decode")
with concurrent.futures.ThreadPoolExecutor(len(RUNS)) as pool:
    for job, (ok, text) in zip(RUNS, pool.map(run, RUNS)):
        failed |= not ok
        print("ok  " if ok else "BAD ", f"{job[0]} {job[1]}, fault {job[2]}: {text}")
sys.exit(failed)
