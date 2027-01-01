#pragma once

#include "Config.h"
#include "RgbwConversion.h"
#include "WordClockState.h"

#include <math.h>
#include <stdint.h>

/*
 * Color temperature -> hue/saturation for the strip that is actually fitted.
 *
 * The clock stores colors as HSB only. Home Assistant (e.g. Adaptive Lighting)
 * sends a color temperature in Kelvin instead. A screen formula (black body ->
 * sRGB) is not good enough for LEDs: on an RGBW strip the RGB -> RGBW
 * conversion (RgbwConversion.h) puts most of a pale tint into the white LED,
 * so every "white" comes out at the white LED's own temperature - 4700 K on a
 * warm white strip looked like 3000 K.
 *
 * Instead, the light the strip emits is modelled: each channel is an emitter
 * with a chromaticity and a relative luminous flux (typical values of 5050
 * RGB/RGBW LEDs; the white LED from WhiteType). For the target on the Planck
 * locus the channel levels are solved so that the emitted mix has exactly the
 * target chromaticity:
 *
 *  - RGB strips: the three colour channels.
 *  - RGBW strips: as much white as possible, like the conversion does - one
 *    colour channel stays at 0, white and the other two are solved. The
 *    result is then turned back into the RGB value that the conversion maps
 *    to exactly these levels.
 *
 * The resulting RGB is expressed as hue/saturation at full value, so the
 * clock's brightness handling is unchanged. The emitter values default to
 * typical LEDs; strips differ a lot (white LED temperature and brightness,
 * weak blue dies), so Config.h can set measured ones (CCT_*). Calibrate by eye
 * against lamps of known temperature: set the clock's colour so it matches,
 * at several temperatures, and fit the values to these pairs.
 */

