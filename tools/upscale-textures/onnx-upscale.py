"""
Upscale every PNG of a folder 4x with an ONNX super-resolution model
(e.g. the game-texture models from openmodeldb.info), for upscale-textures.ps1
-Model onnx:<name>.  Uses the GPU through DirectML on Windows
(onnxruntime-directml) or CUDA where available, else the CPU.

  python onnx-upscale.py <model.onnx> <in dir> <out dir> [--tile 256]

Images are processed in overlapping tiles so large ones fit in video memory;
alpha is ignored (q2texprep puts the original's back).  Files that already
have a result are skipped.
"""
import os
import sys

import numpy as np
import onnxruntime as ort
from PIL import Image


def session(path):
    want = ["DmlExecutionProvider", "CUDAExecutionProvider", "CPUExecutionProvider"]
    have = [p for p in want if p in ort.get_available_providers()]
    so = ort.SessionOptions()
    so.log_severity_level = 3
    return ort.InferenceSession(path, so, providers=have)


def run(sess, img, tile, pad=16):
    """img: HxWx3 float32 0..1 -> (4H)x(4W)x3, in tiles with pad overlap."""
    name = sess.get_inputs()[0].name
    h, w, _ = img.shape
    scale = None
    out = None
    for y0 in range(0, h, tile):
        for x0 in range(0, w, tile):
            ya, yb = max(0, y0 - pad), min(h, y0 + tile + pad)
            xa, xb = max(0, x0 - pad), min(w, x0 + tile + pad)
            part = img[ya:yb, xa:xb].transpose(2, 0, 1)[None]
            res = sess.run(None, {name: np.ascontiguousarray(part)})[0][0].transpose(1, 2, 0)
            if scale is None:
                scale = res.shape[0] // (yb - ya)
                out = np.zeros((h * scale, w * scale, 3), np.float32)
            ty, tx = y0 - ya, x0 - xa
            th, tw = min(tile, h - y0), min(tile, w - x0)
            out[y0 * scale:(y0 + th) * scale, x0 * scale:(x0 + tw) * scale] = \
                res[ty * scale:(ty + th) * scale, tx * scale:(tx + tw) * scale]
    return out


def main():
    args = sys.argv[1:]
    tile = 256
    if "--tile" in args:
        i = args.index("--tile")
        tile = int(args[i + 1])
        del args[i:i + 2]
    if len(args) != 3:
        sys.exit(__doc__)
    model, indir, outdir = args
    os.makedirs(outdir, exist_ok=True)
    sess = session(model)
    print("onnx-upscale: %s on %s" % (os.path.basename(model), sess.get_providers()[0]))
    names = sorted(f for f in os.listdir(indir) if f.lower().endswith(".png"))
    for n, f in enumerate(names, 1):
        dst = os.path.join(outdir, f)
        if os.path.exists(dst) and os.path.getsize(dst) > 0:
            continue
        img = np.asarray(Image.open(os.path.join(indir, f)).convert("RGB"), np.float32) / 255
        res = run(sess, img, tile)
        Image.fromarray((np.clip(res, 0, 1) * 255 + 0.5).astype(np.uint8)).save(dst + ".part.png")
        os.replace(dst + ".part.png", dst)
        if n % 50 == 0 or n == len(names):
            print("%d/%d" % (n, len(names)), flush=True)


if __name__ == "__main__":
    main()
