#!/usr/bin/env -S uv run --script
# /// script
# requires-python = ">=3.10"
# dependencies = ["manifold3d", "trimesh", "numpy", "rtree", "scipy", "shapely"]
# ///
"""Fit and printability checks for the Voxel Skin. Run after changing generate.py.

Interference checks build solids with manifold3d and measure overlap volume;
any overlap above 0.001 mm3 fails. Wall checks cast rays through the STLs:

- outer walls (skin, rounded edges, port pad, mitre walls: every surface on the
  outside of the cube or on a mitre) must be at least MIN_WALL thick, measured
  to the nearly parallel face behind them;
- every feature must be at least MIN_PART thick, counting wedges up to 45
  degrees.

    uv run check_fit.py                        # 65 mm panels
    VOXEL_PROFILE=80x80 uv run check_fit.py    # 80 mm panels
"""

import itertools
import os
import sys

import numpy as np
import trimesh

import generate as g

TOL = 1e-3
failures = []


def check(name, vol, want_zero=True):
    ok = vol <= TOL if want_zero else vol > TOL
    print(f"{'ok  ' if ok else 'FAIL'} {name}: {vol:.4f}")
    if not ok:
        failures.append(name)


def panel(dx=0.0, dy=0.0, oversize=0.0, gdy=0.0, pieces=None):
    """Panel stack + LEDs + capacitors in face coordinates, shifted by dx, dy in its pocket;
    gdy moves the LED grid on the board (65 mm boards: up to 0.5 mm along the 66 mm side)."""
    hx, hy = g.HX + oversize / 2, g.HY + oversize / 2
    pcb = g.box(-hx + dx, hx + dx, -hy + dy, hy + dy, g.Z_BACK, g.Z_PCB)
    leds, caps = [], []
    for i in range(g.GRID_N):
        for j in range(g.GRID_N):
            cx = (i + 0.5) * g.PITCH - g.H + dx
            cy = (j + 0.5) * g.PITCH - g.H + dy + gdy
            leds.append(g.box(cx - 2.5, cx + 2.5, cy - 2.5, cy + 2.5, g.Z_PCB, g.Z_PCB + g.LED_H))
            caps.append(g.box(cx - 1.0, cx + 1.0, cy + 2.75, cy + 3.35, g.Z_PCB, g.Z_PCB + 1.25))
    if pieces is not None:
        pieces[:] = [pcb] + leds + caps
    return pcb, g.sum_all(leds), g.sum_all(caps)


def grown(m, d=0.4):
    out = m
    for v in ([d, 0, 0], [-d, 0, 0], [0, d, 0], [0, -d, 0], [0, 0, d], [0, 0, -d]):
        out = out + m.translate(v)
    return out


cut = g.port_cut()
shell = g.face_shell()
shells = {n: (g.face_shell(g.PORT_FACES[n]).rotate(r) - cut) if n in g.PORT_FACES else shell.rotate(r)
          for n, r in g.FACES.items()}
parts = g.sum_all(list(shells.values()))
s = g.FIT
goff = (g.PANEL_Y - g.GRID_SPAN) / 2


def placed_panel(name, dx=0.0, dy=0.0, gdy=0.0):
    """One face's panel stack, LEDs and capacitors in cube coordinates."""
    return g.sum_all(list(panel(dx, dy, gdy=gdy))).rotate(g.FACES[name])


print(f"== every panel in its pocket (centred, and pushed {g.FIT} mm into each corner)")
for name in g.FACES:
    worst = 0.0
    for gdy in sorted({0.0, goff, -goff}):
        # an off-centre LED grid is checked with the panel centred, as the 0.5 mm is a worst case already
        for dx, dy in [(0, 0), (s, s), (-s, s), (s, -s), (-s, -s)] if not gdy else [(0, 0)]:
            worst = max(worst, (parts ^ placed_panel(name, dx, dy, gdy=gdy)).volume())
    check(f"{name} panel, LEDs and capacitors vs the shells", worst)
over = round(2 * g.FIT - 0.1, 2)
pcb, _, _ = panel(oversize=over)
check(f"panel {g.PANEL_X + over} x {g.PANEL_Y + over} mm vs the shells",
      max((parts ^ pcb.rotate(r)).volume() for r in g.FACES.values()))
for name, r in g.FACES.items():
    contact = g.box(-g.HX, g.HX, -g.HY, g.HY, g.Z_PCB, g.Z_PCB + 0.05).rotate(r)
    check(f"{name} clamp ring rests on the panel margin (must be > 0)", (parts ^ contact).volume(), want_zero=False)

