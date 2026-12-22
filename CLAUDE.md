# gravity-cube-espidf

ESP-IDF 6.1 firmware in C for an 8x8x8 WS2812 LED cube on an ESP32-S3
(ESP32-S3 SuperMini) with a BMI160 IMU. README.md describes the
hardware, wiring and design.

## Layout

- `main/core/` holds everything that needs no hardware (fluid, colours,
  frames, panel map and the fluid's picture on it, motion filter, IMU
  decoding and batching, beat detection). It must not include
  ESP-IDF or `sdkconfig.h` headers, so it builds on the host.
- `main/*.c` are the ESP-IDF parts: main loop, BMI160, INMP441 and WS2812
  drivers. Pins and options come from `main/Kconfig.projbuild`.
- `test/host/` has Unity tests for `main/core`; every `test_*.c` there is
  one test binary.

## Before committing

```bash
cmake -S test/host -B build-host && cmake --build build-host
ctest --test-dir build-host --output-on-failure
idf.py build
```

Host tests build with `-Wall -Wextra -Werror`; keep the firmware build
free of warnings too.

## House style

- Physics constants are per step, at the step period in menuconfig.
- Mermaid for diagrams, not ASCII art.
