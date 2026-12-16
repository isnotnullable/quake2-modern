#!/usr/bin/env python3
"""Renderer test suite report (tools/rendertest).

    python3 report.py <results dir> [--hashes <other results dir>] [--out <dir>]

Reads what run-suite wrote (<demo>.json, <demo>.csv, <demo>_<renderer>.frames.csv)
and writes into --out (default: the results dir):

  report.md                 the summary: per demo and pair of renderers, how
                            many frames are identical, the mean RGB difference,
                            the share of visibly different pixels, the 99th
                            percentile and the worst frame
  overview.svg              mean RGB difference of every demo, per pair
  <demo>-diff.svg           the per-frame difference over the whole demo

With --hashes, every renderer's frame hashes are checked against the same
renderer in another results folder (another machine, or another run): the
software renderer should give the same pixels everywhere.

Python 3 standard library only.
"""
import argparse, csv, glob, json, os, sys

# chart colours: the first three slots of the validated categorical palette
# (light surface), one per pair of renderers, always in this order
SLOTS = ['#257de0', '#f47230', '#00b894']
TEXT, TEXT2, GRID, SURFACE = '#191919', '#666666', '#e6e6e6', '#ffffff'
NAMES = {'soft': 'Software', 'gl': 'OpenGL', 'vk': 'Vulkan'}


def pretty(name):
    return NAMES.get(name, name)


def load_demo(results, demo):
    with open(os.path.join(results, demo + '.json')) as f:
        summary = json.load(f)
    series = {}
    path = os.path.join(results, demo + '.csv')
    if os.path.exists(path):
        with open(path, newline='') as f:
            r = csv.reader(f)
            head = next(r)
            cols = {h: i for i, h in enumerate(head)}
            pairs = [(p['a'], p['b']) for p in summary['pairs']]
            for a, b in pairs:
                series[(a, b)] = []
            ti = cols['time']
            t0 = None
            for row in r:
                t = int(row[ti])
                if t0 is None:
                    t0 = t
                for a, b in pairs:
                    series[(a, b)].append(((t - t0) / 1000.0, float(row[cols['%s_%s_mad' % (a, b)]])))
    return summary, series


def nice_max(v):
    for m in (0.4, 1, 2, 4, 8, 12, 16, 20, 24, 32, 40, 60, 80, 100, 160, 200, 256):
        if v <= m:
            return m
    return 255


def esc(s):
    return s.replace('&', '&amp;').replace('<', '&lt;').replace('>', '&gt;')


