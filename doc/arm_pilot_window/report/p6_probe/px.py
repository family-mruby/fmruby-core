# px.py A.jpg B.jpg X0 Y0 X1 Y1 BW BH: pixels that differ in the picture, without the numbers' box
import sys
from PIL import Image, ImageChops
a, b = [Image.open(f).convert("RGB") for f in sys.argv[1:3]]
x0, y0, x1, y1, bw, bh = map(int, sys.argv[3:9])
d = ImageChops.difference(a, b).load()
n = m = t = 0
for y in range(y0, y1):
    for x in range(x0, x1):
        if x < x0 + bw and y < y0 + bh: continue
        t += 1; v = max(d[x, y]); n += v > 0; m = max(m, v)
print(sys.argv[1][-10:], sys.argv[2][-10:], a.size, "differ", n, "of", t, "largest", m)
