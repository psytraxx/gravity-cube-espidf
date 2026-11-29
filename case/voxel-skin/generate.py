#!/usr/bin/env -S uv run --script
# /// script
# requires-python = ">=3.10"
# dependencies = ["manifold3d", "trimesh", "numpy"]
# ///
"""Voxel Skin enclosure for the Gravity Cube.

A translucent resin cube printed as six mitred face shells, each holding one
WS2812 8x8 panel. Every shell is a folded plate of constant thickness: the outer
skin, the rounded edges and the 45 degree mitre walls are one continuous 1.4 mm
wall, and that wall carries the load. Glued together, the six shells form a
closed box whose mitre walls lie face to face. 1.3 mm baffles split the light
into 8x8 funnel cells; the outermost cells run right out to the mitre walls, so
there is no solid material along the edges.

Two 8x8 panel profiles (VOXEL_PROFILE environment variable), same firmware:
  65x65  65 x 66 mm rigid panels, 8.125 mm pitch -> 65x65/  (default)
  80x80  80 x 80 mm flexible panels on a 1 mm backing sheet, 10 mm pitch -> 80x80/

Coordinates: mm, cube centred on the origin. A shell is modelled with its
face normal along +Z; the front (skin) face is at z = OUTER.

    uv run generate.py                        # 65 mm panels
    VOXEL_PROFILE=80x80 uv run generate.py    # 80 mm panels

uv reads the dependencies from the header above and installs them on first run.
"""

import json
import math
import os

import numpy as np
import trimesh
from manifold3d import Manifold

PROFILE = os.environ.get("VOXEL_PROFILE", "65x65")
if PROFILE not in ("65x65", "80x80"):
    raise SystemExit(f"unknown VOXEL_PROFILE {PROFILE!r}; use 65x65 or 80x80")
OUT_DIR = os.path.join(os.path.dirname(os.path.abspath(__file__)), PROFILE)
SQ2 = math.sqrt(2)

# ---------------------------------------------------------------- panel
GRID_N = 8
PCB_T = 1.6  # panel stack thickness
if PROFILE == "65x65":
    # Rigid boards, 65 x 66 mm: the 65 mm side runs along X, the 66 mm side
    # along Y. The LED grid (8.125 mm pitch) is assumed centred; on the 66 mm
    # side it may sit up to 0.5 mm off-centre.
    PANEL_X, PANEL_Y = 65.0, 66.0
    GRID_SPAN = 65.0
    FIT = 0.25  # clearance around the panel in its pocket
else:
    # Flexible boards, 80 x 80 mm, 10 mm pitch, glued to an 80 x 80 x 1 mm
    # backing sheet: panel + glue + sheet make the same 1.6 mm stack.
    PANEL_X, PANEL_Y = 80.0, 80.0
    GRID_SPAN = 80.0
    FIT = 0.4  # an 80.7 mm backing sheet still fits
PITCH = GRID_SPAN / GRID_N
LED_H = 1.6  # WS2812 5050 package height
H = GRID_SPAN / 2  # half the LED grid
HX, HY = PANEL_X / 2, PANEL_Y / 2
HMAX = max(HX, HY)  # depths use the long side, so every panel clears its neighbours either way round

# ---------------------------------------------------------------- walls
SKIN = 1.4  # outer skin: structural wall and diffuser (> 1.2 mm)
MITRE_T = 1.4  # mitre wall, measured square to the mitre (> 1.2 mm)
BEVEL_T = 1.4  # wall under the rounded edges and the port pad (> 1.2 mm)
BAFFLE = 1.3  # light baffles, measured square to their faces (> 1.2 mm)
MIN_WALL = 1.3  # outer walls must be at least this (the rule is > 1.2)
MIN_PART = 0.8  # every other feature must be at least this

# ---------------------------------------------------------------- faces
# Panel back to the neighbour's panel edge. The USB-C leads pass between the
# panel corners along the port edge: with centred panels that slot is
# sqrt(2) * PANEL_GAP = 1.7 mm wide.
PANEL_GAP = 1.2
RELIEF = 1.3  # baffles stop this far above the PCB (clears the capacitors)
GRID_DEPTH = 7.82  # PCB front to the back of the skin: 6.2 mm from the LED tops, so the pixels spread
CLAMP_RING = 0.6  # ring that rests on the panel margin
LIP_MIN = 0.85  # the pocket lip is cut off where it would be thinner than this

Z_BACK = HMAX + PANEL_GAP  # back of the panel stack
Z_PCB = Z_BACK + PCB_T  # front of the panel (LED side)
Z_GRID = Z_PCB + RELIEF  # bottom of the baffles
Z_SKIN = Z_PCB + GRID_DEPTH  # back of the skin
OUTER = Z_SKIN + SKIN  # front face: 45.02 / 52.02 -> 90.04 / 104.04 mm cube
Z_LIP = max(Z_BACK, HMAX + FIT + LIP_MIN)  # back edge of each face (bottom of the pocket lip)
MITRE_OFF = MITRE_T * SQ2  # inner face of the mitre wall: |x| = z - MITRE_OFF
EDGE_R = 4.0  # radius of the twelve rounded edges; the corners are spherical
# The USB-C socket and switch need a flat: along the bottom front edge a 45 degree pad is cut
# BEVEL_S deep (measured square to it, from the sharp edge) into the rounding, over |x| <= PAD_X.
BEVEL_S = 2.5
FACET_D = OUTER * SQ2 - BEVEL_S  # pad distance from the centre
W_SKIN = Z_SKIN - MITRE_OFF  # half the lit width at the skin (41.6 / 48.6)
BIG = OUTER + 20

