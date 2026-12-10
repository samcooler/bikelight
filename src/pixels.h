// Float frame -> 8-bit WS2812 bytes, with power limiting. Pure math, no hardware.
#pragma once
#include <stdint.h>
#include "render.h"

// px: linear-light colors (0..1, may overshoot). Writes 3 bytes per LED in
// wire order. Scales everything down if the estimated draw would exceed
// maxMilliamps.
inline void pixelsEncode(const RGBf* px, int n, float master, float maxMilliamps,
                         bool grb, uint8_t* out, float* milliampsOut) {
    auto clip = [](float v) { return v < 0 ? 0.0f : (v > 1 ? 1.0f : v); };

    float sum = 0;
    for (int i = 0; i < n; i++)
        sum += clip(px[i].r * master) + clip(px[i].g * master) + clip(px[i].b * master);
    const float idle = n * 1.0f;        // ~1 mA per LED just for being powered
    float mA = sum * 20.0f + idle;      // ~20 mA per fully lit channel
    if (mA > maxMilliamps) {
        float k = maxMilliamps > idle ? (maxMilliamps - idle) / (sum * 20.0f) : 0.0f;
        master *= k;
        mA = sum * k * 20.0f + idle;
    }
    if (milliampsOut) *milliampsOut = mA;

    for (int i = 0; i < n; i++) {
        uint8_t r = (uint8_t)(clip(px[i].r * master) * 255.0f + 0.5f);
        uint8_t g = (uint8_t)(clip(px[i].g * master) * 255.0f + 0.5f);
        uint8_t b = (uint8_t)(clip(px[i].b * master) * 255.0f + 0.5f);
        *out++ = grb ? g : r;
        *out++ = grb ? r : g;
        *out++ = b;
    }
}
