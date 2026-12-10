// Everything you might want to tune lives here.
#pragma once

// ---- LED strip (WS2812 / SK6812 style, 3-wire) ----
// Chained after the onboard 8x8 matrix: strip DIN goes to the board's DOUT pad.
// Inside of a 700c rim is ~1.87 m around: ~112 LEDs at 60/m, ~268 at 144/m.
// Every LED costs 30 us per frame (the 64 matrix LEDs too): 112 on the strip
// runs at ~135 frames/s (measured); expect roughly half that for 268.
#define NUM_LEDS            112
#define STRIP_GRB           1         // 1 for WS2812B (GRB); 0 if red and green are swapped

// Where LED 0 sits and which way the strip runs. These are only defaults:
// both can be adjusted live from the debug web page and are saved to flash.
#define STRIP_OFFSET_TURNS  0.0f
#define STRIP_REVERSED      false

// ---- Brightness & power ----
#define BRIGHTNESS          0.40f     // master, 0..1 (0.4 is ~0.75 A on 112 LEDs)
#define IDLE_BRIGHTNESS     0.50f     // extra dimming while the wheel is not turning
#define MAX_MILLIAMPS       1500.0f   // hard power budget for the strip
#define SLEEP_AFTER_S       180.0f    // lights out after this long without motion
#define SLEEP_POLL_MS       250       // how often we peek at the IMU while asleep
#define CPU_MHZ             240       // the LEDs dwarf the CPU's draw; speed buys frame rate

// ---- Motion sensing ----
// Board must be mounted flat in the plane of the wheel (its Z axis parallel
// to the axle). Flip GYRO_SIGN only if the debug page shows "up" spinning
// with the wheel instead of staying put (it shouldn't be needed).
#define GYRO_SIGN           1.0f

// ---- Debug WiFi access point ----
#define AP_SSID             "bikelight"
#define AP_WINDOW_MS        120000    // AP lives this long after power-on...
#define AP_MAX_MS           600000    // ...or until you disconnect, up to this

// ---- Onboard hardware (fixed by the Waveshare ESP32-S3-Matrix) ----
#define PIN_MATRIX          14        // data for the matrix and, through DOUT, the strip
#define MATRIX_LEDS         64
#define MATRIX_LEVEL        10.0f     // 0..255 brightness of the 8x8; 0 = off. Keep low: heat.
// How the matrix grid sits relative to the motion sensor's axes. If the white
// "up" dot shows on the wrong edge, step QUARTER_TURNS (0..3); if it moves the
// wrong way round when you turn the board, toggle FLIP.
#define MATRIX_QUARTER_TURNS 1
#define MATRIX_FLIP         0
#define PIN_IMU_SDA         11
#define PIN_IMU_SCL         12
#define TIRE_CIRCUMFERENCE_M 2.14f    // only used for the km/h readout
