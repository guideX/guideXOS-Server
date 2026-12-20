"""Verify displayed counter digits against the pinned bitmap font."""
import argparse
import json
from pathlib import Path
from PIL import Image

FONT = "0e11131519110e 040c040404040e 0e11010204081f 1e01010e01011e 02060a121f0202 1f10101e01011e 0e10101e11110e 1f010204080808 0e11110e11110e 0e11110f01010e"
GLYPHS = {bytes.fromhex(value): str(i) for i, value in enumerate(FONT.split())}


def read_count(path):
    with Image.open(path) as image:
        pixels = image.convert("RGB").load()
        x, y = (image.width-240)//2, (image.height-120)//2
        digits = []
        for dx in (144, 152, 160):
            rows = bytes(sum(1 << (4-col) for col in range(5)
                             if pixels[x+dx+col, y+64+row] == (232,244,255))
                         for row in range(7))
            digits.append(GLYPHS.get(rows, "?"))
        return "".join(digits)


def main():
    parser = argparse.ArgumentParser()
    parser.add_argument("directory", type=Path)
    args = parser.parse_args()
    expected = {
        "counter-000": "000", "counter-001": "001", "counter-decrement": "000",
        "counter-reset": "000", "counter-mouse-plus": "001",
        "second-overlap": "000", "second-increment": "001",
        "first-exposed": "001", "first-increment-after-exposure": "002",
        "survivor-increment": "003", "relaunched": "000",
    }
    actual = {name: read_count(args.directory / (name+".ppm")) for name in expected}
    print(json.dumps(actual, indent=2))
    return int(actual != expected)


if __name__ == "__main__":
    raise SystemExit(main())