print("== assembled cube")
names = list(shells)
check("shells vs each other", max((shells[a] ^ shells[b]).volume() for a, b in itertools.combinations(names, 2)))
for d in ((0, 0), (g.FIT, 0), (-g.FIT, 0), (0, g.FIT), (0, -g.FIT)):
    bs = [placed_panel(n, *d) for n in g.FACES]
    w = max((bs[a] ^ bs[b]).volume() for a in range(6) for b in range(a + 1, 6))
    check(f"panels vs each other, all shifted {d}", w)
allboards = g.sum_all([placed_panel(n) for n in g.FACES])
usb, sw = g.usb_socket_model(), g.switch_model()
check("USB-C socket vs shells and panels", (parts ^ usb).volume() + (allboards ^ usb).volume())
check("switch vs shells and panels", (parts ^ sw).volume() + (allboards ^ sw).volume())

print("== light cells")
for name, side in g.PORT_FACES.items():
    cells = g.sum_all(g.light_cells(side)).rotate(g.FACES[name])
    check(f"{name} port pockets vs light cells, 0.4 mm margin", (grown(cut) ^ cells).volume())
check("dowel slots vs light cells, 0.4 mm margin",
      (grown(g.pin_slots()) ^ (g.sum_all(g.light_cells(0)) - g.pin_bosses())).volume())
check("dowel slots vs port pockets", sum((g.pin_slots().rotate(g.FACES[n]) ^ cut).volume() for n in g.PORT_FACES))

print("== dowels")
pins = g.sum_all([g.dowels().rotate(r) for r in g.FACES.values()])  # 24 pins, 2 mm x 5.5 mm, in place
check("24 dowels vs the shells and panels", (pins ^ parts).volume() + (pins ^ allboards).volume())
# any shell can go on last: slide it on along its face normal past the pins already in its neighbours
worst = 0.0
for name, r in g.FACES.items():
    n = [0.0, 0.0, 0.0]  # the shell's outward face normal
    n[{"front": 2, "back": 2, "top": 1, "bottom": 1, "right": 0, "left": 0}[name]] = \
        1.0 if name in ("front", "top", "right") else -1.0
    for t in np.arange(0.25, 15.0, 0.25):
        moved = shells[name].translate([v * t for v in n])
        worst = max(worst, (moved ^ pins).volume())
check("every shell slides on last past the pins in its neighbours", worst)

print(f"== printability: outer walls >= {g.MIN_WALL} mm, every part >= {g.MIN_PART} mm")


def confirm(tm, o, dirs, d, dot, limit=1.4, step=0.05):
    """Re-cast the rays that found a thin spot from four points 0.05 mm around their origin and
    keep the median: a real thin wall stays thin, a ray that grazes an edge does not."""
    d = d.copy()
    idx = np.where((d < limit) & (dot < -0.7))[0]
    if not len(idx):
        return d
    t1 = np.cross(dirs[idx], [0.577, 0.577, 0.577])
    t1 /= np.linalg.norm(t1, axis=1, keepdims=True)
    t2 = np.cross(dirs[idx], t1)
    runs = [d[idx]]
    for t in (t1, -t1, t2, -t2):
        oo = o[idx] + t * step
        loc, ri, _ = tm.ray.intersects_location(oo, dirs[idx], multiple_hits=False)
        r = np.full(len(idx), np.inf)
        r[ri] = np.linalg.norm(loc - oo[ri], axis=1)
        runs.append(r)
    d[idx] = np.median(np.vstack(runs), axis=0)
    return d


def outer_surface(pts):
    """Points on the outside of the cube (faces, rounded edges and corners, the port pad) or on
    a mitre, for a shell in its own frame (face normal +Z)."""
    a = np.abs(pts)
    on_face = np.isclose(a.max(1), g.OUTER, atol=1e-3)
    c = g.OUTER - g.EDGE_R
    on_round = np.isclose(np.linalg.norm(np.maximum(a - c, 0), axis=1), g.EDGE_R, atol=0.05) & \
        ((a > c).sum(1) >= 2)
    on_pad = np.isclose((a[:, 1] + a[:, 2]) / g.SQ2, g.FACET_D, atol=1e-3) & (pts[:, 2] > 0)
    on_bevel = on_round | on_pad
    on_mitre = (pts[:, 2] > 0) & np.isclose(np.maximum(a[:, 0], a[:, 1]), pts[:, 2], atol=1e-3)
    return on_face | on_bevel | on_mitre


PIN_ZONE = None


