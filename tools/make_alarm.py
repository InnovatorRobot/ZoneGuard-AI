"""Generate assets/alarm.wav: a two-tone alarm, about one second, loopable."""

import math
import os
import struct
import wave

RATE = 44100
TONE_SECONDS = 0.25
FADE_SECONDS = 0.01  # avoids clicks between tones
PATTERN = [880, 660, 880, 660]


def main():
    samples = []
    count = int(RATE * TONE_SECONDS)
    for frequency in PATTERN:
        for i in range(count):
            t = i / RATE
            fade = min(1.0, t / FADE_SECONDS, (TONE_SECONDS - t) / FADE_SECONDS)
            samples.append(int(0.8 * 32767 * fade * math.sin(2 * math.pi * frequency * t)))

    root = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
    with wave.open(os.path.join(root, "assets", "alarm.wav"), "wb") as output:
        output.setnchannels(1)
        output.setsampwidth(2)
        output.setframerate(RATE)
        output.writeframes(struct.pack(f"<{len(samples)}h", *samples))


if __name__ == "__main__":
    main()
