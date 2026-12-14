#!/usr/bin/env python3
"""Draw docs/fps-by-threads.svg from a timedemo sweep CSV.

CSV columns: res,threads,affinity,texfilter,frames,seconds,fps[,...]
Only rows with affinity 4 (physical cores, pinned) are plotted: one panel
per resolution, one line each for the texture filter on and off.

    python3 scripts/fps_chart.py sweep.csv docs/fps-by-threads.svg "CPU name" [build]
"""
import csv
import sys
from collections import defaultdict

W, H = 920, 410
PANEL_W, PANEL_H = 340, 250
TOP, LEFT0, GAP = 70, 70, 110
SERIES = [  # (texfilter, label, css class)
    ("1", "Filter on (true colour)", "s1"),
    ("0", "Filter off (8-bit)", "s2"),
]


def load(path):
    data = defaultdict(dict)  # (res, tf) -> {threads: fps}
    for r in csv.DictReader(open(path)):
        if r.get("affinity", "4").strip() != "4":
            continue
        data[(r["res"].strip(), r["texfilter"].strip())][int(r["threads"])] = float(r["fps"])
    return data


def nice_max(v):
    for step in (10, 20, 25, 50, 100):
        top = step * int(v / step + 1)
        if top / step <= 8:
            return top, step
    return v, v


def main():
    src, out = sys.argv[1], sys.argv[2]
    cpu = sys.argv[3] if len(sys.argv) > 3 else ""
    build = (" " + sys.argv[4]) if len(sys.argv) > 4 else ""
    data = load(src)
    resolutions = sorted({k[0] for k in data}, key=lambda r: -int(r.split("x")[0]))
    threads = sorted({t for d in data.values() for t in d})
    ymax, ystep = nice_max(max(f for d in data.values() for f in d.values()))

    o = []
    o.append(f'<svg xmlns="http://www.w3.org/2000/svg" width="{W}" height="{H}" viewBox="0 0 {W} {H}" '
             'font-family="-apple-system, Segoe UI, Helvetica, Arial, sans-serif" role="img" '
             'aria-label="Software renderer frames per second by thread count">')
    o.append("""<style>
.bg{fill:#ffffff}.t1{fill:#191919}.t2{fill:#666666}.grid{stroke:#e6e6e6}.axis{stroke:#bdbdbd}
.s1{stroke:#257de0}.s1f{fill:#257de0}.s2{stroke:#f47230}.s2f{fill:#f47230}
.ring{stroke:#ffffff}
@media (prefers-color-scheme: dark){
.bg{fill:#0d1117}.t1{fill:#efefef}.t2{fill:#9c9c9c}.grid{stroke:#2a2f36}.axis{stroke:#4a4f56}
.s1{stroke:#338ced}.s1f{fill:#338ced}.s2{stroke:#e76624}.s2f{fill:#e76624}.ring{stroke:#0d1117}}
</style>""")
    o.append(f'<rect class="bg" width="{W}" height="{H}" rx="8"/>')
    o.append(f'<text class="t1" x="24" y="30" font-size="17" font-weight="600">Software renderer{build}: fps by thread count (timedemo demo1)</text>')
    o.append(f'<text class="t2" x="24" y="50" font-size="12">One thread per physical core, pinned (sw_threadaffinity 4). Measured on {cpu}; other CPUs will differ.</text>')

    for pi, res in enumerate(resolutions[:2]):
        x0 = LEFT0 + pi * (PANEL_W + GAP)
        y0 = TOP + 20
        xs = {t: x0 + PANEL_W * i / (len(threads) - 1) for i, t in enumerate(threads)}
        y = lambda f: y0 + PANEL_H - PANEL_H * f / ymax
        o.append(f'<text class="t1" x="{x0}" y="{y0 - 8}" font-size="13" font-weight="600">{res.replace("x", " × ")}</text>')
        v = 0
        while v <= ymax:
            o.append(f'<line class="grid" x1="{x0}" x2="{x0 + PANEL_W}" y1="{y(v):.1f}" y2="{y(v):.1f}" stroke-width="1"/>')
            o.append(f'<text class="t2" x="{x0 - 8}" y="{y(v) + 4:.1f}" font-size="11" text-anchor="end">{v}</text>')
            v += ystep
        o.append(f'<line class="axis" x1="{x0}" x2="{x0 + PANEL_W}" y1="{y(0)}" y2="{y(0)}" stroke-width="1"/>')
        for t in threads:
            o.append(f'<text class="t2" x="{xs[t]:.1f}" y="{y(0) + 18:.1f}" font-size="11" text-anchor="middle">{t}</text>')
        o.append(f'<text class="t2" x="{x0 + PANEL_W / 2}" y="{y(0) + 36:.1f}" font-size="11" text-anchor="middle">render threads (cores)</text>')
        if pi == 0:
            o.append(f'<text class="t2" x="{x0 - 44}" y="{y0 + PANEL_H / 2}" font-size="11" text-anchor="middle" '
                     f'transform="rotate(-90 {x0 - 44} {y0 + PANEL_H / 2})">frames per second</text>')
        ends = []
        for tf, label, cls in SERIES:
            pts = data.get((res, tf), {})
            if not pts:
                continue
            ts = [t for t in threads if t in pts]
            path = " ".join(f'{"M" if i == 0 else "L"}{xs[t]:.1f},{y(pts[t]):.1f}' for i, t in enumerate(ts))
            o.append(f'<path class="{cls}" d="{path}" fill="none" stroke-width="2" stroke-linejoin="round"/>')
            for t in ts:
                o.append(f'<circle class="{cls}f ring" cx="{xs[t]:.1f}" cy="{y(pts[t]):.1f}" r="4" stroke-width="2">'
                         f'<title>{label}, {t} threads: {pts[t]:.1f} fps</title></circle>')
            last = ts[-1]
            ends.append([y(pts[last]), f"{pts[last]:.0f} fps", cls])
        # end labels, nudged apart
        ends.sort()
        for i in range(1, len(ends)):
            if ends[i][0] - ends[i - 1][0] < 14:
                ends[i][0] = ends[i - 1][0] + 14
        for yy, txt, cls in ends:
            o.append(f'<text class="t1" x="{x0 + PANEL_W + 8}" y="{yy + 4:.1f}" font-size="11">{txt}</text>')

    # legend
    lx, ly = LEFT0, H - 14
    for tf, label, cls in SERIES:
        o.append(f'<line class="{cls}" x1="{lx}" x2="{lx + 18}" y1="{ly - 4}" y2="{ly - 4}" stroke-width="2"/>')
        o.append(f'<circle class="{cls}f ring" cx="{lx + 9}" cy="{ly - 4}" r="4" stroke-width="2"/>')
        o.append(f'<text class="t1" x="{lx + 26}" y="{ly}" font-size="12">{label}</text>')
        lx += 220
    o.append("</svg>")
    open(out, "w").write("\n".join(o) + "\n")


if __name__ == "__main__":
    main()
