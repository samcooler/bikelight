// The pretty part. Pure math, no hardware dependencies.
#pragma once
#include <stdint.h>

struct RGBf { float r, g, b; };

namespace render {

const int MAX_LEDS = 400;

struct Info {
    const char* palette;
    const char* nextPalette;
    const char* map;
    const char* nextMap;
    float blend;     // 0..1 crossfade progress between looks
    float sparkle;   // 0..1 current sparkle intensity
    int stars;       // shooting stars alive
};

void begin(int numLeds, uint32_t seed);
void setGeometry(float offsetTurns, bool reversed);

// Render one frame. upTurns: board-frame angle of world "up", in turns.
// marker: draw a white blip at the top of the wheel (for calibration).
void frame(float dt, float upTurns, bool marker, RGBf* out);

// World angle (turns clockwise-or-not from up) of LED i for the last frame.
float worldAngle(int i, float upTurns);

RGBf sample(float u);   // current palette, for the onboard matrix
void nextLook();        // jump to a new look now
Info info();

}  // namespace render
