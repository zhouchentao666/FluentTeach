#!/usr/bin/env python3
"""Compile the shipped Lucide SVG icon set into a compact C++ stroke table.

The SVGs in tools/icons/ are unmodified upstream Lucide icons (ISC license,
24x24, stroke-width 2, round caps/joins). We parse every path/circle/rect/line/
polyline into polylines on the same 24-unit grid; curves are sampled. At runtime
Painter::line (capsule distance field, round caps) draws each polyline, so the
rendered icons are the real Lucide outlines -- no hand-drawn approximations.
"""
import os
import re
import math
import xml.etree.ElementTree as ET

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
ICONS = os.path.join(ROOT, "tools", "icons")
NUM = re.compile(r"[-+]?(?:\d*\.\d+|\d+\.?)(?:[eE][-+]?\d+)?")
CMD = re.compile(r"([MmLlHhVvCcSsQqTtAaZz])")
NS = "{http://www.w3.org/2000/svg}"


def nums(s):
    return [float(x) for x in NUM.findall(s)]


def bezier(p0, p1, p2, p3, steps=12):
    out = []
    for i in range(1, steps + 1):
        t = i / steps
        u = 1 - t
        x = u**3 * p0[0] + 3*u*u*t*p1[0] + 3*u*t*t*p2[0] + t**3*p3[0]
        y = u**3 * p0[1] + 3*u*u*t*p1[1] + 3*u*t*t*p2[1] + t**3*p3[1]
        out.append((x, y))
    return out


def quad(p0, p1, p2, steps=10):
    out = []
    for i in range(1, steps + 1):
        t = i / steps
        u = 1 - t
        out.append((u*u*p0[0] + 2*u*t*p1[0] + t*t*p2[0],
                    u*u*p0[1] + 2*u*t*p1[1] + t*t*p2[1]))
    return out


def arc(p0, rx, ry, phi, large, sweep, p1, steps=16):
    # SVG endpoint -> centre parameterization (F.6.5), sampled as a polyline.
    if rx == 0 or ry == 0 or p0 == p1:
        return [p1]
    phi = math.radians(phi)
    cp, sp = math.cos(phi), math.sin(phi)
    dx2, dy2 = (p0[0]-p1[0])/2, (p0[1]-p1[1])/2
    x1p, y1p = cp*dx2 + sp*dy2, -sp*dx2 + cp*dy2
    rx, ry = abs(rx), abs(ry)
    lam = (x1p/rx)**2 + (y1p/ry)**2
    if lam > 1:
        k = math.sqrt(lam); rx *= k; ry *= k
    num = rx*rx*ry*ry - rx*rx*y1p*y1p - ry*ry*x1p*x1p
    den = rx*rx*y1p*y1p + ry*ry*x1p*x1p
    co = math.sqrt(max(0, num/den)) if den else 0
    if bool(large) == bool(sweep): co = -co
    cxp, cyp = co*rx*y1p/ry, -co*ry*x1p/rx
    cx = cp*cxp - sp*cyp + (p0[0]+p1[0])/2
    cy = sp*cxp + cp*cyp + (p0[1]+p1[1])/2
    def ang(ux, uy, vx, vy):
        d = math.hypot(ux, uy) * math.hypot(vx, vy)
        if d == 0: return 0
        a = math.acos(max(-1, min(1, (ux*vx+uy*vy)/d)))
        return -a if ux*vy - uy*vx < 0 else a
    th1 = ang(1, 0, (x1p-cxp)/rx, (y1p-cyp)/ry)
    dth = ang((x1p-cxp)/rx, (y1p-cyp)/ry, (-x1p-cxp)/rx, (-y1p-cyp)/ry)
    if not sweep and dth > 0: dth -= 2*math.pi
    elif sweep and dth < 0: dth += 2*math.pi
    out = []
    for i in range(1, steps + 1):
        th = th1 + dth*i/steps
        x = cp*rx*math.cos(th) - sp*ry*math.sin(th) + cx
        y = sp*rx*math.cos(th) + cp*ry*math.sin(th) + cy
        out.append((x, y))
    out[-1] = p1
    return out