# Along the port edge the outer row of cells in PORT_COLS is kept narrow so
# the solid material around the USB-C socket and the switch stays clear of it.
PORT_COLS = (1, 2, 3, 4, 5, 6) if PROFILE == "65x65" else (2, 3, 4, 5)  # the parts span ~37 mm
PORT_BOTTOM = H - PITCH / 2 + 2.5 + 0.8  # outer side of those cells beside the LEDs (0.8 clear of the LED body)
PORT_EDGE = OUTER - 10.0  # ... and at the skin (35 / 42)

# ---------------------------------------------------------------- pins
# 2 mm dowels across every mitre, two per edge. Each hole sits in a small boss at the root
# of the mitre wall, centred on a baffle and clear of the panel and LEDs. A round hole would
# stop a shell going on once it meets two neighbours, so every hole is a slot: it runs on
# from the hole towards the back of the shell, straight along the shell's face normal, the
# way the shell slides on. A pin standing in a neighbour then slides up the slot; once both
# shells are on, the pin sits in two slots at right angles and cannot move, and it keeps the
# two shells from sliding along their edge.
PIN_D = 2.1
PIN_DEPTH = 3.0  # per side
PIN_ALONG = (H - PITCH,)  # on the baffle between the outer two LED columns
BOSS_WALL = 1.2
BOSS_R = PIN_D / 2 + BOSS_WALL
# pin axis meets the mitre at x = z = PIN_AT: the boss clear of the panel corner, and 0.4 mm
# more, so the clamp ring keeps more than 1 mm beside the slot
PIN_AT = round((HMAX + FIT + Z_PCB) / 2 + (BOSS_R + 0.15) / SQ2 + 0.4, 1)
PIN_SLIDE = PIN_DEPTH * SQ2 + PIN_D  # how far a shell travels while a pin in its neighbour enters it

# ---------------------------------------------------------------- USB-C + switch (cube coordinates; front = +Z, bottom = -Y)
# A snap-in USB-C socket and an SS12F15 slide switch sit on a flat pad cut into the rounded bottom front edge
# and point diagonally into the wedge between the front and bottom panels.
# Part geometry is written as if the facet were a front face at z = OUTER with
# its centre line at y = 0; bevel_place() turns it onto the facet.
USB_FLANGE = (15.8, 8.2, 2.0)
USB_BODY = (12.2, 5.2)
USB_BODY_DEPTH = 9.0
USB_WINGS = 15.6
USB_CUTOUT = (14.2, 5.5)  # supplier's panel cut-out 14.2 x 5.4, 0.1 taller for resin
USB_WALL = 1.7  # wall the snap wings grip
USB_NECK = 0.5  # pocket stays body-tight this far behind the wall, so it opens out 1.35 under the faces
USB_POCKET_H = 8.6  # pocket height behind the neck
USB_TAIL_H = 6.0  # pocket height over the last part of the body, clear of the light cells
USB_X = -10.5 if PROFILE == "65x65" else -9.2  # socket centre along the edge
SW_PLATE = (19.6, 5.5)
SW_BODY = (11.5, 5.5)
SW_BODY_DEPTH = 5.0
SW_DEPTH = 7.8
SW_SOLDER = 2.5
SW_PLATE_T = 0.6
SW_HOLE_PITCH = 15.0
SW_LEVER = (3.3, 2.0)
SW_SLOT = (7.0, 2.4)  # 3 mm travel + 3.3 lever; 2.4 tall leaves 1.3 to each face along the facet
SW_WALL = 2.4  # keeps the plate pocket corners >= 1.3 under the faces
SW_X = 8.7 if PROFILE == "65x65" else 10.0  # the 65 mm grid packs both parts closer to the middle
PART_FIT = 0.2
PAD_X = max(abs(USB_X) + USB_FLANGE[0] / 2, SW_X + SW_PLATE[0] / 2) + 1.5  # pad covers both parts
WIRE_SLOT = (8.0, 4.0)  # wire channel from each pocket into the cube, along the diagonal
WIRE_LEN = 6.0

SEG = 48


def box(x0, x1, y0, y1, z0, z1):
    return Manifold.cube([x1 - x0, y1 - y0, z1 - z0]).translate([x0, y0, z0])


def sum_all(parts):
    out = parts[0]
    for p in parts[1:]:
        out = out + p
    return out


