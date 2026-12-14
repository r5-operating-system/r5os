#!/usr/bin/env python3
# SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
# SPDX-License-Identifier: MIT
"""Check the Godot G3 tone in what QEMU played (distro/godot/test/g3).

Usage: godot-g3-check-wav.py <wav> [<hz> [<seconds>]]

QEMU writes what the guest plays to <wav> with "-audiodev wav,id=snd0,
path=<wav>" and "-device intel-hda -device hda-duplex,audiodev=snd0".
The test plays a 440 Hz sine for 3 seconds. This finds the longest stretch
that is not silent, measures its pitch from the rising zero crossings of
the first channel (their count over the time from the first to the last),
and passes when the pitch is within 3 % of <hz> (440) and the stretch lasts
at least 2/3 of <seconds> (3). Prints one line,
"godot-g3: wav ok|FAIL ...", and exits 0 or 1. Python standard library only.
"""

import struct
import sys
import wave

WINDOW_SECONDS = 0.05  # loudness is judged per window
SILENT = 0.02  # peak below this (of full scale) is silence


def samples(path):
    with wave.open(path, "rb") as handle:
        rate = handle.getframerate()
        channels = handle.getnchannels()
        width = handle.getsampwidth()
        raw = handle.readframes(handle.getnframes())
    if width == 2:
        values = struct.unpack("<%dh" % (len(raw) // 2), raw)
        scale = 32768.0
    elif width == 1:
        values = [b - 128 for b in raw]
        scale = 128.0
    elif width == 4:
        values = struct.unpack("<%di" % (len(raw) // 4), raw)
        scale = 2147483648.0
    else:
        raise SystemExit("godot-g3: wav FAIL sample width %d" % width)
    first = [v / scale for v in values[::channels]]
    return rate, first


def main():
    if len(sys.argv) < 2:
        print(__doc__)
        return 2
    hz = float(sys.argv[2]) if len(sys.argv) > 2 else 440.0
    seconds = float(sys.argv[3]) if len(sys.argv) > 3 else 3.0
    rate, data = samples(sys.argv[1])
    window = max(1, int(rate * WINDOW_SECONDS))

    # The longest run of loud windows.
    best = (0, 0)
    start = None
    for index in range(0, len(data), window):
        loud = max((abs(v) for v in data[index:index + window]), default=0) >= SILENT
        if loud and start is None:
            start = index
        if (not loud or index + window >= len(data)) and start is not None:
            end = index + window if loud else index
            if end - start > best[1] - best[0]:
                best = (start, end)
            start = None
    length = (best[1] - best[0]) / rate
    if length <= 0:
        print("godot-g3: wav FAIL silent (%d Hz, %.1f s)" % (rate, len(data) / rate))
        return 1

    # The pitch from the first to the last rising zero crossing, so the
    # loudness windows at both ends do not count.
    part = data[best[0]:best[1]]
    rising = [i for i, (a, b) in enumerate(zip(part, part[1:])) if a < 0 <= b]
    if len(rising) < 2:
        print("godot-g3: wav FAIL no tone (%d Hz, %.2f s)" % (rate, length))
        return 1
    pitch = (len(rising) - 1) * rate / (rising[-1] - rising[0])
    peak = max(abs(v) for v in part)
    ok = abs(pitch - hz) <= hz * 0.03 and length >= seconds * 2 / 3
    print("godot-g3: wav %s pitch %.1f Hz, %.2f s, peak %.2f, file %d Hz" % (
        "ok" if ok else "FAIL", pitch, length, peak, rate))
    return 0 if ok else 1


if __name__ == "__main__":
    sys.exit(main())
