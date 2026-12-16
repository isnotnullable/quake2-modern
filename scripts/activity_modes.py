#!/usr/bin/env python3
"""Work done with the owner giving feedback against work done by AI left alone.

    python3 scripts/activity_modes.py --messages <owner-messages.csv> [--until TIME]
    python3 scripts/activity_modes.py [--until TIME]          # reuse docs/activity/periods.json

The owner's feedback reaches the AI as messages in the project's chat. A
"with owner" period starts at an owner message and runs on while the next
message comes within 45 minutes, plus 30 minutes after the last one (time
for the AI to act on it). Everything else, from the first commit of the
repository on, counts as "alone". --messages takes a CSV whose first column
is each owner message's UTC time (created_at_utc); only the periods made from
it are written to the repository (docs/activity/periods.json), never the
messages themselves.

For every period it counts, from git history on main:
  * commits written (non-merge commits, by author time),
  * pull requests merged (merge commits "Merge PR #N", by merge time),
  * lines changed by those pull requests (diff of the merge against main
    before it, leaving out third_party/ and images and data files:
    svg, png, jpg, json, csv).

Writes docs/activity/periods.json, docs/activity/periods.csv and
docs/activity/with-owner-vs-alone.svg (commits written per hour, split by
mode), and prints the totals as a Markdown table. Times are UTC.
"""
import csv
import datetime as dt
import json
import os
import re
import subprocess
import sys

GAP = dt.timedelta(minutes=45)
TAIL = dt.timedelta(minutes=30)
START = "2026-12-14T17:17:00Z"           # the repository's first commit on main
SKIP = re.compile(r"^(third_party/|.*\.(svg|png|jpg|json|csv)$)")

ROOT = subprocess.check_output(["git", "rev-parse", "--show-toplevel"]).decode().strip()
OUT = os.path.join(ROOT, "docs", "activity")
PERIODS = os.path.join(OUT, "periods.json")

WITH = "#257de0"     # categorical slot 1
ALONE = "#e0802b"    # categorical slot 2
SURFACE = "#ffffff"
INK = "#1f1f1f"
INK2 = "#5c5c5c"
GRID = "#e7e7e7"
BAND = "#eef4fc"


def utc(s):
    return dt.datetime.fromisoformat(s.replace("Z", "+00:00")).astimezone(dt.timezone.utc)


def iso(t):
    return t.strftime("%Y-%m-%dT%H:%MZ")


def git(*a):
    return subprocess.check_output(["git", "-C", ROOT] + list(a)).decode()


def owner_periods(path):
    times = sorted(utc(r[0]) for i, r in enumerate(csv.reader(open(path))) if i and r)
    ses = []
    for t in times:
        if ses and t - ses[-1][1] <= GAP:
            ses[-1][1] = t
        else:
            ses.append([t, t])
    return [(a, b + TAIL) for a, b in ses]


def main():
    args = sys.argv[1:]
    opt = {}
    for k in ("--messages", "--until"):
        if k in args:
            i = args.index(k)
            opt[k] = args[i + 1]
            del args[i:i + 2]
    ref = args[0] if args else "origin/main"
    start = utc(START)
    end = utc(opt["--until"]) if "--until" in opt else dt.datetime.now(dt.timezone.utc).replace(second=0, microsecond=0)

    if "--messages" in opt:
        owner = owner_periods(opt["--messages"])
    else:
        owner = [(utc(p["from"]), utc(p["to"])) for p in json.load(open(PERIODS)) if p["mode"] == "with owner"]

    segs, cur = [], start
    for a, b in owner:
        if b <= start or a >= end:
            continue
        a, b = max(a, start), min(b, end)
        if a > cur:
            segs.append(["alone", cur, a])
        segs.append(["with owner", a, b])
        cur = b
    if cur < end:
        segs.append(["alone", cur, end])

    def mode_at(t):
        for m, a, b in segs:
            if a <= t < b:
                return m
        return None

    commits = []
    for line in git("log", "--no-merges", "--format=%at", ref).split():
        t = dt.datetime.fromtimestamp(int(line), dt.timezone.utc)
        if start <= t < end:
            commits.append(t)

    prs, seen = [], set()
    for line in git("log", "--merges", "--format=%H%x09%ct%x09%s", ref).splitlines():
        h, ct, s = line.split("\t", 2)
        m = re.match(r"Merge (?:PR #|pull request #)(\d+)", s)
        t = dt.datetime.fromtimestamp(int(ct), dt.timezone.utc)
        if not m or not start <= t < end or int(m.group(1)) in seen:
            continue
        seen.add(int(m.group(1)))
        n = 0
        for x in git("diff", "--numstat", h + "^1", h).splitlines():
            a, d, p = x.split("\t", 2)
            if a != "-" and not SKIP.match(p):
                n += int(a) + int(d)
        prs.append((t, int(m.group(1)), n))

    rows = []
    for m, a, b in segs:
        c = sum(1 for t in commits if a <= t < b)
        p = [x for x in prs if a <= x[0] < b]
        rows.append({"mode": m, "from": iso(a), "to": iso(b), "hours": round((b - a).total_seconds() / 3600, 2),
                     "commits": c, "prs_merged": len(p), "pr_lines": sum(x[2] for x in p),
                     "prs": " ".join(f"#{x[1]}" for x in sorted(p))})

    os.makedirs(OUT, exist_ok=True)
    json.dump([{"mode": r["mode"], "from": r["from"], "to": r["to"]} for r in rows], open(PERIODS, "w"), indent=1)
    with open(os.path.join(OUT, "periods.csv"), "w", newline="") as f:
        w = csv.DictWriter(f, fieldnames=list(rows[0]))
        w.writeheader()
        w.writerows(rows)

    print("| | hours | commits written | per hour | PRs merged | per hour | PR lines changed | per hour |")
    print("|---|---:|---:|---:|---:|---:|---:|---:|")
    for m in ("with owner", "alone"):
        R = [r for r in rows if r["mode"] == m]
        h = sum(r["hours"] for r in R)
        c = sum(r["commits"] for r in R)
        p = sum(r["prs_merged"] for r in R)
        n = sum(r["pr_lines"] for r in R)
        print(f"| {m} | {h:.1f} | {c} | {c / h:.1f} | {p} | {p / h:.2f} | {n:,} | {n / h:,.0f} |")

    draw(segs, commits, start, end, mode_at)


