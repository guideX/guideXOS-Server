"""Locate the desktop's 12x19 cursor in a QEMU P6 screendump."""
import json
import re
import sys
from pathlib import Path

BLACK = b"\x00\x00\x00"
WHITE = b"\xff\xff\xff"


def locate(data):
    header = re.match(rb"P6\s+(\d+)\s+(\d+)\s+255[ \t\r\n]", data)
    if not header:
        raise ValueError("Expected QEMU P6 image")
    width, height = map(int, header.groups())
    pixels = data[header.end():]
    if len(pixels) != width * height * 3:
        raise ValueError("Invalid image size")

    # Match the opaque triangle at the top of s_cursorBitmap.
    needle = BLACK + WHITE + BLACK
    matches = []
    start = 0
    while True:
        pos = pixels.find(needle, start)
        if pos < 0:
            break
        start = pos + 1
        if pos % 3:
            continue
        index = pos // 3 - 2 * width
        if index < 0:
            continue
        y, x = divmod(index, width)
        if x + 11 >= width or y + 10 >= height:
            continue
        valid = True
        for row in range(1, 11):
            offset = ((y + row) * width + x) * 3
            expected = BLACK + WHITE * (row - 1) + BLACK
            if pixels[offset:offset + len(expected)] != expected:
                valid = False
                break
        if valid:
            matches.append((x, y))
    if len(matches) != 1:
        raise ValueError(f"Expected one cursor, found {len(matches)}")
    # NativeWindowOwner centers the 640x480 client below a 24px title bar.
    # Verify the rendered Reset panel edges against the screenshot.
    wx, wy = (width - 640) // 2, (height - 480) // 2
    left, top = wx + 230, wy + 24 + 91
    panel = bytes((64, 74, 89))
    def pixel(x, y):
        i = (y * width + x) * 3
        return pixels[i:i + 3]
    if width < 640 or height < 504 or not all(
        pixel(x, y) == panel for x, y in
        [(left, top), (left + 91, top), (left, top + 29), (left + 91, top + 29)]
    ) or any(pixel(x, y) == panel for x, y in
             [(left - 1, top), (left, top - 1), (left + 92, top), (left, top + 30)]):
        raise ValueError("Rendered Reset bounds do not match centered window geometry")
    result = dict(x=matches[0][0], y=matches[0][1], width=width, height=height,
                  windowX=wx, windowY=wy, clientX=wx, clientY=wy + 24,
                  reset=dict(left=left, top=top, right=left + 92, bottom=top + 30))
    px, py = wx + 20, wy + 24 + 127
    if all(pixel(x, y) == panel for x, y in
           [(px, py), (px + 133, py), (px, py + 26), (px + 133, py + 26)]):
        result["play"] = dict(left=px, top=py, right=px + 134, bottom=py + 27)
    px, py = wx + 230, wy + 24 + 52
    if all(pixel(x, y) == panel for x, y in
           [(px, py), (px + 161, py), (px, py + 29), (px + 161, py + 29)]) and all(
               pixel(x, y) != panel for x, y in
               [(px, py - 1), (px + 162, py), (px, py + 30)]):
        result["projection"] = dict(left=px, top=py, right=px + 162, bottom=py + 30)
    px, py = wx + 478, wy + 24 + 12
    if all(pixel(x, y) == panel for x, y in
           [(px, py), (px + 129, py), (px, py + 29), (px + 129, py + 29)]):
        result["date"] = dict(left=px, top=py, right=px + 130, bottom=py + 30)
    dx, dy = wx + 52, wy + 24 + 188
    if pixel(dx, dy) == bytes((64, 81, 106)):
        for name, x, w in (("dateGo", 330, 106), ("dateCancel", 442, 126)):
            px, py = wx + x, wy + 24 + 301
            if all(pixel(a, b) == panel for a, b in
                   [(px, py), (px+w-1, py), (px, py+29), (px+w-1, py+29)]):
                result[name] = dict(left=px, top=py, right=px+w, bottom=py+30)
    return result


if __name__ == "__main__":
    try:
        print(json.dumps(locate(Path(sys.argv[1]).read_bytes())))
    except (ValueError, OSError, IndexError) as exc:
        print(str(exc))
        sys.exit(1)
