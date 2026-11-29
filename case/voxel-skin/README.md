# Voxel Skin enclosure

![Voxel Skin 65×65 in the 3D viewer](preview.png)

A translucent resin cube printed as six mitred face shells, each holding one WS2812 8×8 panel. It comes in two sizes from the same generator:

| | `65x65/` | `80x80/` |
|---|---|---|
| Panel | rigid 65 × 66 mm, 8.125 mm pitch | flexible 80 × 80 mm, 10 mm pitch, on a 1 mm backing sheet |
| Outer cube | **90.0 mm** | **104.0 mm** |
| Resin | 165 cm³ (27.3 cm³ per shell) | 203 cm³ (33.7 cm³ per shell) |
| Lit width per face | 83.3 mm | 97.3 mm |
| Pocket clearance per side | 0.25 mm | 0.4 mm |

View it in 3D: <https://psytraxx.github.io/gravity-cube-espidf/voxel-skin/viewer.html> (add `?p=80x80` for the larger cube).

## Design

```mermaid
flowchart LR
    skin["Skin 1.4 mm<br/>diffuser + main wall"] --- bevel["Rounded edge, R 4 mm<br/>1.4 mm wall under it"]
    bevel --- mitre["Mitre wall 1.4 mm<br/>glued face to face<br/>with the next shell"]
    skin --- baffles["Baffles 1.3 mm<br/>8×8 funnel cells"]
    mitre --- ring["Clamp ring + pocket lip<br/>hold the panel"]
```

Each shell is a folded plate of constant thickness. The outer skin, the rounded edges and the 45° mitre walls are one continuous **1.4 mm** wall, and this wall carries the load. All twelve edges of the cube are rounded to a 4 mm radius and the corners are spherical; under every rounding the light cells keep 1.4 mm away from the surface. Glued together, the six shells form a closed box: along every edge two mitre walls lie face to face over their whole width (about 13 mm), which gives a large glue joint and a 2.8 mm double wall at each edge.

Inside the skin, **1.3 mm** baffles split the light into 8×8 funnel cells, **6.2 mm** deep from the top of the LEDs to the skin, so each LED spreads over its cell before it reaches the skin. Each baffle is a strip of constant thickness, bent just above the LEDs: square to the face beside them, then sloping out to its place on the skin. As on a bent strip, the face on the inside of the bend starts to slope a little lower than the other, so the baffle stays 1.3 mm thick through the bend; the bend is placed so that this stays above the LEDs. The outermost cells run out to the mitre walls, which reflect their light, so the pixels reach almost to the rounded edges and no solid material runs along the edges.

The panel sits in a pocket with a short lip at its edge. A clamp ring rests on the panel margin, outside the LEDs and the capacitors; the baffles stop 1.3 mm above the panel. The panel backs sit 1.2 mm inside the neighbouring panel edges.

Two 2 mm dowels cross every mitre, 24 in all. Each hole sits in a small boss at the root of the mitre wall, centred on the baffle between the outer two LED columns and clear of the panel and the LEDs. A round hole would stop a shell from going on once it meets two neighbours, as every shell after the first pair does. So each hole runs on as a slot towards the back of the shell, straight along the direction the shell slides on. A pin already standing in a neighbour slides up the slot, so any shell can go on last. Once both shells of a joint are on, the pin sits in two slots at right angles and cannot move, and it stops the shells from sliding along their edge. The slots open towards the inside of the cube and stay clear of the light cells. Around each slot the boss wall is 1.2 mm; where a slot passes the pocket lip and the clamp ring, both are notched through under the pin, and the ring holds the panel everywhere else.

The USB-C socket and the SS12F15 switch sit on a flat pad along the middle of the bottom front edge: a 45° flat cut 2.5 mm into the rounding (about 4.9 mm wide), split between the front and bottom shells. They point diagonally into the wedge between the front and bottom panels. Above them the outermost cells stop short of the edge (columns 1–6 on the 65 mm cube, 2–5 on the 80 mm cube), leaving solid resin for the pockets. The leads pass between the two panel corners into the cube; with centred panels that slot is 1.7 mm wide.

### Wall rules

`check_fit.py` checks two rules on every printed STL:

- every outer wall (surfaces on the outside of the cube or on a mitre) and every mitre wall is at least **1.3 mm** thick, measured to the nearly parallel face behind it;
- every feature is at least **0.8 mm** thick, counting wedges up to 45°.

The thinnest outer or mitre wall is 1.37 mm (beside the port pockets). The thinnest feature is 0.98 mm on the 65 mm cube and 0.88 mm on the 80 mm cube; the pocket lip of the fit-test slice is 0.85 mm.

| Dimension | 65x65 | 80x80 |
|---|---|---|
| Skin, rounded edges and mitre walls | 1.4 | 1.4 |
| Baffles | 1.3 | 1.3 |
| LED to baffle (centred grid) | 0.91 | 1.85 |
| Top of the LEDs to the skin | 6.2 | 6.2 |
| Panel back to the neighbouring panel edge | 1.2 | 1.2 |
| Clamp ring on the panel margin | 0.6 | 0.6 |
| Edge radius | 4 | 4 |
| Port pad depth (from the sharp edge) | 2.5 | 2.5 |

## Files

Each profile folder holds:

