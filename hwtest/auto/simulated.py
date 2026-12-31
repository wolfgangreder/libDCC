"""Simulated test setup: the finished firmware in the AVR core model, behind
generator and scope that understand the commands of instruments.py.

For developing test cases without hardware. It proves nothing about the real
instruments or the real chip."""
import pathlib
import sys

import numpy as np

ROOT = pathlib.Path(__file__).resolve().parents[2]
sys.path.insert(0, str(ROOT / "scripts"))
from avrcore import Core                                            # noqa: E402

US = 16                                 # cycles
MS = 16000
DT_US = 0.4
BEFORE_MS, AFTER_MS = 40, 360

# I/O registers of the ATmega8535 as memory addresses
UDR, UCSRA, PIND, PORTD, PORTC, PORTB, PORTA = 0x2C, 0x2B, 0x30, 0x32, 0x35, 0x38, 0x3B
EECR, EEDR, EEAR = 0x3C, 0x3D, 0x3E
ICR1, OCR1A, TCNT1, TCCR1B, TCCR0 = 0x46, 0x4A, 0x4C, 0x4E, 0x53
TIFR, TIMSK, GIFR, GICR, SREG = 0x58, 0x59, 0x5A, 0x5B, 0x5F


def read_hex(path):
    flash = bytearray(b"\xff" * 0x2000)
    for line in pathlib.Path(path).read_text().split():
        b = bytes.fromhex(line[1:])
        if b[3] == 0:
            a = b[1] << 8 | b[2]
            flash[a:a + b[0]] = b[4:4 + b[0]]
    return bytes(flash)