def rounded_slot(w, h, depth):
    """Stadium-shaped prism, centred in XY, extruded along +Z from 0 to depth."""
    r = h / 2
    c = Manifold.cylinder(depth, r, r, SEG)
    return Manifold.batch_hull([c.translate([-(w / 2 - r), 0, 0]), c.translate([w / 2 - r, 0, 0])])


def frustum(z0=None):
    """Mitred slab: |x| <= z and |y| <= z for z0 <= z <= OUTER."""
    z0 = Z_LIP if z0 is None else z0
    pts = [[sx * z, sy * z, z] for z in (z0, OUTER) for sx in (-1, 1) for sy in (-1, 1)]
    return Manifold.hull_points(np.array(pts))


def _rotation_to(n):
    """3x3 rotation taking +Z onto the unit vector n."""
    z = np.array([0.0, 0.0, 1.0])
    n = np.asarray(n, float) / np.linalg.norm(n)
    v = np.cross(z, n)
    c = float(z @ n)
    if np.linalg.norm(v) < 1e-12:
        return np.eye(3) if c > 0 else np.diag([1.0, -1.0, -1.0])
    vx = np.array([[0, -v[2], v[1]], [v[2], 0, -v[0]], [-v[1], v[0], 0]])
    return np.eye(3) + vx + vx @ vx / (1 + c)


def rounded_cube(inset=0.0):
    """The outer cube with all edges rounded to EDGE_R, shrunk by inset (an exact offset)."""
    c, r = OUTER - EDGE_R, EDGE_R - inset
    ball = Manifold.sphere(r, 4 * SEG)
    return Manifold.batch_hull([ball.translate([sx * c, sy * c, sz * c])
                                for sx in (-1, 1) for sy in (-1, 1) for sz in (-1, 1)])


def _pin_axes():
    """(along, quarter turn) for every dowel of one shell."""
    return [(s * a, k) for a in PIN_ALONG for s in (-1, 1) for k in range(4)]


def _pin(r, length, start):
    """Cylinder along a pin axis of the +X edge, from start to start + length (measured from the
    mitre into this shell), still to be placed with _place_pin."""
    return Manifold.cylinder(length, r, r, SEG).translate([0, 0, start]).rotate([0, -45, 0])


def _place_pin(m, along, k):
    return m.translate([PIN_AT, along, PIN_AT]).rotate([0, 0, 90 * k])


def pin_slots():
    """The dowel holes, each run on as a slot towards the back of the shell (see PIN_SLIDE)."""
    out = []
    for along, k in _pin_axes():
        hole = _pin(PIN_D / 2, 2 * PIN_DEPTH, -PIN_DEPTH)
        slot = Manifold.batch_hull([hole, hole.translate([0, 0, -PIN_SLIDE])])
        # where the slot passes the pocket lip it would leave thin flakes of it standing: notch the
        # lip right through, a little wider than the slot
        w = PIN_D / 2 + 0.2
        notch = box(min(HX, HY) + FIT - 0.5, PIN_AT + PIN_D, -w, w, Z_LIP - 1.0, Z_PCB)
        notch = notch.translate([-PIN_AT, 0, -PIN_AT])
        out.append(_place_pin(slot + notch, along, k))
    return sum_all(out)


def pin_bosses():
    """Solid around each dowel slot on this shell's side of the mitre, swept along with the slot.
    Each boss stops flush with the inside of the clamp ring, so none of it hangs over the LEDs
    as a thin plate."""
    out = []
    for along, k in _pin_axes():
        boss = _pin(BOSS_R, PIN_DEPTH + BOSS_WALL + 0.5, -0.5)
        boss = Manifold.batch_hull([boss, boss.translate([0, 0, -PIN_SLIDE])])
        ring_in = (HX if k % 2 == 0 else HY) - CLAMP_RING  # inside of the clamp ring along this edge
        boss = boss ^ box(ring_in - PIN_AT, 50, -50, 50, -50, 50)
        out.append(_place_pin(boss, along, k))
    return sum_all(out)


def dowels(d=2.0, length=5.5):
    """The dowels of one shell's four edges, in place (for the checks)."""
    return sum_all([_place_pin(_pin(d / 2, length, -length / 2), along, k) for along, k in _pin_axes()])


# ---------------------------------------------------------------- light cells
# Baffle centre lines: square to the face beside the LEDs (on the LED cell
# boundaries), then fanning out to GRID_N equal cells across the lit width.
LED_LINES = [-H + k * PITCH for k in range(GRID_N + 1)]
SKIN_LINES = [-W_SKIN + k * 2 * W_SKIN / GRID_N for k in range(GRID_N + 1)]


def _kink_geometry(z_kink):
    """Half widths along the face of the sloped baffles, and how far below z_kink the face on
    the inside of each bend starts to slope, for baffles bending at z_kink."""
    rise = Z_SKIN - z_kink
    half, drop = [], []
    for k in range(GRID_N + 1):
        run = abs(SKIN_LINES[k] - LED_LINES[k])
        h = BAFFLE / 2 / math.cos(math.atan2(run, rise))
        half.append(h)
        drop.append((h - BAFFLE / 2) * rise / run if run > 1e-9 else 0.0)
    return half, drop


