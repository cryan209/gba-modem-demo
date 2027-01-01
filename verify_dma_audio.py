#!/usr/bin/env python3
"""Compare actual mGBA Direct Sound capture against the polling reference."""
import array
import sys
import wave

def read(path):
    with wave.open(path, "rb") as f:
        assert f.getsampwidth() == 2 and f.getframerate() == 32768
        channels = f.getnchannels()
        data = array.array("h", f.readframes(f.getnframes()))
        if sys.byteorder != "little":
            data.byteswap()
    start = next(i for i in range(0, len(data), channels)
                 if max(abs(x) for x in data[i:i+channels]) > 500)
    return channels, data, start

ca, a, ai = read(sys.argv[1])
cb, b, bi = read(sys.argv[2])
assert ca == cb
length = min(len(a)-ai, len(b)-bi)
# The test harness may stop at DONE before the tail drains. Allow at most
# one video frame plus the small additional DMA FIFO latency.
assert abs((len(a)-ai)-(len(b)-bi)) < ca*640
assert a[ai:ai+length] == b[bi:bi+length], "DMA alters the generated speaker waveform"
print(f"DMA vs polling: {length//ca:,} aligned frames, {ca} channel(s), "
      f"{length:,} sample values exact; start offset {(bi-ai)//ca} frames")
