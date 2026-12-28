#!/usr/bin/env python3
"""Writes a synthetic plucked guitar riff: 48 kHz mono 16-bit, about 8 s.

usage: make_riff.py [out.wav]
"""
import array
import random
import sys
import wave

RATE = 48000
SECONDS = 8.0
PEAK_DBFS = -12.0

# (start in seconds, frequencies in Hz plucked together)
E2, G2, A2, B2, D3, E3, G3, B3 = 82.41, 98.00, 110.00, 123.47, 146.83, 164.81, 196.00, 246.94
RIFF = [
    (0.00, [E2]), (0.50, [E2]), (0.75, [G2]), (1.00, [A2]), (1.50, [E2]),
    (2.00, [E3]), (2.25, [D3]), (2.50, [B2]), (3.00, [A2]), (3.50, [G2]),
    (4.00, [E2]), (4.50, [E2]), (4.75, [G2]), (5.00, [A2]), (5.50, [D3]),
    (6.00, [E2, B2, E3, G3, B3]),
]


def pluck(buffer, start, hz, rng):
    """Karplus-Strong: a noise burst circulating in a low-passed delay line."""
    # The averaging filter adds half a sample to the period.
    period = max(2, round(RATE / hz - 0.5))
    line = [rng.uniform(-1.0, 1.0) for _ in range(period)]
    mean = sum(line) / period
    line = [x - mean for x in line]
    first = int(start * RATE)
    for n in range(first, len(buffer)):
        i = (n - first) % period
        buffer[n] += line[i]
        line[i] = 0.996 * 0.5 * (line[i] + line[(i + 1) % period])


def main():
    path = sys.argv[1] if len(sys.argv) > 1 else "riff.wav"
    rng = random.Random(1)
    mix = [0.0] * int(RATE * SECONDS)
    for index, (start, notes) in enumerate(RIFF):
        end = RIFF[index + 1][0] if index + 1 < len(RIFF) else SECONDS
        voice = [0.0] * int(end * RATE)
        for hz in notes:
            pluck(voice, start, hz, rng)
        # Mute the string just before the next pluck, without a click.
        fade = int(0.01 * RATE)
        for k in range(fade):
            voice[-1 - k] *= k / fade
        for n, x in enumerate(voice):
            mix[n] += x
    scale = 10.0 ** (PEAK_DBFS / 20.0) * 32767.0 / max(abs(x) for x in mix)
    samples = array.array("h", (round(x * scale) for x in mix))
    if sys.byteorder == "big":
        samples.byteswap()
    with wave.open(path, "wb") as out:
        out.setnchannels(1)
        out.setsampwidth(2)
        out.setframerate(RATE)
        out.writeframes(samples.tobytes())
    print(f"{path}: {SECONDS:.0f} s, peak {PEAK_DBFS:.0f} dBFS")


if __name__ == "__main__":
    main()