# Each baffle is a strip of constant thickness, bent at Z_KINK: square to the face beside the
# LEDs, then sloping out to its place on the skin. The face on the inside of a bend starts to
# slope a little below Z_KINK; Z_KINK is set so that this stays above the LEDs.
Z_KINK = max(Z_PCB + LED_H + 0.2, Z_GRID + MIN_PART + 0.05)
for _ in range(20):
    Z_KINK = max(Z_KINK, Z_PCB + LED_H + 0.1 + max(_kink_geometry(Z_KINK)[1]))
RISE = Z_SKIN - Z_KINK
HALF, DROP = _kink_geometry(Z_KINK)


def _half(k):
    """Half the baffle width, measured along the face, for a BAFFLE thick sloped baffle."""
    return HALF[k]


def _edge(z):
    """Inner face of the mitre wall at height z."""
    return z - MITRE_OFF


def _baffle(k, z):
    """(left face, right face) of baffle k at height z, measured along the face.

    Beside the LEDs the baffle is BAFFLE wide and square to the face; above the bend it
    slopes out towards its place on the skin and is wider along the face, so it stays
    BAFFLE thick. Each face bends where its two straight parts meet, as on a bent strip."""
    b, h, w = LED_LINES[k], HALF[k], BAFFLE / 2
    lean = SKIN_LINES[k] - b
    out = []
    for side in (-1, 1):
        # the face on the side the baffle leans to is on the inside of the bend and bends lower
        bend = Z_KINK - DROP[k] if side * lean > 0 else Z_KINK + DROP[k]
        if z <= bend or abs(lean) < 1e-9:
            out.append(b + side * w)
        else:
            out.append(b + (z - Z_KINK) / RISE * lean + side * h)
    return tuple(out)


def _bends(k):
    """Heights where the faces of baffle k bend."""
    return (Z_KINK - DROP[k], Z_KINK + DROP[k]) if 0 < k < GRID_N else ()


def _bounds(i, z, port):
    """(lo, hi) of cell column i at height z. port = -1 / +1 narrows the outer
    cell on the -/+ side to PORT_BOTTOM beside the LEDs and PORT_EDGE at the skin."""
    def outer(sign):
        if port == sign:
            t = max(0.0, (z - Z_KINK) / RISE)
            return PORT_BOTTOM + t * (PORT_EDGE - PORT_BOTTOM)
        return _edge(z)

    lo = -outer(-1) if i == 0 else _baffle(i, z)[1]
    hi = outer(1) if i == GRID_N - 1 else _baffle(i + 1, z)[0]
    return lo, hi


def _cell(i, j, port_side):
    """One cell: hulls between the levels where its sides change slope."""
    py = port_side if i in PORT_COLS else 0
    bends = {Z_KINK} | {z for k in (i, i + 1, j, j + 1) for z in _bends(k)}
    levels = [Z_GRID - 0.01] + sorted(z for z in bends if Z_GRID < z < Z_SKIN) + [Z_SKIN]
    parts = []
    for z0, z1 in zip(levels, levels[1:]):
        pts = []
        for z in (z0, z1):
            x0, x1 = _bounds(i, z, 0)
            y0, y1 = _bounds(j, z, py)
            pts += [[x, y, z] for x in (x0, x1) for y in (y0, y1)]
        parts.append(Manifold.hull_points(np.array(pts)))
    return sum_all(parts)


def light_cells(port_side=0):
    """The GRID_N x GRID_N cells of one face (as solids to subtract), kept BEVEL_T inside the rounded outside."""
    inner = rounded_cube(BEVEL_T)
    return [_cell(i, j, port_side) ^ inner for i in range(GRID_N) for j in range(GRID_N)]


def face_shell(port_side=0):
    """One face shell in its own frame. port_side = -1 / +1 narrows the outer cells along the
    -Y / +Y edge in PORT_COLS, leaving solid material for the USB-C socket and switch."""
    return (frustum() ^ rounded_cube()) - face_cuts(port_side)


def face_cuts(port_side=0):
    """Everything removed from a face, in its own frame: pocket, relief, light cells and dowel slots."""
    ax, ay = HX + FIT, HY + FIT
    rx, ry = HX - CLAMP_RING, HY - CLAMP_RING
    cut = box(-ax, ax, -ay, ay, Z_LIP - 1, Z_PCB)  # panel pocket
    cut = cut + box(-rx, rx, -ry, ry, Z_PCB - 0.01, Z_GRID)  # relief over the LEDs and capacitors
    return cut + (sum_all(light_cells(port_side)) - pin_bosses()) + pin_slots()


def bevel_place(m):
    """Move geometry from the facet frame (surface at z = OUTER, centre line y = 0) onto the port pad."""
    c = OUTER - BEVEL_S / SQ2
    return m.translate([0, 0, -OUTER]).rotate([45, 0, 0]).translate([0, -c, c])


