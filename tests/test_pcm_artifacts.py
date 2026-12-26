"""Synthetic WAV regression for the PCM artifact scanner."""
import array
import random
import subprocess
import sys
import tempfile
import unittest
import wave
from pathlib import Path

ROOT = Path(__file__).resolve().parents[1]
SCANNER = ROOT / "tools/perf/pcm_artifacts.py"


class PcmArtifactTest(unittest.TestCase):
    def scan(self, frames, extra=()):
        samples = array.array("h")
        for left, right in frames:
            samples.extend((left, right))
        with tempfile.TemporaryDirectory(prefix="cryo-pcm-synthetic-") as tmp:
            path = Path(tmp) / "synthetic.wav"
            with wave.open(str(path), "wb") as wav:
                wav.setnchannels(2)
                wav.setsampwidth(2)
                wav.setframerate(48000)
                wav.writeframes(samples.tobytes())
            return subprocess.run([sys.executable, str(SCANNER), str(path), *extra],
                                  check=True, capture_output=True, text=True).stdout

    def test_finds_gap_click_repeat_and_clip(self):
        rate = 48000
        mono = [5000] * 4800 + [0] * 480 + [5000] * 9600
        mono[4800 + 480 + 300] = -30000
        mono[4800 + 480 + 900] = 32767
        samples = array.array("h")
        for value in mono:
            samples.extend((value, value))
        with tempfile.TemporaryDirectory(prefix="cryo-pcm-synthetic-") as tmp:
            path = Path(tmp) / "synthetic.wav"
            with wave.open(str(path), "wb") as wav:
                wav.setnchannels(2)
                wav.setsampwidth(2)
                wav.setframerate(rate)
                wav.writeframes(samples.tobytes())
            result = subprocess.run([sys.executable, str(SCANNER), str(path)],
                                    check=True, capture_output=True, text=True)
        for kind in ("silence-gap", "discontinuity", "repeated-block", "clipping"):
            self.assertIn(kind, result.stdout)
        self.assertIn("frames=14880", result.stdout)

    def test_finds_five_ms_gap(self):
        frames = [(5000, 5000)] * 4800 + [(0, 0)] * 240 + [(5000, 5000)] * 4800
        output = self.scan(frames)
        self.assertIn("silence-gap", output)
        self.assertIn("size=240", output)

    def test_finds_unaligned_4096_frame_repeat(self):
        rng = random.Random(7)
        prefix = [(rng.randrange(-10000, 10000), rng.randrange(-10000, 10000)) for _ in range(173)]
        block = [(rng.randrange(-10000, 10000), rng.randrange(-10000, 10000)) for _ in range(4096)]
        frames = prefix + block + block + [(1000, -1000)] * 100
        output = self.scan(frames, ("--repeat-blocks", "4096"))
        self.assertIn("repeated-block", output)
        self.assertIn("size=4096", output)
        self.assertIn("0.0036s", output)


if __name__ == "__main__":
    unittest.main()
