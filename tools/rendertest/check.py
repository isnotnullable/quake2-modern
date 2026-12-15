"""Check render-test shots: each renderer against a baseline run of itself,
and the renderers against each other.
  check.py <shots dir> [--baseline <dir>] [--report <dir>]
<dir>/<scene>/<ref>_<sec>.png.  Exits 1 when a renderer drifts from its
baseline (SSIM below --min-ssim or mean difference above --max-mad) or when
OpenGL and Vulkan, which share their scene code, differ.  Software against
OpenGL is reported but never fails: the two are meant to look alike, not to
match pixel for pixel.  With --report, a side-by-side sheet is written for
every frame that fails."""
import argparse, glob, os, subprocess, sys
import numpy as np
from PIL import Image
from skimage.metrics import structural_similarity

ap = argparse.ArgumentParser()
ap.add_argument('shots'); ap.add_argument('--baseline'); ap.add_argument('--report')
ap.add_argument('--min-ssim', type=float, default=0.995)
ap.add_argument('--max-mad', type=float, default=0.5)
ap.add_argument('--min-ssim-glvk', type=float, default=0.97)
a = ap.parse_args()
here = os.path.dirname(os.path.abspath(__file__))


def load(f):
    return np.asarray(Image.open(f).convert('RGB'), dtype=np.int16)


def score(fa, fb):
    A, B = load(fa), load(fb)
    if A.shape != B.shape:
        return 255.0, 0.0
    ga = np.asarray(Image.open(fa).convert('L')); gb = np.asarray(Image.open(fb).convert('L'))
    return float(np.abs(A - B).mean()), float(structural_similarity(ga, gb, data_range=255))


def sheet(scene_dir, sec, refs, name, other_dir=None):
    if not a.report:
        return
    os.makedirs(a.report, exist_ok=True)
    src = scene_dir
    if other_dir:   # baseline frame next to the new one
        tmp = os.path.join(a.report, '_tmp'); os.makedirs(tmp, exist_ok=True)
        Image.open(os.path.join(other_dir, '%s_%s.png' % (refs[0], sec))).save(os.path.join(tmp, 'baseline_%s.png' % sec))
        Image.open(os.path.join(scene_dir, '%s_%s.png' % (refs[0], sec))).save(os.path.join(tmp, 'new_%s.png' % sec))
        src, refs = tmp, ['baseline', 'new']
    subprocess.call([sys.executable, '-I', os.path.join(here, 'sheet.py'), src, sec,
                     os.path.join(a.report, name), *refs])


fail = 0
for scene_dir in sorted(glob.glob(os.path.join(a.shots, '*/'))):
    scene = os.path.basename(scene_dir.rstrip('/'))
    for f in sorted(glob.glob(os.path.join(scene_dir, '*_*.png'))):
        ref, sec = os.path.basename(f)[:-4].rsplit('_', 1)
        if a.baseline:
            b = os.path.join(a.baseline, scene, os.path.basename(f))
            if not os.path.exists(b):
                print('%-14s %-4s %s  no baseline' % (scene, ref, sec))
                continue
            mad, ssim = score(f, b)
            bad = ssim < a.min_ssim or mad > a.max_mad
            print('%-14s %-4s %s  vs baseline: mad %.2f ssim %.4f%s' % (scene, ref, sec, mad, ssim, '  FAIL' if bad else ''))
            if bad:
                fail = 1
                sheet(scene_dir, sec, [ref], '%s_%s_%s_vs_baseline.png' % (scene, ref, sec), os.path.join(a.baseline, scene))
        if ref == 'gl':
            for other in ('vk', 'soft'):
                o = os.path.join(scene_dir, '%s_%s.png' % (other, sec))
                if not os.path.exists(o):
                    continue
                mad, ssim = score(f, o)
                bad = other == 'vk' and ssim < a.min_ssim_glvk
                print('%-14s gl-%-4s %s  mad %.2f ssim %.4f%s' % (scene, other, sec, mad, ssim, '  FAIL' if bad else ''))
                if bad:
                    fail = 1
                    sheet(scene_dir, sec, ['gl', other], '%s_gl_%s_%s.png' % (scene, other, sec))
sys.exit(fail)