class Chip(Core):
    """ATmega8535 with timers 0 and 1, input capture, INT0, UART and EEPROM."""

    def __init__(self, flash):
        super().__init__(flash)
        self.eeprom = bytearray(b"\xff" * 512)
        self.eeprom_ready = None
        self.tifr = self.gifr = self.tcnt_high = 0
        self.timer0 = self.timer1 = self.compare = None
        self.uart_free = 0
        self.level = 1
        self.m[PIND] = 0xFF
        self.setword(0x5D, 0x25F)
        self.track = []                 # future edges, in cycles
        self.log = []                   # (cycle, sample)
        self.uart = []                  # (cycle, level)
        self.shown = None

    def count(self):
        return (self.cycles - self.timer1) // 8 & 0xFFFF if self.timer1 is not None else 0

    def read(self, a):
        if a == TIFR: return self.tifr
        if a == GIFR: return self.gifr
        if a == TCNT1:
            v = self.count()
            self.tcnt_high = v >> 8
            return v & 255
        if a == TCNT1 + 1: return self.tcnt_high
        return super().read(a)

    def write(self, a, v):
        if a == TIFR: self.tifr &= ~v; return
        if a == GIFR: self.gifr &= ~v; return
        super().write(a, v)
        if a == UDR:
            t = max(self.cycles, self.uart_free)
            self.uart_free = t + 40 * US
            for i, bit in enumerate([0] + [v >> n & 1 for n in range(8)] + [1]):
                self.uart.append((t + i * 4 * US, bit))
        elif a == TCCR1B and v & 7 and self.timer1 is None: self.timer1 = self.cycles
        elif a == TCCR0 and v & 7: self.timer0 = self.cycles + MS
        elif a == OCR1A and self.timer1 is not None:
            self.compare = self.cycles + ((self.word(OCR1A) - self.count() & 0xFFFF) or 65536) * 8

    def single(self, o, d):
        if o == 0x9518:                                             # reti
            hi = self.pop()
            self.pc = hi << 8 | self.pop()
            self.I = 1
            self.cycles += 3
        else:
            super().single(o, d)

    def interrupt(self, vector):
        self.call(self.pc)
        self.pc = vector
        self.I = 0
        self.cycles += 4

    def hardware(self):
        m, now = self.m, self.cycles
        m[UCSRA] = 0x22 if self.uart_free - now < 40 * US else 0x02
        e = m[EECR]
        if e:
            a = self.word(EEAR) & 511
            if e & 1:
                m[EEDR] = self.eeprom[a]
                m[EECR] = e = e & ~1
            if e & 2 and self.eeprom_ready is None:
                self.eeprom[a] = m[EEDR]
                self.eeprom_ready = now + 136000                    # 8.5 ms
            if self.eeprom_ready and now >= self.eeprom_ready:
                m[EECR] &= ~6
                self.eeprom_ready = None
        if self.timer0 and now >= self.timer0:
            self.tifr |= 0x02
            self.timer0 += MS
        if self.compare and now >= self.compare:
            self.tifr |= 0x10
            self.compare += 65536 * 8
        if self.track and now >= self.track[-1]:
            self.track.pop()
            self.level ^= 1
            m[PIND] = m[PIND] & ~0x44 | (0x44 if self.level else 0)
            if self.timer1 is not None and bool(m[TCCR1B] & 0x40) == bool(self.level):
                self.tifr |= 0x20
                self.setword(ICR1, self.count())
            if m[GICR] & 0x40: self.gifr |= 0x40
        if self.I:
            due = self.tifr & m[TIMSK]
            if self.gifr & m[GICR] & 0x40: self.gifr &= ~0x40; self.interrupt(1)
            elif due & 0x20: self.tifr &= ~0x20; self.interrupt(5)
            elif due & 0x10: self.tifr &= ~0x10; self.interrupt(6)

    def state(self):
        return self.pc, self.sreg(), self.tifr, self.gifr, bytes(self.m[:0x260])

    def next_event(self, until):
        """Before this time the hardware changes nothing by itself."""
        times = [until, self.track[-1] if self.track else until]
        times += [t for t in (self.timer0, self.compare, self.eeprom_ready) if t]
        if self.uart_free > self.cycles - 40 * US:
            times.append(self.cycles)
        return min(times)

    def run(self, until):
        """A loop that returns to exactly the same state repeats itself until
        the next event of the hardware, so whole passes are skipped."""
        m = self.m
        steps, anchor, begin, event = 0, None, 0, 0
        while self.cycles < until:
            self.step()
            self.pc &= 0xFFF                    # relative jumps wrap around in 8 KB
            self.hardware()
            steps += 1
            if self.cycles >= event:            # start again after each event
                event, steps, anchor = self.next_event(until), 0, None
            elif steps == 300:
                anchor, begin = self.state(), self.cycles
            elif anchor and self.pc == anchor[0]:
                if self.state() == anchor:
                    length = self.cycles - begin
                    self.cycles += max(0, (event - self.cycles - 1) // length) * length
                    anchor = None
                elif steps > 1000:
                    anchor = None
            now = m[PORTA] | m[PORTC] << 8 | self.level << 16 | (m[PORTD] & 0x10) << 14
            if now != self.shown:
                self.shown = now
                self.log.append((self.cycles, now))


class World:
    """What generator and scope share: the wires."""

    def __init__(self, firmware, fault=None):
        self.fault = fault
        self.points = None
        self.armed = False
        self.samples = None
        self.chip = Chip(read_hex(firmware))
        self.chip.run(20 * MS)
        while self.chip.m[PORTD] & 0x20 == 0:                       # LED: started
            self.chip.run(self.chip.cycles + MS)

    def trigger(self, period_us):
        from dcc import POINTS
        c = self.chip
        begin = c.cycles + BEFORE_MS * MS
        at = np.flatnonzero(np.diff(self.points.astype(int))) + 1
        first = at[0] * period_us / POINTS if len(at) else 0
        edges = [int(begin + (x * period_us / POINTS - first) * US) for x in at]
        if self.fault == "loose_wire": edges = []
        c.track = edges[::-1]
        c.log, c.uart, c.shown = [], [], None
        start = c.cycles
        c.run(begin + AFTER_MS * MS)
        if edges:
            self.samples = self.record(start) if self.armed else None
            self.armed = False

    def record(self, start):
        n = int((BEFORE_MS + AFTER_MS) * 1000 / DT_US)
        def lane(log, first):
            out = np.empty(n, dtype=np.uint32)
            at = [min(n, max(0, -int(-(c - start) // (DT_US * US)))) for c, _ in log] + [n]
            out[:at[0]] = first
            for (_, value), a, b in zip(log, at, at[1:]):
                out[a:b] = value
            return out
        s = lane(self.chip.log, self.chip.log[0][1]) | lane(self.chip.uart, 1) << np.uint32(17)
        if self.fault == "no_ack": s &= ~np.uint32(1 << 18)
        if self.fault == "bus_bit": s |= np.uint32(1 << 9)
        if self.fault == "dead": s &= np.uint32(1 << 16)
        if self.fault == "err": s[n // 4:n // 4 + 100] |= np.uint32(1 << 3)
        return s


class Port:
    """Transport like UsbTmc; unknown commands are an error."""

    def __init__(self, world):
        self.world = world
        self.out = b""

    def write(self, data):
        text = data[:60].split(b"\n")[0].decode("latin-1")
        name, _, argument = text.partition(" ")
        self.message(name.rstrip(), argument, data)

    def read(self, size):
        part, self.out = self.out[:size], self.out[size:]
        return part

    def close(self): pass


class FakeAfg(Port):
    ANSWERS = {"*IDN?": b"TEKTRONIX,AFG3021B,SIM,0\n", "*OPC?": b"1\n", "SYSTem:ERRor?": b'0,"No error"\n'}
    COMMANDS = {"*CLS", "*RST", "OUTPut1:STATe", "OUTPut1:IMPedance", "TRACe:DEFine",
                "SOURce1:VOLTage:LEVel:IMMediate:HIGH", "SOURce1:VOLTage:LEVel:IMMediate:LOW",
                "SOURce1:FUNCtion:SHAPe", "SOURce1:BURSt:MODE", "SOURce1:BURSt:NCYCles",
                "SOURce1:BURSt:STATe", "TRIGger:SEQuence:SOURce"}
    period_us = 0

    def message(self, name, argument, data):
        if name in self.ANSWERS: self.out = self.ANSWERS[name]
        elif name == "TRACe:DATA":
            start = data.index(b"#")
            digits = int(data[start + 1:start + 2])
            body = data[start + 2 + digits:start + 2 + digits + int(data[start + 2:start + 2 + digits])]
            self.world.points = np.frombuffer(body, dtype=">u2") > 8191
        elif name == "SOURce1:FREQuency:FIXed": self.period_us = 1e6 / float(argument.removesuffix("Hz"))
        elif name == "*TRG": self.world.trigger(self.period_us)
        elif name not in self.COMMANDS: raise ValueError(f"generator: unknown command {name}")


class FakeMso(Port):
    COMMANDS = {"*CLS", "HEADer", "ACQuire:MODe", "ACQuire:STOPAfter", "HORizontal:RECOrdlength",
                "HORizontal:SCAle", "HORizontal:DELay:MODe", "HORizontal:POSition", "TRIGger:A:TYPe",
                "TRIGger:A:EDGE:SOUrce", "TRIGger:A:EDGE:SLOpe", "TRIGger:A:MODe", "DATa:SOUrce",
                "DATa:RESOlution", "DATa:ENCdg", "DATa:WIDth", "DATa:STARt", "DATa:STOP"}

    def message(self, name, argument, data):
        w = self.world
        if name == "ACQuire:STATE": w.armed = argument == "RUN"
        elif name == "CURVe?":
            body = w.samples.astype(">u4").tobytes()
            self.out = b"#7%07d" % len(body) + body + b"\n"
        elif name.endswith("?"):
            self.out = {"*IDN?": "TEKTRONIX,MSO2014,SIM,0", "*OPC?": "1", "*ESR?": "0",
                        "TRIGger:STATE?": "READY" if w.armed else "SAVE",
                        "ACQuire:STATE?": str(int(w.armed)),
                        "WFMOutpre:XINcr?": f"{DT_US}E-6"}[name].encode() + b"\n"
        elif name not in self.COMMANDS and not name.startswith(("CH", "SELect:", "TRIGger:A:LEVel:")):
            raise ValueError(f"scope: unknown command {name}")


def bench(config, firmware, fault=None):
    from instruments import Bench
    world = World(firmware, fault)
    ports = {config["afg"]: FakeAfg(world), config["mso"]: FakeMso(world)}
    b = Bench.__new__(Bench)
    b.simulated = True
    Bench.__init__(b, config, ports.__getitem__)
    return b
