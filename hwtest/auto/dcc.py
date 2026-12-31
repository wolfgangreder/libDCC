"""DCC packets, their signal for the generator, and decoding of a measured signal.

Times are in microseconds."""
from dataclasses import dataclass

POINTS = 125000             # whole generator memory used per signal ...
POINT_US = 2                # ... at 2 us per point: exactly 250 ms
LEAD_US = 200               # high level before the first edge


@dataclass
class Packet:
    data: bytes             # with checksum
    label: str
    group: int              # number of the "send" entry it comes from
    end: float = 0          # last edge of the packet end bit, from the first edge


def with_checksum(data):
    x = 0
    for b in data:
        x ^= b
    return bytes(data) + bytes([x])


# ---- Packet types: name in the test case -> function(value) -> bytes, label ----
# A new type needs only one more function here.

def idle(_):
    return with_checksum([0xFF, 0x00]), "idle"


def reset(_):
    return with_checksum([0x00, 0x00]), "reset"


def _service(kind, cv, data):
    return with_checksum([0x70 | kind | (cv - 1) >> 8, (cv - 1) & 0xFF, data])


def verify(v):
    return _service(0x04, v["cv"], v["value"]), f"verify CV {v['cv']} = {v['value']}"


def verify_bit(v):
    data = 0xE0 | v["state"] << 3 | v["bit"]
    return _service(0x08, v["cv"], data), f"verify CV {v['cv']} bit {v['bit']} = {v['state']}"


def write(v):
    return _service(0x0C, v["cv"], v["value"]), f"write CV {v['cv']} = {v['value']}"


def raw(v):                 # all bytes as given, the checksum too
    return bytes(v), "raw"


TYPES = {f.__name__: f for f in (idle, reset, verify, verify_bit, write, raw)}


# ---- Signal ----

class Signal:
    """Half-bits of a list of packets. The first half-bit is low."""

    def __init__(self):
        self.halves = []
        self.packets = []

    def bit(self, one, timing):
        self.halves += [timing["one" if one else "zero"]] * 2

    def packet(self, data, label, group, timing):
        for _ in range(timing["preamble"]):
            self.bit(1, timing)
        for byte in data:
            self.bit(0, timing)
            for i in range(7, -1, -1):
                self.bit(byte >> i & 1, timing)
        self.bit(1, timing)
        self.packets.append(Packet(data, label, group, sum(self.halves)))

    def finish(self, timing):
        """The last packet needs a following edge."""
        for _ in range(4):
            self.bit(1, timing)

    def edges(self):
        """Times of all edges. The level after the last one stays high."""
        t, out = 0, [0]
        for h in self.halves[:-1]:
            t += h
            out.append(t)
        return out

    def points(self):
        """0 or 1 for each point of the generator memory."""
        import numpy as np
        edges = self.edges()
        if LEAD_US + edges[-1] + 1000 > POINTS * POINT_US:
            raise ValueError(f"signal too long: {edges[-1] / 1000:.0f} ms, at most 248 ms")
        out = np.ones(POINTS, dtype=np.uint8)
        at = [round((LEAD_US + e) / POINT_US) for e in edges]
        for start, stop in zip(at[0::2], at[1::2]):
            out[start:stop] = 0
        return out


def build(items, timing):
    """items: list of (type, value, repeat, own timing)."""
    signal = Signal()
    for group, (name, value, repeat, own) in enumerate(items):
        data, label = TYPES[name](value)
        for _ in range(repeat):
            signal.packet(data, label, group, {**timing, **own})
    signal.finish(timing)
    return signal


def decode(edges):
    """Packets in a measured signal: list of (end time, bytes with checksum)."""
    kinds = []
    for a, b in zip(edges, edges[1:]):
        d = b - a
        kinds.append(1 if 52 <= d <= 64 else 0 if 90 <= d <= 10000 else None)
    out, i, ones = [], 0, 0
    while i < len(kinds):
        if kinds[i] == 1:
            ones += 1
            i += 1
            continue
        if kinds[i] is None or ones < 20:
            ones = 0
            i += 1
            continue
        data, ones = [], 0
        while kinds[i:i + 2] == [0, 0]:                 # start bit, 8 data bits
            bits = [kinds[i + 2 + 2 * n:i + 4 + 2 * n] for n in range(8)]
            if any(b not in ([0, 0], [1, 1]) for b in bits):
                break
            data.append(sum(b[0] << 7 - n for n, b in enumerate(bits)))
            i += 18
        if data and kinds[i:i + 2] == [1, 1]:           # packet end bit
            out.append((edges[i + 2], bytes(data)))
            i += 2
        else:
            i += 1
    return out
