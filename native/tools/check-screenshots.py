"""Fails if a screenshot is missing, too small, or blank (a flat colour or almost no variety). Needs Pillow."""
import glob
import os
import sys

from PIL import Image

folder = sys.argv[1]
pngs = sorted(glob.glob(os.path.join(folder, "*.png")))
bad = 0
if len(pngs) < 12:
    print(f"expected at least 12 screenshots, found {len(pngs)}")
    bad += 1
for p in pngs:
    im = Image.open(p).convert("RGB")
    w, h = im.size
    colours = len(im.getcolors(maxcolors=1 << 24) or [])
    ok = w >= 800 and h >= 500 and colours >= 50
    print(f"{'ok  ' if ok else 'BAD '}{os.path.basename(p)}  {w}x{h}  {colours} colours")
    bad += 0 if ok else 1
sys.exit(1 if bad else 0)
