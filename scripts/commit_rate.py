#!/usr/bin/env python3
"""Draw commits per hour on main (UTC) as an SVG bar chart, from git history.

    python3 scripts/commit_rate.py [ref] [--until TIME]
    python3 scripts/commit_rate.py 2b298d0 --until 2026-12-15T04:59:59Z   # the committed chart

The committed chart is a fixed snapshot of the first day of work and the
night after it (a test of what got done while the owner was asleep), made
with --until set to the end of the owner's day. It is not redrawn with
new commits.

Writes docs/commits-per-hour.svg and docs/commits-per-hour.csv. Optional
shaded periods (for example while the owner was away) come from
docs/commit-markers.json:

    [{"from": "2026-12-15T04:00Z", "to": "2026-12-15T12:00Z", "label": "Owner asleep"}]

Times are UTC. Every commit reachable from the ref counts once (merges too).
"""
import datetime as dt
import json
import os
import subprocess
import sys

ARGS = sys.argv[1:]
UNTIL = None
if "--until" in ARGS:
    i = ARGS.index("--until")
    UNTIL = ARGS[i + 1]
    del ARGS[i:i + 2]
REF = ARGS[0] if ARGS else "HEAD"
ROOT = subprocess.check_output(["git", "rev-parse", "--show-toplevel"]).decode().strip()
SVG = os.path.join(ROOT, "docs", "commits-per-hour.svg")
CSV = os.path.join(ROOT, "docs", "commits-per-hour.csv")
MARKERS = os.path.join(ROOT, "docs", "commit-markers.json")

BAR = "#257de0"          # categorical slot 1
SURFACE = "#ffffff"
INK = "#1f1f1f"
INK2 = "#5c5c5c"
GRID = "#e7e7e7"
BAND = "#f1f1f1"


def utc(s):
    return dt.datetime.fromisoformat(s.replace("Z", "+00:00")).astimezone(dt.timezone.utc)