def svg_lines(title, subtitle, series, width=960, height=300):
    """Per-frame mean RGB difference; each pair one line (averaged over
    windows so a long demo fits), the worst frame of each window as a faint
    band would hide the line, so the window maximum is listed in report.md
    instead."""
    left, right, top, bottom = 56, 150, 54, 40
    pw, ph = width - left - right, height - top - bottom
    tmax = max((s[-1][0] for s in series.values() if s), default=1) or 1
    window = max(1, int(max(len(s) for s in series.values()) / pw))
    pts = {}
    ymax = 0
    for k, s in series.items():
        out = []
        for i in range(0, len(s), window):
            chunk = s[i:i + window]
            v = sum(c[1] for c in chunk) / len(chunk)
            out.append((chunk[0][0], v))
            ymax = max(ymax, v)
        pts[k] = out
    ymax = nice_max(ymax * 1.1 if ymax else 1)
    o = ['<svg xmlns="http://www.w3.org/2000/svg" width="%d" height="%d" viewBox="0 0 %d %d" font-family="Helvetica, Arial, sans-serif">' % (width, height, width, height),
         '<rect width="100%%" height="100%%" fill="%s"/>' % SURFACE,
         '<text x="%d" y="22" font-size="15" font-weight="600" fill="%s">%s</text>' % (left, TEXT, esc(title)),
         '<text x="%d" y="40" font-size="12" fill="%s">%s</text>' % (left, TEXT2, esc(subtitle))]
    for i in range(5):
        y = top + ph - ph * i / 4
        v = ymax * i / 4
        o.append('<line x1="%d" x2="%d" y1="%.1f" y2="%.1f" stroke="%s" stroke-width="1"/>' % (left, left + pw, y, y, GRID))
        o.append('<text x="%d" y="%.1f" font-size="11" fill="%s" text-anchor="end">%s</text>' % (left - 6, y + 4, TEXT2, ('%.2f' % v).rstrip('0').rstrip('.')))
    step = next(s for s in (10, 30, 60, 120, 300, 600) if tmax / s <= 10)
    t = 0
    while t <= tmax:
        x = left + pw * t / tmax
        o.append('<text x="%.1f" y="%d" font-size="11" fill="%s" text-anchor="middle">%s</text>' % (x, top + ph + 16, TEXT2, '%d:%02d' % (t // 60, t % 60)))
        t += step
    o.append('<text x="%d" y="%d" font-size="11" fill="%s">game time (min:s)</text>' % (left + pw - 100, top + ph + 32, TEXT2))
    o.append('<text transform="translate(14 %d) rotate(-90)" font-size="11" fill="%s" text-anchor="middle">mean RGB difference (0-255)</text>' % (top + ph // 2, TEXT2))
    ends = []
    for idx, (k, p) in enumerate(pts.items()):
        if not p:
            continue
        d = ' '.join('%s%.1f,%.1f' % ('M' if i == 0 else 'L', left + pw * t / tmax, top + ph - ph * min(v, ymax) / ymax) for i, (t, v) in enumerate(p))
        o.append('<path d="%s" fill="none" stroke="%s" stroke-width="2" stroke-linejoin="round"/>' % (d, SLOTS[idx % 3]))
        mean = sum(v for _, s in [(0, series[k])] for _, v in s) / len(series[k])
        ends.append((top + ph - ph * min(p[-1][1], ymax) / ymax, idx, '%s vs %s' % (pretty(k[0]), pretty(k[1])), mean))
    # direct labels at the right end, spread so they don't collide
    ends.sort()
    last = -1e9
    for y, idx, label, mean in ends:
        y = max(y, last + 30)
        last = y
        o.append('<rect x="%d" y="%.1f" width="10" height="3" rx="1" fill="%s"/>' % (left + pw + 8, y - 2, SLOTS[idx % 3]))
        o.append('<text x="%d" y="%.1f" font-size="12" fill="%s">%s</text>' % (left + pw + 22, y + 3, TEXT, esc(label)))
        o.append('<text x="%d" y="%.1f" font-size="11" fill="%s">mean %.2f</text>' % (left + pw + 22, y + 17, TEXT2, mean))
    o.append('</svg>')
    return '\n'.join(o)


def svg_overview(rows, pairs, width=960):
    """Horizontal grouped bars: each demo, mean RGB difference per pair."""
    left, right, top = 190, 70, 70
    bar, gap, group_gap = 8, 2, 12
    gh = len(pairs) * (bar + gap) - gap
    height = top + len(rows) * (gh + group_gap) + 30
    pw = width - left - right
    vmax = nice_max(max((r['pairs'].get(p, {}).get('mean_diff', 0) for r in rows for p in pairs), default=1) * 1.05)
    o = ['<svg xmlns="http://www.w3.org/2000/svg" width="%d" height="%d" viewBox="0 0 %d %d" font-family="Helvetica, Arial, sans-serif">' % (width, height, width, height),
         '<rect width="100%%" height="100%%" fill="%s"/>' % SURFACE,
         '<text x="16" y="22" font-size="15" font-weight="600" fill="%s">How far apart the renderers are, per demo</text>' % TEXT,
         '<text x="16" y="40" font-size="12" fill="%s">Mean RGB difference over every frame (0 = identical pixels, 255 = opposite)</text>' % TEXT2]
    lx = 16
    for idx, p in enumerate(pairs):
        label = '%s vs %s' % (pretty(p[0]), pretty(p[1]))
        o.append('<rect x="%d" y="50" width="10" height="10" rx="2" fill="%s"/>' % (lx, SLOTS[idx % 3]))
        o.append('<text x="%d" y="59" font-size="12" fill="%s">%s</text>' % (lx + 14, TEXT, esc(label)))
        lx += 24 + 7 * len(label)
    for i in range(5):
        x = left + pw * i / 4
        o.append('<line x1="%.1f" x2="%.1f" y1="%d" y2="%d" stroke="%s"/>' % (x, x, top - 4, height - 26, GRID))
        o.append('<text x="%.1f" y="%d" font-size="11" fill="%s" text-anchor="middle">%s</text>' % (x, height - 10, TEXT2, ('%.2f' % (vmax * i / 4)).rstrip('0').rstrip('.')))
    y = top
    for r in rows:
        o.append('<text x="%d" y="%.1f" font-size="12" fill="%s" text-anchor="end">%s</text>' % (left - 8, y + gh / 2 + 4, TEXT, esc(r['demo'])))
        for idx, p in enumerate(pairs):
            v = r['pairs'].get(p, {}).get('mean_diff')
            if v is not None:
                w = max(pw * v / vmax, 1)
                o.append('<rect x="%d" y="%d" width="%.1f" height="%d" rx="2" fill="%s"/>' % (left, y, w, bar, SLOTS[idx % 3]))
                if idx == 0 or v > vmax * 0.02:
                    o.append('<text x="%.1f" y="%d" font-size="10" fill="%s">%.2f</text>' % (left + w + 4, y + bar - 1, TEXT2, v))
            y += bar + gap
        y += group_gap - gap
    o.append('</svg>')
    return '\n'.join(o)


def read_hashes(path):
    out = {}
    with open(path) as f:
        for line in f:
            if line[0].isdigit():
                p = line.strip().split(',')
                out[int(p[0])] = (int(p[1]), p[3])
    return out


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument('results')
    ap.add_argument('--hashes', help='another results folder to check every renderer\'s frame hashes against')
    ap.add_argument('--out')
    ap.add_argument('--title', default='Renderer test suite')
    a = ap.parse_args()
    out = a.out or a.results
    os.makedirs(out, exist_ok=True)

    order = []
    here = os.path.dirname(os.path.abspath(__file__))
    with open(os.path.join(here, 'demos.txt')) as f:
        for line in f:
            if line.strip() and not line.startswith('#'):
                order.append(line.split()[0])
    found = [os.path.basename(p)[:-5] for p in glob.glob(os.path.join(a.results, '*.json'))]
    demos = [d for d in order if d in found] + sorted(d for d in found if d not in order)

    rows, pairs = [], []
    md = ['# %s' % a.title, '']
    for demo in demos:
        summary, series = load_demo(a.results, demo)
        row = {'demo': demo, 'frames': summary['frames'], 'complete': summary['complete'], 'pairs': {}}
        for p in summary['pairs']:
            key = (p['a'], p['b'])
            if key not in pairs:
                pairs.append(key)
            row['pairs'][key] = p
        rows.append(row)
        if series:
            mins = summary['frames'] / summary['fps'] / 60
            svg = svg_lines('%s: difference between the renderers, frame by frame' % demo,
                            '%d frames at %d fps of game time (%.1f min), %dx%d; lines averaged over short windows'
                            % (summary['frames'], summary['fps'], mins, summary['width'], summary['height']), series)
            with open(os.path.join(out, demo + '-diff.svg'), 'w') as f:
                f.write(svg)

    if rows:
        with open(os.path.join(out, 'overview.svg'), 'w') as f:
            f.write(svg_overview(rows, pairs))
        md += ['![Mean RGB difference per demo](overview.svg)', '',
               'Mean difference: the average over every pixel and channel of |a - b|, 0 to 255. '
               'Visible: the share of pixels where some channel differs by more than 16 levels. '
               'p99: 99% of frames differ less than this. Identical: frames whose pixels match exactly.', '']
        for key in pairs:
            md += ['## %s vs %s' % (pretty(key[0]), pretty(key[1])), '',
                   '| Demo | Frames | Identical | Mean difference | Visible | p99 | Worst frame |',
                   '|---|---:|---:|---:|---:|---:|---|']
            for r in rows:
                p = r['pairs'].get(key)
                if not p:
                    continue
                worst = max(p['worst_frames'], key=lambda w: w['mean_diff'], default=None)
                md.append('| %s%s | %d | %d (%.1f%%) | %.2f | %.2f%% | %.2f | %s |' % (
                    r['demo'], '' if r['complete'] else ' (incomplete)', p['frames'], p['identical'],
                    100.0 * p['identical'] / p['frames'] if p['frames'] else 0, p['mean_diff'],
                    p['pct_visible'], p['p99'],
                    '%d (%.2f)' % (worst['frame'], worst['mean_diff']) if worst else '-'))
            md.append('')
        md += ['## Per demo', '']
        for r in rows:
            if os.path.exists(os.path.join(out, r['demo'] + '-diff.svg')):
                md += ['![%s](%s-diff.svg)' % (r['demo'], r['demo']), '']

    if a.hashes:
        md += ['## Same renderer, two runs', '',
               'Every frame\'s pixel hash against the same renderer in `%s`.' % a.hashes, '',
               '| Demo | Renderer | Frames here | Frames there | Same frames | First different |', '|---|---|---:|---:|---:|---|']
        for path in sorted(glob.glob(os.path.join(a.results, '*.frames.csv'))):
            name = os.path.basename(path)[:-len('.frames.csv')]
            other = os.path.join(a.hashes, os.path.basename(path))
            if not os.path.exists(other):
                continue
            demo, ref = name.rsplit('_', 1)
            h1, h2 = read_hashes(path), read_hashes(other)
            common = sorted(set(h1) & set(h2))
            same = sum(1 for k in common if h1[k] == h2[k])
            first = next((k for k in common if h1[k] != h2[k]), None)
            md.append('| %s | %s | %d | %d | %d | %s |' % (demo, pretty(ref), len(h1), len(h2), same,
                                                          '-' if first is None else str(first)))
        md.append('')

    with open(os.path.join(out, 'report.md'), 'w') as f:
        f.write('\n'.join(md))
    print('wrote', os.path.join(out, 'report.md'))


if __name__ == '__main__':
    main()
