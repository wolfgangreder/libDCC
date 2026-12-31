#!/usr/bin/env python3
"""Builds the release package build/libDCC-<version>.zip.

    scripts/build-all.sh && scripts/make-release.py [--tag v<version>]

Contains the libraries of all devices, header, documentation, the hardware test
programs and their test protocols. Stops if a protocol is missing, not PASS,
simulated, or made with another version or firmware."""
import argparse
import hashlib
import json
import pathlib
import re
import sys
import tomllib
import zipfile

ROOT = pathlib.Path(__file__).resolve().parent.parent
PROGRAMS = ("vehicle", "accessory")
FILES = ["README.md", "CHANGELOG.md", "LICENSE", "include/dcc.h", "doc/API.md", "doc/GLOSSARY.md",
         "doc/INTEGRATION.md", "doc/README.md", "hwtest/README.md"]


def protocol_problems(root, version, program, firmware):
    folder = root / "hwtest/protocols" / version / program
    digest = hashlib.sha256(firmware.read_bytes()).hexdigest() if firmware.exists() else None
    if digest is None:
        yield f"{firmware.name} is not built"
    for path in sorted((root / "hwtest/auto/cases").glob("*.toml")):
        for case in tomllib.loads(path.read_text())["case"]:
            name = f"{program}/{case['id']}"
            try:
                p = json.loads((folder / f"{case['id']}.json").read_text())
            except OSError:
                yield f"{name}: no protocol for version {version}"
                continue
            if p["result"] != "PASS":
                yield f"{name}: result is {p['result']}"
            if p["simulated"]:
                yield f"{name}: made without hardware"
            if (p["version"], p["program"]) != (version, program):
                yield f"{name}: made with {p['program']} {p['version']}"
            if digest and p["firmware_sha256"] != digest:
                yield f"{name}: made with another firmware"


def main(root=ROOT, arguments=None):
    a = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    a.add_argument("--tag", help="git tag, must be v<version>")
    tag = a.parse_args(arguments).tag

    header = (root / "include/dcc.h").read_text()
    version = ".".join(re.search(rf"^#define DCC_VERSION_{p} +(\d+)$", header, re.M)[1]
                       for p in ("MAJOR", "MINOR", "PATCH"))
    problems = [f"tag {tag} does not fit version {version}"] if tag and tag != f"v{version}" else []

    content = {name: root / name for name in FILES}
    presets = json.loads((root / "CMakePresets.json").read_text())["configurePresets"]
    for device in [p["name"] for p in presets if "AVR_MCU" in p.get("cacheVariables", {})]:
        libraries = sorted((root / "build" / device).glob("lib*.a"))
        if not libraries:
            problems.append(f"{device} is not built")
        content |= {f"lib/{device}/{l.name}": l for l in libraries}
    for program in PROGRAMS:
        firmware = root / f"build/atmega8535/hwtest/hwtest_{program}.hex"
        problems += protocol_problems(root, version, program, firmware)
        content[f"hwtest/{firmware.name}"] = firmware
        folder = root / "hwtest/protocols" / version / program
        content |= {str(f.relative_to(root)): f for f in sorted(folder.glob("*"))}
    if problems:
        sys.exit("No release package:\n  " + "\n  ".join(problems))

    package = root / "build" / f"libDCC-{version}.zip"
    with zipfile.ZipFile(package, "w", zipfile.ZIP_DEFLATED) as z:
        for name, path in content.items():
            z.write(path, f"libDCC-{version}/{name}")
    print(f"{package}: {len(content)} files")


if __name__ == "__main__":
    main()
