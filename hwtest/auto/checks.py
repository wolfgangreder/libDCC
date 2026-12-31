"""Comparison of a recorded step with its expected behaviour.

setup_checks() decides whether the test setup works: a failure there is an
ERROR, not a fault of the decoder. EXPECT holds one function per name that may
appear in "expect" of a test case; a new kind of check is one more function."""
from dataclasses import dataclass

import capture as cap

ACK_MS = (5.0, 7.0)                     # RCN-216
ACK_WINDOW_MS = 50                      # for reading, from the second command
EDGE_US = 1.0                           # allowed deviation of the sent signal
STATUS_MS, STATUS_TOLERANCE = 250, 0.005


@dataclass
class Check:
    name: str
    ok: bool
    expected: str
    measured: str


@dataclass
class Step:
    title: str
    signal: object                      # dcc.Signal
    expect: dict
    capture: object
    flash_crc: int                      # of the firmware file

    def __post_init__(self):
        self.events = self.capture.events()

    def named(self, number):
        return [e for e in self.events if e[1] == number]


def _hex(data):
    return data.hex(" ").upper()


def setup_checks(s):
    """Stops at the first problem, because the rest would only be confusing."""
    want = s.signal.edges()
    got = s.capture.edges(cap.DCC)
    yield Check("DCC signal on CH1: edges", len(got) == len(want), str(len(want)), str(len(got)))
    if len(got) != len(want):
        return
    worst = max(abs((got[i + 1] - got[i]) - (want[i + 1] - want[i])) for i in range(len(want) - 1))
    yield Check("DCC signal on CH1: half-bits", worst <= EDGE_US,
                f"within {EDGE_US:.1f} µs", f"largest deviation {worst:.2f} µs")

    status = [e for e in s.named(cap.EV_STATUS) if len(e[2]) == 6]
    yield Check("program runs (status event)", bool(status), "at least 1", str(len(status)))
    if not status:
        return
    # A line of the trace bus that never changes, although the packets sent need it
    ones = zeros = 0
    for p in s.signal.packets:
        for b in p.data:
            ones, zeros = ones | b, zeros | ~b & 0xFF
    stuck = [f"D{cap.DATA + n}" for n in range(8)
             if ones & zeros & 1 << n and not len(s.capture.edges(cap.DATA + n))]
    yield Check("trace bus: lines that never change", not stuck, "none", ", ".join(stuck) or "none")
    if stuck:
        return
    crc = int.from_bytes(status[-1][2][4:6], "big")
    yield Check("firmware in the chip (flash CRC)", crc == s.flash_crc,
                f"{s.flash_crc:04X}", f"{crc:04X}")
    if len(status) > 1:
        ms = (status[1][0] - status[0][0]) / 1000
        yield Check("clock of the chip (status period)",
                    abs(ms / STATUS_MS - 1) <= STATUS_TOLERANCE,
                    f"{STATUS_MS} ms ±{STATUS_TOLERANCE:.1%}", f"{ms:.2f} ms")


def decoder_checks(s):
    want = [p.data for p in s.signal.packets]
    got = [e[2] for e in s.named(cap.EV_PACKET)]
    text = f"{len(got)} packets"
    if got != want:
        n = next((i for i, (a, b) in enumerate(zip(want, got)) if a != b), min(len(want), len(got)))
        text += f", first difference at packet {n + 1}: " + (_hex(got[n]) if n < len(got) else "none")
    yield Check("packets received unchanged", got == want, f"{len(want)} packets", text)

    accepted, errors = len(s.capture.rising(cap.PKT)), len(s.capture.rising(cap.ERR))
    yield Check("PKT pulses", accepted == len(want), str(len(want)), str(accepted))
    yield Check("ERR pulses", errors == 0, "0", str(errors))
    for name, value in s.expect.items():
        yield from EXPECT[name](s, value)


# ---- Expectations of test cases ----

def service(s, wanted):
    seen = [e[2] for e in s.named(cap.EV_SERVICE)]
    want = [b"\x01", b"\x00"] if wanted else []
    words = {b"\x01": "on", b"\x00": "off"}
    show = lambda l: ", ".join(words.get(e, "?") for e in l) or "never"
    yield Check("service mode", seen == want, show(want), show(seen))


def ack(s, wanted):
    pulses = s.capture.pulses(cap.ACK)
    yield Check("number of ACK pulses", len(pulses) == int(wanted), str(int(wanted)), str(len(pulses)))
    if not wanted or len(pulses) != 1:
        return
    start, length = pulses[0][0] / 1000, pulses[0][1] / 1000
    yield Check("ACK length", ACK_MS[0] <= length <= ACK_MS[1],
                f"{ACK_MS[0]:g}..{ACK_MS[1]:g} ms", f"{length:.2f} ms")
    commands = [p for p in s.signal.packets if p.label.startswith(("verify", "write"))]
    if len(commands) > 1:
        delay = start - commands[1].end / 1000
        yield Check("ACK start after the second command", 0 <= delay <= ACK_WINDOW_MS,
                    f"0..{ACK_WINDOW_MS} ms", f"{delay:.2f} ms")


def cv_read(s, wanted):
    """Calls of the hook cv_read, in this order. Without "value" it does not matter."""
    show = lambda cv, value, exists: f"CV {cv} = {value}" if exists else f"CV {cv} missing"
    got = [(int.from_bytes(d[:2], "big"), d[2], bool(d[3]))
           for _, _, d in s.named(cap.EV_CV_READ) if len(d) == 4]
    want = [(w["cv"], w.get("value"), w["exists"]) for w in wanted]
    ok = len(got) == len(want) and all(
        g[0] == w[0] and g[2] == w[2] and w[1] in (None, g[1]) for g, w in zip(got, want))
    yield Check("CV read by the library", ok,
                ", ".join(show(*w) for w in want) or "none", ", ".join(show(*g) for g in got) or "none")


EXPECT = {f.__name__: f for f in (service, ack, cv_read)}
