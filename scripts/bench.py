#!/usr/bin/env python3
"""Run time of the interrupt functions on an ATmega1284P.

    scripts/bench.py [build/atmega1284p/examples/bench.elf]

Runs the compiled program (test/bench.c) in the core model of avrcore.py. Interrupt
entry and exit are not included. Fails if a time limit is exceeded."""
import pathlib
import re
import subprocess
import sys
import tempfile

from avrcore import Core

ROOT = pathlib.Path(__file__).resolve().parent.parent
MHZ = 16
# Limits in us. An edge must be done before the next half-bit. Channel 1 is
# prepared from 40 to 80 us after the packet, channel 2 from 96 to 193 us.
LIMITS = {"bench_edge": 40, "bench_end": 40, "bench_prepare": 40, "bench_reply": 97}

elf = sys.argv[1] if len(sys.argv) > 1 else str(ROOT / "build/atmega1284p/examples/bench.elf")
cache = (pathlib.Path(elf).resolve().parent.parent / "CMakeCache.txt").read_text()
BIN = re.search(r"CMAKE_AR:\w+=(.*)avr-ar", cache).group(1)


def tool(name, *args):
    return subprocess.run([BIN + name, *args], capture_output=True, check=True).stdout


names = {m[2].decode(): int(m[1], 16)
         for m in re.finditer(rb"^(\w+) \w (\w+)$", tool("avr-nm", elf), re.M)}
with tempfile.TemporaryDirectory() as tmp:
    image = pathlib.Path(tmp) / "image.bin"
    tool("avr-objcopy", "-O", "binary", "-j", ".text", "-j", ".data", elf, str(image))
    flash = image.read_bytes()


class Bench(Core):
    def read(self, a):
        if a == 0xC0:                   # UCSR0A: UART always ready
            return self.m[a] | 0x20
        return super().read(a)


core = Bench(flash)
failed = False
where = {names[n] // 2: n for n in LIMITS}
start = {}
for _ in range(2000000):
    if core.pc == names["bench_done"] // 2:
        break
    if core.pc in where and where[core.pc] not in start:
        name = where[core.pc]
        start[name] = core.cycles
        sp = core.word(0x5D)
        while core.word(0x5D) <= sp:
            core.step()
            if core.cycles - start[name] > 100000:
                sys.exit(f"{name} does not return")
        us = (core.cycles - start[name]) / MHZ
        late = us > LIMITS[name]
        failed |= late
        print(f"{name:14}{core.cycles - start[name]:6} cycles = {us:5.1f} us at {MHZ} MHz"
              f"{'  TOO LONG' if late else ''}")
    else:
        core.step()
else:
    sys.exit("program does not end")

# the prepared RailCom bytes prove that the decoder really worked
at = names["dcc"] & 0xFFFF
# address 100, high part: ID 1, 0; then DYN 1 for index 0 and DYN 2 for index 1
expected = bytes.fromhex("a3ac" "5aaaac" "5aa9aa")
found = bytes(core.m[at:at + 200]).find(expected)
if found < 0:
    sys.exit("wrong RailCom reply: " + bytes(core.m[at:at + 160]).hex())
print("RailCom reply:", bytes(core.m[at + found:at + found + 8]).hex(" "))
sys.exit(failed or len(start) != len(LIMITS))