def draw(segs, commits, start, end, mode_at):
    first = start.replace(minute=0)
    hours = []
    h = first
    while h < end:
        hours.append(h)
        h += dt.timedelta(hours=1)
    cnt = {h: [0, 0] for h in hours}
    for t in commits:
        cnt[t.replace(minute=0, second=0, microsecond=0)][0 if mode_at(t) == "with owner" else 1] += 1

    W, H = 940, 380
    L, R, T, B = 56, 20, 96, 70
    pw, ph = W - L - R, H - T - B
    n = len(hours)
    slot = pw / n
    bw = max(2.0, slot - 2)
    vmax = max(sum(v) for v in cnt.values())
    step = 5 if vmax <= 30 else 10
    ymax = step * (vmax // step + 1)

    def x(i):
        return L + i * slot

    def y(v):
        return T + ph - ph * v / ymax

    def xt(t):
        return L + (t - first).total_seconds() / 3600 * slot

    o = [f'<svg xmlns="http://www.w3.org/2000/svg" viewBox="0 0 {W} {H}" width="{W}" height="{H}" '
         f'font-family="-apple-system,Segoe UI,Helvetica,Arial,sans-serif">',
         f'<rect width="{W}" height="{H}" fill="{SURFACE}"/>',
         f'<text x="{L}" y="30" font-size="17" font-weight="600" fill="{INK}">Commits written per hour: with the owner giving feedback, and AI left alone</text>',
         f'<text x="{L}" y="52" font-size="13" fill="{INK2}">{len(commits)} commits on main from {start:%Y-%m-%d %H:%M} to {end:%Y-%m-%d %H:%M} UTC; '
         f'shaded: the owner was writing to the AI</text>']
    lx = L
    for col, lab in ((WITH, "with the owner"), (ALONE, "AI alone")):
        o.append(f'<rect x="{lx}" y="64" width="12" height="12" rx="2" fill="{col}"/>')
        o.append(f'<text x="{lx + 18}" y="74" font-size="12" fill="{INK}">{lab}</text>')
        lx += 130
    for m, a, b in segs:
        if m == "with owner":
            o.append(f'<rect x="{xt(a):.1f}" y="{T}" width="{xt(b) - xt(a):.1f}" height="{ph}" fill="{BAND}"/>')
    for v in range(0, ymax + 1, step):
        o.append(f'<line x1="{L}" x2="{W - R}" y1="{y(v):.1f}" y2="{y(v):.1f}" stroke="{GRID}"/>')
        o.append(f'<text x="{L - 8}" y="{y(v) + 4:.1f}" font-size="11" text-anchor="end" fill="{INK2}">{v}</text>')
    for i, h in enumerate(hours):
        w_, a_ = cnt[h]
        bx = x(i) + (slot - bw) / 2
        base = 0
        for c, col, lab in ((w_, WITH, "with the owner"), (a_, ALONE, "AI alone")):
            if not c:
                continue
            o.append(f'<rect x="{bx:.1f}" y="{y(base + c):.1f}" width="{bw:.1f}" height="{y(base) - y(base + c):.1f}" '
                     f'fill="{col}"><title>{h:%Y-%m-%d %H:00} UTC: {c} commits, {lab}</title></rect>')
            base += c
    dated = None
    for i, h in enumerate(hours):
        if h.hour % 6:
            continue
        cx = x(i)
        o.append(f'<line x1="{cx:.1f}" x2="{cx:.1f}" y1="{T + ph}" y2="{T + ph + 4}" stroke="{INK2}"/>')
        o.append(f'<text x="{cx:.1f}" y="{T + ph + 18}" font-size="11" text-anchor="middle" fill="{INK2}">{h:%H:00}</text>')
        if h.date() != dated:
            dated = h.date()
            o.append(f'<text x="{cx:.1f}" y="{T + ph + 34}" font-size="11" text-anchor="middle" fill="{INK}">{h:%b %d}</text>')
    o.append(f'<line x1="{L}" x2="{W - R}" y1="{T + ph}" y2="{T + ph}" stroke="{INK2}"/>')
    o.append(f'<text x="{L}" y="{H - 10}" font-size="11" fill="{INK2}">Drawn by scripts/activity_modes.py from git history; '
             f'periods and counts in docs/activity/periods.csv.</text>')
    o.append("</svg>")
    path = os.path.join(OUT, "with-owner-vs-alone.svg")
    open(path, "w").write("\n".join(o) + "\n")
    print(f"{path}: {len(commits)} commits over {n} hours")


if __name__ == "__main__":
    main()
