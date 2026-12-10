// Bike wheel light for the Waveshare ESP32-S3-Matrix + a WS2812 strip in the rim,
// chained after the onboard 8x8 matrix on the same data line.
#include <Arduino.h>
#include <Adafruit_NeoPixel.h>
#include <Preferences.h>
#include <WebServer.h>
#include <WiFi.h>
#include <esp_sleep.h>

#include "config.h"
#include "imu.h"
#include "orient.h"
#include "pixels.h"
#include "render.h"
#include "webpage.h"

static Imu imu;
static Orientation orient;
// One chain: 64 matrix LEDs (RGB order), then the strip. Bytes are written raw.
static Adafruit_NeoPixel chain(MATRIX_LEDS + NUM_LEDS, PIN_MATRIX, NEO_RGB + NEO_KHZ800);
// Data takes 30 us per LED and everything latches at the end of the frame.
static const float TX_SECONDS = (MATRIX_LEDS + NUM_LEDS) * 30e-6f;
static WebServer server(80);
static Preferences prefs;

static RGBf leds[NUM_LEDS];

static float stripOffset = STRIP_OFFSET_TURNS;
static bool stripReversed = STRIP_REVERSED;

static bool apActive = false;
static ImuSample lastSample = {};
static float upTurns = 0;        // where "up" is, as used for the current frame
static float speedSmooth = 0;    // rad/s, smoothed |wheel rate|
static float fade = 0;           // 0..1 global fade (power-on, sleep, wake)
static float idleSeconds = 0;
static float accRef[3] = {0, 0, 0}, accLp[3] = {0, 0, 0};
static float fps = 0, milliamps = 0, masterNow = 0;
static uint32_t imuErrors = 0;
static float renderUs = 0;

// ---------------------------------------------------------------- strip
static void stripShow(float master) {
    pixelsEncode(leds, NUM_LEDS, master, MAX_MILLIAMPS, STRIP_GRB,
                 chain.getPixels() + 3 * MATRIX_LEDS, &milliamps);
    chain.show();   // blocks until the frame is on the wire
}

static void stripBlank() {
    for (auto& c : leds) c = {0, 0, 0};
    stripShow(0);
}

// ---------------------------------------------------------------- web debug
static void handleJson() {
    render::Info inf = render::info();
    String j;
    j.reserve(900 + NUM_LEDS * 6);
    char b[720];
    const float RAD2DEG = 57.29578f;
    float rpm = orient.rate * 60.0f / 6.2831853f;
    uint32_t ms = millis();
    char ap[48];
    if (ms < AP_WINDOW_MS) snprintf(ap, sizeof ap, "closing in %lu s", (unsigned long)((AP_WINDOW_MS - ms) / 1000 + 1));
    else snprintf(ap, sizeof ap, "open while you stay connected");
    char look[80];
    if (inf.blend > 0)
        snprintf(look, sizeof look, "%s %s > %s %s (%d%%)", inf.palette, inf.map, inf.nextPalette, inf.nextMap, (int)(inf.blend * 100));
    else
        snprintf(look, sizeof look, "%s %s", inf.palette, inf.map);
    snprintf(b, sizeof b,
             "{\"st\":\"%s\",\"ap\":\"%s\",\"imu\":\"%s\",\"acc\":\"%.2f / %.2f / %.2f\",\"dps\":\"%.1f\","
             "\"rpm\":\"%.1f\",\"kmh\":\"%.1f\",\"up\":\"%.0f\",\"lock\":\"%s\",\"bias\":\"%.2f\",\"rcm\":\"%.1f\","
             "\"fps\":\"%.0f\",\"ma\":\"%.0f\",\"bri\":\"%.2f\",\"look\":\"%s\",\"spk\":\"%.2f\",\"stars\":\"%d\","
             "\"geo\":\"%.4f / %s\",\"t\":\"%lu\",\"w0\":%.4f,\"dir\":%d,\"leds\":\"",
             speedSmooth > 1.0f ? "rolling" : "still", ap,
             imu.ok ? (imu.addr == 0x6B ? "ok (0x6B)" : "ok (0x6A)") : "NOT FOUND",
             lastSample.ax, lastSample.ay, lastSample.az, lastSample.gz * RAD2DEG,
             fabsf(rpm), fabsf(rpm) * TIRE_CIRCUMFERENCE_M * 0.06f, orient.up * RAD2DEG,
             orient.gravityOk ? "yes" : "no", orient.bias * RAD2DEG, orient.mountRadiusM() * 100.0f,
             fps, milliamps, masterNow, look, inf.sparkle, inf.stars,
             stripOffset, stripReversed ? "yes" : "no", (unsigned long)(ms / 1000),
             render::worldAngle(0, upTurns), stripReversed ? -1 : 1);
    j = b;
    for (int i = 0; i < NUM_LEDS; i++) {
        auto ch = [](float v) { v = v < 0 ? 0 : (v > 1 ? 1 : v); return (int)(sqrtf(v) * 255.0f); };
        char h[8];
        snprintf(h, sizeof h, "%02x%02x%02x", ch(leds[i].r), ch(leds[i].g), ch(leds[i].b));
        j += h;
    }
    j += "\"}";
    server.send(200, "application/json", j);
}

