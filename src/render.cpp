#include "render.h"
#include <math.h>

namespace render {

static const float TAU = 6.2831853f;

// ---------- small helpers ----------
static uint32_t rngState = 0x1234567;
static uint32_t rnd() {
    rngState ^= rngState << 13; rngState ^= rngState >> 17; rngState ^= rngState << 5;
    return rngState;
}
static float rndf() { return (rnd() >> 8) * (1.0f / 16777216.0f); }
static float rndRange(float a, float b) { return a + (b - a) * rndf(); }
// floorf/cosf are slow library calls on the ESP32; these are plenty accurate.
static inline float frac(float x) {
    x -= (float)(int)x;
    return x < 0 ? x + 1.0f : x;
}
static float cosTab[257];
static inline float cosTurns(float t) {   // cos(2*pi*t)
    float x = frac(t) * 256.0f;
    int i = (int)x;
    return cosTab[i] + (cosTab[i + 1] - cosTab[i]) * (x - i);
}
static float clamp01(float x) { return x < 0 ? 0 : (x > 1 ? 1 : x); }
static float smooth(float x) { x = clamp01(x); return x * x * (3 - 2 * x); }

// ---------- palettes ----------
// Each palette is a walk through fully saturated hues (in turns: 0 red,
// 0.17 yellow, 0.33 green, 0.5 cyan, 0.67 blue, 0.83 magenta). The lookup
// table goes there and back again, so it is seamless at any offset.
struct PalDef { const char* name; int n; float hue[5]; };
static const PalDef PALS[] = {
    {"sunset",  5, {0.80f, 0.92f, 1.00f, 1.07f, 1.13f}},
    {"ocean",   4, {0.46f, 0.55f, 0.64f, 0.74f}},
    {"aurora",  5, {0.28f, 0.36f, 0.46f, 0.58f, 0.78f}},
    {"candy",   4, {0.52f, 0.76f, 0.88f, 0.97f}},
    {"citrus",  4, {0.01f, 0.09f, 0.17f, 0.31f}},
    {"rainbow", 2, {0.00f, 1.00f}},
};
static const int NPAL = sizeof(PALS) / sizeof(PALS[0]);
static const int LUT = 256;
static RGBf lut[NPAL][LUT];

static RGBf hueColor(float h) {
    h = frac(h) * 6.0f;
    RGBf c = {clamp01(fabsf(h - 3) - 1), clamp01(2 - fabsf(h - 2)), clamp01(2 - fabsf(h - 4))};
    // gamma: the hue wheel as a screen would show it, in linear light
    c.r = powf(c.r, 2.2f); c.g = powf(c.g, 2.2f); c.b = powf(c.b, 2.2f);
    return c;
}

static void buildPalettes() {
    for (int k = 0; k <= 256; k++) cosTab[k] = cosf(TAU * k / 256.0f);
    for (int p = 0; p < NPAL; p++) {
        for (int k = 0; k < LUT; k++) {
            float x = k / (float)LUT;
            float tri = x < 0.5f ? x * 2 : 2 - x * 2;          // 0 -> 1 -> 0
            tri = smooth(tri);                                 // linger at the end colors
            float pos = tri * (PALS[p].n - 1);
            int i = (int)pos;
            if (i > PALS[p].n - 2) i = PALS[p].n - 2;
            float f = pos - i;
            lut[p][k] = hueColor(PALS[p].hue[i] + (PALS[p].hue[i + 1] - PALS[p].hue[i]) * f);
        }
    }
}

static RGBf pal(int p, float u) {
    float x = frac(u) * LUT;
    int i = (int)x;
    float f = x - i;
    const RGBf& a = lut[p][i & (LUT - 1)];
    const RGBf& b = lut[p][(i + 1) & (LUT - 1)];
    return {a.r + (b.r - a.r) * f, a.g + (b.g - a.g) * f, a.b + (b.b - a.b) * f};
}

// ---------- looks: a palette + a way of laying it on the wheel ----------
enum Map { HORIZON, TIDE, ORBIT, DUO, NMAP };
static const char* MAP_NAMES[NMAP] = {"horizon", "tide", "orbit", "duo"};
struct Look { int pal; int map; };

static float phaseSlow = 0;   // palette drift
static float phaseSpin = 0;   // slow rotation in the world frame

// w: angle around the wheel in turns, 0 = top, stabilized against rotation.
static RGBf lookColor(const Look& L, float w) {
    switch (L.map) {
        default:
        case HORIZON: {  // top-to-bottom gradient, colors slowly flowing through
            float u = 0.5f - 0.5f * cosTurns(w);
            return pal(L.pal, 0.5f * u + phaseSlow);
        }
        case TIDE: {     // gradient whose axis slowly swings around
            float u = 0.5f - 0.5f * cosTurns(w - phaseSpin);
            return pal(L.pal, 0.5f * u);
        }
        case ORBIT:      // whole palette around the rim, drifting
            return pal(L.pal, w + phaseSpin);
        case DUO: {      // two bold halves with a soft seam, slowly turning
            float s = cosTurns(w - phaseSpin);
            return pal(L.pal, phaseSlow + 0.5f * smooth(s + 0.5f));
        }
    }
}

// ---------- state ----------
static int N = 0;
static float phi[MAX_LEDS];      // board-frame angle of each LED, turns
static float spark[MAX_LEDS];    // brightness of each LED's spark, decaying fast
static RGBf sparkCol[MAX_LEDS]; // and its color
static float geomOffset = 0, geomDir = 1;

static Look cur = {0, HORIZON}, nxt = {0, HORIZON};
static float blend = 0;          // 0 = showing cur; >0 = fading to nxt
static float holdLeft = 30;

static const float BASE_LEVEL = 0.55f;   // gradients leave headroom so sparkles pop
static const float BLEND_SECONDS = 7.0f;

// A sparkler: a patch of the wheel (fixed in space, drifting a little) that
// spits sharp sparks for a few seconds, like a sparkler: bold pure colors
// with some white-hot ones mixed in.
static float sparkleWait = 5, sparkleAge = 0, sparkleDur = 0;
static float sparkleLevel = 0;
static float sparklerPos = 0, sparklerVel = 0, sparklerWidth = 0.05f;   // turns

struct Star { bool on; float pos, vel, age, dur, tail; RGBf tint; };
static const int NSTAR = 3;
static Star stars[NSTAR];
static float starWait = 10;
static int starBurst = 0;

static void pickNext() {
    nxt.pal = (cur.pal + 1 + (int)(rnd() % (NPAL - 1))) % NPAL;
    nxt.map = (cur.map + 1 + (int)(rnd() % (NMAP - 1))) % NMAP;
    blend = 1e-6f;
}

void begin(int numLeds, uint32_t seed) {
    N = numLeds > MAX_LEDS ? MAX_LEDS : numLeds;
    rngState = seed ? seed : 1;
    buildPalettes();
    for (int i = 0; i < N; i++) spark[i] = 0;
    for (auto& s : stars) s.on = false;
    cur.pal = rnd() % NPAL;
    cur.map = HORIZON;
    holdLeft = rndRange(20, 30);
    setGeometry(0, false);
}

void setGeometry(float offsetTurns, bool reversed) {
    geomOffset = offsetTurns;
    geomDir = reversed ? -1.0f : 1.0f;
    for (int i = 0; i < N; i++)
        phi[i] = offsetTurns + (reversed ? -1.0f : 1.0f) * i / (float)N;
}

float worldAngle(int i, float upTurns) { return frac(phi[i] - upTurns); }

RGBf sample(float u) { return pal(cur.pal, u); }

void nextLook() {
    if (blend > 0) { cur = nxt; blend = 0; }
    pickNext();
}

Info info() {
    int alive = 0;
    for (auto& s : stars) alive += s.on;
    return {PALS[cur.pal].name, PALS[nxt.pal].name, MAP_NAMES[cur.map], MAP_NAMES[nxt.map],
            blend, sparkleLevel, alive};
}

static void spawnStar() {
    for (auto& s : stars) {
        if (s.on) continue;
        s.on = true;
        s.pos = rndf();
        s.vel = rndRange(0.6f, 1.3f) * ((rnd() & 1) ? 1.0f : -1.0f);
        s.age = 0;
        s.dur = rndRange(0.8f, 1.4f);
        s.tail = rndRange(0.05f, 0.10f);
        s.tint = hueColor(rndf());   // any fully saturated hue, never white
        return;
    }
}

static void animate(float dt, float upTurns) {
    phaseSlow = frac(phaseSlow + dt * 0.030f);
    phaseSpin = frac(phaseSpin + dt * 0.065f);

    // look changes
    if (blend > 0) {
        blend += dt / BLEND_SECONDS;
        if (blend >= 1) { cur = nxt; blend = 0; holdLeft = rndRange(25, 45); }
    } else if ((holdLeft -= dt) <= 0) {
        pickNext();
    }

    // sparkler episodes: quiet most of the time, then a few seconds of fizz
    if (sparkleDur > 0) {
        sparkleAge += dt;
        // quick to light, burns steadily, sputters out
        sparkleLevel = smooth(sparkleAge / 0.3f) * smooth((sparkleDur - sparkleAge) / 0.8f);
        sparklerPos = frac(sparklerPos + sparklerVel * dt);
        if (sparkleAge >= sparkleDur) { sparkleDur = 0; sparkleLevel = 0; sparkleWait = rndRange(8, 22); }
    } else if ((sparkleWait -= dt) <= 0) {
        sparkleAge = 0;
        sparkleDur = rndRange(3, 7);
        sparklerPos = rndf();
        sparklerVel = rndRange(-0.06f, 0.06f);
        sparklerWidth = rndRange(0.03f, 0.07f);
    }
    float decay = expf(-dt / 0.06f);
    for (int i = 0; i < N; i++) spark[i] *= decay;
    float expected = sparkleLevel * 140.0f * dt;      // sparks per second at full burn
    int births = (int)(expected + rndf());
    for (int k = 0; k < births; k++) {
        // bunched around the sparkler's centre, a few flung wider
        float g = (rndf() + rndf() + rndf() - 1.5f) * 2.0f;
        float w = sparklerPos + g * sparklerWidth;                      // world angle
        int i = (int)(frac((w + upTurns - geomOffset) * geomDir) * N);  // -> LED on the strip
        if (i >= N) i = N - 1;
        float b = rndRange(0.35f, 1.0f);
        if (b > spark[i]) {
            spark[i] = b;
            // mostly bold pure hues, with some white-hot ones mixed in
            sparkCol[i] = rndf() < 0.3f ? RGBf{1, 1, 1} : hueColor(rndf());
        }
    }

    // shooting stars: singles, sometimes a little shower
    for (auto& s : stars) {
        if (!s.on) continue;
        s.age += dt;
        s.pos = frac(s.pos + s.vel * dt);
        if (s.age >= s.dur) s.on = false;
    }
    if ((starWait -= dt) <= 0) {
        spawnStar();
        if (starBurst > 0) { starBurst--; starWait = rndRange(0.25f, 0.6f); }
        else {
            starWait = rndRange(12, 35);
            if (rndf() < 0.15f) { starBurst = 1; starWait = rndRange(0.3f, 0.7f); }
        }
    }
}

void frame(float dt, float upTurns, bool marker, RGBf* out) {
    animate(dt, upTurns);
    const float mix = smooth(blend);
    const float aa = 1.3f / N;   // one-LED soft edge

    for (int i = 0; i < N; i++) {
        const float w = frac(phi[i] - upTurns);

        RGBf c = lookColor(cur, w);
        if (blend > 0) {
            RGBf d = lookColor(nxt, w);
            c.r += (d.r - c.r) * mix; c.g += (d.g - c.g) * mix; c.b += (d.b - c.b) * mix;
        }
        c.r *= BASE_LEVEL; c.g *= BASE_LEVEL; c.b *= BASE_LEVEL;

        // Sparks: instant, vivid, gone in a blink. They replace the color
        // underneath so a pure hue stays pure.
        if (spark[i] > 0.02f) {
            float k = spark[i] * spark[i] * 1.6f;
            if (k > 1) k = 1;
            c.r += (sparkCol[i].r - c.r) * k;
            c.g += (sparkCol[i].g - c.g) * k;
            c.b += (sparkCol[i].b - c.b) * k;
        }

        for (const auto& s : stars) {
            if (!s.on) continue;
            float env = smooth(s.age / 0.2f) * smooth((s.dur - s.age) / (0.4f * s.dur));
            float d = frac((s.pos - w) * (s.vel > 0 ? 1.0f : -1.0f));   // distance behind the head
            float I = 0;
            if (d < s.tail) { float x = 1 - d / s.tail; I = x * x * env; }
            else if (1 - d < aa) I = (1 - (1 - d) / aa) * env;          // soft leading edge
            // Replace rather than add, so the star keeps its own pure color.
            c.r += (s.tint.r - c.r) * I;
            c.g += (s.tint.g - c.g) * I;
            c.b += (s.tint.b - c.b) * I;
        }

        if (marker) {
            float d = w < 0.5f ? w : 1 - w;
            if (d < 1.5f / N) { c.r = c.g = c.b = 1.5f; }
        }
        out[i] = c;
    }
}

}  // namespace render
