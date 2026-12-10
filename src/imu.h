// Minimal QMI8658 driver: +-16 g, +-2048 dps, ~940 Hz, on-chip low-pass.
#pragma once
#include <Arduino.h>
#include <Wire.h>

struct ImuSample {
    float ax, ay, az;   // g
    float gx, gy, gz;   // rad/s
    bool accelClipped, gyroClipped;
};

class Imu {
public:
    bool ok = false;
    uint8_t addr = 0;

    bool begin(int sda, int scl) {
        Wire.begin(sda, scl, 400000);
        Wire.setTimeOut(20);
        return init();
    }

    bool init() {
        ok = false;
        for (uint8_t a : {0x6B, 0x6A}) {
            addr = a;
            uint8_t id = 0;
            if (readReg(0x00, &id, 1) && id == 0x05) { ok = true; break; }
        }
        if (!ok) return false;
        writeReg(0x60, 0xB0);   // soft reset
        delay(30);
        writeReg(0x02, 0x40);   // CTRL1: address auto-increment, little endian
        writeReg(0x03, 0x33);   // CTRL2: accel +-16 g, ~940 Hz
        writeReg(0x04, 0x73);   // CTRL3: gyro +-2048 dps, ~940 Hz
        writeReg(0x06, 0x77);   // CTRL5: low-pass both at ~13% of ODR
        writeReg(0x08, 0x03);   // CTRL7: accel + gyro on
        delay(30);
        ImuSample s;
        ok = read(s);
        return ok;
    }

    bool read(ImuSample& s) {
        uint8_t b[12];
        if (!readReg(0x35, b, 12)) return false;
        int16_t v[6];
        for (int i = 0; i < 6; i++) v[i] = (int16_t)(b[2 * i] | (b[2 * i + 1] << 8));
        const float A = 1.0f / 2048.0f;                    // LSB -> g
        const float G = (1.0f / 16.0f) * 0.0174532925f;    // LSB -> rad/s
        s.ax = v[0] * A; s.ay = v[1] * A; s.az = v[2] * A;
        s.gx = v[3] * G; s.gy = v[4] * G; s.gz = v[5] * G;
        s.accelClipped = abs(v[0]) > 32000 || abs(v[1]) > 32000;
        s.gyroClipped = abs(v[5]) > 32700;
        return true;
    }

private:
    bool writeReg(uint8_t reg, uint8_t val) {
        Wire.beginTransmission(addr);
        Wire.write(reg);
        Wire.write(val);
        return Wire.endTransmission() == 0;
    }
    bool readReg(uint8_t reg, uint8_t* out, uint8_t n) {
        Wire.beginTransmission(addr);
        Wire.write(reg);
        if (Wire.endTransmission(false) != 0) return false;
        if (Wire.requestFrom(addr, n) != n) return false;
        for (uint8_t i = 0; i < n; i++) out[i] = Wire.read();
        return true;
    }
};