| File | Qty | Purpose |
|---|---|---|
| `shell.stl` | 4 | Plain face shell (top, back, left, right) |
| `shell_port_front.stl` | 1 | Front shell with the USB-C cut-out and switch slot |
| `shell_port_bottom.stl` | 1 | Bottom shell with the matching relief; that edge faces the front shell |
| `fit_test.stl` | optional | Pocket lip and clamp ring of one face; order it first to check that a real panel seats in its pocket |
| `stand.stl` | optional | Triangular stand that holds the cube on one corner (see [Stand](#stand)); prints foot down |
| `part_*.stl` | – | USB-C socket and switch reference models, in cube coordinates (not printed) |
| `profile.json` | – | Dimensions the viewer reads |

`generate.py` builds every file, `check_fit.py` runs the fit and wall checks, and `viewer.html` shows either profile.

**Material:** translucent or clear resin (SLA) for all six shells. Sand or bead-blast the outside for an even frosted glow. Print with the skin up; supports go on the baffle edges and the clamp ring, which face the panel. Every cell is open to the back, so no resin is trapped.

## Stand

`stand.stl` holds the cube on its bottom back right corner, with the diagonal through the cube upright. A level cut through a cube corner is an equilateral triangle; the stand is that triangle, grown outwards, with each side square under one of the three bottom faces. The sides lean out at 45°, so the stand is widest at the bottom; the last 1.5 mm above the table stands upright, so the rim meets the table square instead of in a knife edge.

```mermaid
flowchart TB
    cube["Cube corner<br/>0.35 mm clear of the socket"] --> socket["Socket: three 1.4 mm plates<br/>under the bottom faces"]
    socket --> webs["Three 1.3 mm webs<br/>under the cube's bottom edges"]
    socket --> deck["Deck 1.4 mm"]
    deck --> walls["Walls 1.4 mm, 45°<br/>baffles at the pixel pitch"]
    webs --> table["Table"]
    walls --> table
```

It is built like the cube: a folded plate of constant thickness (deck, walls and socket plates all 1.4 mm), open underneath, with the cube's 4 mm rounded edges, in the same translucent resin. Baffles 1.3 mm thick stand on the inside of each wall at the pitch of the cube's pixels on its skin, so the walls show the same grid of square cells. Three webs run from the socket to the corners of the stand, under the cube's three bottom edges, and carry the socket straight down to the table.

| | 65x65 | 80x80 |
|---|---|---|
| Height | 16.2 mm | 18.7 mm |
| Across the top (inradius) | 15.8 mm | 18.2 mm |
| Across the bottom (inradius) | 30.5 mm | 35.4 mm |
| Cube's lowest point above the table | 4 mm | 4 mm |
| Resin | 13.6 cm³ | 18.1 cm³ |

With the bottom back right corner down, the front face and the USB-C / switch edge stay free and the port edge sits at mid-height, so the cable leaves sideways. The viewer's **Stand** button sets the cube on it. `check_fit.py` checks that the stand clears the cube, the USB-C socket and the switch, that the cube seats in the socket, and the stand's walls.

## Bought parts

| Qty | Part |
|---|---|
| 6 | WS2812 8×8 panel: rigid 65 × 66 × 1.6 mm, or flexible 80 × 80 mm |
| 6 | 80 × 80 mm only: backing sheet 80 × 80 × 1 mm (aluminium, FR4 or acrylic) |
| 1 | Snap-in USB-C socket with leads: flange 15.8 × 8.2 × 2.0, body 12.2 × 5.2, snap wings 15.6 across |
| 1 | SS12F15 slide switch: plate 19.6 × 5.5, body 11.5 × 5.5 × 5.0, lugs 7.8 deep |
| 24 | 2 mm dowel, about 5.5 mm long (1.75 mm filament works) |

A flexible panel will not stay flat on its own: glue it to its backing sheet with thin double-sided tape or a thin layer of glue. The pocket takes a 1.6 mm stack (flexible PCB, adhesive and the 1 mm sheet). If your stack differs, change `PCB_T` and rebuild.

`USB_CUTOUT` follows the supplier drawing (14.2 × 5.4 panel cut-out). If your socket differs, measure it and change `USB_BODY` and `USB_CUTOUT` before ordering.

## Assembly

1. 80 × 80 mm panels only: glue each flexible panel flat onto its backing sheet.
2. Press each panel into its shell, LEDs towards the baffles. On the 65 mm cube the 66 mm side runs along the long side of the pocket. A few dots of glue on the clamp ring hold it.
3. Put a dowel with a dab of glue in each hole along one edge of the front shell, then glue the bottom shell on along that mitre. Both port pockets are split between these two shells, so fit the parts now, while the corner is still open: the switch from inside (plate against the inside of the wall, lever through the slot, glued there), and the USB-C socket from outside until its snap wings click in behind the wall.
4. Wire the panels, ESP32 and battery inside the cube. The USB-C and switch leads come in from their pockets through the slot between the front and bottom panel corners.
5. Glue the other four shells on one by one along their mitres. Before each one goes on, put dowels in the holes of the edges it will meet; the new shell goes on straight along its own face, and the dowels slide up its slots. Tape holds the cube square while the glue sets. Leave the last shell dry-fitted, held with tape or a few dots of hot glue, if you want to open the cube again.

The mitre walls are translucent, so some light passes from the edge cells of one face into the next. Painting the mitre faces white or black before gluing stops it.

## Rebuilding

```bash
cd case/voxel-skin
uv run generate.py                        # 65x65/
VOXEL_PROFILE=80x80 uv run generate.py    # 80x80/
uv run check_fit.py                       # must end with "All checks passed."
VOXEL_PROFILE=80x80 uv run check_fit.py
```

The scripts carry their dependencies in a [PEP 723](https://peps.python.org/pep-0723/) header, so [uv](https://docs.astral.sh/uv/) installs them on the first run; no virtual environment to set up.

All dimensions are constants at the top of `generate.py`.

To view the STLs locally, serve the `case/` folder (browsers will not load STL files from `file://`):

```bash
cd case && python3 -m http.server 8000
# open http://localhost:8000/voxel-skin/viewer.html
```
