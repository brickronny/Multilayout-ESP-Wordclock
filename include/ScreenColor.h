#pragma once

#include "PictureColor.h"
#include "RgbwConversion.h"
#include <math.h>

/*
 * Colours from Home Assistant (hue/saturation) -> what the LEDs need to show
 * the same colour.
 *
 * A colour picked in HA or on a KNX panel's colour wheel is a screen colour:
 * "red" from a GVS wheel arrives as 204/0/30, which looks red on a screen
 * because a screen gives 30/204 of a channel only about 1.5 % of the light.
 * LEDs are linear, so the same values give 15 % blue and the clock shows a
 * purple. Smart bulbs convert this themselves; the clock does it here, with
 * the same correction as pictures (PictureColor.h, toLed): gamma 2.2 relative
 * to the largest channel, fading out towards colours the white LED produces.
 *
 * Colour temperatures do not come through here - they are modelled for the
 * LEDs already (ColorTemperature.h).
 */

namespace screencolor {

struct HueSat {
    float h; // 0..1
    float s; // 0..1
};

inline HueSat toLed(float h, float s, WhiteType wType) {
    float r, g, b;
    rgbw::hsbToRgb(HsbColor(h, s, 1.f), r, g, b);
    const float largest = rgbw::max3f(r, g, b);
    if (largest <= 0.f) {
        return {h, s};
    }

    const uint8_t w = static_cast<uint8_t>(wType);
    float white = r * 255.f / rgbw::whiteAdjR[w];
    if (g * 255.f / rgbw::whiteAdjG[w] < white) {
        white = g * 255.f / rgbw::whiteAdjG[w];
    }
    if (b * 255.f / rgbw::whiteAdjB[w] < white) {
        white = b * 255.f / rgbw::whiteAdjB[w];
    }
    white /= largest;
    float keep = (white - picture::WHITE_FADE_START) /
                 (1.f - picture::WHITE_FADE_START);
    if (keep >= .97f) {
        return {h, s};
    }
    keep = keep <= 0.f ? 0.f : keep * keep * (3.f - 2.f * keep);

    auto channel = [&](float value) -> float {
        if (value <= 0.f || value >= largest) {
            return value;
        }
        const float corrected =
            largest * powf(value / largest, picture::SCREEN_GAMMA);
        return corrected + (value - corrected) * keep;
    };
    r = channel(r);
    g = channel(g);
    b = channel(b);

    // Back to hue/saturation (value stays 1: brightness is not touched).
    const float mx = rgbw::max3f(r, g, b);
    const float mn = r < g ? (r < b ? r : b) : (g < b ? g : b);
    const float delta = mx - mn;
    float hue = h;
    if (delta > 0.f) {
        if (mx == r) {
            hue = (g - b) / delta;
        } else if (mx == g) {
            hue = (b - r) / delta + 2.f;
        } else {
            hue = (r - g) / delta + 4.f;
        }
        hue /= 6.f;
        if (hue < 0.f) {
            hue += 1.f;
        }
    }
    return {hue, mx > 0.f ? delta / mx : 0.f};
}

/*
 * Remembers the last requested colour and what it became on the LEDs, so the
 * state reported back is the colour HA (or a panel) asked for - otherwise the
 * panel's colour wheel would jump to the corrected value.
 */
class Memory {
public:
    void remember(HueSat requested, HueSat shown) {
        m_requested = requested;
        m_shown = shown;
        m_valid = true;
    }
    void forget() { m_valid = false; }

    /* The colour to report for what is shown now. */
    HueSat report(float h, float s) const {
        if (m_valid && near(h, m_shown.h) && fabsf(s - m_shown.s) < .005f) {
            return m_requested;
        }
        return {h, s};
    }

private:
    static bool near(float a, float b) {
        float d = fabsf(a - b);
        if (d > .5f) {
            d = 1.f - d;
        }
        return d < .003f;
    }

    HueSat m_requested{0.f, 0.f};
    HueSat m_shown{0.f, 0.f};
    bool m_valid = false;
};

} // namespace screencolor
