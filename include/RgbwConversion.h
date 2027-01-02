#pragma once

#include "WordClockState.h"
#include <NeoPixelBus.h>

/*
 * RGB -> RGBW for strips with a white channel.
 *
 * The white LED replaces as much of the requested colour as it can: its own
 * colour (whiteAdj*, per WhiteType) is subtracted from R, G and B, and the
 * remainder is mixed in with the colour LEDs.
 *
 * maximizeOutput: the conversion keeps the requested colour but, for tints
 * the white LED covers well (e.g. warm whites on a warm white strip), leaves
 * every output channel below 255 even at full brightness - the strip could
 * give more light of the same colour. With maximizeOutput all four channels
 * are scaled up together until the largest output channel equals the largest
 * requested channel. The colour stays the same, brightness control stays
 * linear, white and pure colours are unchanged.
 */

namespace rgbw {

const uint8_t whiteAdjR[3] = {255, 255, 255};
const uint8_t whiteAdjG[3] = {180, 215, 107};
const uint8_t whiteAdjB[3] = {107, 177, 253};

inline uint8_t max3(uint8_t a, uint8_t b, uint8_t c) {
    return a > b ? (a > c ? a : c) : (b > c ? b : c);
}

inline RgbwColor convert(RgbColor light, WhiteType wType,
                         bool maximizeOutput = false) {
    RgbwColor returnColor;
    uint8_t wIdx = static_cast<uint8_t>(wType);

    // Use fast 32-bit integer math! (255 * 255 = 65025, easily fits in
    // uint32_t)
    uint32_t whiteValueR = (light.R * 255) / whiteAdjR[wIdx];
    uint32_t whiteValueG = (light.G * 255) / whiteAdjG[wIdx];
    uint32_t whiteValueB = (light.B * 255) / whiteAdjB[wIdx];

    // Find the minimum using integer comparison
    uint32_t minValW = whiteValueR;
    if (whiteValueG < minValW) {
        minValW = whiteValueG;
    }
    if (whiteValueB < minValW) {
        minValW = whiteValueB;
    }
    returnColor.W = (minValW <= 255 ? (uint8_t)minValW : 255);

    // Integer math for the return channels
    returnColor.R =
        static_cast<uint8_t>(light.R - (minValW * whiteAdjR[wIdx]) / 255);
    returnColor.G =
        static_cast<uint8_t>(light.G - (minValW * whiteAdjG[wIdx]) / 255);
    returnColor.B =
        static_cast<uint8_t>(light.B - (minValW * whiteAdjB[wIdx]) / 255);

    if (maximizeOutput) {
        const uint8_t requested = max3(light.R, light.G, light.B);
        uint8_t produced = max3(returnColor.R, returnColor.G, returnColor.B);
        if (returnColor.W > produced) {
            produced = returnColor.W;
        }
        if (produced > 0 && produced < requested) {
            // Round to nearest; the largest channel lands exactly on
            // `requested`, all others stay below it.
            returnColor.R =
                (returnColor.R * requested + produced / 2) / produced;
            returnColor.G =
                (returnColor.G * requested + produced / 2) / produced;
            returnColor.B =
                (returnColor.B * requested + produced / 2) / produced;
            returnColor.W =
                (returnColor.W * requested + produced / 2) / produced;
        }
    }

    return returnColor;
}

/*
 * The same conversion without 8-bit steps in between.
 *
 * convert() takes a colour that has already been dimmed to 8 bits. At low
 * brightness that rounding decides the mix: a warm white whose blue channel
 * rounds to 0 loses its white LED entirely, so the clock turns darker and
 * redder at one step of the brightness, and the white channel jumps back and
 * forth between neighbouring steps (3, 2, 5, 10, 9 ...). Here the colour stays
 * a float down to the LED levels, so all four channels scale together and
 * only the final values are rounded.
 */

/* LED levels 0..255 as floats, not yet rounded. */
struct RgbwF {
    float R = 0.f, G = 0.f, B = 0.f, W = 0.f;
};

/* HSB (all 0..1) to RGB 0..1, the usual hexcone. */
inline void hsbToRgb(const HsbColor &hsb, float &r, float &g, float &b) {
    const float v = hsb.B;
    if (hsb.S <= 0.f) {
        r = g = b = v;
        return;
    }
    float h = hsb.H - static_cast<int>(hsb.H);
    if (h < 0.f) {
        h += 1.f;
    }
    h *= 6.f;
    const int sector = static_cast<int>(h) % 6;
    const float f = h - static_cast<int>(h);
    const float p = v * (1.f - hsb.S);
    const float q = v * (1.f - hsb.S * f);
    const float t = v * (1.f - hsb.S * (1.f - f));
    switch (sector) {
    case 0: r = v, g = t, b = p; break;
    case 1: r = q, g = v, b = p; break;
    case 2: r = p, g = v, b = t; break;
    case 3: r = p, g = q, b = v; break;
    case 4: r = t, g = p, b = v; break;
    default: r = v, g = p, b = q; break;
    }
}

inline float max3f(float a, float b, float c) {
    return a > b ? (a > c ? a : c) : (b > c ? b : c);
}

/* r, g, b in LED levels 0..255 (floats); same rules as convert(). */
inline RgbwF convertF(float r, float g, float b, WhiteType wType,
                      bool maximizeOutput = false) {
    const uint8_t w = static_cast<uint8_t>(wType);
    const float aR = whiteAdjR[w] / 255.f;
    const float aG = whiteAdjG[w] / 255.f;
    const float aB = whiteAdjB[w] / 255.f;

    float white = r / aR;
    if (g / aG < white) {
        white = g / aG;
    }
    if (b / aB < white) {
        white = b / aB;
    }
    if (white > 255.f) {
        white = 255.f;
    }
    if (white < 0.f) {
        white = 0.f;
    }

    RgbwF out;
    out.W = white;
    out.R = r - white * aR;
    out.G = g - white * aG;
    out.B = b - white * aB;
    if (out.R < 0.f) out.R = 0.f;
    if (out.G < 0.f) out.G = 0.f;
    if (out.B < 0.f) out.B = 0.f;

    if (maximizeOutput) {
        const float requested = max3f(r, g, b);
        float produced = max3f(out.R, out.G, out.B);
        if (out.W > produced) {
            produced = out.W;
        }
        if (produced > 0.f && produced < requested) {
            const float k = requested / produced;
            out.R *= k;
            out.G *= k;
            out.B *= k;
            out.W *= k;
        }
    }
    return out;
}

inline RgbwF convertF(const HsbColor &color, WhiteType wType,
                      bool maximizeOutput = false) {
    float r, g, b;
    hsbToRgb(color, r, g, b);
    return convertF(r * 255.f, g * 255.f, b * 255.f, wType, maximizeOutput);
}

inline uint8_t toLevel(float value) {
    if (value <= 0.f) {
        return 0;
    }
    if (value >= 255.f) {
        return 255;
    }
    return static_cast<uint8_t>(value + .5f);
}

inline RgbwColor toRgbw(const RgbwF &c) {
    RgbwColor out;
    out.R = toLevel(c.R);
    out.G = toLevel(c.G);
    out.B = toLevel(c.B);
    out.W = toLevel(c.W);
    return out;
}

} // namespace rgbw
