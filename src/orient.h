// Wheel orientation estimator. Pure math, no hardware dependencies.
//
// The board spins with the wheel, flat in the wheel plane. We track `up`:
// the direction of world "up" as seen in the board's own X/Y frame.
//
//  - The gyro Z rate is integrated for a smooth, fast angle.
//  - Gravity (accelerometer X/Y) slowly pulls the angle back to truth and
//    learns the gyro's bias (a PI loop).
//  - Above ~43 km/h the gyro clips at 2048 deg/s; a second, faster integrator
//    (`boost`) then makes up the missing rate from gravity alone.
//  - Being off-centre, the board feels centripetal acceleration (w^2 * r),
//    which is constant in the board frame while gravity averages to zero over
//    a revolution. We learn it from per-revolution averages and subtract it.
#pragma once
#include <math.h>

struct Orientation {
    float up = 0;          // rad: board-frame angle of world up
    float rate = 0;        // rad/s: d(up)/dt
    float bias = 0;        // rad/s: learned gyro correction
    float boost = 0;       // rad/s: extra rate while the gyro is clipped
    float cx = 0, cy = 0;  // centripetal coefficient, g per (rad/s)^2
    bool inited = false;
    bool gravityOk = false;

    static constexpr float KP = 2.0f;         // 1/s
    static constexpr float KI = 1.0f;         // 1/s^2
    static constexpr float BIAS_MAX = 1.0f;   // rad/s (datasheet offset is far below this)
    static constexpr float BOOST_MAX = 30.0f; // rad/s
    static constexpr float TWO_PI_F = 6.2831853f;

    static float wrapPi(float a) {
        a = fmodf(a + 3.14159265f, TWO_PI_F);
        if (a < 0) a += TWO_PI_F;
        return a - 3.14159265f;
    }

    // ax, ay in g; gz in rad/s about the board Z axis; accelValid = not clipped.
    void update(float ax, float ay, float gz, float dt, bool accelValid, bool gyroClipped = false) {
        if (!inited) {
            up = atan2f(ay, ax);
            inited = true;
        }
        // A world-fixed vector seen from a body rotating at +gz turns at -gz.
        if (!gyroClipped) boost = 0;
        float w = -gz + bias + boost;
        rate = w;
        up = wrapPi(up + w * dt);

        // Learn centripetal term from whole-revolution averages.
        // (Only from revolutions where neither sensor clipped.)
        if (!accelValid || gyroClipped) sBad = true;
        sax += ax * dt; say += ay * dt; sw2 += w * w * dt;
        srev += fabsf(w) * dt; sT += dt;
        if (srev >= TWO_PI_F || sT > 4.0f) {
            if (srev >= TWO_PI_F && !sBad && sw2 > 36.0f * sT) {  // mean rate above ~6 rad/s
                cx += 0.3f * (sax / sw2 - cx);
                cy += 0.3f * (say / sw2 - cy);
            }
            sax = say = sw2 = srev = sT = 0;
            sBad = false;
        }

        // Gravity correction.
        float gx = ax - w * w * cx, gy = ay - w * w * cy;
        float m = hypotf(gx, gy);
        gravityOk = accelValid && m > 0.5f && m < 1.6f;
        if (gravityOk) {
            float e = wrapPi(atan2f(gy, gx) - up);
            if (gyroClipped) {
                up = wrapPi(up + 6 * KP * e * dt);
                boost += 36 * KI * e * dt;
                if (boost > BOOST_MAX) boost = BOOST_MAX;
                if (boost < -BOOST_MAX) boost = -BOOST_MAX;
            } else {
                up = wrapPi(up + KP * e * dt);
                bias += KI * e * dt;
                if (bias > BIAS_MAX) bias = BIAS_MAX;
                if (bias < -BIAS_MAX) bias = -BIAS_MAX;
            }
        }
    }

    // Distance of the board from the axle, in metres (as learned).
    float mountRadiusM() const { return hypotf(cx, cy) * 9.81f; }

private:
    float sax = 0, say = 0, sw2 = 0, srev = 0, sT = 0;
    bool sBad = false;
};
