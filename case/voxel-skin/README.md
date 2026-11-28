# Voxel Skin enclosure

![Voxel Skin 65×65 in the 3D viewer, lid lifted off the box](preview.png)

A translucent resin cube whose six faces each hold one WS2812 8×8 panel. Five faces print as one open **box**; the front face is the **lid**. It comes in two sizes from the same generator:

| | `65x65/` | `80x80/` |
|---|---|---|
| Panel | rigid 65 × 66 mm, 8.125 mm pitch | flexible 80 × 80 mm, 10 mm pitch, on a 1 mm backing sheet |
| Outer cube | **86.0 mm** | **100.0 mm** |
| Resin | 127 cm³ (box 105.3 + lid 22.0) | 159 cm³ (box 131.4 + lid 27.4) |
| Lit width per face | 79.2 mm | 93.2 mm |
| Pocket clearance per side | 0.25 mm | 0.4 mm |

View it in 3D: <https://psytraxx.github.io/gravity-cube-espidf/voxel-skin/viewer.html> (add `?p=80x80` for the larger cube).

## Design

```mermaid
flowchart LR
    subgraph box["box.stl: back, top, bottom, left, right"]
        skin["Skin 1.4 mm<br/>diffuser + main wall"] --- bevel["Rounded edge, R 4 mm<br/>1.4 mm wall under it"]
        bevel --- edge["Edge wall 1.4 mm<br/>shared by two faces"]
        skin --- baffles["Baffles 1.3 mm<br/>8×8 funnel cells"]
        edge --- ring["Clamp ring + pocket lip<br/>hold the panel"]
    end
    subgraph lid["lid.stl: front"]
        lskin["Skin, rounded edges, baffles<br/>as on the box"] --- lmitre["Mitre walls 1.4 mm"]
    end
    edge --- bmitre["Mitre walls 1.4 mm<br/>round the opening"]
    bmitre ---|"glued face to face<br/>lid swings shut"| lmitre
```

Every face is a folded plate of constant thickness. The outer skin, the rounded edges and the edge walls are one continuous **1.4 mm** wall, and this wall carries the load. All twelve edges are rounded to a 4 mm radius and the corners are spherical; under every rounding the light cells keep 1.4 mm away from the surface. The eight edges inside the box are a single 1.4 mm wall shared by the two faces, so the box is one stiff monolithic part. Along the four edges of the opening, the box and the lid each have a 1.4 mm mitre wall; they lie face to face over their whole width (about 10 mm) and form the only glue joint.

Inside the skin, **1.3 mm** baffles split the light into 8×8 funnel cells. Each baffle is a strip of constant thickness, bent just above the LEDs: square to the face beside them, then sloping out to its place on the skin. As on a bent strip, the face on the inside of the bend starts to slope a little lower than the other, so the baffle stays 1.3 mm thick through the bend; the bend is placed so that this stays above the LEDs. The outermost cells run out to the edge walls, which reflect their light, so the pixels reach almost to the rounded edges and no solid material runs along the edges.

The panel sits in a pocket with a short lip at its edge. A clamp ring rests on the panel margin, outside the LEDs and the capacitors; the baffles stop 1.3 mm above the panel. The panel backs sit 1.2 mm inside the neighbouring panel edges.

