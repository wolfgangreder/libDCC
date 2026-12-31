#!/usr/bin/env python3
"""size-report.py <device> <boot flash limit> <boot RAM limit>

Library size inside the linked examples: all symbols named dcc_* and the
library's local ones, found through the archive. Fails above the limit."""
import pathlib
import re
import subprocess
import sys

device, flash_max, ram_max = sys.argv[1], int(sys.argv[2]), int(sys.argv[3])
build = pathlib.Path(__file__).resolve().parent.parent / "build" / device
cache = (build / "CMakeCache.txt").read_text()
nm = re.search(r"CMAKE_AR:\w+=(.*)avr-ar", cache).group(1) + "avr-nm"


def symbols(path):
    out = subprocess.run([nm, "-S", str(path)], capture_output=True, text=True, check=True).stdout
    for line in out.splitlines():
        f = line.split()
        if len(f) == 4:
            yield f[3], int(f[1], 16), f[2].lower()


def library_size(library, elf):
    names = {name for name, _, _ in symbols(build / f"lib{library}.a")}
    flash = ram = 0
    for name, size, kind in symbols(build / "examples" / f"{elf}.elf"):
        if name in names and kind in "tr":
            flash += size
        elif name == "dcc" and kind == "b":
            ram = size                      # the dcc_t of the example
    return flash, ram


pairs = [("DCCv", "vehicle"), ("DCCa", "accessory"), ("DCCvc", "vehicle_zcd"),
         ("DCCac", "accessory_zcd"), ("DCCv_boot", "bootloader_v"), ("DCCa_boot", "bootloader_a"),
         ("DCCvc_boot", "bootloader_vc"), ("DCCac_boot", "bootloader_ac")]
failed = False
parts = []
for library, elf in pairs:
    if not (build / f"lib{library}.a").exists():
        continue
    flash, ram = library_size(library, elf)
    note = ""
    if library.endswith("_boot") and (flash > flash_max or ram > ram_max):
        note, failed = " TOO BIG", True
    parts.append(f"{library} {flash}/{ram}{note}")
print(f"{device:12} flash/RAM: " + ", ".join(parts))
sys.exit(failed)
