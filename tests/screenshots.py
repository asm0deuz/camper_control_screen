"""Run the page simulator and save its pictures as PNG files.

Used by: ./test.sh --screenshots, inside the container.
"""

from pathlib import Path
import subprocess
import sys

from PIL import Image

BUILD = Path(".esphome/build/camper-sim")
PICTURES = Path(".esphome/snapshots/camper-sim")
OUTPUT = Path(".build/screenshots")
EXPECTED = 20  # number of steps in camper_sim.cpp

OUTPUT.mkdir(parents=True, exist_ok=True)
for old in [*OUTPUT.glob("*.png"), *PICTURES.glob("*.bmp")]:
    old.unlink()

program = next(p for p in BUILD.rglob("program") if p.is_file())
result = subprocess.run([program], capture_output=True, text=True, timeout=90)
for bmp in sorted(PICTURES.glob("*.bmp")):
    Image.open(bmp).save(OUTPUT / f"{bmp.stem}.png")

count = len(list(OUTPUT.glob("*.png")))
print(f"{count} pictures in {OUTPUT}/")
if result.returncode != 0 or count != EXPECTED:
    print(result.stdout[-3000:], result.stderr[-3000:])
    sys.exit(f"The simulator failed (exit code {result.returncode})")
