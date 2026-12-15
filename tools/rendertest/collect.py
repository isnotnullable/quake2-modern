"""Move rt_<sec>.tga/.pcx test shots from any <game>/<mod>/scrnshot into
<out>/<ref>_<sec>.png.  Usage: collect.py <game dir> <out dir> <ref>"""
import glob, os, sys
from PIL import Image

game, out, ref = sys.argv[1:4]
n = 0
for f in sorted(glob.glob(os.path.join(game, '*', 'scrnshot', 'rt_*.*'))):
    sec = os.path.splitext(os.path.basename(f))[0][3:]
    Image.open(f).convert('RGB').save(os.path.join(out, '%s_%s.png' % (ref, sec)))
    os.remove(f)
    n += 1
print('   %d shots' % n)