def port_cut():
    """USB-C socket and slide switch cavities in cube coordinates (on the port pad of the bottom front edge)."""
    f = PART_FIT
    cw, ch = USB_CUTOUT
    cut = box(USB_X - cw / 2, USB_X + cw / 2, -ch / 2, ch / 2, OUTER - USB_WALL - 0.01, OUTER + 1)
    pw = USB_FLANGE[0]  # pocket as wide as the flange: room for the snap wings, every opening covered
    cut = cut + box(USB_X - pw / 2, USB_X + pw / 2, -ch / 2, ch / 2, OUTER - USB_WALL - USB_NECK - 0.01, OUTER - USB_WALL)
    # The cut-out is taller than the 5 mm facet: flare its mouth square to the faces (under the
    # flange) so it does not meet them in a knife edge
    flare = USB_WALL + 1
    cut = cut + Manifold.hull_points(np.array([[USB_X + sx * cw / 2, sy * h, z]
                                               for sx in (-1, 1) for sy in (-1, 1)
                                               for h, z in ((ch / 2, OUTER - USB_WALL), (ch / 2 + flare, OUTER + 1))]))
    usb_back = OUTER - USB_WALL - USB_BODY_DEPTH + USB_FLANGE[2] - 0.5
    # behind the neck the pocket opens at 45 degrees, parallel to the faces, to its full height,
    # then narrows again over the tail of the body where the light cells come close
    ph, th = USB_POCKET_H, USB_TAIL_H
    h0 = ch / 2
    z0 = OUTER - USB_WALL - USB_NECK
    z1 = z0 - (ph / 2 - h0)
    taper = Manifold.hull_points(np.array([[USB_X + sx * pw / 2, sy * h, z]
                                           for sx in (-1, 1) for sy in (-1, 1)
                                           for h, z in ((h0, z0 + 0.01), (ph / 2, z1))]))
    z2 = usb_back + 2.0
    narrow = Manifold.hull_points(np.array([[USB_X + sx * pw / 2, sy * h, z]
                                            for sx in (-1, 1) for sy in (-1, 1)
                                            for h, z in ((ph / 2, z2 + (ph - th) / 2), (th / 2, z2))]))
    cut = cut + taper + box(USB_X - pw / 2, USB_X + pw / 2, -ph / 2, ph / 2, z2 + (ph - th) / 2, z1 + 0.01)
    cut = cut + narrow + box(USB_X - pw / 2, USB_X + pw / 2, -th / 2, th / 2, usb_back, z2 + 0.01)
    # switch: plate against the inside of a thin wall, lever through a slot
    sw, sh = SW_PLATE[0] + 2 * f, SW_PLATE[1] + 2 * f
    plate = OUTER - SW_WALL
    sw_back = plate - SW_DEPTH - SW_SOLDER
    cut = cut + box(SW_X - sw / 2, SW_X + sw / 2, -sh / 2, sh / 2, plate - SW_PLATE_T - 0.2, plate)
    bw, bh = SW_BODY[0] / 2 + f, SW_BODY[1] / 2 + f
    cut = cut + box(SW_X - bw, SW_X + bw, -bh, bh, sw_back, plate)
    cut = cut + box(SW_X - SW_SLOT[0] / 2, SW_X + SW_SLOT[0] / 2,
                    -SW_SLOT[1] / 2, SW_SLOT[1] / 2, plate - 1, OUTER + 1)
    ww, wh = WIRE_SLOT
    # each wire channel is as wide as its pocket, so the pocket floor runs straight on into the
    # corner cleared below it and leaves no thin ledge
    wires = ((USB_X, usb_back, pw), (SW_X, sw_back, max(ww, 2 * bw)))
    for x, zb, w in wires:
        cut = cut + box(x - w / 2, x + w / 2, -wh / 2, wh / 2, zb - WIRE_LEN, zb + 0.01)
    cut = bevel_place(cut)
    # where the pockets and wire channels cross the pocket lips and clamp rings of both faces,
    # clear the whole corner up to the bottom of the baffles: otherwise thin fins stay standing
    r0 = HY - CLAMP_RING - 0.01
    # (only under the narrow port cells: the full cells beside them keep their clamp ring)
    lim = LED_LINES[GRID_N - PORT_COLS[0]] - BAFFLE / 2
    for x, w in ((USB_X, pw), (SW_X, max(ww, 2 * bw))):
        x0, x1 = max(x - w / 2, -lim), min(x + w / 2, lim)
        cut = cut + box(x0, x1, -Z_GRID, -r0, r0, Z_GRID)
    # the flat pad the parts sit on, cut into the rounded edge
    cut = cut + bevel_place(box(-PAD_X, PAD_X, -20, 20, OUTER, OUTER + 20))
    return cut


def rounded_rect(w, h, r, depth):
    """Rounded rectangle prism, centred in XY, extruded along +Z from 0 to depth."""
    c = Manifold.cylinder(depth, r, r, SEG)
    return Manifold.batch_hull([c.translate([sx * (w / 2 - r), sy * (h / 2 - r), 0]) for sx in (-1, 1) for sy in (-1, 1)])


