# Changelog

Versions follow [semantic versioning](https://semver.org).

## 0.0.1 (unreleased)

First version, beta. Tested on the PC, not yet on hardware.

- Libraries for vehicle/function and accessory decoders, with zero-cross input and bootloader versions on AVR DD
- Service mode, programming on the main, RailCom channels 1 and 2
- Examples with ZIMO CV numbers: vehicle like MS/MN, accessory like MX820
- Version constants in `dcc.h`
- Docker image with toolchain and device packs, used by the GitHub workflow
- Hardware test programs for the ATmega8535 with diagnosis pins (`hwtest/`)
- Automatic hardware test with AFG3021B and MSO2014, with a protocol per test case (`hwtest/auto/`)
- Release packages with libraries, documentation, test programs and test protocols
