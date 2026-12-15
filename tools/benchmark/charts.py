#!/usr/bin/env python3
"""Regenerate the benchmark charts and table from benchmarks/*.json.

    python3 tools/benchmark/charts.py        (from the repository root)

Reads every results file that benchmark.bat (or a timedemo with bench_out set)
wrote, and writes:
  docs/bench/fps-by-machine.svg        fps of each renderer on each machine
  docs/bench/index-<file>-<demo>.svg   each frame's fps / 100 for every
                                       renderer (1.00 = 100 fps)
and replaces the table between <!-- bench:begin --> and <!-- bench:end -->
in MODERN_CHANGES.md.  Standard library only.
"""
import glob, json, os, re, sys
from xml.sax.saxutils import escape

ROOT = os.path.abspath(os.path.join(os.path.dirname(__file__), "..", ".."))
OUT = os.path.join(ROOT, "docs", "bench")
DOC = os.path.join(ROOT, "MODERN_CHANGES.md")

# renderer -> (label, colour): categorical slots 1-3 of the docs palette,
# fixed per renderer so a renderer keeps its colour on every chart
REFS = [("soft", "Software", "#257de0"), ("gl", "OpenGL", "#f47230"), ("vk", "Vulkan", "#00b894")]
TEXT, TEXT2, GRID, SURFACE = "#191919", "#666666", "#e6e6e6", "#ffffff"
BASE_FPS = 100			# the per-frame charts' fixed scale: 1.00 = 100 fps
FONT = "font-family='system-ui, -apple-system, Segoe UI, sans-serif'"


def load():
    files = []
    for path in sorted(glob.glob(os.path.join(ROOT, "benchmarks", "*.json"))):
        with open(path, encoding="utf-8") as f:
            d = json.load(f)
        d["_name"] = os.path.splitext(os.path.basename(path))[0]
        files.append(d)
    return files


def gpu_of(d):
    for r in d["runs"]:
        if r["renderer"] in ("gl", "vk") and r.get("gpu"):
            return r["gpu"]
    return "no GPU run"


def latest(d, demo, ref):
    """the last run of a renderer on a demo in a file"""
    runs = [r for r in d["runs"] if r.get("demo") == demo and r["renderer"] == ref]
    return runs[-1] if runs else None


def build_of(d):
    """'r261 5418ac2' from the first run's build string"""
    parts = d["runs"][0].get("build", "").split()
    return " ".join(parts[-2:]) if len(parts) >= 2 else "?"


def build_num(d):
    m = re.search(r"\br(\d+)\b", d["runs"][0].get("build", ""))
    return int(m.group(1)) if m else 0


def run_date(d):
    m = re.match(r"(\d{4}-\d{2}-\d{2})", d["_name"])
    return m.group(1) if m else ""


def demos(d):
    seen = []
    for r in d["runs"]:
        if r.get("demo") not in seen:
            seen.append(r.get("demo"))
    return seen


def svg_text(x, y, s, size=12, color=TEXT, anchor="start", weight="normal"):
    return (f"<text x='{x:.1f}' y='{y:.1f}' font-size='{size}' fill='{color}' "
            f"text-anchor='{anchor}' font-weight='{weight}' {FONT}>{escape(s)}</text>")


def fps_chart(rows, path):
    """grouped horizontal bars: one group per machine and demo"""
    bar, gap, group_gap, left, right = 14, 2, 18, 360, 80
    width = 900
    top = 56
    height = top + len(rows) * (3 * (bar + gap) + group_gap) + 20
    vmax = max([r[ref] for r in rows for ref, _, _ in REFS if r.get(ref)] + [1])
    scale = (width - left - right) / vmax
    out = [f"<svg xmlns='http://www.w3.org/2000/svg' width='{width}' height='{height}' viewBox='0 0 {width} {height}'>",
           f"<rect width='100%' height='100%' fill='{SURFACE}'/>",
           svg_text(16, 24, "timedemo fps by machine (higher is faster)", 15, TEXT, weight="600")]
    lx = 16
    for ref, label, color in REFS:      # legend: three series
        out.append(f"<rect x='{lx}' y='36' width='10' height='10' rx='2' fill='{color}'/>")
        out.append(svg_text(lx + 14, 45, label, 12, TEXT2))
        lx += 90
    y = top
    for r in rows:
        clip = lambda t, n: t if len(t) <= n else t[:n - 1] + "…"
        out.append(svg_text(16, y + 12, clip(r["machine"], 50), 12, TEXT))
        out.append(svg_text(16, y + 28, clip(r["detail"], 56), 11, TEXT2))
        for i, (ref, label, color) in enumerate(REFS):
            v = r.get(ref)
            by = y + i * (bar + gap)
            if v is None:
                out.append(svg_text(left + 4, by + bar - 3, f"{label}: no run", 11, TEXT2))
                continue
            w = max(v * scale, 2)
            out.append(f"<path d='M{left},{by} h{w-4:.1f} q4,0 4,4 v{bar-8} q0,4 -4,4 h-{w-4:.1f} z' fill='{color}'/>")
            out.append(svg_text(left + w + 6, by + bar - 3, f"{v:.0f}", 11, TEXT))
        y += 3 * (bar + gap) + group_gap
    out.append("</svg>")
    with open(path, "w", encoding="utf-8") as f:
        f.write("\n".join(out) + "\n")