USB_C_PORT = (8.94, 3.26)  # USB-C receptacle opening (standard)
USB_LEAD_D = 1.2  # lead outer diameter
USB_LEAD_LEN = 5.5  # lead stubs drawn behind the body (they continue into the cube)


def usb_socket_parts():
    """Reference model of the snap-in USB-C socket, as separate parts for colouring.

    Facet frame first (front face of the flange at OUTER + flange thickness),
    then moved onto the port pad. Sizes from the supplier drawing: flange
    15.8 x 8.2 x 2.0, body 12.2 x 5.2, 15.6 across the snap wings.
    """
    fw, fh, ft = USB_FLANGE
    front = OUTER + ft
    back = front - USB_BODY_DEPTH - ft
    bw, bh = USB_BODY
    # clear housing: rounded flange + rounded body
    housing = rounded_rect(fw, fh, 2.6, ft).translate([USB_X, 0, OUTER])
    housing = housing + rounded_rect(bw, bh, 1.4, OUTER - back).translate([USB_X, 0, back])
    # snap wings: thin ramps on both sides, widest just behind the 1.6 mm wall
    wing_z0, wing_z1 = OUTER - USB_WALL - 0.2, OUTER - USB_WALL - 3.6
    for sx in (-1, 1):
        x_in = USB_X + sx * bw / 2
        x_out = USB_X + sx * USB_WINGS / 2
        pts = []
        for y in (-1.8, 1.8):
            pts += [[x_in, y, wing_z0], [x_out, y, wing_z0], [x_in, y, wing_z1]]
        housing = housing + Manifold.hull_points(np.array(pts))
    pw, ph = USB_C_PORT
    mouth = rounded_slot(pw, ph, 7.0).translate([USB_X, 0, front - 7.0 + 0.01])
    housing = housing - mouth
    # metal receptacle shell and the tongue inside it
    shell = rounded_slot(pw, ph, 6.6) - rounded_slot(pw - 0.5, ph - 0.5, 6.7).translate([0, 0, -0.05])
    tongue = box(-3.3, 3.3, -0.35, 0.35, 0, 5.2)
    metal = (shell + tongue).translate([USB_X, 0, front - 6.6 - 0.05])
    # leads: black and red, side by side, out of the back of the body
    leads = {}
    for colour, dx in (("black", -1.5), ("red", 1.5)):
        r = USB_LEAD_D / 2
        leads[colour] = Manifold.cylinder(USB_LEAD_LEN + 0.5, r, r, SEG).translate([USB_X + dx, 0, back - USB_LEAD_LEN])
    parts = {"housing": housing, "metal": metal, "lead_black": leads["black"], "lead_red": leads["red"]}
    return {k: bevel_place(v) for k, v in parts.items()}


def usb_socket_model():
    """The whole USB-C socket as one solid, placed in cube coordinates (for fit checks)."""
    return sum_all(list(usb_socket_parts().values()))


def switch_model():
    """Reference model of the SS12F15 slide switch, placed in cube coordinates."""
    plate_z = OUTER - SW_WALL
    pw, ph = SW_PLATE
    bl, bw = SW_BODY
    # plate: 5.5 wide in the middle, 3.2 wide ears with the screw holes
    plate = box(SW_X - pw / 2, SW_X + pw / 2, -1.6, 1.6, plate_z - 0.5, plate_z)
    plate = plate + box(SW_X - bl / 2, SW_X + bl / 2, -ph / 2, ph / 2, plate_z - 0.5, plate_z)
    for dx in (-SW_HOLE_PITCH / 2, SW_HOLE_PITCH / 2):
        plate = plate - Manifold.cylinder(2, 1.0, 1.0, SEG).translate([SW_X + dx, 0, plate_z - 1])
    body = box(SW_X - bl / 2, SW_X + bl / 2, -bw / 2, bw / 2, plate_z - SW_BODY_DEPTH, plate_z - 0.5)
    pins = sum_all([box(SW_X + dx - 0.75, SW_X + dx + 0.75, -0.25, 0.25, plate_z - SW_DEPTH, plate_z - SW_BODY_DEPTH)
                    for dx in (-3, 0, 3)])
    lw, lt = SW_LEVER
    lever = box(SW_X - 1.5 - lw / 2, SW_X - 1.5 + lw / 2, -lt / 2, lt / 2, plate_z, OUTER + 2.5)
    return bevel_place(plate + body + pins + lever)





def fit_test():
    """Thin slice of a face: pocket lip and clamp ring, no baffles or skin.

    Cheap to print. Press a real panel (on its backing sheet) in: if it seats flat
    on the clamp ring, the pockets fit.
    """
    # square outer sides at the lip, so the slice has no 45 degree knife edges
    a = HMAX + FIT + LIP_MIN
    return face_shell() ^ box(-a, a, -a, a, Z_LIP - 1, Z_GRID)


