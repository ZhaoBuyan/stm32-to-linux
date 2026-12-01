"""Convert the RGB565 UI dumps (PPM) into PNG for screenshot review."""
from __future__ import annotations

import glob
import os

from PIL import Image

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
OUT = os.path.join(ROOT, "Tests", "out")


def main() -> None:
    os.makedirs(OUT, exist_ok=True)
    for ppm in sorted(glob.glob(os.path.join(OUT, "*.ppm"))):
        img = Image.open(ppm)
        png = ppm[:-4] + ".png"
        img.save(png)
        print("wrote", png, img.size)


if __name__ == "__main__":
    main()
