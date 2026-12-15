"""Compare render-test shots between two renderers (or two runs).
  compare.py <dir with <ref>_<sec>.png> <ref a> <ref b> [--dir-b other dir]
Prints per-frame mean absolute difference (0-255), share of pixels off by more
than 24 levels, and SSIM (grey), worst first, and writes a CSV next to them."""
import argparse, glob, os, sys
import numpy as np
from PIL import Image
from skimage.metrics import structural_similarity

ap = argparse.ArgumentParser()
ap.add_argument('dir'); ap.add_argument('a'); ap.add_argument('b')
ap.add_argument('--dir-b')
args = ap.parse_args()
dir_b = args.dir_b or args.dir
rows = []
for fa in sorted(glob.glob(os.path.join(args.dir, args.a + '_*.png'))):
    sec = fa.rsplit('_', 1)[1][:-4]
    fb = os.path.join(dir_b, '%s_%s.png' % (args.b, sec))
    if not os.path.exists(fb):
        continue
    A = np.asarray(Image.open(fa).convert('RGB'), dtype=np.int16)
    B = np.asarray(Image.open(fb).convert('RGB'), dtype=np.int16)
    if A.shape != B.shape:
        rows.append((sec, 255.0, 1.0, 0.0)); continue
    d = np.abs(A - B).max(axis=2)
    ga = np.asarray(Image.open(fa).convert('L')); gb = np.asarray(Image.open(fb).convert('L'))
    ssim = structural_similarity(ga, gb, data_range=255)
    rows.append((sec, float(d.mean()), float((d > 24).mean()), float(ssim)))
rows.sort(key=lambda r: r[3])
out = os.path.join(args.dir, 'compare_%s_%s.csv' % (args.a, args.b))
with open(out, 'w') as f:
    f.write('sec,mad,frac_off24,ssim\n')
    for r in rows:
        f.write('%s,%.3f,%.4f,%.4f\n' % r)
for r in rows:
    print('%s  mad %6.2f  off>24 %5.1f%%  ssim %.4f' % (r[0], r[1], r[2] * 100, r[3]))