def parse_path(d):
    """Return list of polylines (each a list of (x,y))."""
    toks = []
    for i, seg in enumerate(CMD.split(d)):
        if seg.strip() == "": continue
        if CMD.fullmatch(seg.strip()): toks.append((seg.strip(), []))
        else: toks.append((None, nums(seg)))
    # split() produces alternating [text, cmd, text, cmd...]; rebuild properly
    parts = CMD.split(d)
    commands = []
    pending = ""
    for seg in parts:
        seg = seg.strip()
        if not seg: continue
        if CMD.fullmatch(seg):
            if pending: commands.append((pending, None))  # shouldn't happen
            pending = seg
        else:
            commands.append((pending or "M", nums(seg)))
            pending = ""
    polys, cur, start = [], [], (0.0, 0.0)
    pos = (0.0, 0.0)
    lastc = None
    lastctrl = None
    for cmd, a in commands:
        rel = cmd.islower()
        c = cmd.upper()
        i = 0
        if c == "M":
            o = (pos[0] if rel else 0, pos[1] if rel else 0)
            p = (a[0] + o[0], a[1] + o[1])
            if len(cur) > 1: polys.append(cur)
            cur = [p]; start = p; pos = p
            i = 2
            while i + 1 < len(a):     # implicit lineto after moveto
                o = (pos[0] if rel else 0, pos[1] if rel else 0)
                q = (a[i] + o[0], a[i+1] + o[1])
                cur.append(q); pos = q; i += 2
        elif c == "L":
            while i + 1 < len(a):
                p = (a[i] + (pos[0] if rel else 0), a[i+1] + (pos[1] if rel else 0))
                cur.append(p); pos = p; i += 2
        elif c == "H":
            while i < len(a):
                p = (a[i] + (pos[0] if rel else 0), pos[1])
                cur.append(p); pos = p; i += 1
        elif c == "V":
            while i < len(a):
                p = (pos[0], a[i] + (pos[1] if rel else 0))
                cur.append(p); pos = p; i += 1
        elif c == "C":
            while i + 5 < len(a):
                o = pos[0] if rel else 0, pos[1] if rel else 0
                p1 = (a[i]+o[0], a[i+1]+o[1]); p2 = (a[i+2]+o[0], a[i+3]+o[1])
                p3 = (a[i+4]+o[0], a[i+5]+o[1])
                cur += bezier(pos, p1, p2, p3); pos = p3; lastctrl = p2; i += 6
        elif c == "S":
            while i + 3 < len(a):
                o = pos[0] if rel else 0, pos[1] if rel else 0
                p2 = (a[i]+o[0], a[i+1]+o[1]); p3 = (a[i+2]+o[0], a[i+3]+o[1])
                p1 = (2*pos[0]-lastctrl[0], 2*pos[1]-lastctrl[1]) if lastc in ("C", "S") and lastctrl else pos
                cur += bezier(pos, p1, p2, p3); pos = p3; lastctrl = p2; i += 4
        elif c == "Q":
            while i + 3 < len(a):
                o = pos[0] if rel else 0, pos[1] if rel else 0
                p1 = (a[i]+o[0], a[i+1]+o[1]); p2 = (a[i+2]+o[0], a[i+3]+o[1])
                cur += quad(pos, p1, p2); pos = p2; lastctrl = p1; i += 4
        elif c == "T":
            while i + 1 < len(a):
                o = pos[0] if rel else 0, pos[1] if rel else 0
                p2 = (a[i]+o[0], a[i+1]+o[1])
                p1 = (2*pos[0]-lastctrl[0], 2*pos[1]-lastctrl[1]) if lastc in ("Q", "T") and lastctrl else pos
                cur += quad(pos, p1, p2); pos = p2; lastctrl = p1; i += 2
        elif c == "A":
            while i + 6 < len(a):
                o = pos[0] if rel else 0, pos[1] if rel else 0
                p1 = (a[i+5]+o[0], a[i+6]+o[1])
                cur += arc(pos, a[i], a[i+1], a[i+2], a[i+3], a[i+4], p1)
                pos = p1; i += 7
        elif c == "Z":
            if cur:
                cur.append(start); polys.append(cur); cur = []; pos = start
        lastc = c
        if c not in ("C", "S", "Q", "T"): lastctrl = None
    if len(cur) > 1: polys.append(cur)
    return polys


def ellipse_poly(cx, cy, rx, ry, steps=28):
    return [(cx + rx*math.cos(2*math.pi*i/steps), cy + ry*math.sin(2*math.pi*i/steps))
            for i in range(steps + 1)]


