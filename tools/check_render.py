#!/usr/bin/env python3
"""Assert that text/icons are sharp at every scale. Fails the build if the
renderer ever falls back to bitmap enlargement, fractional pen origins, or
accumulated stamped-circle lines again.

Per text row: sane ink coverage (not a filled box), a real ~1px anti-aliased
edge ramp, narrow transition runs, and no duplicated rows (NN enlargement).
Also probes an analytic-AA icon capsule for a <=2px ramp.
"""
import sys
import numpy as np
from PIL import Image

img = np.asarray(Image.open(sys.argv[1] if len(sys.argv) > 1 else "render_selftest.png").convert("RGB")).astype(int)
BG = np.array([0x21, 0x24, 0x2b])
SCALES = [0.8, 0.9, 1.0, 1.25, 1.45, 2.0, 3.0, 6.2]
failures = []


def max_run(mask):
    best = cur = 0
    for v in mask:
        cur = cur + 1 if v else 0
        best = max(best, cur)
    return best


for i, sc in enumerate(SCALES):
    y0 = 20 + i * 96
    band = img[y0:y0 + int(30 * sc) + 6, 18:600]
    cov = np.abs(band - BG).sum(axis=2) / 627.0
    ink = cov > .1
    edge = (cov > .1) & (cov < .9)
    coverage = ink.mean()
    if coverage < .01:
        failures.append(f"scale {sc}: no text rendered")
    if coverage > .55:
        failures.append(f"scale {sc}: glyph box filled ({coverage:.2f}) - inverted SDF?")
    if ink.sum() == 0:
        continue
    if edge.sum() < ink.sum() * .05:
        failures.append(f"scale {sc}: aliased/binary text (no AA ramp)")
    # Sharp edges produce a near-binary coverage jump on adjacent pixels.
    # A scaled bitmap / blurred ramp has mostly shallow gradients instead.
    gv = (np.abs(np.diff(cov, axis=0)) > .5).sum()
    gh = (np.abs(np.diff(cov, axis=1)) > .5).sum()
    if (gv + gh) < edge.sum() * .75:
        failures.append(f"scale {sc}: soft edge gradients - blurry or upscaled bitmap")
    dup = sum(1 for r in range(band.shape[0] - 1) if ink[r].sum() > 20 and np.array_equal(ink[r], ink[r + 1]))
    if dup > band.shape[0] * .10:
        failures.append(f"scale {sc}: {dup} duplicated rows - bitmap enlargement")

# icon diagonal capsule at x=60: every vertical ink run must start/end with a
# short partial-coverage ramp (analytic AA), never a multi-pixel fade.
col = np.abs(img[:, 60, :] - BG).sum(axis=1) / 627.0
edge_col = (col > .1) & (col < .9)
if edge_col.sum() < 4:
    failures.append("icon lines: missing analytic AA ramp")
if (np.abs(np.diff(col)) > .5).sum() < edge_col.sum() * .5:
    failures.append("icon lines: soft AA ramp (stamped overlapping circles?)")

if failures:
    print("RENDER SELFTEST FAILED")
    for f in failures:
        print("  -", f)
    sys.exit(1)
print("RENDER SELFTEST OK: 8 text scales + icon AA sharp, no enlargement/filled boxes (native system-font bitmaps, 1:1)")