def profile_info():
    """Numbers the viewer needs to draw the panels and the lit pixels."""
    return {"profile": PROFILE, "n": GRID_N, "pcb_x": PANEL_X, "pcb_y": PANEL_Y, "pcb_t": PCB_T,
            "pitch": PITCH, "z_back": Z_BACK, "z_pcb": Z_PCB, "z_skin": Z_SKIN, "outer": OUTER,
            "skin_lines": SKIN_LINES, "baffle_half": [_half(k) for k in range(GRID_N + 1)],
            "port_cols": list(PORT_COLS), "port_edge": PORT_EDGE, "skin": SKIN, "baffle": BAFFLE}


FACES = {
    "front": [0, 0, 0],  # +Z
    "back": [180, 0, 0],  # -Z
    "top": [-90, 0, 0],  # +Y
    "bottom": [90, 0, 0],  # -Y
    "right": [0, 90, 0],  # +X
    "left": [0, -90, 0],  # -X
}
# The port edge is the bottom front edge: -Y on the front face, +Y on the bottom face.
PORT_FACES = {"front": -1, "bottom": 1}


# ---------------------------------------------------------------- stand
# A low triangular plinth that holds the cube on one corner, body diagonal upright.
# A level cut through a cube corner is an equilateral triangle; the plinth is that
# triangle, grown outwards, with each side square under one of the three bottom
# faces. The sides lean out at 45 degrees, so the plinth is widest on the table. Like the cube it is a folded plate of constant thickness (deck, walls and
# the three socket plates), open underneath, with the cube's rounded edges, printed
# in the same translucent resin. Baffles on the inside of each wall, at the pitch of
# the cube's pixels on its skin, give the walls the same grid of square cells. Three
# webs under the cube's three bottom edges carry the socket straight down to the table.
# The bottom back right corner goes down: the lid and the USB-C / switch edge stay
# free, and the port edge sits at mid-height, so the cable leaves sideways.
STAND_CORNER = (1, -1, -1)  # cube corner that rests in the socket (cube coordinates)
STAND_CLEAR = 0.35  # gap between cube and socket
STAND_T = SKIN  # wall thickness, as the cube's skin
STAND_H = 0.18 * 2 * OUTER  # plinth height
STAND_IN_R = 0.175 * 2 * OUTER  # plinth inradius at the top (centre to the middle of a side)
STAND_SLOPE = 1.0  # the sides lean out by this much per mm down: 45 degrees
STAND_LIFT = 4.0  # height of the cube's lowest point above the table
STAND_RIB_D = 5.0  # how far the wall baffles reach in from the walls
STAND_FOOT = 1.5  # the walls stand upright for this height above the table: no knife edge at the rim


def stand_frame():
    """(3x3 rotation, offset) taking cube coordinates to stand coordinates: table at z = 0,
    the socket corner straight down on the z axis."""
    c = np.array(STAND_CORNER, float) / np.linalg.norm(STAND_CORNER)
    m = _rotation_to(-c).T  # takes the corner direction to -z
    lowest = (OUTER - EDGE_R) * math.sqrt(3) + EDGE_R  # centre to the rounded corner
    return m, np.array([0.0, 0.0, STAND_LIFT + lowest])


def _to_stand(m_):
    rot, off = stand_frame()
    return m_.transform(np.hstack([rot, off.reshape(3, 1)]))


def _side_normals():
    """Horizontal outward normals of the plinth sides: under the three bottom faces."""
    rot, _ = stand_frame()
    out = []
    for a in range(3):
        n = np.zeros(3)
        n[a] = STAND_CORNER[a]
        v = rot @ n
        v[2] = 0
        out.append(v / np.linalg.norm(v))
    return out


def _plinth(in_r, z0, z1, r, z_foot):
    """Equilateral triangular frustum: inradius in_r at the top (z1), its sides leaning out by
    STAND_SLOPE per mm down to z_foot and upright below it, every edge rounded to r except
    along the bottom (z0), which stays flat.

    Built as a sloped frustum (its sides run on below z_foot) cut by an upright rounded prism
    as wide as the frustum at z_foot: the two meet at an angle, so the mesh stays clean."""
    k = math.sqrt(1 + STAND_SLOPE ** 2)  # a sphere touching a sloped side sits r * k in from it

    def rho(z_side):  # sphere centre for a side at height z_side: centre of the plinth to the side
        return in_r + STAND_SLOPE * (z1 - z_side) - r * k

    sloped, upright = [], []
    for n in _side_normals():
        for z in (z0 - 5.0, z1 - r):
            v = -n * 2 * rho(z)  # vertices sit opposite the sides
            sloped.append(Manifold.sphere(r, 3 * SEG).translate([v[0], v[1], z]))
        v = -n * 2 * (rho(z_foot) + r * (k - 1))  # the upright band touches the sloped sides at z_foot
        for z in (z0 - 5.0, z1 + 5.0):
            upright.append(Manifold.sphere(r, 3 * SEG).translate([v[0], v[1], z]))
    # only the bottom is trimmed: the spheres already end at z1, and a cut there would lie on the top face
    return Manifold.batch_hull(sloped) ^ Manifold.batch_hull(upright) ^ box(-300, 300, -300, 300, z0, z1 + 1.0)