def icon_polys(path):
    root = ET.parse(path).getroot()
    sw = float(root.attrib.get("stroke-width", 2))
    vb = root.attrib.get("viewBox", "0 0 24 24")
    v = nums(vb)
    sx = 24.0 / (v[2] if len(v) > 2 else 24)
    sy = 24.0 / (v[3] if len(v) > 3 else 24)
    ox, oy = (v[0], v[1]) if len(v) > 3 else (0, 0)
    polys = []
    def scale(pl): return [((x-ox)*sx, (y-oy)*sy) for x, y in pl]
    for el in root.iter():
        tag = el.tag.replace(NS, "")
        a = el.attrib
        if tag == "path" and "d" in a:
            polys += [scale(pl) for pl in parse_path(a["d"])]
        elif tag == "circle":
            polys.append(scale(ellipse_poly(float(a.get("cx", 0)), float(a.get("cy", 0)),
                                           float(a.get("r", 0)), float(a.get("r", 0)))))
        elif tag == "ellipse":
            polys.append(scale(ellipse_poly(float(a.get("cx", 0)), float(a.get("cy", 0)),
                                           float(a.get("rx", 0)), float(a.get("ry", 0)))))
        elif tag == "line":
            polys.append(scale([(float(a["x1"]), float(a["y1"])), (float(a["x2"]), float(a["y2"]))]))
        elif tag in ("polyline", "polygon"):
            pl = [(float(p[0]), float(p[1])) for p in [pair.split(",") for pair in a["points"].split()]]
            if tag == "polygon" and pl: pl.append(pl[0])
            polys.append(scale(pl))
        elif tag == "rect":
            x, y, w, h = float(a.get("x", 0)), float(a.get("y", 0)), float(a.get("width", 0)), float(a.get("height", 0))
            r = float(a.get("rx", 0))
            if r:
                pl = []
                for cx, cy, a0 in [(x+w-r, y+r, -math.pi/2), (x+w-r, y+h-r, 0),
                                  (x+r, y+h-r, math.pi/2), (x+r, y+r, math.pi)]:
                    for i in range(7):
                        th = a0 + (math.pi/2)*i/6
                        pl.append((cx + r*math.cos(th), cy + r*math.sin(th)))
                pl.append(pl[0]); polys.append(scale(pl))
            else:
                polys.append(scale([(x, y), (x+w, y), (x+w, y+h), (x, y+h), (x, y)]))
    return [p for p in polys if len(p) > 1], sw


def main():
    mapping = []
    with open(os.path.join(ICONS, "MAP.txt"), encoding="utf-8") as f:
        for line in f:
            line = line.strip()
            if not line: continue
            i, name = line.split()
            mapping.append((int(i), name))
    pts, strokes = [], []
    for icon_id, name in mapping:
        polys, sw = icon_polys(os.path.join(ICONS, name + ".svg"))
        for pl in polys:
            off = len(pts) // 2
            for x, y in pl:
                pts.append(x - 12); pts.append(y - 12)   # centre on (0,0)
            strokes.append((icon_id, off, len(pl), sw))
    out = ["#pragma once",
           "// Generated by tools/svg_icons.py from tools/icons/*.svg (Lucide, ISC).",
           "// Real SVG outlines on a 24-unit grid, centred at (0,0). DO NOT EDIT.",
           "namespace ft {",
           "struct IconStroke { int id; int off; int n; float w; };",
           "static const float kIconPts[] = {"]
    for i in range(0, len(pts), 24):
        out.append("    " + ",".join("%.3ff" % v for v in pts[i:i+24]) + ",")
    out.append("};")
    out.append("static const IconStroke kIconStrokes[] = {")
    for i, off, n, w in strokes:
        out.append("    {%d,%d,%d,%.2ff}," % (i, off, n, w))
    out.append("};")
    out.append("static const int kIconStrokeCount = %d;" % len(strokes))
    out.append("} // namespace ft")
    text = "\n".join(out) + "\n"
    with open(os.path.join(ROOT, "src", "icon_paths.h"), "w", encoding="utf-8") as f:
        f.write(text)
    print("SVG icons:", len(mapping), "strokes:", len(strokes), "points:", len(pts)//2,
          "header:", len(text), "bytes")


if __name__ == "__main__":
    main()
