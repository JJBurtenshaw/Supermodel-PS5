"""Supermodel's shelf wallpaper (ps5/sce_sys/shelf_bg.jpg, the Model 3 theme's): a synthwave dusk over the sea after
the app's logo (a striped sun from yellow to red, the sea's blue), dark enough for the text and title screens in front.
Usage: python3 ps5/tools/make-shelf-wallpaper.py ps5/sce_sys/shelf_bg.jpg (1920x1080 JPEG; numpy, Pillow)"""
import sys
import numpy as np
from PIL import Image, ImageFilter
W, H = 1920, 1080
out = sys.argv[1]
y = np.linspace(0, 1, H)[:, None]
x = np.linspace(-1, 1, W)[None, :]
horizon = 0.918  # level with the purple line over the hints (the shelf keeps its title screens above)
def lerp(a, b, t):
    return np.asarray(a, np.float32) + (np.asarray(b, np.float32) - np.asarray(a, np.float32)) * t[..., None]
img = np.zeros((H, W, 3), np.float32)
# sky: night navy at the top, plum, then a magenta-orange glow at the horizon
t = np.clip(y / horizon, 0, 1) * np.ones_like(x)
sky = lerp((8, 8, 30), (40, 14, 62), np.clip(t / 0.7, 0, 1))
sky = np.where((t > 0.7)[..., None], lerp((40, 14, 62), (150, 40, 70), np.clip((t - 0.7) / 0.3, 0, 1) ** 1.6), sky)
img[:] = sky
# stars, faint, in the top half
rng = np.random.default_rng(7)
for _ in range(260):
    sx, sy = rng.integers(0, W), rng.integers(0, int(H * horizon * 0.6))
    b = rng.uniform(60, 170) * (1 - sy / (H * horizon * 0.6))
    img[sy, sx] += b
# the sun: centred, half under the horizon, yellow at the top to red, cut by stripes that widen downwards
cx, cy, r = W / 2, H * horizon, 240
yy, xx = np.mgrid[0:H, 0:W].astype(np.float32)
d = np.sqrt((xx - cx) ** 2 + (yy - cy) ** 2)
inside = np.clip(r - d + 0.5, 0, 1)
u = np.clip((yy - (cy - r)) / r, 0, 1)
sun = lerp((255, 214, 60), (255, 120, 20), np.clip(u / 0.6, 0, 1))
sun = np.where((u > 0.6)[..., None], lerp((255, 120, 20), (232, 32, 60), np.clip((u - 0.6) / 0.4, 0, 1)), sun)
stripes = np.ones((H, W), np.float32)
for i, (pos, width) in enumerate([(0.40, 3), (0.53, 4), (0.64, 6), (0.74, 8), (0.83, 10), (0.92, 12)]):
    yc = cy - r + pos * r
    stripes *= np.clip(np.abs(yy - yc) - width / 2 + 0.5, 0, 1)
a = inside * stripes * (yy < cy)
img = img * (1 - a[..., None]) + sun * 0.88 * a[..., None]
# the sun's glow in the sky
glow = np.exp(-((d / (r * 1.9)) ** 2)) * (yy < cy)
img += glow[..., None] * np.array([90, 30, 40], np.float32)
# the sea below: deep blue, darker towards the front, the sun's reflection broken into lines
sea_t = np.clip((y - horizon) / (1 - horizon), 0, 1) * np.ones_like(x)
sea = lerp((22, 34, 92), (4, 6, 18), sea_t ** 0.7)
below = (yy >= cy)
img = np.where(below[..., None], sea, img)
ref_w = r * (1.1 - 0.5 * sea_t) * (1 + 0.15 * np.sin(yy * 0.9))
lines = (np.sin(yy * (0.25 + sea_t * 0.05) * 3.0) > 0.35)
refl = below & (np.abs(xx - cx) < ref_w) & lines
fade = np.exp(-sea_t * 3.2)
rc = lerp((255, 150, 40), (220, 40, 70), np.clip(sea_t * 2, 0, 1))
img = np.where(refl[..., None], img * (1 - fade[..., None] * 0.8) + rc * fade[..., None] * 0.8, img)
# a bright horizon line, then everything darkened at the top and bottom (the header and the hints) and at the sides
hl = np.exp(-((yy - cy) / 2.2) ** 2)
img += hl[..., None] * np.array([120, 70, 90], np.float32)
vig = (1 - 0.35 * x ** 2) * (0.55 + 0.45 * np.clip(y / 0.4, 0, 1) ** 0.5)  # the header darker
img *= vig[..., None]
img *= 0.74  # the title screens stand out in front
im = Image.fromarray(np.clip(img, 0, 255).astype(np.uint8)).filter(ImageFilter.GaussianBlur(0.6))
im.save(out, quality=90)
