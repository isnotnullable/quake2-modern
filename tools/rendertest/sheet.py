"""Side-by-side sheet of one frame across renderers, with a difference map.
  sheet.py <shot dir> <sec> <out.png> <ref>... [--scale 0.5]
The last panel is the per-pixel difference between the first two refs
(brightened 4x)."""
import argparse, os
import numpy as np
from PIL import Image, ImageDraw

ap = argparse.ArgumentParser()
ap.add_argument('dir'); ap.add_argument('sec'); ap.add_argument('out')
ap.add_argument('refs', nargs='+'); ap.add_argument('--scale', type=float, default=0.5)
ap.add_argument('--crop', help='x,y,w,h in full-size pixels')
a = ap.parse_args()
ims = [Image.open(os.path.join(a.dir, '%s_%s.png' % (r, a.sec))).convert('RGB') for r in a.refs]
x = np.asarray(ims[0], dtype=np.int16); y = np.asarray(ims[1], dtype=np.int16)
diff = Image.fromarray(np.clip(np.abs(x - y) * 4, 0, 255).astype(np.uint8))
panels = ims + [diff]; names = a.refs + ['|%s-%s| x4' % (a.refs[0], a.refs[1])]
if a.crop:
    cx, cy, cw, ch = map(int, a.crop.split(','))
    panels = [p.crop((cx, cy, cx + cw, cy + ch)) for p in panels]
w, h = panels[0].size; w2, h2 = int(w * a.scale), int(h * a.scale)
cols = 2
rows = (len(panels) + cols - 1) // cols
sheet = Image.new('RGB', (cols * w2, rows * (h2 + 20)), (20, 20, 20))
d = ImageDraw.Draw(sheet)
for i, (p, n) in enumerate(zip(panels, names)):
    px, py = (i % cols) * w2, (i // cols) * (h2 + 20)
    sheet.paste(p.resize((w2, h2), Image.LANCZOS), (px, py + 20))
    d.text((px + 6, py + 4), '%s  t=%ss' % (n, a.sec), fill=(255, 255, 255))
sheet.save(a.out)
