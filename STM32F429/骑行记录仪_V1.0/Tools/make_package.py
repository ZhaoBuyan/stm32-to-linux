"""Create the submission archive (source + docs + hex + screenshots)."""
from __future__ import annotations

import os
import zipfile

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
OUT = os.path.join(ROOT, "BikeComputer_V1.0.zip")
HEX = os.path.join(ROOT, "MDK-ARM", "BikeComputer", "BikeComputer.hex")

SKIP_DIRS = {"__pycache__", "obj", "BikeComputer"}
SKIP_PREFIX = (os.path.join("Tests", "out") + os.sep,)
SKIP_EXT = {".ppm", ".axf", ".exe", ".uvguix", ".pyc", ".chm", ".pdf", ".zip", ".log", ".lst"}


def include(path: str) -> bool:
    if os.path.abspath(path) == os.path.abspath(OUT):
        return False
    rel = os.path.relpath(path, ROOT)
    parts = rel.split(os.sep)
    if any(p in SKIP_DIRS for p in parts):
        return False
    if any(rel.startswith(p) for p in SKIP_PREFIX) and not rel.endswith(".png"):
        return False
    if rel.startswith("Tests" + os.sep + "out" + os.sep) and rel.endswith(".png"):
        return True
    return os.path.splitext(path)[1].lower() not in SKIP_EXT


def main() -> None:
    count = 0
    with zipfile.ZipFile(OUT, "w", zipfile.ZIP_DEFLATED, compresslevel=9) as z:
        if os.path.exists(HEX):
            z.write(HEX, os.path.join("MDK-ARM", "BikeComputer.hex"))
            count += 1
        for base, dirs, files in os.walk(ROOT):
            dirs[:] = [d for d in dirs if d not in SKIP_DIRS]
            for name in files:
                path = os.path.join(base, name)
                if not include(path):
                    continue
                z.write(path, os.path.relpath(path, ROOT))
                count += 1
    print("wrote", OUT, "files:", count, "size:", os.path.getsize(OUT))


if __name__ == "__main__":
    main()
