"""Recorded signals of the scope, and what can be read from them.

Layout of a sample as in the MSO2000: bits 0..15 = D0..D15, bits 16..19 =
logic state of CH1..CH4. Meaning of the channels: see hwtest/diag.h."""
import numpy as np

CAP, TMR, PKT, ERR, PROC, SERVICE, START, STROBE = range(8)
DATA = 8                                # D8..D15: trace bus
DCC, RAILCOM, ACK, MOTOR = 16, 17, 18, 19

EV_STATUS, EV_PACKET, EV_RESET, EV_SERVICE, EV_CV_READ, EV_CV_WRITE = 2, 0x10, 0x11, 0x12, 0x13, 0x14


class Capture:
    def __init__(self, samples, dt_us):
        self.samples = np.asarray(samples, dtype=np.uint32)
        self.dt = float(dt_us)
        self.zero = 0.0                 # time 0 of all results: first DCC edge
        dcc = self.edges(DCC)
        if len(dcc):
            self.zero = float(dcc[0])

    def save(self, path):
        np.savez_compressed(path, samples=self.samples, dt_us=self.dt)

    @classmethod
    def load(cls, path):
        with np.load(path) as f:
            return cls(f["samples"], float(f["dt_us"]))

    def _changes(self, bit):
        level = (self.samples >> np.uint32(bit) & 1).astype(np.int8)
        return level, np.flatnonzero(np.diff(level)) + 1

    def edges(self, bit):
        return self._changes(bit)[1] * self.dt - self.zero

    def rising(self, bit):
        level, at = self._changes(bit)
        return at[level[at] == 1] * self.dt - self.zero

    def pulses(self, bit):
        """(start, length) of all complete high pulses."""
        level, at = self._changes(bit)
        if len(at) and level[at[0]] == 0:
            at = at[1:]
        return [(a * self.dt - self.zero, (b - a) * self.dt) for a, b in zip(at[0::2], at[1::2])]

    def events(self):
        """Trace bus: list of (time, event number, bytes)."""
        level, at = self._changes(STROBE)
        out = []
        for i in at[level[at] == 1]:
            s = int(self.samples[i])
            value = s >> DATA & 0xFF
            if s >> START & 1:
                out.append((i * self.dt - self.zero, value, bytearray()))
            elif out:
                out[-1][2].append(value)
        return [(t, n, bytes(d)) for t, n, d in out]