def edge_wall(pts, nn):
    """Faces at 45 degrees between two axes: the mitre walls, from inside and out. The dowel
    bosses and slots are left out; they are parts, held to MIN_PART."""
    global PIN_ZONE
    if PIN_ZONE is None:
        PIN_ZONE = g.to_trimesh(grown(g.pin_slots() + g.pin_bosses(), 0.3))
    a = np.sort(np.abs(nn), axis=1)
    sel = np.isclose(a[:, 1], 0.7071, atol=0.01) & np.isclose(a[:, 2], 0.7071, atol=0.01)
    return sel & ~PIN_ZONE.contains(pts)


for fname in ("shell.stl", "shell_port_front.stl", "shell_port_bottom.stl", "fit_test.stl"):
    tm = trimesh.load(os.path.join(g.OUT_DIR, fname))
    np.random.seed(0)
    pts, fi = trimesh.sample.sample_surface_even(tm, 120000)
    nn = tm.face_normals[fi]
    o = pts - nn * 1e-3
    loc, ri, ti = tm.ray.intersects_location(o, -nn, multiple_hits=False)
    d = np.linalg.norm(loc - o[ri], axis=1)
    dot = (tm.face_normals[ti] * nn[ri]).sum(1)
    d = confirm(tm, o[ri], -nn[ri], d, dot)
    part = d[dot < -0.7]
    thinnest = float(part.min())
    check(f"{fname} thinnest part {thinnest:.2f} mm (>= {g.MIN_PART})",
          g.MIN_PART - thinnest if thinnest < g.MIN_PART - 0.005 else 0.0)
    if fname != "fit_test.stl":
        sel = (outer_surface(pts[ri]) | edge_wall(pts[ri], nn[ri])) & (dot < -0.9)
        wall = float(d[sel].min())
        check(f"{fname} thinnest outer and edge wall {wall:.2f} mm (>= {g.MIN_WALL})",
              g.MIN_WALL - wall if wall < g.MIN_WALL - 0.005 else 0.0)

print("== stand")
stand = g.stand()
check("stand vs the cube on it", (stand ^ g._to_stand(parts)).volume())
check("stand vs USB-C socket and switch", (stand ^ g._to_stand(usb)).volume() + (stand ^ g._to_stand(sw)).volume())
seat = g._to_stand(g.rounded_cube(-(g.STAND_CLEAR + 0.05)))
check("cube seats in the socket (must be > 0)", (stand ^ seat).volume(), want_zero=False)
tm = trimesh.load(os.path.join(g.OUT_DIR, "stand.stl"))
np.random.seed(0)
pts, fi = trimesh.sample.sample_surface_even(tm, 40000)  # ray casting on this mesh needs ~0.1 GB per 1000
nn = tm.face_normals[fi]
o = pts - nn * 1e-3
loc, ri, ti = tm.ray.intersects_location(o, -nn, multiple_hits=False)
d = np.linalg.norm(loc - o[ri], axis=1)
dot = (tm.face_normals[ti] * nn[ri]).sum(1)
d = confirm(tm, o[ri], -nn[ri], d, dot)
thinnest = float(d[dot < -0.7].min())
check(f"stand.stl thinnest part {thinnest:.2f} mm (>= {g.MIN_PART})",
      g.MIN_PART - thinnest if thinnest < g.MIN_PART - 0.005 else 0.0)
wall = float(d[dot < -0.9].min())
check(f"stand.stl thinnest wall, deck, socket plate or baffle {wall:.2f} mm (>= {g.MIN_WALL})",
      g.MIN_WALL - wall if wall < g.MIN_WALL - 0.005 else 0.0)

print("== wiring")
# slot between the front and bottom panel corners along the port edge, panels centred
gap = g.SQ2 * (g.Z_BACK - g.HY)
print(f"     slot between panel corners on the port edge: {gap:.2f} mm (USB-C leads {g.USB_LEAD_D} mm)")
check("slot passes the USB-C leads", 0.0 if gap >= g.USB_LEAD_D + 0.3 else 1.0)
corner = g.box(-20, 20, -g.Z_BACK, -g.HY, g.HY, g.Z_BACK)
check("port pockets reach the slot between the panels (must be > 0)", (cut ^ corner).volume(), want_zero=False)

print()
inner = (g.PITCH - g.BAFFLE - 5.0) / 2
print(f"LED to baffle: {inner:.2f} mm per side (LED grid centred); lit width {2 * g.W_SKIN:.1f} mm of {2 * g.OUTER:.1f} mm")
print(f"LED top to skin: {g.Z_SKIN - g.Z_PCB - g.LED_H:.1f} mm; outer cube {2 * g.OUTER:.1f} mm")
if failures:
    print("FAILED:", ", ".join(failures))
    sys.exit(1)
print("All checks passed.")
