#!/usr/bin/env python3
"""Plays test cases on an ATmega8535 with AFG3021B and MSO2014.

    run.py smoke                     all cases of cases/smoke.toml
    run.py cv_read_ok cv_read_bits   single cases
    run.py --list                    what there is
    run.py --simulate smoke          without hardware, in a simulated chip
    run.py --release                 all cases; protocols go into the release

Exit code 0 only if every case is PASS. See ../README.md."""
import argparse
import datetime
import hashlib
import multiprocessing
import pathlib
import re
import shutil
import subprocess
import sys
import tomllib
import zipfile

import checks
import dcc
import protocol
from instruments import Bench, SetupError, find
from simulated import read_hex

HERE = pathlib.Path(__file__).resolve().parent
ROOT = HERE.parents[1]


def version():
    text = (ROOT / "include/dcc.h").read_text()
    return ".".join(re.search(rf"^#define DCC_VERSION_{p} +(\d+)$", text, re.M)[1]
                    for p in ("MAJOR", "MINOR", "PATCH"))


def commit():
    run = lambda *a: subprocess.run(["git", "-C", str(ROOT), *a], capture_output=True, text=True).stdout.strip()
    return (run("rev-parse", "--short=12", "HEAD") or "unknown") + (" + local changes" if run("status", "--porcelain") else "")


def flash_crc(flash):
    """CRC-CCITT as _crc_ccitt_update() of AVR-LibC"""
    crc = 0xFFFF
    for b in flash:
        crc ^= b
        for _ in range(8):
            crc = crc >> 1 ^ 0x8408 if crc & 1 else crc >> 1
    return crc


# ---- Test cases ----

def resolve(value, cvs):
    """Replaces "@cv1" by the value of CV 1 and "~cv1" by a wrong one."""
    if isinstance(value, dict):
        return {k: resolve(v, cvs) for k, v in value.items()}
    if isinstance(value, list):
        return [resolve(v, cvs) for v in value]
    if isinstance(value, str) and re.fullmatch(r"[@~]cv\d+", value):
        v = cvs[value[3:]]
        return v if value[0] == "@" else v ^ 0xFF
    return value


def read_cv_steps(cv, value):
    """Reading as a control station does it: every bit, then the whole byte."""
    def step(title, command, ack):
        return {"title": title, "send": [{"reset": {}, "repeat": 5}, {**command, "repeat": 5},
                                         {"reset": {}, "repeat": 7}, {"idle": {}, "repeat": 2}],
                "expect": {"service": True, "ack": ack,
                           "cv_read": [{"cv": cv, "value": value, "exists": True}]}}
    return [step(f"bit {b} = 1?", {"verify_bit": {"cv": cv, "bit": b, "state": 1}}, bool(value >> b & 1))
            for b in range(7, -1, -1)] + [step(f"value {value}?", {"verify": {"cv": cv, "value": value}}, True)]


def load_cases(cvs):
    cases = []
    for path in sorted((HERE / "cases").glob("*.toml")):
        data = tomllib.loads(path.read_text())
        for case in data["case"]:
            case["suite"] = path.stem
            case["timing"] = {**data["defaults"]["timing"], **case.get("timing", {})}
            if "read_cv" in case:
                case["step"] = read_cv_steps(case["read_cv"], cvs[str(case["read_cv"])])
            for step in case["step"]:
                step["send"] = [packet_item(resolve(i, cvs), case["id"]) for i in step["send"]]
                step["expect"] = resolve(step["expect"], cvs)
                unknown = set(step["expect"]) - set(checks.EXPECT)
                if unknown:
                    sys.exit(f"{case['id']}: unknown expectation {', '.join(unknown)}")
            cases.append(case)
    names = [c["id"] for c in cases]
    if len(set(names)) != len(names):
        sys.exit("test case names must be unique")
    return cases


def packet_item(item, case):
    kinds = [k for k in item if k in dcc.TYPES]
    if len(kinds) != 1 or set(item) - {*kinds, "repeat", "timing"}:
        sys.exit(f"{case}: exactly one packet type per entry, not {item}")
    return kinds[0], item[kinds[0]], item.get("repeat", 1), item.get("timing", {})


# ---- Run ----

def run_case(bench, case, crc, folder, info):
    """Returns PASS, FAIL or ERROR and the reason."""
    done, result, reason = [], "PASS", ""
    try:
        for n, step in enumerate(case["step"], 1):
            signal = dcc.build(step["send"], case["timing"])
            s = checks.Step(step.get("title", case["title"]), signal, step["expect"],
                            bench.play(signal), crc)
            setup = list(checks.setup_checks(s))
            bad = [c for c in setup if not c.ok]
            decoder = [] if bad else list(checks.decoder_checks(s))
            done.append((s, setup, decoder))
            if bad:
                result, reason = "ERROR", f"test setup: {bad[0].name} is {bad[0].measured}, expected {bad[0].expected}"
                break
            wrong = [c for c in decoder if not c.ok]
            if wrong and result == "PASS":
                where = f"step {n}: " if len(case["step"]) > 1 else ""
                result, reason = "FAIL", f"{where}{wrong[0].name}: {wrong[0].measured}, expected {wrong[0].expected}"
    except SetupError as e:
        result, reason = "ERROR", f"test setup: {e}"
    protocol.write(folder, case, result, reason, done,
                   {**info, "time": datetime.datetime.now().isoformat(" ", "seconds")})
    return result, reason


