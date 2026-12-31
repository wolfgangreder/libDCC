# Hardware test on an ATmega8535

The [automatic test](#automatic-test) at the end of this page needs an AFG3021B in addition; everything before works with any DCC source.

Two programs that check libDCC on real hardware, with a Tektronix MSO2014 (4 analog and 16 digital channels) in mind:

| Program | Source | Default address |
|---|---|---|
| `hwtest_vehicle` | [vehicle/main.c](vehicle/main.c) | vehicle 3 |
| `hwtest_accessory` | [accessory/main.c](accessory/main.c) | turnouts 1–4 (decoder address 1) |

Both always contain RailCom, unlike the normal ATmega8535 libraries. [diag.h](diag.h) defines all diagnosis pins and events. The numbers marked "expected" come from a simulation of the finished programs, not from hardware.

## Build and program

```sh
cmake --preset atmega8535 && cmake --build --preset atmega8535
avrdude -c <programmer> -p m8535 -U lfuse:w:0x3F:m -U hfuse:w:0xC9:m      # once
avrdude -c <programmer> -p m8535 -U flash:w:build/atmega8535/hwtest/hwtest_vehicle.hex:i
```

The fuses select a 16 MHz crystal with full swing (CKOPT), brown-out reset at 4.0 V and no AT90S8535 mode. **Connect the crystal before you set them**, otherwise the chip no longer answers the programmer. Use the ATmega8535 with 5 V; the ATmega8535L is only specified up to 8 MHz.

## Wiring

| Pin | Use |
|---|---|
| PD6 (ICP1) | DCC signal, 0/5 V |
| PD2 (INT0) | only for the test of the INT0 input: the same DCC signal; otherwise open |
| PD1 | RailCom data (TXD), idle high |
| PD4 | ACK pulse, high active |
| PD5 | LED: on = running; blinks n times = error n of `dcc_init()` |
| PD7 | vehicle: speed as PWM, 977 Hz |
| PB0–PB7 | outputs, see below; LEDs with 1 kΩ or more, because PB5–PB7 are also the programming pins |
| PD0 to GND at reset | all CVs back to default |
| PD3 to GND at reset | DCC input is PD2 instead of PD6; otherwise open |

- Never connect the track directly. Use for example a fast optocoupler (6N137) with 1 kΩ from output to 5 V. It also isolates the scope's ground from the track.
- The programming track sees the ACK only if PD4 switches a load of at least 60 mA across the rectified track voltage, through a transistor.
- RailCom reaches the track only with a RailCom transmitter circuit. PD1 shows the data without it, but only if the control station makes the RailCom gap (cutout). Without a gap the library stays silent.

| Output | Vehicle | Accessory |
|---|---|---|
| PB0, PB1 | F0 forward, F0 reverse | turnout 1, output 0 and 1 |
| PB2, PB3 | F1, F2 | turnout 2 |
| PB4, PB5 | F3, F4 | turnout 3 |
| PB6, PB7 | F5, F6 | turnout 4 |

F7–F12 appear only on the trace bus.

## Scope

| Channel | Signal | |
|---|---|---|
| CH1 | PD6 | DCC signal |
| CH2 | PD1 | RailCom data |
| CH3 | PD4 | ACK |
| CH4 | PD7 | motor PWM, or the track current during ACK |
| D0 | PA0 CAP | high while the edge interrupt runs |
| D1 | PA1 TMR | high while the timer interrupt runs (RailCom, ACK) |
| D2 | PA2 PKT | rises when a packet is accepted, falls at the next edge |
| D3 | PA3 ERR | rises when a packet is rejected or lost, falls at the next edge |
| D4 | PA4 PROC | high while `dcc_process()` works on a packet |
| D5 | PA5 SERVICE | high in service mode |
| D6 | PA6 START | high: the trace byte is an event number |
| D7 | PA7 STROBE | rising edge: trace byte valid |
| D8–D15 | PC0–PC7 | trace byte |

Set the threshold of both digital groups to 2.5 V (5 V CMOS).

**Trace bus:** press B1, choose Parallel. Define Inputs: Clocked Data Yes, clock D7, rising edge, 9 data bits; bits 0–7 = D8–D15, bit 8 = D6 (START). Bus Display: Hex. Event numbers then read `1xx`, data bytes `0xx`. The event table lists all bytes with their time and can be saved as CSV. The bus trigger works without an extra module, for example on value `120` for a speed command.

A strobe is 1 µs long. Up to 20 ms per division with 1 M points the scope catches every one.

| Event | Name | Bytes |
|---|---|---|
| 101 | start | version (3 bytes), result of `dcc_init()` (0 = OK), reset cause (MCUCSR) |
| 102 | status, every 250 ms | accepted packets (2), ERR count, free stack in bytes, CRC-CCITT of the flash (2) |
| 110 | packet | all bytes with checksum |
| 111 | reset packet | – |
| 112 | service mode | 1 begin, 0 end |
| 113 | CV read | CV (2), value, 1 = exists |
| 114 | CV write | CV (2), value, 1 = accepted |
| 120 | speed | address (2), step (FF = emergency stop), steps, 1 = forward |
| 121 | functions | address (2), first function, count, states |
| 130 | accessory | number (2), output, 1 = on |

Values of 2 bytes start with the high byte. Counters start again at 0 after their maximum.

## Test steps

Common to both programs:

| # | Do | Trigger | Expected |
|---|---|---|---|
| 1 | Switch on, no DCC | bus `101` | result 0, LED on. The first start takes about 0.1 s longer (CV defaults) |
| 2 | Check the clock | bus `102` | exactly 250.0 ms between two events; otherwise fuses or crystal are wrong |
| 3 | DCC on | PKT rising | every packet of CH1 gives PKT and a `110` event with the same bytes; ERR stays low |
| 4 | Interrupt times | CAP, pulse width | 13–26 µs, always less than a half-bit (58 µs). PKT rises 20–29 µs after the last edge of the packet |
| 5 | RailCom gap | PKT rising, 50 µs/div | see the next table |
| 6 | Run for some minutes | ERR rising | rare at most; the `102` events show the count. Free stack stays about 200 |
| 7 | INT0 input: connect PD2 to the DCC signal and PD3 to GND, reset, repeat 3–5 | | the same; CAP up to 28 µs. An ERR during an ACK pulse is normal here: the timer interrupt delays the measurement on INT0 |

RailCom bytes on PD1 (250 kbaud, 40 µs per byte), after the last edge of the packet end bit:

| | Allowed start | Expected start |
|---|---|---|
| Channel 1, vehicle only, 2 bytes | 80 µs, end by 177 µs | 87–88 µs (INT0: 94–95 µs) |
| Channel 2, 2–6 bytes | 193 µs, end by 454 µs | 201–202 µs (INT0: 208–209 µs) |

Vehicle:

| # | Send to address 3 | Expected |
|---|---|---|
| 8 | speed 63 of 126, forward | `120 000 003 03F 07E 001`; PD7 duty 50 % |
| 9 | speed 0, emergency stop | step 00 and FF; PD7 low |
| 10 | F0 with both directions | PB0 forward, PB1 reverse |
| 11 | F1–F12 | `121` events; PB2–PB7 for F1–F6 |
| 12 | RailCom after any vehicle packet | channel 1 alternates `A3 AC` and `99 A5` (address 3) |
| 13 | RailCom after a packet to address 3 | channel 2 `0F 0F` (ACK) or the step as dynamic value 0 |
| 14 | read CV 1 on the main | `113 000 001 003 001`; a later reply is `AC A5` (value 3) |
| 15 | write CV 3 on the main | one `114` event for all repetitions |

Accessory:

| # | Send | Expected |
|---|---|---|
| 8 | turnout 1, output 0 on | `130 000 001 000 001`; PB0 on for 0.5 s (CV 3) or until the off command |
| 9 | turnouts 2–4, both outputs | PB2–PB7; the other output of the turnout goes off first |
| 10 | turnout 5 | `110` but no `130` event |
| 11 | RailCom after a packet to turnout 1–4 | channel 2 with the position: `B4 AA` output 0, `B4 A9` output 1, `B2 AC` before the first command. The reply to the first packet of a command still shows the old position |
| 12 | CV 6 = 0 | turnout 4 stays on permanently |

Programming track, both programs:

| # | Do | Trigger | Expected |
|---|---|---|---|
| 16 | read CV 1 | SERVICE rising | `112 001`, then `113` with the second identical packet, then ACK |
| 17 | ACK | CH3 rising | one pulse of 6 ms ±1 ms, expected 6.06 ms |
| 18 | verify with a wrong value | | `113` event, no ACK |
| 19 | write CV 5, read it back | | `114`, ACK; then `113` with the new value |
| 20 | write 8 to CV 8 | | defaults are back |

PROC is normally 40–150 µs long. After writing a CV it can reach about 9 ms, because the next access waits for the EEPROM.

## Automatic test

`auto/run.py` plays test cases with a Tektronix AFG3021B, records them with the MSO2014, compares and writes one protocol per test case. So far there are smoke tests for reading CVs on the programming track with ideal timing. The instrument control follows the manuals and has only been tried in a simulation.

### Setup

- Wiring and scope channels as above. The generator output goes through 1 kΩ to PD6, without optocoupler. To test the INT0 input, connect PD2 too, set the jumper PD3 and change `input` in `auto/bench.toml`. The resistor protects the chip if the generator is on while the 5 V is off.
- Connect both instruments with USB cables to the type B socket on their **rear** (the front socket of the generator is for memory sticks).
- Once: install the access rule [auto/70-tektronix.rules](auto/70-tektronix.rules); the commands are in the file.
- Python 3.11 or newer with numpy.
- Flash the program and disconnect the programmer. PD0 to GND at reset restores the CV defaults that the tests expect.
- [auto/bench.toml](auto/bench.toml) holds the program under test, the DCC input, signal levels and CV values.

The script resets the settings of the generator and changes those of the scope.

### Use

```sh
hwtest/auto/run.py --list                   # all test cases
hwtest/auto/run.py signal                   # first: does the setup work?
hwtest/auto/run.py smoke                    # all smoke tests
hwtest/auto/run.py --program accessory smoke
hwtest/auto/run.py --simulate smoke         # without hardware, about 20 s
hwtest/auto/selftest.py                     # tests the script itself with simulated faults
```

| Result | Meaning |
|---|---|
| PASS | everything as expected |
| FAIL | the decoder behaves wrongly |
| ERROR | the setup is wrong: no signal, wrong firmware, wrong clock, instrument not found |

The protocols are in `build/protocols/<date>_<program>/`: `README.md` is the overview, and each test case has a `.md` to read, a `.json` to process and the recorded signals as `.npz`. The flash CRC in the protocol comes from the chip itself and proves which firmware was tested.

### New test cases

Every file in `auto/cases/` is a suite. A test case is a list of steps; each step is one signal of at most 248 ms:

```toml
[[case]]
id = "cv_read_short_sync"
title = "20 sync bits are enough"
timing = { preamble = 20 }          # rest from [defaults]
[[case.step]]
send = [{ reset = {}, repeat = 5 }, { verify = { cv = 1, value = "@cv1" }, repeat = 5 }, { reset = {}, repeat = 7 }, { idle = {}, repeat = 2 }]
expect = { service = true, ack = true, cv_read = [{ cv = 1, value = "@cv1", exists = true }] }
```

- Packets: `idle`, `reset`, `verify`, `verify_bit`, `write`, and `raw` for any bytes including the checksum. An entry can have its own `timing`. Times are rounded to 2 µs.
- `"@cv1"` is the value of CV 1 in `bench.toml`, `"~cv1"` a wrong one.
- Expectations: `service`, `ack`, `cv_read`. That all packets arrive unchanged and none is rejected is always checked.
- New packet types are functions in `auto/dcc.py`, new expectations functions in `auto/checks.py`.

### Release

1. Set the version, build with `scripts/build-all.sh`, flash and test each program: `hwtest/auto/run.py --release --program vehicle`, then `accessory`. If all cases pass, the protocols are copied to `hwtest/protocols/<version>/`.
2. Commit them, then push the tag `v<version>`. The workflow [release.yml](../.github/workflows/release.yml) builds the package with libraries, documentation, test programs and protocols, and makes a draft release.
3. Attach the two files `build/libDCC-<version>-rawdata-<program>.zip` to the draft and publish it.

`scripts/make-release.py` builds the package locally. It refuses if a protocol is missing, is not PASS, comes from the simulation or belongs to another version or firmware.
