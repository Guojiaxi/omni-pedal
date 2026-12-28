#!/usr/bin/env python3
"""Compares the sound the PC and the emulated Arm chip made from the same riff.

usage: compare.py <pc samples> <arm samples without fusing> <arm samples>

Arm can fuse a multiply and an add into one rounding, which this PC build does
not. Without fusing, every sample must be identical. With it, as on the pedal,
the difference was -96 dBFS when this test was written, and all of it came from
fusing. LIMIT_DBFS leaves some room for new Effects.
"""
import array
import math
import sys

LIMIT_DBFS = -80.0


def read(path):
    samples = array.array("f")
    with open(path, "rb") as file:
        samples.frombytes(file.read())
    return samples


def main():
    pc, exact, arm = (read(path) for path in sys.argv[1:4])
    if not len(pc) == len(exact) == len(arm) or not pc:
        sys.exit(f"the PC made {len(pc)} samples, and Arm {len(exact)} and {len(arm)}")
    if max(map(abs, pc)) < 0.05:
        sys.exit("the sound is almost silent, so comparing it proves nothing")
    if pc.tobytes() != exact.tobytes():
        first = next(i for i, (a, b) in enumerate(zip(pc, exact)) if a != b)
        sys.exit(f"sound: without fusing, Arm differs from the PC from sample {first}")
    worst = max(abs(a - b) for a, b in zip(pc, arm))
    level = 20.0 * math.log10(worst) if worst > 0 else -math.inf
    print(f"sound: {len(pc) / 48000:.0f} s identical without fusing, within {level:.0f} dBFS with it")
    if not level < LIMIT_DBFS:
        sys.exit(f"sound: that is over {LIMIT_DBFS:.0f} dBFS")


if __name__ == "__main__":
    main()