def _wall_in(z):
    """Centre to the inside of a stand wall at height z."""
    return STAND_IN_R + STAND_SLOPE * (STAND_H - max(z, STAND_FOOT)) - STAND_T * math.sqrt(1 + STAND_SLOPE ** 2)


def stand():
    """The stand, in stand coordinates (table at z = 0)."""
    socket = _to_stand(rounded_cube(-STAND_CLEAR))
    t = STAND_T
    outer = _plinth(STAND_IN_R, 0.0, STAND_H, EDGE_R, STAND_FOOT)
    # the hollow inside: every wall and the deck stay t thick, measured square to them
    cavity = _plinth(_wall_in(STAND_H - t), -1.0, STAND_H - t, EDGE_R - t, STAND_FOOT) - \
        _to_stand(rounded_cube(-STAND_CLEAR - t))
    # wall baffles: square to each wall, centred on it, at the cube's pixel pitch on the skin,
    # reaching STAND_RIB_D in from the wall all the way down
    pitch = 2 * W_SKIN / GRID_N
    ribs = []
    for n in _side_normals():
        along = np.array([-n[1], n[0], 0.0])
        half = math.sqrt(3) * (STAND_IN_R + STAND_SLOPE * STAND_H - EDGE_R)  # half a side at the bottom
        ang = math.degrees(math.atan2(n[1], n[0]))
        for i in range(-int(half // pitch), int(half // pitch) + 1):
            ends = [box(_wall_in(z) - STAND_RIB_D, _wall_in(z) + 1.0, -BAFFLE / 2, BAFFLE / 2, z, z + 0.01)
                    for z in (-3.0, STAND_H + 1.0)]
            rib = Manifold.batch_hull(ends).rotate([0, 0, ang])
            off = along * (i * pitch)
            ribs.append(rib.translate([off[0], off[1], 0]))
    # three supports: webs from the socket straight down to the table, running out to the three
    # corners of the plinth, under the cube's three bottom edges
    reach = 2 * (STAND_IN_R + STAND_SLOPE * STAND_H) + 5.0
    for n in _side_normals():
        ang = math.degrees(math.atan2(-n[1], -n[0]))  # towards the corner opposite this side
        ribs.append(box(-1.0, reach, -BAFFLE / 2, BAFFLE / 2, -3.0, STAND_H + 1.0).rotate([0, 0, ang]))
    cavity = cavity - sum_all(ribs)
    return outer - cavity - socket


def stand_to_cube():
    """4x4 matrix (row-major) taking stand coordinates to cube coordinates, for the viewer."""
    rot, off = stand_frame()
    m = np.eye(4)
    m[:3, :3] = rot.T
    m[:3, 3] = -rot.T @ off
    return m


def unplace(m, rot):
    return m.rotate([-a for a in rot])


def to_trimesh(m):
    mesh = m.to_mesh()
    return trimesh.Trimesh(vertices=np.asarray(mesh.vert_properties)[:, :3], faces=np.asarray(mesh.tri_verts))


def main():
    out = OUT_DIR
    os.makedirs(out, exist_ok=True)
    cut = port_cut()
    parts = {"shell.stl": face_shell(), "fit_test.stl": fit_test(), "stand.stl": stand()}
    for name, side in PORT_FACES.items():  # the port shells, in their own frame
        parts[f"shell_port_{name}.stl"] = unplace(face_shell(side).rotate(FACES[name]) - cut, FACES[name])
    vols = {}
    for fname, m in parts.items():
        t = to_trimesh(m)
        t.export(os.path.join(out, fname))
        vols[fname] = t.volume / 1000
        print(f"{fname:24s} watertight={t.is_watertight} volume={t.volume / 1000:.1f} cm3 "
              f"bbox={np.round(t.extents, 2)}")
    usb = usb_socket_parts()
    refs = {"part_usb_c_socket.stl": usb["housing"], "part_usb_c_metal.stl": usb["metal"],
            "part_usb_c_lead_black.stl": usb["lead_black"], "part_usb_c_lead_red.stl": usb["lead_red"],
            "part_slide_switch_ss12f15.stl": switch_model()}
    for fname, m in refs.items():
        to_trimesh(m).export(os.path.join(out, fname))
        print(f"{fname:24s} (reference only, placed in cube coordinates)")
    resin = 4 * vols["shell.stl"] + vols["shell_port_front.stl"] + vols["shell_port_bottom.stl"]
    print(f"cube {2 * OUTER:.1f} mm, resin {resin:.1f} cm3 for the six shells")
    info = profile_info()
    info["shell_cm3"] = round(vols["shell.stl"], 1)
    info["cube_cm3"] = round(resin, 1)
    info["stand_cm3"] = round(vols["stand.stl"], 1)
    info["stand_to_cube"] = [round(float(v), 6) for v in stand_to_cube().ravel()]
    with open(os.path.join(out, "profile.json"), "w") as f:
        json.dump(info, f, indent=1)
        f.write("\n")


if __name__ == "__main__":
    main()
