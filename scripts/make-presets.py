#!/usr/bin/env python3
"""Writes CMakePresets.json: one preset per device, plus the PC tests."""
import json
import pathlib

CLASSIC = {"atmega8515": 16, "atmega8535": 16, "atmega328pb": 16, "atmega1284p": 16,
           "atmega4809": 16}
DD = {f"avr{size}dd{pins}": 24 for size in (16, 32, 64) for pins in (14, 20, 28, 32)}

configure = [
    {"name": "host", "displayName": "PC tests", "generator": "Ninja",
     "binaryDir": "${sourceDir}/build/host"},
    {"name": "avr", "hidden": True, "generator": "Ninja",
     "binaryDir": "${sourceDir}/build/${presetName}",
     "toolchainFile": "${sourceDir}/cmake/avr-toolchain.cmake"},
]
for mcu, mhz in {**CLASSIC, **DD}.items():
    configure.append({"name": mcu, "inherits": "avr", "cacheVariables": {
        "AVR_MCU": mcu, "AVR_F_CPU": str(mhz * 1000000)}})

build = [{"name": p["name"], "configurePreset": p["name"]}
         for p in configure if not p.get("hidden")]
test = [{"name": "host", "configurePreset": "host", "output": {"outputOnFailure": True}}]

out = pathlib.Path(__file__).resolve().parent.parent / "CMakePresets.json"
out.write_text(json.dumps({"version": 3, "configurePresets": configure,
                           "buildPresets": build, "testPresets": test}, indent=2) + "\n")
