# SPDX-License-Identifier: MIT
# Usage: contrast.py PICTURE.bmp ROWS: is each line of an open menu as far from its background as the last one? ROWS is System Events' answer: the
# items' x, y, ..., then their width, height, ...
import re, struct, sys

data = open(sys.argv[1], "rb").read()
start, = struct.unpack_from("<I", data, 10)
width, height = struct.unpack_from("<ii", data, 18)
size = struct.unpack_from("<H", data, 28)[0] // 8
stride = (width * size + 3) // 4 * 4

def light(x, y):
    row = y if height < 0 else height - 1 - y
    return sum(data[start + row * stride + x * size:][:3]) / 3

numbers = [int(n) for n in re.findall(r"-?\d+", open(sys.argv[2]).read())]
half = len(numbers) // 2
rows = [(*numbers[i:i + 2], *numbers[half + i:half + i + 2]) for i in range(0, half, 2)]
found = []
for x, y, w, h in rows:
    if h < 16: continue # the separator
    values = [light(a, b) for a in range(x + 10, x + w - 10) for b in range(y + 3, y + h - 3)]
    usual = sorted(values)[len(values) // 2]
    found.append(max(abs(v - usual) for v in values))
print("contrast of the lines:", [round(f) for f in found])
sys.exit(len(found) < 4 or min(found) < 0.85 * found[-1])