def simulate_case(job):
    import simulated
    case, crc, folder, info, config, firmware, fault = job
    return run_case(simulated.bench(config, firmware, fault), case, crc, folder, info)


def show(case, result, reason):
    print(f"{result:5} {case['id']:18} {reason or case['title']}", flush=True)
    return case, result, reason


def main(arguments=None):
    p = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    p.add_argument("names", nargs="*", help="test cases or suites")
    p.add_argument("--list", action="store_true", help="show the test cases")
    p.add_argument("--simulate", action="store_true", help="simulated chip and instruments")
    p.add_argument("--program", choices=["vehicle", "accessory"], help="instead of bench.toml")
    p.add_argument("--yes", action="store_true", help="do not ask before the start")
    p.add_argument("--release", action="store_true", help="all cases, protocols for the release package")
    p.add_argument("--output", type=pathlib.Path, help="folder for the protocols")
    p.add_argument("--fault", help=argparse.SUPPRESS)       # for selftest.py
    a = p.parse_args(arguments)

    setup = tomllib.loads((HERE / "bench.toml").read_text())
    program = a.program or setup["dut"]["program"]
    cvs = setup["cv"][program]
    cases = load_cases(cvs)
    if a.list:
        for c in cases:
            print(f"{c['suite']:10} {c['id']:18} {c['title']}")
        return 0
    if a.release and (a.simulate or a.names):
        p.error("--release always runs all cases on real hardware")
    known = {c["id"] for c in cases} | {c["suite"] for c in cases}
    if set(a.names) - known:
        p.error(f"unknown: {', '.join(set(a.names) - known)}; see --list")
    if not a.names and not a.release:
        p.error("which test cases? See --list")
    chosen = [c for c in cases if a.release or c["id"] in a.names or c["suite"] in a.names]

    firmware = ROOT / f"build/atmega8535/hwtest/hwtest_{program}.hex"
    if not firmware.exists():
        sys.exit(f"{firmware} is missing: build the preset atmega8535 first")
    crc = flash_crc(read_hex(firmware))
    config = setup["instruments"]
    now = datetime.datetime.now()
    folder = a.output or ROOT / "build/protocols" / f"{now:%Y-%m-%d_%H-%M-%S}_{program}"
    folder.mkdir(parents=True)
    info = {"simulated": a.simulate, "program": program, "version": version(), "git_commit": commit(),
            "firmware": firmware.name, "firmware_sha256": hashlib.sha256(firmware.read_bytes()).hexdigest(),
            "flash_crc": f"{crc:04X}", "dcc_input": setup["dut"]["input"]}

    if a.simulate:
        info |= {"generator": "simulated", "scope": "simulated"}
        config |= {"afg": "afg", "mso": "mso"}
        jobs = [(c, crc, folder, info, config, firmware, a.fault) for c in chosen]
        with multiprocessing.Pool(max(1, multiprocessing.cpu_count() // 2)) as pool:
            results = [show(c, *r) for c, r in zip(chosen, pool.imap(simulate_case, jobs))]
    else:
        print(f"Program {program}, DCC input {setup['dut']['input']}, "
              f"CVs {', '.join(f'{k} = {v}' for k, v in cvs.items())}")
        print("5 V on? CVs at default (PD0 to GND at reset)? Programmer disconnected?")
        if not a.yes:
            input("Enter starts the test, Ctrl+C stops. ")
        bench = None
        try:
            if "auto" in (config["afg"], config["mso"]):
                found = find()
                for key, name in (("afg", "generator AFG3000"), ("mso", "scope MSO2000")):
                    if config[key] == "auto":
                        if key not in found:
                            raise SetupError(f"{name} not found at /dev/usbtmc*")
                        config[key] = found[key]
            bench = Bench(config)
            info |= {"generator": bench.afg.id, "scope": bench.mso.id}
            results = [show(c, *run_case(bench, c, crc, folder, info)) for c in chosen]
        except SetupError as e:
            sys.exit(f"ERROR test setup: {e}")
        finally:
            if bench:
                bench.close()

    protocol.summary(folder, results, info)
    passed = sum(r == "PASS" for _, r, _ in results)
    print(f"{passed} of {len(results)} PASS. Protocols: {folder}")
    if a.release and passed == len(results):
        release(folder, program)
    return passed != len(results)


def release(folder, program):
    target = ROOT / "hwtest/protocols" / version() / program
    if target.exists():
        shutil.rmtree(target)
    target.mkdir(parents=True)
    for f in [*folder.glob("*.md"), *folder.glob("*.json")]:
        shutil.copy(f, target)
    raw = ROOT / "build" / f"libDCC-{version()}-rawdata-{program}.zip"
    with zipfile.ZipFile(raw, "w") as z:
        for f in sorted(folder.glob("*.npz")):
            z.write(f, f.name)
    print(f"For the release: commit {target.relative_to(ROOT)}\n"
          f"Raw data, to be attached to the release: {raw.relative_to(ROOT)}")


if __name__ == "__main__":
    sys.exit(main())