The four 45° mitres centre the lid on the box. Each mitre also has two 2 mm dowel holes in small bosses at the root of the mitre wall, but they stay empty: the lid swings shut about the bottom front edge (see [Assembly](#assembly)), and a dowel square to a 45° mitre would block that.

The USB-C socket and the SS12F15 switch sit on a flat pad along the middle of the bottom front edge: a 45° flat cut 2.5 mm into the rounding (about 4.9 mm wide), split between the box and the lid. They point diagonally into the wedge between the front and bottom panels. Above them the outermost cells stop short of the edge (columns 1–6 on the 65 mm cube, 2–5 on the 80 mm cube), leaving solid resin for the pockets. The leads pass between the two panel corners into the cube; with centred panels that slot is 1.7 mm wide.

### Wall rules

`check_fit.py` checks two rules on every printed STL:

- every outer wall (surfaces on the outside of the cube or on a mitre) and every edge wall is at least **1.3 mm** thick, measured to the nearly parallel face behind it;
- every feature is at least **0.8 mm** thick, counting wedges up to 45°.

The thinnest outer or edge wall is 1.30 mm on the 65 mm cube and 1.37 mm on the 80 mm cube. The thinnest features are the 0.9 mm walls of the dowel bosses and the 0.85 mm pocket lip of the fit-test slice.

| Dimension | 65x65 | 80x80 |
|---|---|---|
| Skin, rounded edges, edge and mitre walls | 1.4 | 1.4 |
| Baffles | 1.3 | 1.3 |
| LED to baffle (centred grid) | 0.91 | 1.85 |
| Top of the LEDs to the skin | 4.2 | 4.2 |
| Panel back to the neighbouring panel edge | 1.2 | 1.2 |
| Clamp ring on the panel margin | 0.6 | 0.6 |
| Edge radius | 4 | 4 |
| Port pad depth (from the sharp edge) | 2.5 | 2.5 |

## Files

Each profile folder holds:

| File | Qty | Purpose |
|---|---|---|
| `box.stl` | 1 | Back, top, bottom, left and right faces in one part, open at the front; in cube coordinates |
| `lid.stl` | 1 | Front face, with the USB-C cut-out and switch slot (the bottom face holds the other half) |
| `fit_test.stl` | optional | Pocket lip and clamp ring of one face; order it first to check that a real panel seats in its pocket |
| `stand.stl` | optional | Triangular stand that holds the cube on one corner (see [Stand](#stand)); prints foot down |
| `part_*.stl` | – | USB-C socket and switch reference models, in cube coordinates (not printed) |
| `profile.json` | – | Dimensions the viewer reads |

`generate.py` builds every file, `check_fit.py` runs the fit and wall checks, and `viewer.html` shows either profile.

**Material:** translucent or clear resin (SLA) for both parts. Sand or bead-blast the outside for an even frosted glow. Supports go on the baffle edges and clamp rings, which face the inside of the cube; on the box they stand inside it. Every cell is open to the inside and the box is open at the front, so no resin is trapped. The box needs a printer or print service that takes a part of the full cube size.

## Stand

`stand.stl` holds the cube on its bottom back right corner, with the diagonal through the cube upright. A level cut through a cube corner is an equilateral triangle; the stand is that triangle, grown outwards, with each side square under one of the three bottom faces. The sides lean out at 45°, so the stand is widest at the bottom; the last 1.5 mm above the table stands upright, so the rim meets the table square instead of in a knife edge.

```mermaid
flowchart TB
    cube["Cube corner<br/>0.3 mm clear of the socket"] --> socket["Socket: three 1.4 mm plates<br/>under the bottom faces"]
    socket --> webs["Three 1.3 mm webs<br/>under the cube's bottom edges"]
    socket --> deck["Deck 1.4 mm"]
    deck --> walls["Walls 1.4 mm, 45°<br/>baffles at the pixel pitch"]
    webs --> table["Table"]
    walls --> table
```

It is built like the cube: a folded plate of constant thickness (deck, walls and socket plates all 1.4 mm), open underneath, with the cube's 4 mm rounded edges, in the same translucent resin. Baffles 1.3 mm thick stand on the inside of each wall at the pitch of the cube's pixels on its skin, so the walls show the same grid of square cells. Three webs run from the socket to the corners of the stand, under the cube's three bottom edges, and carry the socket straight down to the table.

| | 65x65 | 80x80 |
|---|---|---|
| Height | 15.5 mm | 18.0 mm |
| Across the top (inradius) | 14.6 mm | 17.0 mm |
| Across the bottom (inradius) | 28.6 mm | 33.5 mm |
| Cube's lowest point above the table | 4 mm | 4 mm |
| Resin | 11.5 cm³ | 15.6 cm³ |

With the bottom back right corner down, the lid and the USB-C / switch edge stay free and the port edge sits at mid-height, so the cable leaves sideways. The viewer's **Stand** button sets the cube on it. `check_fit.py` checks that the stand clears the cube, the USB-C socket and the switch, that the cube seats in the socket, and the stand's walls.

## Bought parts

| Qty | Part |
|---|---|
| 6 | WS2812 8×8 panel: rigid 65 × 66 × 1.6 mm, or flexible 80 × 80 mm |
| 6 | 80 × 80 mm only: backing sheet 80 × 80 × 1 mm (aluminium, FR4 or acrylic) |
| 1 | Snap-in USB-C socket with leads: flange 15.8 × 8.2 × 2.0, body 12.2 × 5.2, snap wings 15.6 across |
| 1 | SS12F15 slide switch: plate 19.6 × 5.5, body 11.5 × 5.5 × 5.0, lugs 7.8 deep |

A flexible panel will not stay flat on its own: glue it to its backing sheet with thin double-sided tape or a thin layer of glue. The pocket takes a 1.6 mm stack (flexible PCB, adhesive and the 1 mm sheet). If your stack differs, change `PCB_T` and rebuild.

`USB_CUTOUT` follows the supplier drawing (14.2 × 5.4 panel cut-out). If your socket differs, measure it and change `USB_BODY` and `USB_CUTOUT` before ordering.

## Assembly

1. 80 × 80 mm panels only: glue each flexible panel flat onto its backing sheet.
2. Fit the back panel first: pass it straight in through the open front, LEDs towards the back face, and press it into its pocket. A few dots of glue on the clamp ring hold it.
3. Fit the four side panels one by one. Hold the panel parallel to its face, LEDs towards that face, about 3.3 mm short of its pocket (towards the middle of the cube), so the LEDs pass under the pocket lip at the opening. Slide it in through the opening until it is level with its pocket, then push it out into the pocket and glue it like the back panel. `check_fit.py` checks this path against the box and the panels already in place. On the 65 mm cube the 66 mm side of each panel runs along the long side of its pocket.
4. Fit the switch from inside: lay its plate against the inside of the wall on the bottom face, lever through the slot, and glue it there. Half of the switch pocket is in the lid, but the switch is held by the box. Wire the panels, ESP32, battery and switch inside the box.
5. Press the front panel into the lid and connect it.
6. Close the lid by swinging it shut: rest its bottom edge on the box's bottom front edge, then swing the top of the lid down until all four mitres sit. Pushed straight on, the lid would hit the switch plate. The mitres centre the lid; leave the dowel holes empty.
7. Push the USB-C socket into the port pad from outside until its snap wings click in behind the wall; its pocket is split between box and lid.
8. Glue the lid along its mitres, or hold it with a few dots of hot glue or tape so the cube can be opened again. To open it, take the USB-C socket out, then swing the lid open about the bottom edge.

The edge walls are translucent, so some light passes from the edge cells of one face into the next. Along the lid, painting the mitre faces white or black before gluing stops it; inside the box the edge walls are shared, so a little bleed stays.

## Rebuilding

```bash
cd case/voxel-skin
pip install manifold3d trimesh numpy rtree scipy shapely
python3 generate.py                        # 65x65/
VOXEL_PROFILE=80x80 python3 generate.py    # 80x80/
python3 check_fit.py                       # must end with "All checks passed."
VOXEL_PROFILE=80x80 python3 check_fit.py
```

All dimensions are constants at the top of `generate.py`.

To view the STLs locally, serve the `case/` folder (browsers will not load STL files from `file://`):

```bash
cd case && python3 -m http.server 8000
# open http://localhost:8000/voxel-skin/viewer.html
```
