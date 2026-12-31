"""Remote control of AFG3000 and MSO2000 through the Linux driver usbtmc.

Commands follow the Tektronix programmer manuals (AFG3000 series; 077-0738-01
for MSO2000/MSO2000B)."""
import fcntl
import glob
import os
import struct
import time

import numpy as np

from capture import Capture
from dcc import POINTS, POINT_US

SET_TIMEOUT = 0x40045B0A                # USBTMC_IOCTL_SET_TIMEOUT, ms
CLEAR = 0x5B02                          # USBTMC_IOCTL_CLEAR


class SetupError(Exception):
    """The test setup does not work; says nothing about the decoder."""


class UsbTmc:
    def __init__(self, path, timeout_ms=20000):
        try:
            self.fd = os.open(path, os.O_RDWR)
            fcntl.ioctl(self.fd, SET_TIMEOUT, struct.pack("I", timeout_ms))
            fcntl.ioctl(self.fd, CLEAR)
        except OSError as e:
            raise SetupError(f"{path}: {e.strerror}") from e
        self.path = path

    def write(self, data):
        try:
            if os.write(self.fd, data) != len(data):
                raise SetupError(f"{self.path}: message not sent completely")
        except OSError as e:
            raise SetupError(f"{self.path}: {e.strerror} after {data[:40]!r}") from e

    def read(self, size):
        try:
            return os.read(self.fd, size)
        except OSError as e:
            raise SetupError(f"{self.path}: {e.strerror} while reading") from e

    def close(self):
        os.close(self.fd)


class Instrument:
    def __init__(self, port):
        self.port = port
        self.command("*CLS")
        self.id = self.query("*IDN?")

    def command(self, text):
        self.port.write(text.encode() + b"\n")

    def query(self, text):
        self.command(text)
        return self.port.read(4096).decode(errors="replace").strip()

    def query_block(self, text):
        """Answer in the form #<digits><length><data>"""
        self.command(text)
        data = self.port.read(1 << 20)
        if data[:1] != b"#":
            raise SetupError(f"{text}: unexpected answer {data[:20]!r}")
        head = 2 + int(data[1:2])
        size = int(data[2:head])
        parts, have = [data], len(data)
        while have < head + size:
            part = self.port.read(1 << 20)
            if not part:
                raise SetupError(f"{text}: data incomplete")
            parts.append(part)
            have += len(part)
        return b"".join(parts)[head:head + size]


class Afg(Instrument):
    """Generator: plays a signal once per trigger. Between signals the output
    stays at the first point, which is high."""

    def setup(self, low, high):
        for c in ("*RST", "OUTPut1:STATe OFF", "OUTPut1:IMPedance INFinity",
                  f"SOURce1:VOLTage:LEVel:IMMediate:HIGH {high}V",
                  f"SOURce1:VOLTage:LEVel:IMMediate:LOW {low}V",
                  f"TRACe:DEFine EMEMory,{POINTS}"):
            self.command(c)
        self.check()

    def load(self, points):
        data = (np.asarray(points).astype(">u2") * 16382).astype(">u2").tobytes()
        size = str(len(data))
        self.port.write(f"TRACe:DATA EMEMory,#{len(size)}{size}".encode() + data + b"\n")
        for c in ("SOURce1:FUNCtion:SHAPe EMEMory",
                  f"SOURce1:FREQuency:FIXed {1e6 / (POINTS * POINT_US):g}Hz",
                  "SOURce1:BURSt:MODE TRIGgered", "SOURce1:BURSt:NCYCles 1",
                  "TRIGger:SEQuence:SOURce EXTernal", "SOURce1:BURSt:STATe ON",
                  "OUTPut1:STATe ON"):
            self.command(c)
        self.query("*OPC?")
        self.check()

    def play(self):
        self.command("*TRG")

    def off(self):
        self.command("OUTPut1:STATe OFF")

    def check(self):
        error = self.query("SYSTem:ERRor?")
        if not error.lstrip("+").startswith("0"):
            raise SetupError(f"generator reports {error}")


class Mso(Instrument):
    """Scope: 400 ms with all 16 digital channels and the state of CH1..CH4."""

    def setup(self, threshold):
        commands = ["HEADer OFF", "ACQuire:STATE STOP", "ACQuire:MODe SAMple"]
        for n in range(1, 5):
            commands += [f"SELect:CH{n} ON", f"CH{n}:COUPling DC", f"CH{n}:SCAle 2.0",
                         f"CH{n}:POSition -2.0", f"TRIGger:A:LEVel:CH{n} {threshold}"]
        commands += [f"SELect:D{n} ON" for n in range(16)]
        commands += [f"TRIGger:A:LEVel:D{n} {threshold}" for n in (0, 8)]
        commands += ["HORizontal:RECOrdlength 1000000", "HORizontal:SCAle 40.0E-3",
                     "HORizontal:DELay:MODe OFF", "HORizontal:POSition 10",
                     "TRIGger:A:TYPe EDGe", "TRIGger:A:EDGE:SOUrce CH1",
                     "TRIGger:A:EDGE:SLOpe FALL", "TRIGger:A:MODe NORMal",
                     "ACQuire:STOPAfter SEQuence"]
        for c in commands:
            self.command(c)
        self.query("*OPC?")
        self.check()

    def check(self):
        if int(self.query("*ESR?")) & 0x3C:             # command, execution, device, query error
            raise SetupError(f"scope reports {self.query('ALLEv?')}")

    def _wait(self, question, wanted, seconds, message):
        end = time.monotonic() + seconds
        while self.query(question) not in wanted:
            if time.monotonic() > end:
                self.command("ACQuire:STATE STOP")
                raise SetupError(message)
            time.sleep(0.05)

    def arm(self):
        self.command("ACQuire:STATE RUN")
        self._wait("TRIGger:STATE?", ("READY", "REA"), 5, "scope does not get ready")

    def fetch(self):
        self._wait("ACQuire:STATE?", ("0",), 5,
                   "scope does not trigger: no DCC signal on CH1")
        for c in ("DATa:SOUrce D0", "DATa:RESOlution FULL", "DATa:ENCdg RPBinary",
                  "DATa:WIDth 4", "DATa:STARt 1", "DATa:STOP 10000000"):
            self.command(c)
        dt = float(self.query("WFMOutpre:XINcr?")) * 1e6
        data = self.query_block("CURVe?")
        self.check()
        return Capture(np.frombuffer(data, dtype=">u4"), dt)


class Bench:
    """Generator and scope together."""

    simulated = False

    def __init__(self, config, open_port=UsbTmc):
        self.afg = Afg(open_port(config["afg"]))
        self.mso = Mso(open_port(config["mso"]))
        for device, name in ((self.afg, "AFG3"), (self.mso, "MSO2")):
            if name not in device.id:
                raise SetupError(f"expected {name}..., found {device.id}")
        self.afg.setup(config["low"], config["high"])
        self.mso.setup(config["threshold"])

    def play(self, signal):
        self.afg.load(signal.points())
        time.sleep(0 if self.simulated else 0.1)
        self.mso.arm()
        self.afg.play()
        return self.mso.fetch()

    def close(self):
        self.afg.off()


def find():
    """Paths of the connected instruments by their name, for "auto"."""
    found = {}
    for path in sorted(glob.glob("/dev/usbtmc*")):
        port = UsbTmc(path)
        port.write(b"*IDN?\n")
        name = port.read(4096).decode(errors="replace")
        port.close()
        for key, text in (("afg", "AFG3"), ("mso", "MSO2")):
            if text in name:
                found[key] = path
    return found