def rolling_median(xs, n=15):
    out = []
    for i in range(len(xs)):
        w = sorted(xs[max(0, i - n // 2): i + n // 2 + 1])
        out.append(w[len(w) // 2])
    return out


def index_chart(d, demo, path):
    """each frame's fps divided by 100, every renderer on one fixed scale
    (1.00 = 100 fps), so noise in one renderer doesn't move the others"""
    series = []
    for ref, label, color in REFS:
        r = latest(d, demo, ref)
        if not r:
            continue
        ys = [(1000.0 / ms) / BASE_FPS if ms > 0 else 0 for ms in r["frame_ms"]]
        series.append((label, color, rolling_median(ys), r["fps"] / BASE_FPS, r["fps"]))
    if not series:
        return False
    width, height, left, right, top, bottom = 900, 336, 56, 190, 66, 36
    n = max(len(s[2]) for s in series)
    vmax = max(1.2, max(max(s[2]) for s in series) * 1.05)
    px = lambda i: left + i * (width - left - right) / max(n - 1, 1)
    py = lambda v: top + (1 - v / vmax) * (height - top - bottom)
    out = [f"<svg xmlns='http://www.w3.org/2000/svg' width='{width}' height='{height}' viewBox='0 0 {width} {height}'>",
           f"<rect width='100%' height='100%' fill='{SURFACE}'/>",
           svg_text(16, 22, f"{demo}, build {build_of(d)} ({run_date(d)}): fps per frame / {BASE_FPS}, higher is faster", 14, TEXT, weight="600"),
           svg_text(16, 38, f"{d['system']['cpu']} / {gpu_of(d).split('/')[0]}; median of 15 frames", 11, TEXT2),
           svg_text(16, 53, f"1.00 = {BASE_FPS} fps, so 1.09 = 109 fps; the same fixed scale on every chart", 11, TEXT2)]
    step = next(x for x in (0.5, 1, 2, 5, 10, 20, 50) if vmax / x <= 8)
    v = 0.0
    while v <= vmax:
        out.append(f"<line x1='{left}' x2='{width-right}' y1='{py(v):.1f}' y2='{py(v):.1f}' stroke='{GRID}' stroke-width='{1.5 if abs(v-1)<1e-6 else 1}'/>")
        out.append(svg_text(left - 6, py(v) + 4, f"{v:.1f}" if step < 1 else f"{v:.0f}", 11, TEXT2, "end"))
        v += step
    for i in range(0, n, max(1, n // 6)):
        out.append(svg_text(px(i), height - bottom + 16, str(i), 11, TEXT2, "middle"))
    out.append(svg_text((left + width - right) / 2, height - 6, "frame", 11, TEXT2, "middle"))
    labels = []
    for label, color, ys, overall, fps in series:
        pts = " ".join(f"{px(i):.1f},{py(y):.1f}" for i, y in enumerate(ys))
        out.append(f"<polyline points='{pts}' fill='none' stroke='{color}' stroke-width='2' stroke-linejoin='round'/>")
        labels.append([py(ys[-1]) + 4, f"{label} {overall:.2f} ({fps:.0f} fps)", color])
    labels.sort()
    for k in range(1, len(labels)):		# keep end labels 14 px apart
        labels[k][0] = max(labels[k][0], labels[k-1][0] + 14)
    for y, text, color in labels:
        out.append(f"<rect x='{width - right + 8}' y='{y - 9:.1f}' width='8' height='8' rx='2' fill='{color}'/>")
        out.append(svg_text(width - right + 20, y, text, 12, TEXT))
    out.append("</svg>")
    with open(path, "w", encoding="utf-8") as f:
        f.write("\n".join(out) + "\n")
    return True


def main():
    files = sorted(load(), key=build_num, reverse=True)		# newest build first
    os.makedirs(OUT, exist_ok=True)
    rows, table, images = [], [], []
    table.append("| Machine | GPU | Demo | Resolution | Build | Software | OpenGL | Vulkan | Software / OpenGL | Vulkan / OpenGL |")
    table.append("|---|---|---|---|---|---|---|---|---|---|")
    for d in files:
        for demo in demos(d):
            got = {ref: latest(d, demo, ref) for ref, _, _ in REFS}
            any_run = next(r for r in got.values() if r)
            row = {"machine": f"{d['system']['cpu']} ({d['system']['logical_cores']} threads)",
                   "detail": f"{demo}; build {any_run['build'].split()[-1]}; {any_run['width']}x{any_run['height']}; {gpu_of(d)}"}
            for ref, _, _ in REFS:
                row[ref] = got[ref]["fps"] if got[ref] else None
            rows.append(row)
            cell = lambda r: (f"{r['fps']:.1f} (1% low {1000 / r['p99_ms']:.0f})" if r and r.get("p99_ms") else "–")
            ratio = (f"{got['soft']['fps'] / got['gl']['fps']:.2f}x" if got["soft"] and got["gl"] else "–")
            vkratio = (f"{got['vk']['fps'] / got['gl']['fps']:.2f}x" if got["vk"] and got["gl"] else "–")
            table.append(f"| {d['system']['cpu']}, {d['system']['logical_cores']} threads | {gpu_of(d)} | {demo} | "
                         f"{any_run['width']}x{any_run['height']} | {any_run['build'].split()[-1]} | "
                         f"{cell(got['soft'])} | {cell(got['gl'])} | {cell(got['vk'])} | {ratio} | {vkratio} |")
            name = f"index-{d['_name']}-{demo}.svg"
            if index_chart(d, demo, os.path.join(OUT, name)):
                def said(ref, label):
                    r = got[ref]
                    return f"{label} {r['fps'] / BASE_FPS:.2f} ({r['fps']:.0f} fps)" if r else None
                parts = [p for p in (said("gl", "OpenGL"), said("vk", "Vulkan"), said("soft", "software")) if p]
                images.append(f"**{demo}, build {build_of(d)}, {run_date(d)}{' (newest)' if d is files[0] else ' (older build)'}:** "
                              + "; ".join(parts) + ".\n\n"
                              f"![{demo}, build {build_of(d)}: each renderer's fps per frame divided by {BASE_FPS}](docs/bench/{name})")
    if not rows:
        print("no results in benchmarks/")
        return
    fps_chart(rows, os.path.join(OUT, "fps-by-machine.svg"))

    block = ("<!-- bench:begin -->\n![timedemo fps by machine](docs/bench/fps-by-machine.svg)\n\n"
             + "\n".join(table) + "\n\n"
             + f"Each chart below is one benchmark run (one machine, one demo, one build), newest build first. "
             f"Every renderer, OpenGL included, is drawn on the same fixed scale: fps on each frame divided by "
             f"{BASE_FPS}, so 1.00 = {BASE_FPS} fps and 1.09 = {BASE_FPS * 109 // 100} fps, higher is faster. "
             "Noise in one renderer's fps doesn't move the others' lines.\n\n"
             + "\n\n".join(images) + "\n<!-- bench:end -->")
    with open(DOC, encoding="utf-8") as f:
        doc = f.read()
    if "<!-- bench:begin -->" not in doc:
        print("MODERN_CHANGES.md has no <!-- bench:begin --> marker; charts written only")
        return
    doc = re.sub(r"<!-- bench:begin -->.*?<!-- bench:end -->", lambda m: block, doc, flags=re.S)
    with open(DOC, "w", encoding="utf-8") as f:
        f.write(doc)
    print(f"{len(files)} file(s), {len(rows)} row(s): charts and table updated")


if __name__ == "__main__":
    main()