def main():
    cmd = ["git", "log", "--format=%ct", REF]
    if UNTIL:
        cmd.insert(2, "--until=" + UNTIL)
    stamps = [int(x) for x in subprocess.check_output(cmd).decode().split()]
    hours = {}
    for t in stamps:
        h = dt.datetime.fromtimestamp(t, dt.timezone.utc).replace(minute=0, second=0)
        hours[h] = hours.get(h, 0) + 1
    first, last = min(hours), max(hours)
    markers = json.load(open(MARKERS)) if os.path.exists(MARKERS) else []
    for m in markers:
        # show a shaded period in full, even if no commits came after it
        end = utc(m["to"]).replace(minute=0, second=0)
        if end > last and not UNTIL:
            last = end
    seq = []
    h = first
    while h <= last:
        seq.append((h, hours.get(h, 0)))
        h += dt.timedelta(hours=1)

    with open(CSV, "w") as f:
        f.write("hour_utc,commits\n")
        for h, n in seq:
            f.write(f"{h:%Y-%m-%dT%H:00Z},{n}\n")

    W, H = 940, 360
    L, R, T, B = 56, 20, 78, 70
    pw, ph = W - L - R, H - T - B
    n = len(seq)
    slot = pw / n
    bw = max(2.0, slot - 2)                      # 2px surface gap between bars
    vmax = max(c for _, c in seq)
    step = 5 if vmax <= 30 else 10
    ymax = step * (vmax // step + 1)

    def x(i):
        return L + i * slot

    def y(v):
        return T + ph - ph * v / ymax

    o = [f'<svg xmlns="http://www.w3.org/2000/svg" viewBox="0 0 {W} {H}" width="{W}" height="{H}" '
         f'font-family="-apple-system,Segoe UI,Helvetica,Arial,sans-serif">',
         f'<rect width="{W}" height="{H}" fill="{SURFACE}"/>',
         f'<text x="{L}" y="30" font-size="17" font-weight="600" fill="{INK}">Commits per hour on main (UTC)</text>',
         f'<text x="{L}" y="52" font-size="13" fill="{INK2}">{len(stamps)} commits from '
         f'{first:%Y-%m-%d %H:00} to {max(hours):%Y-%m-%d %H:00} UTC; busiest hour {vmax}</text>']

    # shaded periods, behind everything
    for m in markers:
        a, b = utc(m["from"]), utc(m["to"])
        i0 = max(0.0, (a - first).total_seconds() / 3600)
        i1 = min(float(n), (b - first).total_seconds() / 3600)
        if b > last + dt.timedelta(hours=1):
            m = dict(m, label=m.get("label", "") + " (until " + b.strftime("%H:%M") + " UTC)")
        if i1 <= 0 or i0 >= n:
            continue
        x0, x1 = x(i0), x(i1)
        o.append(f'<rect x="{x0:.1f}" y="{T}" width="{x1 - x0:.1f}" height="{ph}" fill="{BAND}"/>')
        label = m.get("label", "")
        if len(label) * 6.5 + 8 < x1 - x0:
            lx, anchor = (x0 + x1) / 2, "middle"
        else:                                    # narrow band: end the label at its right edge
            lx, anchor = x1 - 4, "end"
        o.append(f'<text x="{lx:.1f}" y="{T + 14}" font-size="12" text-anchor="{anchor}" '
                 f'fill="{INK2}">{label}</text>')

    for v in range(0, ymax + 1, step):
        o.append(f'<line x1="{L}" x2="{W - R}" y1="{y(v):.1f}" y2="{y(v):.1f}" stroke="{GRID}" stroke-width="1"/>')
        o.append(f'<text x="{L - 8}" y="{y(v) + 4:.1f}" font-size="11" text-anchor="end" fill="{INK2}">{v}</text>')

    for i, (h, c) in enumerate(seq):
        if not c:
            continue
        top, bh = y(c), ph * c / ymax
        r = min(4, bw / 2, bh)
        bx = x(i) + (slot - bw) / 2
        # rounded top, square base on the baseline
        o.append(f'<path d="M{bx:.1f},{T + ph:.1f} V{top + r:.1f} Q{bx:.1f},{top:.1f} {bx + r:.1f},{top:.1f} '
                 f'H{bx + bw - r:.1f} Q{bx + bw:.1f},{top:.1f} {bx + bw:.1f},{top + r:.1f} V{T + ph:.1f} Z" '
                 f'fill="{BAR}"><title>{h:%Y-%m-%d %H:00} UTC: {c} commits</title></path>')

    every = 3 if n <= 48 else 6
    dated = False
    for i, (h, _) in enumerate(seq):
        if h.hour % every:
            continue
        cx = x(i)
        o.append(f'<line x1="{cx:.1f}" x2="{cx:.1f}" y1="{T + ph}" y2="{T + ph + 4}" stroke="{INK2}"/>')
        o.append(f'<text x="{cx:.1f}" y="{T + ph + 18}" font-size="11" text-anchor="middle" fill="{INK2}">{h:%H:00}</text>')
        if h.hour == 0 or not dated:
            dated = True
            o.append(f'<text x="{cx:.1f}" y="{T + ph + 34}" font-size="11" text-anchor="middle" fill="{INK}">{h:%b %d}</text>')
    o.append(f'<line x1="{L}" x2="{W - R}" y1="{T + ph}" y2="{T + ph}" stroke="{INK2}" stroke-width="1"/>')
    o.append(f'<text x="{L}" y="{H - 10}" font-size="11" fill="{INK2}">Drawn by scripts/commit_rate.py from git history; '
             f'hourly counts in docs/commits-per-hour.csv.</text>')
    o.append("</svg>")
    open(SVG, "w").write("\n".join(o) + "\n")
    print(f"{SVG}: {len(stamps)} commits over {n} hours")


if __name__ == "__main__":
    main()