static void handleSet() {
    if (server.hasArg("d")) {
        stripOffset += server.arg("d").toFloat();
        stripOffset -= floorf(stripOffset);
        prefs.putFloat("off", stripOffset);
    }
    if (server.hasArg("rev")) {
        stripReversed = !stripReversed;
        prefs.putBool("rev", stripReversed);
    }
    if (server.hasArg("next")) render::nextLook();
    render::setGeometry(stripOffset, stripReversed);
    server.send(200, "text/plain", "ok");
}

static void apStart() {
    WiFi.mode(WIFI_AP);
    bool up = WiFi.softAP(AP_SSID);
    Serial.printf("softAP %s  ip %s  mac %s  ch %d\n", up ? "ok" : "FAILED", WiFi.softAPIP().toString().c_str(),
                  WiFi.softAPmacAddress().c_str(), WiFi.channel());
    server.on("/", []() { server.send_P(200, "text/html", WEBPAGE); });
    server.on("/j", handleJson);
    server.on("/set", handleSet);
    server.onNotFound([]() { server.sendHeader("Location", "/"); server.send(302, "text/plain", ""); });
    server.begin();
    apActive = true;
}

static void apStop() {
    server.stop();
    WiFi.softAPdisconnect(true);
    WiFi.mode(WIFI_OFF);
    apActive = false;
    Serial.println("AP off");
}

// Onboard 8x8: a live view of what the motion sensing believes.
//  - The color swirl is locked to gravity, so it stays put in space while the
//    board turns under it.
//  - A white dot is a bubble level: it sits toward whichever edge is "up", and
//    slides to the centre as the board is laid flat.
// Kept dim: the matrix gets hot if driven hard.
static void matrixDraw(float level) {
    const float up = orient.up;
    // How much of gravity lies in the board's plane (1 = board upright).
    float mag = speedSmooth > 1.0f ? 1.0f : sqrtf(accLp[0] * accLp[0] + accLp[1] * accLp[1]);
    if (mag > 1.0f) mag = 1.0f;
    const float dotX = 3.2f * mag * cosf(up), dotY = 3.2f * mag * sinf(up);

    for (int y = 0; y < 8; y++) {
        for (int x = 0; x < 8; x++) {
            // pixel -> board X/Y axes
            float bx = x - 3.5f, by = y - 3.5f;
            if (MATRIX_FLIP) bx = -bx;
            for (int q = 0; q < MATRIX_QUARTER_TURNS; q++) { float t = bx; bx = -by; by = t; }

            RGBf c = render::sample((atan2f(by, bx) - up) / 6.2831853f + sqrtf(bx * bx + by * by) * 0.06f);
            float d2 = (bx - dotX) * (bx - dotX) + (by - dotY) * (by - dotY);
            float dot = d2 < 1.6f ? (1.0f - d2 / 1.6f) * 3.0f : 0.0f;
            auto q8 = [level](float v) { v = v * level + 0.5f; return (uint8_t)(v > 255 ? 255 : v); };
            chain.setPixelColor(y * 8 + x, q8(c.r + dot), q8(c.g + dot), q8(c.b + dot));
        }
    }
}

// ---------------------------------------------------------------- sleep
// Strip dark, CPU in light sleep, waking a few times a second to see whether
// the bike has been touched.
static void sleepUntilMotion() {
    chain.clear();
    stripBlank();
    Serial.println("sleeping");
    Serial.flush();
    ImuSample ref = {};
    bool haveRef = false;
    for (;;) {
        esp_sleep_enable_timer_wakeup((uint64_t)SLEEP_POLL_MS * 1000ULL);
        esp_light_sleep_start();
        ImuSample s;
        if (!imu.read(s)) break;
        if (!haveRef) { ref = s; haveRef = true; continue; }
        float d = fabsf(s.ax - ref.ax) + fabsf(s.ay - ref.ay) + fabsf(s.az - ref.az);
        if (d > 0.10f) break;
    }
    orient.inited = false;                 // re-acquire gravity instantly
    idleSeconds = SLEEP_AFTER_S - 20.0f;   // a bump only buys 20 s of light
}

