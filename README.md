# Gravity Cube (ESP-IDF)

Firmware for an 8x8x8 LED cube whose particles fall the way the cube is
tilted. Tilt it and the fluid flows downhill; shake it and the fluid
sloshes; spin it and the fluid swirls against the spin and out to the
walls. A double tap steps through the presets, five colours and one
whose colours move to the bass of the music, on this cube and every linked cube in range. Knock two cubes together and the fluid pours
from one into the other.

It runs on an ESP32-S3 (ESP32-S3 SuperMini) with a BMI160 IMU and
six 8x8 WS2812 panels, and is written in C for ESP-IDF 6.1. The physics is
a port of the fluid solver in
[gravity-cube-rs](https://github.com/psytraxx/gravity-cube-rs).

## Hardware

| Part | Notes |
|---|---|
| ESP32-S3 SuperMini | ESP32-S3FH4R2: 4 MB flash, 2 MB PSRAM (not used) |
| BMI160 breakout | 12-pin board (VIN, 3V3, GND, SCL, SDA, CS, SA0, …), wired for SPI |
| 6 × 8x8 WS2812B panels | 384 LEDs in one chain |
| 330 Ω resistor | In series with the data line, at the first panel |
| 1500 µF capacitor | Across 5 V and GND at the first panel (10 V or more), against the inrush when the LEDs switch |
| 1N5819 Schottky diode | From the 5 V supply to the SuperMini's 5V pin, so USB cannot feed the LEDs or the supply |
| INMP441 breakout | I2S microphone, 1.8–3.3 V; hears the music for the [sound preset](#sound-preset); optional |
| 5 V supply | Sized for the LEDs; the firmware keeps them dim (one channel at 60/255 or less) |

## Wiring

![Wiring](docs/wiring.svg)

### Power

The 5 V supply feeds the panels directly and the SuperMini through the
1N5819, anode on the supply, cathode (the band) on the board's 5V pin.
As a Schottky it drops about 0.3 V at the board's current, so the
SuperMini's regulator gets about 4.7 V. With USB plugged in as well, the
diode keeps USB's 5 V out of the supply and the LEDs; the board then runs
from whichever is higher. The 1500 µF
capacitor sits across 5 V and GND where the supply meets the first
panel, + to 5 V. All grounds are common.

### LEDs

| SuperMini | Goes to |
|---|---|
| GPIO 2 | 330 Ω → DIN of panel 0 |

The panels chain OUT to IN. The four side panels run round the cube, each
with IN at the bottom of the edge it shares with the previous panel. Inside
a panel the chain runs one of two ways, set by *Panel wiring* in
menuconfig:

- **Rows** (default): along the bottom row, then each row above it from the
  same side, to OUT at the top of the edge with the next panel.
- **Zigzag columns**: up the first column, down the next and so on, to OUT
  at the bottom of the edge with the next panel.

Top and Bottom keep their IN corner and turn the same way.

```mermaid
flowchart LR
    ESP[GPIO 2] --> P0["0 Left (x = 0)"] --> P1["1 Back (y = 0)"] --> P2["2 Right (x = 7)"]
    P2 --> P3["3 Front (y = 7)"] --> P4["4 Bottom (z = 0)"] --> P5["5 Top (z = 7)"]
```

The per-panel rotation and mirroring is in
[`main/core/panel.c`](main/core/panel.c).

### BMI160 (SPI)

The IMU uses GPIO 10–13, the ESP32-S3's SPI2 IOMUX pins, and GPIO 9 for
its interrupt line, all on the SuperMini's header:

| BMI160 board | SuperMini |
|---|---|
| 3V3 | 3V3 |
| GND | GND |
| SCL (SCK) | GPIO 12 (SPI_CLK) |
| SDA (SDI / MOSI) | GPIO 11 (SPI_D) |
| SA0 (SDO / MISO) | GPIO 13 (SPI_Q) |
| CS (CSB) | GPIO 10 (SPI_CS) |
| INT1 | GPIO 9 |

VIN (into the board's regulator), INT2 and the auxiliary pins (OCS,
SCX, SDX) stay unconnected. INT1 is push-pull at 3.3 V, so it needs no
resistor. The chip starts on I2C; the first rising edge on CS switches
it to SPI until it is power cycled. SPI runs at 1 MHz (the chip takes
up to 10 MHz). The pins are settable in menuconfig.

### INMP441 microphone (I2S)

| INMP441 board | SuperMini |
|---|---|
| VDD | 3V3 |
| GND | GND |
| SCK | GPIO 5 (I2S bit clock) |
| WS | GPIO 6 (I2S word select) |
| SD | GPIO 7 (I2S data) |
| L/R | GND (left channel) |

The [sound preset](#sound-preset) listens to it; the
[microphone test](#microphone-test) checks its wiring. Without a microphone
the cube leaves that preset out. The ESP32-S3 routes I2S to any
GPIO, so these pins are just free ones next to each other on the header,
clear of the strapping pins.

### Mounting

The IMU board lies flat on the top face with its Z axis pointing up and
its X axis along the cube's x axis. Mounted any other way, edit
`BMI160_AXIS_MAP` in [`main/core/bmi160_decode.h`](main/core/bmi160_decode.h):
if tilting moves the fluid the wrong way on an axis, flip that axis' sign.

## Build and flash

ESP-IDF 6.1 ([install guide](https://docs.espressif.com/projects/esp-idf/en/v6.1/esp32s3/get-started/)):

```bash
idf.py build
idf.py -p /dev/ttyACM0 flash monitor
```

### Assembly pattern

To check that every panel sits on its face the right way round while
putting the cube together, turn on *Assembly pattern instead of the
fluid* in menuconfig. The cube then shows a still pattern for good,
re-sent once a second so panels light up as you plug them in:

- The 4x4 centre of each panel glows in that panel's own colour.
- Each edge strip (corners dark) glows in the colour of the panel on the
  other side of that edge.

| Panel | Own colour |
|---|---|
| 0 Left | red |
| 1 Back | green |
| 2 Right | blue |
| 3 Front | yellow |
| 4 Bottom | magenta |
| 5 Top | white |

On a correctly built cube every edge strip matches the centre of the
panel beside it, so along each seam the two strips swap colours. A wrong
centre colour means a panel on the wrong face; edge colours on the wrong
sides mean a panel turned or flipped. The monitor logs the colour table
at startup. Turn the option off again for the fluid.

### Microphone test

To check the INMP441's wiring, turn on *Microphone test instead of the
fluid* in menuconfig. The LEDs stay dark and the monitor logs the sound
level of both I2S channels five times a second, in dB below full scale:

```
Mic: left  -62 dB, right -140 dB: data on the left channel, clap: the level should jump
```

Clap or talk next to the microphone: the left level should jump. -140 dB
means no signal at all, which is normal on the right.

| Log says | Check |
|---|---|
| data on the left channel | If the level does not follow the sound: loose SCK, WS or SD, or SCK and WS swapped |
| data on the right channel only | L/R belongs at GND |
| line stays low | VDD, GND, SCK, WS and SD: one is open, or SD is shorted to GND |
| line stays high | SD shorted to 3V3 |
| the same value over and over | SCK and WS |

Turn the option off again for the fluid.

### Normal operation

The gyro calibrates its zero offset whenever the cube lies still for half a
second, so put it down for a moment after power on.

The monitor logs a status line every 100 frames: acceleration,
rotation rate, and the physics, frame and LED send times.

## Updates over Wi-Fi

Once the cube has been flashed over USB with a Wi-Fi SSID set, it takes
new firmware over the network. Set the SSID and password (and, ideally,
an update token) in `idf.py menuconfig` → *Gravity cube* → *Wi-Fi and
firmware updates*, flash over USB once, then for every update:

```bash
idf.py build
curl -H "Authorization: Bearer $TOKEN" \
     --data-binary @build/gravity-cube.bin http://cube.local/ota
```

`tools/flash.sh build` does the upload with the host name and token from the
build's settings, and waits until the cube keeps the new firmware.

`http://cube.local/` shows the running version (from `git describe`) and
the app slot. If `cube.local` does not resolve, use the IP address the
monitor logs once Wi-Fi is up. Two more pages help to see what a cube does:

- `/log`: the startup messages and the latest log lines.
- `/telemetry`: a CSV line for each of the last 400 frames, about 7 s, with
  the motion sensor's readings, knocks, the portal, particle counts,
  timings, and in the sound preset the bass level and the beats. `tools/telemetry.py 60 cube1.local cube2.local` records several
  cubes for a minute on one clock and prints a timeline of events.

They need no token, so anyone on the network can read them, the Wi-Fi name
included.

```mermaid
sequenceDiagram
    participant PC
    participant Cube
    participant Boot as Bootloader
    PC->>Cube: POST /ota (app image)
    Cube->>Cube: write image to the other slot, check it
    Cube-->>PC: Update written, restarting
    Cube->>Boot: restart
    Boot->>Cube: boot new image (pending)
    Cube->>Cube: Wi-Fi up and 100 frames run within 2 min?
    alt yes
        Cube->>Boot: keep new image
    else no, or it crashes first
        Boot->>Cube: boot previous image
    end
```

The 4 MB flash has two 1984 KB app slots ([`partitions.csv`](partitions.csv)):
the running firmware writes the new image into the other one and boots
it. A new image only stays if it gets onto the network and runs the main
loop for 100 frames within two minutes; if not, or if it crashes first,
the bootloader goes back to the previous image. So a broken build cannot
cut the cube off from further updates, but one built with no SSID turns
updates off for good, until the next USB flash.

Wi-Fi, the network stack and the update server run on core 1, next to
the LED task, so the physics on core 0 keeps its time. Flash writes
pause both cores for moments at a time, so the fluid stutters for the
few seconds an update takes.

Without a token, anyone on the network can reflash the cube.

## Settings

`idf.py menuconfig` → *Gravity cube*:

| Setting | Default | |
|---|---|---|
| LED data GPIO | 2 | |
| Panel wiring | Rows | Rows or zigzag columns, see [LEDs](#leds) |
| Physics step period | 18 ms | The physics constants are per step; a fluid step takes ~14 ms, up to ~28 ms in a cube holding the fluid of two |
| Assembly pattern | off | A still pattern instead of the fluid, for putting the panels in, see [Assembly pattern](#assembly-pattern) |
| Microphone test | off | Logs the microphone's level instead of running the fluid, see [Microphone test](#microphone-test) |
| Microphone SCK, WS, SD | 5, 6, 7 | I2S pins of the [microphone](#inmp441-microphone-i2s) |
| Tap threshold | 1000 mg | In 125 mg steps. Raise it if sloshing changes the preset, lower it if taps are missed |
| IMU SPI pins | 11, 13, 12, 10 | MOSI, MISO, SCLK, CS |
| IMU INT1 GPIO | 9 | Double-tap interrupt |
| Wi-Fi SSID, password | empty | Network for updates over Wi-Fi; an empty SSID turns Wi-Fi off |
| Hostname | cube | Answers at `http://cube.local/` |
| Update token | empty | Updates need `Authorization: Bearer <token>`; empty lets anyone on the network update |
| Link with other cubes | on | Double taps change the preset of every linked cube, see [Linked cubes](#linked-cubes), and knocked together two cubes share their fluid, see [Pouring between cubes](#pouring-between-cubes) |
| Channel without Wi-Fi | 1 | Link channel when no Wi-Fi SSID is set |
| Knock threshold | 500 mg | Jolt that counts as a knock; lower it if knocking the cubes together goes unnoticed |

The particle count and colour are in [`main/core/config.h`](main/core/config.h).

## How it works

```mermaid
flowchart LR
    IMU[BMI160 FIFO<br/>200 Hz] --> MF[motion filter]
    TAP[BMI160 tap engine] -->|double tap: next preset| FB
    TAP -->|hue| NOW[ESP-NOW<br/>other cubes]
    NOW -->|hue| FB
    NOW <-->|fluid through a portal| FX
    MF -->|gravity + amplified motion| FX[fluid step]
    IMU -->|gyro, integrated| FX
    MIC[INMP441<br/>16 kHz] --> SND[bass and beats<br/>core 1]
    SND -->|palette| FB
    FX --> FB[frame builder]
    FB -->|queue| LED[LED task<br/>core 1, led_strip]
```

**Core 0** reads every IMU sample since the last frame, runs one physics
step and builds the frame. **Core 1** sends frames to the LEDs with
Espressif's [led_strip](https://components.espressif.com/components/espressif/led_strip)
component over RMT (~11.5 ms for 384 LEDs); the two overlap, and core 0 only waits if core 1
is still sending. An unchanged frame is re-sent once a second, so a settled
cube keeps the data line mostly quiet and LEDs powered up late still catch up.

**IMU.** The BMI160 samples accelerometer (±4 g) and gyro (±1000 °/s)
at 200 Hz into its FIFO, in headerless 12-byte frames. Each frame uses the mean acceleration and the
gyro integrated over all samples since the last frame.

**Motion filter.** A complementary filter tracks gravity: the gyro turns
the estimate as the cube tilts, and the accelerometer slowly corrects it.
Whatever acceleration is left over is the cube's own motion, and is
tripled before reaching the fluid, so shaking sloshes it but tilting does
not overshoot.

**Double tap.** The BMI160's tap engine finds them: a jump in
acceleration above the threshold, after at least 30 ms of stillness,
counts as a tap, and the 50 ms after it belong to the same tap; a second
tap within 375 ms latches a double tap and drives INT1 high. The main
loop checks the pin once a frame, and only when it is high reads and
clears the interrupt over SPI; it answers with the next preset: green,
blue, purple, red, orange, sound, and green again. Shaking never has the
stillness, so it does not change the preset. Every hue's channels add up to 60/255, so the cube
draws the same current in any colour.

**Fluid.** An incompressible FLIP fluid: inviscid Navier-Stokes on a
staggered grid with one cell per voxel, carried by 512 particles (two per
voxel of a half-full cube). Each step the particles take gravity and the
forces of the turning cube (Euler, Coriolis, centrifugal), hand their
velocity to the grid, and a Gauss-Seidel pressure solve makes the flow
divergence-free against the walls. The particles take back the change
(80 % FLIP, 20 % PIC to damp noise), move, and are pushed apart so they
stay evenly spread; cells packed above two particles get a little
outflow, so the fluid keeps its volume. A voxel lights once the particle
density at its centre reaches 1.2 and goes dark below 0.4, so a settled
surface does not flicker. A step takes ~14 ms on the ESP32-S3.

### Sound preset

Double-tap past orange and the bass of the music plays with the colours.
Bands of colour flow through the fluid: rings out of a point that wanders
around inside the cube, crossed by a wave along an axis that keeps turning.

- **Bass** makes the bands run faster and spread over more of the colour
  wheel.
- **Every beat** swings all of them on by 137.5°, so the next beats all
  bring other colours.
- **Quiet** leaves a few neighbouring colours that drift slowly.

The fluid itself moves as in any other preset, and the LEDs draw the same
current in every colour. While fluid pours between two cubes the bands keep to
fewer colours, so the two fluids stay apart to the eye.

How it hears the music:

- **Beats.** A filter keeps the bass, below about 150 Hz, and measures it
  every 8 ms. A beat is the bass rising well
  above its average of the last second or two, so the volume does not
  matter. The cube also looks for a rhythm, 60 to 187 beats a minute: once
  the bass repeats steadily, it adds up the repeats and takes the strongest
  rise in each as the beat. That picks the kick out of a fast rolling
  bassline, as in psychedelic trance at 140 beats a minute. With a bassline
  as loud as the kick it can settle on a bass note instead, still in tempo.
- **Hands.** The microphone hears hands on the cube far louder than the
  music. The cube cuts such peaks off and goes back to the music within
  about two seconds.
- **Core.** The microphone runs in this preset only, on core 1, so the
  physics keeps its time.

At startup the cube listens for a moment. If the microphone does not
answer, the log says which wire to check and the double tap skips this
preset. The log also shows the bass level and beats every 100 frames.

The constants are in [`main/core/sound.c`](main/core/sound.c) and
[`main/core/palette.c`](main/core/palette.c). They are tuned on
computed music and on the bass levels two cubes recorded from a track at
about 158 beats a minute.

## Linked cubes

Cubes in range of each other change preset together: a double tap on one
picks the next preset on all of them. In the sound preset each cube listens
with its own microphone; one without keeps its colour. All cubes need
firmware with the same presets. Each cube broadcasts its new preset, as a hue, over
[ESP-NOW](https://docs.espressif.com/projects/esp-idf/en/stable/esp32s3/api-reference/network/esp_now.html),
Espressif's connectionless Wi-Fi packets, so there is no pairing and no
router in the path; any number of cubes join in.

```mermaid
sequenceDiagram
    participant A as Cube A
    participant B as Cube B
    A->>A: double tap: next preset
    A--)B: hue, sequence n (3 times)
    B->>B: first copy of n: take the hue
```

- **Channel.** ESP-NOW only reaches cubes on the same Wi-Fi channel. Cubes
  that join the same Wi-Fi network share its channel. Cubes with no SSID
  set run the radio for the link alone, on *Channel without Wi-Fi*; give
  them all the same one.
- **Delivery.** Broadcasts are not acknowledged, so each message goes out
  three times with one sequence number, and the receiver drops the
  repeats. Wi-Fi power saving is off, because a sleeping radio misses
  ESP-NOW packets.
- **Cores.** Packets arrive in the Wi-Fi task on core 1, which only queues
  them; the main loop on core 0 takes the hue at its next frame.

The monitor logs every hue that comes in with its signal strength (RSSI).
The message format is in [`main/core/link_msg.h`](main/core/link_msg.h).

### Pouring between cubes

Knock two cubes together, face to face, and the faces they touch with
become one opening: a portal. Tip the pair and the fluid pours from one
cube into the other. One cube switches to the opposite colour, so the two
fluids stay apart to the eye as they mix.

- **Move apart.** The cubes stay connected wherever they go: tip one over
  its open face and the fluid comes out of the other cube's. Out of radio
  reach the flow stops, and goes on once they are back.
- **Sort back.** A double tap on either cube sends every drop home and ends
  the connection: both cubes are as they started, half full, each with its
  own fluid. If the other cube is silent for three seconds, the tapped cube
  starts afresh on its own. Two knocks within 375 ms count as a double tap
  here too, as the tap engine misses some. The first half second after the
  portal opens does not count.

```mermaid
sequenceDiagram
    participant A as Cube A (leader)
    participant B as Cube B
    Note over A,B: knocked together
    A--)B: knock: jolt and gravity
    B--)A: knock: jolt and gravity
    A->>A: which faces touch, how is B turned?
    A->>B: portal: session, face, turn
    loop every frame, both ways
        A->>B: free cells, gravity, particles (batch n)
        B->>A: free cells, gravity, particles, "got n"
    end
```

- **Faces.** Each cube's jolt points at the face that was hit, and both
  know which way is down. The cube with the lower MAC address picks the
  pair of faces and the turn between the cubes that fit both best. That is
  only a first guess, as a jolt can point the wrong way; the motion of the
  pair corrects it, usually within a second or two of tilting. Only the
  right turn keeps both gravities in agreement. And when the pair rotates,
  the sensor of the other cube, 9 cm away, feels a slightly different
  acceleration, which shows on which side it is
  ([`main/core/pair.h`](main/core/pair.h)).
- **Flow.** A particle only leaves where the other cube reports a free
  cell; elsewhere the face stays a wall. So fluid at the same level in both
  cubes rests, and a higher level runs over into the lower.
- **No drop lost.** A batch of particles is repeated every frame until the
  other cube confirms it, and taken in only once. While the
  other cube is out of reach the batch waits.
- **Speed.** Frame time grows with the number of particles: a cube that
  holds nearly all the fluid of both takes about 25 ms a frame, and its
  fluid moves in slow motion.

The log shows every knock, the faces a portal opens through, and how many
particles the cube holds. The protocol is in
[`main/core/portal.h`](main/core/portal.h).

## Enclosure

[`case/voxel-skin/`](case/voxel-skin/README.md) holds the Voxel Skin
enclosure: six mitred, translucent resin face shells. On every shell the skin,
the rounded edges and the mitre walls are one 1.4 mm wall that carries the
load, with 1.3 mm light baffles inside and 6.2 mm between the LEDs and the
skin. The USB-C socket and slide switch sit on the bottom front edge, and an
optional triangular stand holds the cube on one corner. One generator builds
two sizes:

- `65x65/`: a 90 mm cube for rigid 65 × 66 mm panels;
- `80x80/`: a 104 mm cube for flexible 80 × 80 mm panels.

`.github/workflows/pages.yml` publishes `case/` to GitHub Pages, with 3D
viewers at <https://psytraxx.github.io/gravity-cube-espidf/>.

## Code layout

| Path | |
|---|---|
| `main/main.c` | Main loop on core 0, LED task on core 1 |
| `main/ota.c` | Wi-Fi, mDNS and the update server on core 1; keeps or rolls back a new image |
| `main/link.c` | ESP-NOW link to other cubes: broadcasts double taps and knocks, and carries the fluid between two cubes |
| `main/listen.c` | Listens to the microphone on core 1 for the sound preset |
| `main/inmp441.c` | INMP441 over I2S |
| `main/telemetry.c` | The last frames' records for `/telemetry` |
| `main/bmi160.c` | BMI160 over SPI: setup, FIFO reads, double taps |
| `main/ws2812.c` | WS2812 chain through the `espressif/led_strip` component (RMT) |
| `main/core/` | Everything that needs no hardware: fluid, colours, frames, the panel map and the fluid's picture on it, assembly pattern, motion filter, IMU sample decoding and batching, cube link messages, knocks, the portal between two cubes, presets, beat detection and the sound palette |
| `tools/flash.sh` | Updates a cube over Wi-Fi and waits until it keeps the new firmware |
| `tools/telemetry.py` | Records the telemetry of several cubes |
| `test/host/` | Unity tests for `main/core`, run on the host |
| `case/` | Enclosure: generator, STLs and 3D viewers |

## Tests

The core has host tests (plain CMake and Unity, no ESP-IDF):

```bash
cmake -S test/host -B build-host && cmake --build build-host
ctest --test-dir build-host --output-on-failure
```

CI runs them and builds the firmware on every push.