namespace colortemp {

// Range offered to Home Assistant, the same as the web interface slider.
constexpr uint16_t MIN_KELVIN = 2200;
constexpr uint16_t MAX_KELVIN = 10000;

struct HueSat {
    float hue;        // 0-360 degrees
    float saturation; // 0-100 %
};

struct Emitter {
    double x;    // CIE 1931 chromaticity
    double y;
    double flux; // relative luminous flux at full drive
};

// Luminous flux and white LED temperatures come from Config.h (CCT_*), with
// the values of typical 5050 SK6812/WS2812 LEDs as defaults.
#ifndef CCT_RED_FLUX
#define CCT_RED_FLUX 1.4
#endif
#ifndef CCT_GREEN_FLUX
#define CCT_GREEN_FLUX 3.2
#endif
#ifndef CCT_BLUE_FLUX
#define CCT_BLUE_FLUX 0.75
#endif
#ifndef CCT_WHITE_FLUX
#define CCT_WHITE_FLUX 5.5
#endif
#ifndef CCT_WARM_WHITE_KELVIN
#define CCT_WARM_WHITE_KELVIN 3000
#endif
#ifndef CCT_NEUTRAL_WHITE_KELVIN
#define CCT_NEUTRAL_WHITE_KELVIN 4300
#endif
#ifndef CCT_COLD_WHITE_KELVIN
#define CCT_COLD_WHITE_KELVIN 6500
#endif

// Chromaticities of typical 5050 colour dies.
constexpr Emitter RED{0.6977, 0.3022, CCT_RED_FLUX};
constexpr Emitter GREEN{0.1724, 0.7468, CCT_GREEN_FLUX};
constexpr Emitter BLUE{0.1355, 0.0399, CCT_BLUE_FLUX};
constexpr double WHITE_FLUX = CCT_WHITE_FLUX;
// Temperature of the white LED per WhiteType.
constexpr uint16_t WHITE_KELVIN[3] = {CCT_WARM_WHITE_KELVIN,
                                      CCT_NEUTRAL_WHITE_KELVIN,
                                      CCT_COLD_WHITE_KELVIN};

inline uint16_t clampKelvin(long kelvin) {
    if (kelvin < MIN_KELVIN) {
        return MIN_KELVIN;
    }
    if (kelvin > MAX_KELVIN) {
        return MAX_KELVIN;
    }
    return static_cast<uint16_t>(kelvin);
}

// Planck locus in CIE 1931 xy (Kim et al. cubic approximation, 1667-25000 K).
inline void planckXy(double kelvin, double &x, double &y) {
    const double t = kelvin;
    if (t < 4000) {
        x = -0.2661239e9 / (t * t * t) - 0.2343589e6 / (t * t) +
            0.8776956e3 / t + 0.179910;
    } else {
        x = -3.0258469e9 / (t * t * t) + 2.1070379e6 / (t * t) +
            0.2226347e3 / t + 0.240390;
    }
    if (t < 2222) {
        y = -1.1063814 * x * x * x - 1.34811020 * x * x + 2.18555832 * x -
            0.20219683;
    } else if (t < 4000) {
        y = -0.9549476 * x * x * x - 1.37418593 * x * x + 2.09137015 * x -
            0.16748867;
    } else {
        y = 3.0817580 * x * x * x - 5.87338670 * x * x + 3.75112997 * x -
            0.37001483;
    }
}

struct Xyz {
    double X, Y, Z;
};

inline Xyz emitted(const Emitter &e, double level) {
    const double Y = e.flux * level;
    return {Y * e.x / e.y, Y, Y * (1 - e.x - e.y) / e.y};
}

inline Emitter whiteEmitter(WhiteType wType) {
    double x, y;
    planckXy(WHITE_KELVIN[static_cast<uint8_t>(wType)], x, y);
    return {x, y, WHITE_FLUX};
}

// Levels a, b, c (unit drive each) of three emitters giving `target`.
// Cramer's rule; false if the emitters are (nearly) collinear.
inline bool solve(const Emitter &ea, const Emitter &eb, const Emitter &ec,
                  const Xyz &target, double &a, double &b, double &c) {
    const Xyz A = emitted(ea, 1), B = emitted(eb, 1), C = emitted(ec, 1);
    auto det = [](const Xyz &p, const Xyz &q, const Xyz &r) {
        return p.X * (q.Y * r.Z - q.Z * r.Y) - q.X * (p.Y * r.Z - p.Z * r.Y) +
               r.X * (p.Y * q.Z - p.Z * q.Y);
    };
    const double d = det(A, B, C);
    if (fabs(d) < 1e-12) {
        return false;
    }
    a = det(target, B, C) / d;
    b = det(A, target, C) / d;
    c = det(A, B, target) / d;
    return true;
}

inline HueSat rgbToHueSat(double red, double green, double blue) {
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
    return {static_cast<float>(hue * 60),
            static_cast<float>(max > 0 ? delta / max * 100 : 0)};
}

// Hue/saturation that make the strip emit `kelvin`. `rgbw`: the strip has a
// white channel of type `wType` (G.Colortype == Grbw, G.wType).
inline HueSat kelvinToHueSat(long kelvinIn, bool rgbw, WhiteType wType) {
    double tx, ty;
    planckXy(clampKelvin(kelvinIn), tx, ty);
    const Xyz target = emitted({tx, ty, 1}, 1);

    double r = 0, g = 0, b = 0;
    bool found = false;
    if (rgbw) {
        // White as high as possible: one colour channel at 0.
        const Emitter white = whiteEmitter(wType);
        const Emitter colours[3] = {RED, GREEN, BLUE};
        const uint8_t w = static_cast<uint8_t>(wType);
        const double adj[3] = {rgbw::whiteAdjR[w] / 255.0,
                               rgbw::whiteAdjG[w] / 255.0,
                               rgbw::whiteAdjB[w] / 255.0};
        for (int zero = 0; zero < 3 && !found; ++zero) {
            const int i = (zero + 1) % 3, j = (zero + 2) % 3;
            double lw, li, lj;
            if (!solve(white, colours[i], colours[j], target, lw, li, lj) ||
                lw < -1e-9 || li < -1e-9 || lj < -1e-9) {
                continue;
            }
            double out[3] = {0, 0, 0};
            out[i] = fmax(li, 0);
            out[j] = fmax(lj, 0);
            lw = fmax(lw, 0);
            // Back to the RGB the conversion turns into these levels.
            r = out[0] + lw * adj[0];
            g = out[1] + lw * adj[1];
            b = out[2] + lw * adj[2];
            found = true;
        }
    }
    if (!found) {
        solve(RED, GREEN, BLUE, target, r, g, b);
        r = fmax(r, 0);
        g = fmax(g, 0);
        b = fmax(b, 0);
    }
    return rgbToHueSat(r, g, b);
}

// Whether the shown hue/saturation (0-1 each, as stored by the clock) is still
// the color a Kelvin value produced, i.e. nobody changed the color since.
inline bool matchesKelvin(float hue01, float sat01, long kelvin, bool rgbw,
                          WhiteType wType) {
    const HueSat expected = kelvinToHueSat(kelvin, rgbw, wType);
    if (fabsf(sat01 * 100.0f - expected.saturation) >= 1.0f) {
        return false;
    }
    if (expected.saturation < 2.0f) {
        return true; // hue is meaningless for (almost) neutral white
    }
    float hueDiff = fabsf(hue01 * 360.0f - expected.hue);
    if (hueDiff > 180.0f) {
        hueDiff = 360.0f - hueDiff;
    }
    return hueDiff < 1.0f;
}

} // namespace colortemp
