#pragma once

#include "RgbwConversion.h"
#include <math.h>

/*
 * Colours of pictures (image/set) -> LED levels.
 *
 * Pictures are drawn on a screen, where a channel value of 0x3B gives only
 * about 4 % of the light. LEDs are linear: there it is 23 %, so the small
 * channels of a colour come out far too strong - #FF3B3B looks pink instead of
 * red, and a light red flashes white because the white LED takes over.
 *
 * toLed() applies the screen's gamma to the channels relative to the largest
 * one. The largest channel stays as it is, so brightness and fades of an
 * animation do not change, only the saturation does.
 *
 * Colours the white LED can produce (e.g. #FFB46B on a warm white strip) and
 * white itself are meant literally and stay untouched. Between these and the
 * coloured ones the correction fades out, so gradients have no step.
 */

namespace picture {

constexpr float SCREEN_GAMMA = 2.2f;
// Share of the white LED (0-1) from which the correction starts to fade out.
constexpr float WHITE_FADE_START = 0.65f;

inline RgbColor toLed(RgbColor colour, WhiteType wType) {
    const uint8_t largest = rgbw::max3(colour.R, colour.G, colour.B);
    if (largest == 0) {
        return colour;
    }

    const uint8_t w = static_cast<uint8_t>(wType);
    const float white =
        fminf(colour.R * 255.f / rgbw::whiteAdjR[w],
              fminf(colour.G * 255.f / rgbw::whiteAdjG[w],
                    colour.B * 255.f / rgbw::whiteAdjB[w])) /
        largest;
    float keep = (white - WHITE_FADE_START) / (1.f - WHITE_FADE_START);
    // The last percent absorbs rounding of dimmed whites.
    if (keep >= .97f) {
        return colour;
    }
    keep = keep <= 0.f ? 0.f : keep * keep * (3.f - 2.f * keep);

    auto channel = [&](uint8_t value) -> uint8_t {
        if (value == 0 || value == largest) {
            return value;
        }
        const float corrected =
            largest * powf(static_cast<float>(value) / largest, SCREEN_GAMMA);
        return static_cast<uint8_t>(corrected + (value - corrected) * keep +
                                    .5f);
    };
    return RgbColor(channel(colour.R), channel(colour.G), channel(colour.B));
}

} // namespace picture
