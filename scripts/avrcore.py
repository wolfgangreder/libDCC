"""Small model of the AVR core with data sheet cycle counts.

Registers of the hardware are only memory; subclasses add behaviour through
read() and write(). Note that sbi, cbi, sbic and sbis access self.m directly."""


class Core:
    def __init__(self, flash):
        self.flash = flash + bytes(0x20000 - len(flash))
        self.m = bytearray(0x4100)      # registers at 0, I/O at 0x20
        self.pc = self.cycles = 0       # pc in words
        self.C = self.Z = self.N = self.V = self.H = self.T = self.I = 0

    # ---- helpers ----
    def word(self, a): return self.m[a] | self.m[a + 1] << 8
    def setword(self, a, v): self.m[a] = v & 255; self.m[a + 1] = v >> 8 & 255
    def op(self, pc): return self.flash[pc * 2] | self.flash[pc * 2 + 1] << 8

    def sreg(self):
        s = self.N ^ self.V
        return (self.C | self.Z << 1 | self.N << 2 | self.V << 3 | s << 4 | self.H << 5 |
                self.T << 6 | self.I << 7)

    def read(self, a):
        return self.sreg() if a == 0x5F else self.m[a]

    def write(self, a, v):
        if a == 0x5F:
            self.C, self.Z, self.N, self.V = v & 1, v >> 1 & 1, v >> 2 & 1, v >> 3 & 1
            self.H, self.T, self.I = v >> 5 & 1, v >> 6 & 1, v >> 7
        else:
            self.m[a] = v

    def push(self, v): sp = self.word(0x5D); self.m[sp] = v; self.setword(0x5D, sp - 1)
    def pop(self): sp = self.word(0x5D) + 1; self.setword(0x5D, sp); return self.m[sp]
    def call(self, to): self.push(self.pc & 255); self.push(self.pc >> 8); self.pc = to

    def add(self, a, b, c):
        r = a + b + c
        self.C, self.H = r >> 8, (a & 15) + (b & 15) + c >> 4
        r &= 255
        self.V, self.N, self.Z = (~(a ^ b) & (a ^ r)) >> 7 & 1, r >> 7, int(r == 0)
        return r

    def sub(self, a, b, c, keep=False):
        r = a - b - c
        self.C, self.H = int(r < 0), int((a & 15) - (b & 15) - c < 0)
        r &= 255
        self.V, self.N = ((a ^ b) & (a ^ r)) >> 7 & 1, r >> 7
        self.Z = int(r == 0) & (self.Z if keep else 1)
        return r

    def logic(self, r): self.V, self.N, self.Z = 0, r >> 7, int(r == 0); return r

    def skip(self):
        o = self.op(self.pc)
        two = (o & 0xFE0C) == 0x940C or (o & 0xFC0F) == 0x9000
        self.pc += 2 if two else 1
        self.cycles += 2 if two else 1

    # ---- one instruction ----
    def step(self):
        m, o = self.m, self.op(self.pc)
        self.pc += 1
        self.cycles += 1
        d, r = o >> 4 & 31, (o >> 5 & 16) | o & 15
        h, k = 16 + (o >> 4 & 15), (o >> 4 & 0xF0) | o & 15
        top, six = o >> 12, o >> 10

        if o == 0: pass
        elif o >> 8 == 0x01:                                    # movw
            m[(o >> 4 & 15) * 2:(o >> 4 & 15) * 2 + 2] = m[(o & 15) * 2:(o & 15) * 2 + 2]
        elif six == 0x01: self.sub(m[d], m[r], self.C, True)    # cpc
        elif six == 0x02: m[d] = self.sub(m[d], m[r], self.C, True)
        elif six == 0x03: m[d] = self.add(m[d], m[r], 0)
        elif six == 0x04:                                       # cpse
            if m[d] == m[r]: self.skip()
        elif six == 0x05: self.sub(m[d], m[r], 0)
        elif six == 0x06: m[d] = self.sub(m[d], m[r], 0)
        elif six == 0x07: m[d] = self.add(m[d], m[r], self.C)
        elif six == 0x08: m[d] = self.logic(m[d] & m[r])
        elif six == 0x09: m[d] = self.logic(m[d] ^ m[r])
        elif six == 0x0A: m[d] = self.logic(m[d] | m[r])
        elif six == 0x0B: m[d] = m[r]
        elif top == 3: self.sub(m[h], k, 0)
        elif top == 4: m[h] = self.sub(m[h], k, self.C, True)
        elif top == 5: m[h] = self.sub(m[h], k, 0)
        elif top == 6: m[h] = self.logic(m[h] | k)
        elif top == 7: m[h] = self.logic(m[h] & k)
        elif top == 14: m[h] = k
        elif top in (8, 10):                                    # ldd, std
            a = self.word(28 if o & 8 else 30) + (o & 7 | o >> 7 & 0x18 | o >> 8 & 0x20)
            self.cycles += 1
            if o & 0x200: self.write(a, m[d])
            else: m[d] = self.read(a)
        elif o >> 9 in (0x48, 0x49): self.move(o, d)
        elif o >> 9 == 0x4A: self.single(o, d)
        elif o >> 9 == 0x4B:                                    # adiw, sbiw
            if o >> 8 == 0x96 or o >> 8 == 0x97:
                a, n = 24 + (o >> 4 & 3) * 2, o & 15 | o >> 2 & 0x30
                v = self.word(a)
                w = (v - n if o & 0x100 else v + n) & 0xFFFF
                self.C = int(v < n) if o & 0x100 else int(v + n > 0xFFFF)
                self.V = ((v & ~w) if o & 0x100 else (~v & w)) >> 15 & 1
                self.N, self.Z = w >> 15, int(w == 0)
                self.setword(a, w)
                self.cycles += 1
        elif o >> 8 in (0x98, 0x99, 0x9A, 0x9B):                # cbi, sbic, sbi, sbis
            a, bit = 0x20 + (o >> 3 & 31), 1 << (o & 7)
            kind = o >> 8 & 3
            if kind & 1:
                if bool(m[a] & bit) == (kind == 3): self.skip()
            else:
                m[a] = m[a] | bit if kind else m[a] & ~bit
                self.cycles += 1
        elif six == 0x27:                                       # mul
            v = m[d] * m[r]
            self.setword(0, v)
            self.C, self.Z = v >> 15, int(v == 0)
            self.cycles += 1
        elif top == 11:
            a = 0x20 + (o & 15 | o >> 5 & 0x30)
            if o & 0x800: self.write(a, m[d])
            else: m[d] = self.read(a)
        elif top in (12, 13):                                   # rjmp, rcall
            k = o & 0xFFF
            to = self.pc + (k - 4096 if k & 2048 else k)
            self.cycles += 1
            if top == 13: self.call(to); self.cycles += 1
            else: self.pc = to
        elif o >> 11 == 0x1E:                                   # brbs, brbc
            k = o >> 3 & 127
            if (self.sreg() >> (o & 7) & 1) != (o >> 10 & 1):
                self.pc += k - 128 if k & 64 else k
                self.cycles += 1
        elif o >> 10 == 0x3E:                                   # bld, bst
            if o & 0x200: self.T = m[d] >> (o & 7) & 1
            else: m[d] = m[d] & ~(1 << (o & 7)) | self.T << (o & 7)
        elif o >> 10 == 0x3F:                                   # sbrc, sbrs
            if (m[d] >> (o & 7) & 1) == (o >> 9 & 1): self.skip()
        else: raise SystemExit(f"opcode {o:04x} at {self.pc * 2 - 2:#x} unknown")

    def move(self, o, d):
        m, mode, store = self.m, o & 15, o >> 9 & 1
        self.cycles += 1
        if mode == 15:
            if store: self.push(m[d])
            else: m[d] = self.pop()
            return
        if mode == 0:
            a = self.op(self.pc)
            self.pc += 1
        elif not store and mode in (4, 5, 6, 7):                # lpm, elpm
            a = self.word(30)
            m[d] = self.flash[a]
            if mode & 1: self.setword(30, a + 1)
            self.cycles += 1
            return
        else:
            p = {0: 30, 2: 28, 3: 26}[mode >> 2]
            a = self.word(p)
            if mode & 3 == 1: self.setword(p, a + 1)
            if mode & 3 == 2: a -= 1; self.setword(p, a)
        if store: self.write(a, m[d])
        else: m[d] = self.read(a)

    def single(self, o, d):
        m, f = self.m, o & 15
        if f == 0: m[d] = self.logic(m[d] ^ 255); self.C = 1
        elif f == 1: m[d] = self.sub(0, m[d], 0)
        elif f == 2: m[d] = m[d] >> 4 | m[d] << 4 & 0xF0
        elif f == 3: v = m[d]; m[d] = self.logic(v + 1 & 255); self.V = int(v == 127)
        elif f == 10: v = m[d]; m[d] = self.logic(v - 1 & 255); self.V = int(v == 128)
        elif f in (5, 6, 7):
            v = m[d]
            high = {5: v & 128, 6: 0, 7: self.C << 7}[f]
            m[d] = self.logic(v >> 1 | high)
            self.C = v & 1
            self.V = self.N ^ self.C
        elif f == 8 and o >> 8 == 0x94:                         # flags
            self.write(0x5F, self.sreg() & ~(1 << (o >> 4 & 7)) if o & 0x80
                       else self.sreg() | 1 << (o >> 4 & 7))
        elif o == 0x9508: hi = self.pop(); self.pc = hi << 8 | self.pop(); self.cycles += 3
        elif o == 0x9509: self.call(self.word(30)); self.cycles += 2
        elif o == 0x9409: self.pc = self.word(30); self.cycles += 1
        elif f in (12, 13): self.pc = self.op(self.pc); self.cycles += 2
        elif f in (14, 15): to = self.op(self.pc); self.pc += 1; self.call(to); self.cycles += 3
        else: raise SystemExit(f"opcode {o:04x} at {self.pc * 2 - 2:#x} unknown")
