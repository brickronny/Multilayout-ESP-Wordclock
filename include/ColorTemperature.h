#pragma once

#include <math.h>
#include <stdint.h>

/*
 * Color temperature -> hue/saturation, without the hardware.
 *
 * The clock stores colors as HSB only. Home Assistant (and e.g. Adaptive
 * Lighting) can send a color temperature in Kelvin instead; it is converted
 * with exactly the formula of the web interface's temperature slider
 * (kelvinToHex() + hexToHsv() in webpage/script.js), so both give the same
 * color. On RGBW strips the RGB -> RGBW conversion then turns warm whites
 * close to the white LED's own temperature into (mostly) the white channel.
 */

namespace colortemp {

// Range offered to Home Assistant, the same as the web interface slider.
constexpr uint16_t MIN_KELVIN = 2200;
constexpr uint16_t MAX_KELVIN = 10000;

struct HueSat {
    uint16_t hue;       // 0-359 degrees
    uint8_t saturation; // 0-100 %
};

inline uint16_t clampKelvin(long kelvin) {
    if (kelvin < MIN_KELVIN) {
        return MIN_KELVIN;
    }
    if (kelvin > MAX_KELVIN) {
        return MAX_KELVIN;
    }
    return static_cast<uint16_t>(kelvin);
}

// Black body approximation after Tanner Helland, rounded to 8 bit per channel
// like the web interface does.
inline void kelvinToRgb(uint16_t kelvin, uint8_t &red, uint8_t &green,
                        uint8_t &blue) {
    const double temp = kelvin / 100.0;
    double r = 255;
    double g;
    double b = 255;
    if (temp <= 66) {
        g = 99.4708025861 * log(temp) - 161.1195681661;
        if (temp <= 19) {
            b = 0;
        } else {
            b = 138.5177312231 * log(temp - 10) - 305.0447927307;
        }
    } else {
        r = 329.698727446 * pow(temp - 60, -0.1332047592);
        g = 288.1221695283 * pow(temp - 60, -0.0755148492);
    }
    auto level = [](double value) -> uint8_t {
        const double rounded = floor(value + 0.5);
        return static_cast<uint8_t>(rounded < 0 ? 0 : rounded > 255 ? 255 : rounded);
    };
    red = level(r);
    green = level(g);
    blue = level(b);
}

inline HueSat kelvinToHueSat(long kelvinIn) {
    uint8_t r8, g8, b8;
    kelvinToRgb(clampKelvin(kelvinIn), r8, g8, b8);
    const double red = r8 / 255.0;
    const double green = g8 / 255.0;
    const double blue = b8 / 255.0;
    const double max = fmax(red, fmax(green, blue));
    const double delta = max - fmin(red, fmin(green, blue));
    double hue = 0;
    if (delta > 0) {
        if (max == red) {
            hue = fmod((green - blue) / delta + 6, 6);
        } else if (max == green) {
            hue = (blue - red) / delta + 2;
        } else {
            hue = (red - green) / delta + 4;
        }
    }
    HueSat result;
    result.hue = static_cast<uint16_t>(static_cast<long>(floor(hue * 60 + 0.5)) % 360);
    result.saturation = max > 0
        ? static_cast<uint8_t>(floor(delta / max * 100 + 0.5))
        : 0;
    return result;
}

// Whether the shown hue/saturation (0-1 each, as stored by the clock) is still
// the color a Kelvin value produced, i.e. nobody changed the color since.
inline bool matchesKelvin(float hue01, float sat01, long kelvin) {
    const HueSat expected = kelvinToHueSat(kelvin);
    float hueDiff = fabsf(hue01 * 360.0f - expected.hue);
    if (hueDiff > 180.0f) {
        hueDiff = 360.0f - hueDiff;
    }
    return hueDiff < 1.0f && fabsf(sat01 * 100.0f - expected.saturation) < 1.0f;
}

} // namespace colortemp
