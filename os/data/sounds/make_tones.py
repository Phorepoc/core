# Copyright The Phorepoc Authors
# SPDX-License-Identifier: EPL-2.0 OR GPL-2.0-or-later
"""make_tones.py -- compute the ringing and alert tones (16-bit mono PCM). The output is the same on every run.

    python3 make_tones.py [outdir]
"""
import math
import os
import struct
import sys
import wave

RATE = 22050
PEAK = 0.7          # of full scale; the profile's volume setting does the rest

NOTE = {n: i for i, n in enumerate("C C# D D# E F F# G G# A A# B".split())}


def hz(name):
    """'A4' -> 440.0"""
    return 440.0 * 2 ** ((NOTE[name[:-1]] - 9) / 12 + int(name[-1]) - 4)


def strike(freq, seconds, partials, decay, attack=0.002):
    """one struck note: partials = (frequency ratio, level, decay factor)"""
    out = []
    for i in range(int(seconds * RATE)):
        t = i / RATE
        v = sum(a * math.exp(-t * decay * k) * math.sin(2 * math.pi * freq * r * t) for r, a, k in partials)
        # soft start, and no click where the note is cut off
        out.append(v * min(1.0, t / attack) * min(1.0, (seconds - t) / 0.01))
    return out


WOOD = ((1.0, 1.0, 1.0), (3.93, 0.28, 3.0), (9.2, 0.08, 7.0))       # a bar of wood
GLASS = ((1.0, 1.0, 1.0), (2.0, 0.35, 1.4), (3.01, 0.15, 2.2), (5.4, 0.05, 4.0))


def mix(length, notes):
    """notes = (start second, samples, level)"""
    buf = [0.0] * int(length * RATE)
    for start, samples, level in notes:
        o = int(start * RATE)
        for i, v in enumerate(samples):
            if o + i < len(buf):
                buf[o + i] += v * level
    return buf


def marimba():
    """the default ringing tone: two bars of eighths, the second an answer to the first, then a rest"""
    beat = 0.17
    line = "A5 . E5 A5 . C#6 . B5 . . E5 . F#5 . A5 . | A5 . E5 A5 . C#6 . E6 . . D6 . C#6 . A5 .".split()
    bass = "A3 . . . . . A3 . D4 . . . D4 . E4 . | F#3 . . . . . F#3 . D4 . . . E4 . A3 .".split()
    notes = []
    for part, level, decay in ((line, 1.0, 9.0), (bass, 0.7, 6.0)):
        steps = [n for n in part if n != "|"]
        notes += [(i * beat, strike(hz(n), 0.6, WOOD, decay), level) for i, n in enumerate(steps) if n != "."]
    return mix(32 * beat + 0.7, notes)


def bell():
    """a telephone with two gongs and a clapper: ring, pause"""
    notes = []
    for i in range(36):
        notes.append((i * 0.048, strike(1180.0 if i % 2 else 1480.0, 0.45, ((1.0, 1.0, 1.0), (2.76, 0.4, 1.6), (5.4, 0.15, 2.5)), 9.0), 1.0))
    return mix(3.6, notes)


def message():
    return mix(1.1, [(0.0, strike(hz("E6"), 0.5, GLASS, 8.0), 0.9), (0.14, strike(hz("B6"), 0.9, GLASS, 6.0), 1.0)])


def email():
    return mix(1.3, [(0.0, strike(hz("C#6"), 0.5, GLASS, 8.0), 1.0), (0.13, strike(hz("A5"), 0.5, GLASS, 8.0), 0.9),
                     (0.26, strike(hz("E6"), 1.0, GLASS, 6.0), 1.0)])


def chat():
    return mix(0.45, [(0.0, strike(hz("A6"), 0.12, WOOD, 22.0), 0.8), (0.08, strike(hz("D7"), 0.35, WOOD, 18.0), 1.0)])


def beep():
    n = int(0.25 * RATE)
    return [math.sin(2 * math.pi * 1000 * i / RATE) * min(1.0, i / 110, (n - i) / 110) for i in range(n)]


TONES = {"marimba": marimba, "bell": bell, "message": message, "email": email, "chat": chat, "beep": beep}


def main():
    out = sys.argv[1] if len(sys.argv) > 1 else os.path.dirname(os.path.abspath(__file__))
    for name, make in TONES.items():
        s = make()
        k = PEAK * 32767 / max(abs(v) for v in s)
        with wave.open(os.path.join(out, name + ".wav"), "wb") as fh:
            fh.setnchannels(1)
            fh.setsampwidth(2)
            fh.setframerate(RATE)
            fh.writeframes(struct.pack("<%dh" % len(s), *(round(v * k) for v in s)))
        print("%s.wav %.2f s" % (name, len(s) / RATE))


if __name__ == "__main__":
    main()
