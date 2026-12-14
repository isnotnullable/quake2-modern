#!/usr/bin/env python3
"""Draw a two-panel grouped bar chart of timedemo fps as SVG.

Input is JSON:
{
  "title": "...", "subtitle": "...",
  "series": ["Filter on", "Filter off"],
  "panels": [
    {"title": "...", "groups": [{"label": "v8", "note": "1 thread", "values": [40.7, 52.7]}, ...]},
    ...
  ]
}

    python3 scripts/fps_bars.py docs/fps-history.json docs/fps-history.svg
"""
import json
import sys

COLORS = [("#257de0", "#338ced"), ("#f47230", "#e76624")]


def main():
    spec = json.load(open(sys.argv[1]))
    panels = spec["panels"]
    W = 940
    PH = 230
    TOP = 96
    H = TOP + PH + 86
    left = 64
    gap = 70
    widths = []
    total_groups = sum(len(p["groups"]) for p in panels)
    avail = W - left - 24 - gap * (len(panels) - 1)
    for p in panels:
        widths.append(avail * len(p["groups"]) / total_groups)
    vmax = max(v for p in panels for g in p["groups"] for v in g["values"] if v is not None)
    step = 25
    ymax = step * int(vmax / step + 1)

    o = []
    o.append(f'<svg xmlns="http://www.w3.org/2000/svg" width="{W}" height="{H}" viewBox="0 0 {W} {H}" '
             'font-family="-apple-system, Segoe UI, Helvetica, Arial, sans-serif" role="img" '
             f'aria-label="{spec["title"]}">')
    css = [".bg{fill:#ffffff}.t1{fill:#191919}.t2{fill:#666666}.grid{stroke:#e6e6e6}.axis{stroke:#bdbdbd}"]
    dark = [".bg{fill:#0d1117}.t1{fill:#efefef}.t2{fill:#9c9c9c}.grid{stroke:#2a2f36}.axis{stroke:#4a4f56}"]
    for i, (lc, dc) in enumerate(COLORS):
        css.append(f".s{i}{{fill:{lc}}}")
        dark.append(f".s{i}{{fill:{dc}}}")
    o.append("<style>" + "".join(css) + "@media (prefers-color-scheme: dark){" + "".join(dark) + "}</style>")
    o.append(f'<rect class="bg" width="{W}" height="{H}" rx="8"/>')
    o.append(f'<text class="t1" x="24" y="30" font-size="17" font-weight="600">{spec["title"]}</text>')
    o.append(f'<text class="t2" x="24" y="50" font-size="12">{spec["subtitle"]}</text>')

    y = lambda v: TOP + PH - PH * v / ymax
    x0 = left
    for pi, p in enumerate(panels):
        pw = widths[pi]
        o.append(f'<text class="t1" x="{x0}" y="{TOP - 16}" font-size="13" font-weight="600">{p["title"]}</text>')
        v = 0
        while v <= ymax:
            o.append(f'<line class="grid" x1="{x0}" x2="{x0 + pw}" y1="{y(v):.1f}" y2="{y(v):.1f}"/>')
            o.append(f'<text class="t2" x="{x0 - 8}" y="{y(v) + 4:.1f}" font-size="11" text-anchor="end">{v}</text>')
            v += step
        gw = pw / len(p["groups"])
        nser = len(spec["series"])
        bw = min(26, (gw - 18) / nser - 2)
        for gi, g in enumerate(p["groups"]):
            cx = x0 + gw * (gi + 0.5)
            bx = cx - (bw * nser + 2 * (nser - 1)) / 2
            for si, val in enumerate(g["values"]):
                if val is None:
                    continue
                top = y(val)
                h = y(0) - top
                r = min(4, h)
                # rounded top, square base
                o.append(f'<path class="s{si}" d="M{bx:.1f},{y(0):.1f} V{top + r:.1f} Q{bx:.1f},{top:.1f} {bx + r:.1f},{top:.1f} '
                         f'H{bx + bw - r:.1f} Q{bx + bw:.1f},{top:.1f} {bx + bw:.1f},{top + r:.1f} V{y(0):.1f} Z">'
                         f'<title>{g["label"]}, {spec["series"][si]}: {val:.1f} fps</title></path>')
                o.append(f'<text class="t1" x="{bx + bw / 2:.1f}" y="{top - 5:.1f}" font-size="10" text-anchor="middle">{val:.0f}</text>')
                bx += bw + 2
            o.append(f'<text class="t1" x="{cx:.1f}" y="{y(0) + 17:.1f}" font-size="11" text-anchor="middle">{g["label"]}</text>')
            if g.get("note"):
                o.append(f'<text class="t2" x="{cx:.1f}" y="{y(0) + 31:.1f}" font-size="10" text-anchor="middle">{g["note"]}</text>')
        o.append(f'<line class="axis" x1="{x0}" x2="{x0 + pw}" y1="{y(0)}" y2="{y(0)}"/>')
        x0 += pw + gap

    o.append(f'<text class="t2" x="18" y="{TOP + PH / 2}" font-size="11" text-anchor="middle" '
             f'transform="rotate(-90 18 {TOP + PH / 2})">frames per second</text>')
    lx, ly = left, H - 16
    for si, name in enumerate(spec["series"]):
        o.append(f'<rect class="s{si}" x="{lx}" y="{ly - 10}" width="12" height="12" rx="2"/>')
        o.append(f'<text class="t1" x="{lx + 18}" y="{ly}" font-size="12">{name}</text>')
        lx += 18 + 8 * len(name) + 30
    o.append("</svg>")
    open(sys.argv[2], "w").write("\n".join(o) + "\n")


if __name__ == "__main__":
    main()
