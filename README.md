# bikelight

A rotation-stabilized light for a 700c front wheel: a Waveshare ESP32-S3-Matrix
on the spokes, a WS2812-style (3-wire) strip around the inside of the rim,
chained after the board's own 8x8 matrix.

Gradients hold still in space while the wheel spins through them. Looks
crossfade every 25-45 s between six saturated palettes (sunset, ocean, aurora,
candy, citrus, rainbow) and four layouts (horizon, tide, orbit, duo). Now
and then a sparkler lights up one patch of the wheel with sharp sparks in bold colors and white,
and a short shooting star in a pure saturated color laps the rim.

## Wiring

| Strip | Connect to |
|-------|------------|
| 5V    | battery / power bank 5 V, directly (not through the board) |
| GND   | battery GND **and** board GND |
| DIN   | the board's `DOUT` pad (output of the last matrix LED) |

Power the board from the same 5 V (USB-C, or the header's 5V pin). A 470-1000 µF
capacitor across the strip's power pads is a good idea. If red and green are
swapped on the strip, set `STRIP_GRB` to 0 in `src/config.h`.

## Mounting

- Board **flat in the plane of the wheel** (its face looking along the axle),
  anywhere on the spokes. Closer to the hub is better: under about 8 cm from
  the axle keeps the accelerometer in range up to roughly 50 km/h.
- Strip on the inside of the rim, facing the hub. Set `NUM_LEDS` in
  `src/config.h` to what actually fits (about 112 at 60 LEDs/m).

## Build and flash

    ~/.platformio/penv/bin/pio run -t upload
    ~/.platformio/penv/bin/pio device monitor

If the port doesn't show up, hold BOOT, tap RESET, release BOOT, then upload.

## First power-on: line it up

For 2 minutes after power-on the board hosts an open WiFi network called
`bikelight`. Join it and open <http://192.168.4.1>. The network stays up while
you are connected (10 minutes at most), then WiFi turns off for good.

While the page is up, the strip shows a white blip that should sit at the top
of the wheel:

1. Tap the nudge buttons until the blip is at the top.
2. Turn the wheel by hand. If the blip runs away instead of staying on top,
   tap "flip strip direction" and nudge again.

Both settings are saved to flash. The page also shows live IMU readings, wheel
rpm, frame rate, estimated strip current, the current look, and a preview.

The onboard 8x8 matrix is a live view of the motion sensing whenever the light
is awake. Its color swirl is locked to gravity, so it holds still in space while
the board turns, and a white dot acts as a bubble level: it sits toward the
edge that is up and slides to the centre when the board lies flat. Brightness
and orientation are `MATRIX_LEVEL`, `MATRIX_QUARTER_TURNS` and `MATRIX_FLIP` in
`src/config.h`.

## Power

- `BRIGHTNESS` 0.4 is estimated at about 0.75 A average on 112 LEDs while
  rolling; `MAX_MILLIAMPS` is a hard cap that scales the whole frame down if
  needed.
- Brightness halves when the wheel is not turning.
- After 3 minutes with no motion the strip goes dark and the CPU light-sleeps,
  checking the accelerometer four times a second. Moving the bike wakes it.
- A dark strip still draws about 1 mA per LED, so unplug for storage.
  Some power banks switch off at that low a load; if yours does, unplug and
  replug to restart.
- It does not sleep while plugged into a computer, so it stays flashable.

## Limits

- The 3-wire protocol caps the frame rate at about 135 per second with 112
  LEDs (the 64 matrix LEDs sit in front of the strip and cost time even when
  dark). At 30 km/h the wheel turns about 11 degrees per frame, so stabilized
  edges are soft rather than crisp at speed.
- Above about 43 km/h the gyro tops out. The light keeps working but the
  stabilized patterns can slip by some tens of degrees, especially when braking
  hard from that speed.
- With the bike lying flat on the ground there is no gravity in the wheel
  plane, so patterns drift slowly.

## Files

- `src/config.h` - everything tunable
- `src/render.cpp` - palettes, looks, sparkles, shooting stars
- `src/orient.h` - gyro + gravity wheel-angle filter
- `src/pixels.h` - 8-bit conversion and power limiting
- `src/imu.h` - QMI8658 driver
- `src/main.cpp` - main loop, debug AP, sleep
