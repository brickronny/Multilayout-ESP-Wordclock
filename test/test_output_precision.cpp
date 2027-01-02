/*
 * Low brightness and fading without 8-bit steps in between:
 * - rgbw::convertF() keeps the mix of a colour down to the lowest levels,
 *   where the 8-bit path loses the white LED of a warm white;
 * - the output stage fades in and out, holding the frame while fading out;
 * - the cross fade dims evenly to the eye.
 * (The New Year countdown needs Led and is checked on the clock.)
 */

#include "ColorTemperature.h"
#include "PowerLimitedLedStrip.h"
#include "RgbwConversion.h"
#include "Transitions/TransitionEffect.h"

#include "support/check.h"

#include <initializer_list>
#include <math.h>
#include <string.h>

namespace {

char message[200];

/* Light a channel mix gives, weighted by the flux of the dies. */
float flux(const RgbwColor &c) {
    return c.R * CCT_RED_FLUX + c.G * CCT_GREEN_FLUX + c.B * CCT_BLUE_FLUX +
           c.W * CCT_WHITE_FLUX;
}

void warmWhiteKeepsItsWhiteLedWhenDim() {
    for (int kelvin : {2200, 2550, 3000}) {
        const colortemp::HueSat hs =
            colortemp::kelvinToHueSat(kelvin, true, WhiteType::WarmWhite);
        const rgbw::RgbwF full = rgbw::convertF(
            HsbColor(hs.hue / 360.f, hs.saturation / 100.f, 1.f),
            WhiteType::WarmWhite, true);
        float lastFlux = 0.f;
        bool monotonic = true;
        bool mixKept = true;
        for (int v = 1; v <= 255; v++) {
            const float level = v / 255.f;
            const rgbw::RgbwF f = rgbw::convertF(
                HsbColor(hs.hue / 360.f, hs.saturation / 100.f, level),
                WhiteType::WarmWhite, true);
            // Every channel is the full-brightness one times the level.
            mixKept = mixKept && fabsf(f.W - full.W * level) < 0.01f &&
                      fabsf(f.R - full.R * level) < 0.01f;
            const float now = flux(rgbw::toRgbw(f));
            monotonic = monotonic && now + 0.001f >= lastFlux;
            lastFlux = now;
        }
        snprintf(message, sizeof(message),
                 "%d K: channels scale together with the brightness", kelvin);
        check(mixKept, message);
        snprintf(message, sizeof(message),
                 "%d K: more brightness never gives less light", kelvin);
        check(monotonic, message);
    }
}

void theOldPathHadTheCliff() {
    // Documents the failure: at 2200 K, level 7/255, the 8-bit path rounds
    // blue to 0 and the white LED goes out.
    const colortemp::HueSat hs =
        colortemp::kelvinToHueSat(2200, true, WhiteType::WarmWhite);
    const RgbColor dim(HsbColor(hs.hue / 360.f, hs.saturation / 100.f, 7.f / 255));
    check(rgbw::convert(dim, WhiteType::WarmWhite, true).W == 0,
          "8-bit path: warm white at 7/255 has no white LED");
    const rgbw::RgbwF f = rgbw::convertF(
        HsbColor(hs.hue / 360.f, hs.saturation / 100.f, 7.f / 255),
        WhiteType::WarmWhite, true);
    check(f.W > 0.f, "float path: the white LED stays in the mix");
}

void floatMatchesIntegerAtFullLevels() {
    // The float path is the same conversion, only unrounded.
    int worst = 0;
    for (int r = 0; r < 256; r += 15) {
        for (int g = 0; g < 256; g += 15) {
            for (int b = 0; b < 256; b += 15) {
                const RgbwColor i = rgbw::convert(RgbColor(r, g, b),
                                                  WhiteType::WarmWhite, false);
                const RgbwColor f = rgbw::toRgbw(
                    rgbw::convertF(r, g, b, WhiteType::WarmWhite, false));
                for (int d : {i.R - f.R, i.G - f.G, i.B - f.B, i.W - f.W}) {
                    worst = abs(d) > worst ? abs(d) : worst;
                }
            }
        }
    }
    snprintf(message, sizeof(message),
             "float and integer conversion agree within 2 (worst %d)", worst);
    check(worst <= 2, message);
}

/* Records what reaches the real strip. */
class FakeStrip : public LedStripInterface {
public:
    RgbwColor pixel[4];
    int shows = 0;
    void setRgbPixel(uint16_t, HsbColor) override {}
    void setRgbwPixel(uint16_t index, RgbwColor color) override {
        pixel[index] = color;
    }
    void clearPixel(uint16_t index) override { pixel[index] = RgbwColor(); }
    void show() override { shows++; }
};

void fadeOutHoldsTheFrameThenClears() {
    FakeStrip *fake = new FakeStrip();
    PowerLimitedLedStrip strip(fake, 4, 0, 20);
    rgbw::RgbwF lit;
    lit.R = 100.f;
    lit.W = 200.f;
    strip.setRgbwPixelF(0, lit);
    strip.show();
    check(fake->pixel[0].W == 200, "full level passes the frame unchanged");

    strip.setOutputLevel(0.f, 800, 1000);
    // The clock draws its dark frame right after switching off.
    strip.clearPixel(0);
    strip.tick(1400); // half way
    check(fake->pixel[0].W > 0 && fake->pixel[0].W < 200,
          "half way out: the held frame, dimmed");
    check(fake->pixel[0].W < 100,
          "half way to the eye is well below half the LED level");
    strip.tick(1900);
    check(!strip.fading() && fake->pixel[0].W == 0, "faded out: dark");

    // Switching on draws the new frame and fades it in.
    strip.setOutputLevel(1.f, 600, 2000);
    strip.setRgbwPixelF(0, lit);
    strip.tick(2300);
    check(fake->pixel[0].W > 0 && fake->pixel[0].W < 200, "half way in");
    strip.tick(2700);
    check(!strip.fading() && fake->pixel[0].W == 200, "faded in: full");
}

void fadeReversesWhereItIs() {
    FakeStrip *fake = new FakeStrip();
    PowerLimitedLedStrip strip(fake, 4, 0, 20);
    rgbw::RgbwF lit;
    lit.W = 200.f;
    strip.setRgbwPixelF(0, lit);
    strip.setOutputLevel(0.f, 1000, 0);
    strip.tick(500);
    const float halfway = strip.outputLevel();
    strip.setOutputLevel(1.f, 1000, 500);
    strip.tick(520);
    check(strip.outputLevel() >= halfway && strip.outputLevel() < 0.6f,
          "switching on mid-fade continues from the current level");
}

void crossFadeIsEvenToTheEye() {
    const RgbfColor on(RgbColor(200, 90, 30));
    const RgbfColor off(RgbColor(0, 0, 0));
    check(perceptualBlendCell(on, off, 0.f).R == 200, "start: old face");
    check(perceptualBlendCell(on, off, 1.f).R == 0, "end: new face");
    // Half way to the eye is (1/2)^2.2 = 22 % of the LED level.
    const uint8_t mid = perceptualBlendCell(on, off, .5f).R;
    check(mid > 38 && mid < 50, "half way: about a fifth of the level");
    bool falling = true;
    uint8_t last = 255;
    for (int i = 0; i <= 100; i++) {
        const uint8_t r = perceptualBlendCell(on, off, i / 100.f).R;
        falling = falling && r <= last;
        last = r;
    }
    check(falling, "fading out never brightens");
}

} // namespace

int main() {
    warmWhiteKeepsItsWhiteLedWhenDim();
    theOldPathHadTheCliff();
    floatMatchesIntegerAtFullLevels();
    fadeOutHoldsTheFrameThenClears();
    fadeReversesWhereItIs();
    crossFadeIsEvenToTheEye();
    return report("output precision");
}
