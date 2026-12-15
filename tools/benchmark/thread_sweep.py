#!/usr/bin/env python3
"""Software renderer thread-scaling chart from a sweep's results folder.

    python3 tools/benchmark/thread_sweep.py <results dir> [label]

The folder holds sweep-<setup>-<mode>-run<n>.json timedemo results (setups
8c8t ... 32c64t, modes a = 8-bit, b = true colour, c = true colour + AI
upscaled textures).  Writes docs/bench/sw-thread-scaling.svg (fps / 100, the
same fixed scale as the other benchmark charts) and .csv.  Standard library
only.
"""
import glob, json, os, re, statistics, sys

ROOT = os.path.abspath(os.path.join(os.path.dirname(__file__), "..", ".."))
OUT = os.path.join(ROOT, "docs", "bench")
SETUPS = ["8c8t", "8c16t", "16c16t", "16c32t", "32c32t", "32c64t"]
MODES = [("a", "8-bit (filter off)", "#8a8a8a"), ("b", "true colour (sw_texfilter 1)", "#257de0"),
         ("c", "true colour + AI-upscaled textures", "#00b894")]
TEXT, TEXT2, GRID, SURFACE = "#191919", "#666666", "#e6e6e6", "#ffffff"
FONT = "font-family='system-ui, -apple-system, Segoe UI, sans-serif'"


def t(x, y, s, size=12, color=TEXT, anchor="start", weight="normal"):
    s = s.replace("&", "&amp;").replace("<", "&lt;")
    return f"<text x='{x:.1f}' y='{y:.1f}' {FONT} font-size='{size}' fill='{color}' text-anchor='{anchor}' font-weight='{weight}'>{s}</text>"


def load(folder):
    cells, build = {}, ""
    for path in glob.glob(os.path.join(folder, "sweep-*-run*.json")):
        m = re.match(r"sweep-(\w+)-([abc])-run\d+\.json", os.path.basename(path))
        if not m:
            continue
        d = json.load(open(path, encoding="utf-8-sig"))
        r = d["runs"][-1]
        build = r.get("build", build)
        cells.setdefault((m.group(1), m.group(2)), []).append(r)
    return cells, build


def main():
    folder = sys.argv[1]
    label = sys.argv[2] if len(sys.argv) > 2 else ""
    cells, build = load(folder)
    setups = [s for s in SETUPS if any((s, m) in cells for m, _, _ in MODES)]
    os.makedirs(OUT, exist_ok=True)
    with open(os.path.join(OUT, "sw-thread-scaling.csv"), "w", encoding="utf-8") as f:
        f.write("setup,mode,runs,fps,render_ms,jobs_ms,present_ms\n")
        for s in setups:
            for m, _, _ in MODES:
                rs = cells.get((s, m))
                if rs:
                    med = lambda k: statistics.mean(statistics.median(r[k]) for r in rs)
                    f.write(f"{s},{m},{len(rs)},{statistics.mean(r['fps'] for r in rs):.1f},"
                            f"{med('render_ms'):.2f},{med('jobs_ms'):.2f},{med('present_ms'):.2f}\n")

    width, height, left, right, top, bottom = 900, 380, 56, 20, 84, 44
    vals = {(s, m): statistics.mean(r["fps"] for r in rs) / 100 for (s, m), rs in cells.items()}
    vmax = max(vals.values()) * 1.12
    step = next(x for x in (0.25, 0.5, 1, 2, 5) if vmax / x <= 7)
    py = lambda v: top + (1 - v / vmax) * (height - top - bottom)
    gw = (width - left - right) / len(setups)
    bw = min(34, (gw - 24) / len(MODES))
    out = [f"<svg xmlns='http://www.w3.org/2000/svg' width='{width}' height='{height}' viewBox='0 0 {width} {height}'>",
           f"<rect width='100%' height='100%' fill='{SURFACE}'/>",
           t(16, 22, "Software renderer: fps / 100 by CPU cores and threads, timedemo demo1, 2560x1440", 14, TEXT, weight="600"),
           t(16, 38, f"Threadripper 2990WX (32 cores, 64 threads), build {' '.join(build.split()[-2:])}{label}; average of "
             f"{min(len(v) for v in cells.values())} runs; 1.00 = 100 fps, higher is faster", 11, TEXT2)]
    lx = 16
    for m, name, color in MODES:
        out.append(f"<rect x='{lx}' y='50' width='10' height='10' rx='2' fill='{color}'/>")
        out.append(t(lx + 14, 59, name, 11, TEXT))
        lx += 24 + len(name) * 6.2
    v = 0.0
    while v <= vmax + 1e-9:
        out.append(f"<line x1='{left}' x2='{width-right}' y1='{py(v):.1f}' y2='{py(v):.1f}' stroke='{GRID}'/>")
        out.append(t(left - 6, py(v) + 4, f"{v:g}", 11, TEXT2, "end"))
        v += step
    for gi, s in enumerate(setups):
        x0 = left + gi * gw + (gw - bw * len(MODES) - 2 * (len(MODES) - 1)) / 2
        for mi, (m, name, color) in enumerate(MODES):
            if (s, m) not in vals:
                continue
            val = vals[(s, m)]
            x = x0 + mi * (bw + 2)
            y = py(val)
            h = py(0) - y
            r = min(4, h / 2)
            out.append(f"<path d='M{x:.1f},{py(0):.1f} V{y + r:.1f} Q{x:.1f},{y:.1f} {x + r:.1f},{y:.1f} "
                       f"H{x + bw - r:.1f} Q{x + bw:.1f},{y:.1f} {x + bw:.1f},{y + r:.1f} V{py(0):.1f} Z' fill='{color}'>"
                       f"<title>{s}, {name}: {val * 100:.1f} fps</title></path>")
            out.append(t(x + bw / 2, y - 4, f"{val:.2f}", 10, TEXT2, "middle"))
        out.append(t(left + gi * gw + gw / 2, height - bottom + 18, s, 12, TEXT, "middle"))
    out.append(t((left + width - right) / 2, height - 8, "c = physical cores, t = threads (render threads, main included)", 11, TEXT2, "middle"))
    out.append("</svg>")
    with open(os.path.join(OUT, "sw-thread-scaling.svg"), "w", encoding="utf-8") as f:
        f.write("\n".join(out) + "\n")
    print(f"{len(cells)} cells -> docs/bench/sw-thread-scaling.svg/.csv")


if __name__ == "__main__":
    main()