// ---------------------------------------------------------------- main
void setup() {
    setCpuFrequencyMhz(CPU_MHZ);
    Serial.begin(115200);
#if ARDUINO_USB_CDC_ON_BOOT
    Serial.setTxTimeoutMs(0);   // never stall the light because nobody is listening
#endif

    chain.begin();
    chain.clear();
    stripBlank();

    prefs.begin("bikelight", false);
    stripOffset = prefs.getFloat("off", STRIP_OFFSET_TURNS);
    stripReversed = prefs.getBool("rev", STRIP_REVERSED);

    render::begin(NUM_LEDS, esp_random());
    render::setGeometry(stripOffset, stripReversed);

    if (!imu.begin(PIN_IMU_SDA, PIN_IMU_SCL)) Serial.println("IMU not found - running unstabilized");

    apStart();
    Serial.printf("bikelight up: %d LEDs, AP \"%s\" at http://192.168.4.1\n", NUM_LEDS, AP_SSID);
}

void loop() {
    static uint32_t lastUs = micros();
    static uint32_t statMs = 0, frames = 0, matrixMs = 0, imuRetryMs = 0;

    uint32_t nowUs = micros();
    float dt = (nowUs - lastUs) * 1e-6f;
    lastUs = nowUs;
    if (dt > 0.05f) dt = 0.05f;
    if (dt < 1e-4f) dt = 1e-4f;
    uint32_t ms = millis();

    // --- sense
    ImuSample s;
    if (imu.ok && imu.read(s)) {
        lastSample = s;
        orient.update(s.ax, s.ay, s.gz * GYRO_SIGN, dt, !s.accelClipped, s.gyroClipped);

        float k = dt * 5.0f, moved = 0;
        const float a[3] = {s.ax, s.ay, s.az};
        for (int i = 0; i < 3; i++) {
            accLp[i] += (a[i] - accLp[i]) * k;
            moved += fabsf(accLp[i] - accRef[i]);
        }
        if (moved > 0.08f) {
            for (int i = 0; i < 3; i++) accRef[i] = accLp[i];
            idleSeconds = 0;
        }
        if (fabsf(orient.rate) > 0.5f) idleSeconds = 0;
        idleSeconds += dt;
    } else {
        // No IMU: keep shining, just not stabilized. Retry now and then.
        orient.rate = 0;
        idleSeconds = 0;
        imuErrors++;
        if (ms - imuRetryMs > 2000) { imuRetryMs = ms; imu.init(); }
    }
    speedSmooth += (fabsf(orient.rate) - speedSmooth) * (dt * 3.0f);

    // --- draw
    // Aim at where the wheel will be in the middle of the time this frame is lit.
    upTurns = (orient.up + orient.rate * (TX_SECONDS + 0.5f * dt)) / 6.2831853f;
    uint32_t r0 = micros();
    render::frame(dt, upTurns, apActive, leds);
    renderUs += (micros() - r0 - renderUs) * 0.05f;

    // Never sleep while a computer is on the USB port: sleeping drops the
    // serial connection and makes reflashing awkward. A power bank doesn't count.
    bool usbHost = false;
#if ARDUINO_USB_CDC_ON_BOOT
    usbHost = Serial.isPlugged();
#endif
    bool wantSleep = !apActive && !usbHost && idleSeconds > SLEEP_AFTER_S;
    fade += (wantSleep ? -dt / 2.0f : dt / 1.5f);
    fade = constrain(fade, 0.0f, 1.0f);

    float rolling = constrain((speedSmooth - 0.5f) / 2.5f, 0.0f, 1.0f);
    masterNow = BRIGHTNESS * (IDLE_BRIGHTNESS + (1.0f - IDLE_BRIGHTNESS) * rolling) * fade * fade;
    stripShow(masterNow);

    // --- housekeeping
    if (ms - matrixMs >= 15) { matrixMs = ms; matrixDraw(MATRIX_LEVEL * fade * fade); }
    if (apActive) {
        server.handleClient();
        if ((ms > AP_WINDOW_MS && WiFi.softAPgetStationNum() == 0) || ms > AP_MAX_MS) apStop();
    }

    frames++;
    if (ms - statMs >= 1000) {
        fps = frames * 1000.0f / (ms - statMs);
        frames = 0;
        statMs = ms;
        Serial.printf("fps %.0f  render %.0fus  imu %s  acc %.2f %.2f %.2f  rpm %.0f  up %.0f  %.0f mA  idle %.0fs  %s\n", fps, renderUs,
                      imu.ok ? "ok" : "MISSING", lastSample.ax, lastSample.ay, lastSample.az,
                      orient.rate * 9.549f, orient.up * 57.3f, milliamps, idleSeconds, apActive ? "AP on" : "AP off");
    }

    if (wantSleep && fade <= 0) {
        sleepUntilMotion();
        lastUs = micros();
    }

}
