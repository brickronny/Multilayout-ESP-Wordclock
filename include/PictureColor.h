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

/*
 * The white LED is much brighter than the colour LEDs at the same level, so in
 * a picture white areas outshine the coloured ones. balanceWhite() dims a
 * colour (as given by toLed()) so that its white channel does not exceed
 * `share` (0-1) of its largest channel; colours with little white stay as they
 * are. Limiting the channel that is really sent keeps gradients monotonic.
 */
inline RgbColor balanceWhite(RgbColor colour, WhiteType wType, float share) {
    const float limit =
        share * rgbw::max3(colour.R, colour.G, colour.B);
    const uint8_t white = rgbw::convert(colour, wType, true).W;
    if (white <= limit) {
        return colour;
    }
    const float factor = limit / white;
    return RgbColor(static_cast<uint8_t>(colour.R * factor + .5f),
                    static_cast<uint8_t>(colour.G * factor + .5f),
                    static_cast<uint8_t>(colour.B * factor + .5f));
}

/*
 * Level (0-1) to draw a balanced picture with at the clock's brightness.
 *
 * Dim, it is 1 / share times the brightness: white is as bright as the time
 * and the colours are raised to match. Towards full brightness, where the
 * colour LEDs have no reserve left, it bends to 1, so the brightness control
 * works over its whole range. share 1: the brightness itself.
 */
inline float balancedLevel(float brightness, float share) {
    if (share >= 1.f || share <= 0.f) {
        return brightness;
    }
    if (brightness <= 0.f) {
        return 0.f;
    }
    if (brightness >= 1.f) {
        return 1.f;
    }
    return 1.f - powf(1.f - brightness, 1.f / share);
}

} // namespace picture
