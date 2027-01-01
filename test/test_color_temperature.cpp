/*
 * Color temperature -> hue/saturation (ColorTemperature.h).
 *
 * The check runs the result through the same path as the firmware - HSB ->
 * RgbColor (8 bit) -> RGBW conversion with maximizeOutput, as Led::setPixel
 * does - and measures the light the modelled strip then emits: it has to lie
 * on the Planck locus at the requested temperature, for RGB strips and for all
 * three white LED types.
 */

#include "ColorTemperature.h"

#include "support/check.h"

#include <stdio.h>

namespace {

using namespace colortemp;

struct Uv {
    double u, v;
};

Uv toUv(double x, double y) {
    const double d = -2 * x + 12 * y + 3;
    return {4 * x / d, 6 * y / d};
}

// Distance (CIE 1960 uv) between what the strip emits and the target.
double deviation(long kelvin, bool rgbwStrip, WhiteType wType) {
    const HueSat hs = kelvinToHueSat(kelvin, rgbwStrip, wType);
    const RgbColor rgb(HsbColor(hs.hue / 360.0f, hs.saturation / 100.0f, 1.0f));
    Xyz sum{0, 0, 0};
    auto add = [&sum](const Emitter &e, uint8_t level) {
        const Xyz p = emitted(e, level / 255.0);
        sum.X += p.X;
        sum.Y += p.Y;
        sum.Z += p.Z;
    };
    if (rgbwStrip) {
        const RgbwColor out = rgbw::convert(rgb, wType, true);
        add(RED, out.R);
        add(GREEN, out.G);
        add(BLUE, out.B);
        add(whiteEmitter(wType), out.W);
    } else {
        add(RED, rgb.R);
        add(GREEN, rgb.G);
        add(BLUE, rgb.B);
    }
    const double s = sum.X + sum.Y + sum.Z;
    const Uv got = toUv(sum.X / s, sum.Y / s);
    double tx, ty;
    planckXy(clampKelvin(kelvin), tx, ty);
    const Uv want = toUv(tx, ty);
    return hypot(got.u - want.u, got.v - want.v);
}

// 0.003 in uv is about the smallest difference one sees side by side.
constexpr double VISIBLE = 0.003;

void emitsTheRequestedWhite() {
    const WhiteType types[3] = {WhiteType::WarmWhite, WhiteType::NeutralWhite,
                                WhiteType::ColdWhite};
    const char *names[3] = {"warm", "neutral", "cold"};
    for (int t = 0; t < 3; ++t) {
        double worst = 0;
        long at = 0;
        for (long k = MIN_KELVIN; k <= MAX_KELVIN; k += 100) {
            const double d = deviation(k, true, types[t]);
            if (d > worst) {
                worst = d;
                at = k;
            }
        }
        char what[80];
        snprintf(what, sizeof what, "RGBW %s white on the locus (worst %.4f at %ld K)",
                 names[t], worst, at);
        check(worst < VISIBLE, what);
    }
    double worst = 0;
    long at = 0;
    for (long k = MIN_KELVIN; k <= MAX_KELVIN; k += 100) {
        const double d = deviation(k, false, WhiteType::WarmWhite);
        if (d > worst) {
            worst = d;
            at = k;
        }
    }
    char what[80];
    snprintf(what, sizeof what, "RGB strip on the locus (worst %.4f at %ld K)",
             worst, at);
    check(worst < VISIBLE, what);
}

void warmWhiteStripUsesItsWhiteLed() {
    // The white LED's own temperature: (almost) only the white channel.
    const HueSat hs =
        kelvinToHueSat(WHITE_KELVIN[0], true, WhiteType::WarmWhite);
    const RgbwColor out = rgbw::convert(
        RgbColor(HsbColor(hs.hue / 360.0f, hs.saturation / 100.0f, 1.0f)),
        WhiteType::WarmWhite, true);
    check(out.W == 255 && out.R <= 3 && out.G <= 3 && out.B <= 3,
          "the white LED's own temperature is the white LED");
}

void coolerIsBluer() {
    // The former screen formula gave nearly the same tint for 4700 and 8300 K
    // on a warm white strip; now a cooler request adds blue.
    // Blue relative to white, as the levels are scaled to full output.
    const auto blue = [](long k) {
        const HueSat hs = kelvinToHueSat(k, true, WhiteType::WarmWhite);
        const RgbwColor o = rgbw::convert(
            RgbColor(HsbColor(hs.hue / 360.0f, hs.saturation / 100.0f, 1.0f)),
            WhiteType::WarmWhite, true);
        return o.W > 0 ? static_cast<float>(o.B) / o.W : 1e9f;
    };
    check(blue(3500) < blue(4700) && blue(4700) < blue(8300),
          "more blue the cooler it gets");
}

void clampsToRange() {
    check(clampKelvin(1000) == MIN_KELVIN, "too warm is clamped");
    check(clampKelvin(50000) == MAX_KELVIN, "too cold is clamped");
    check(clampKelvin(3000) == 3000, "inside the range unchanged");
    const HueSat low = kelvinToHueSat(500, true, WhiteType::WarmWhite);
    const HueSat min = kelvinToHueSat(MIN_KELVIN, true, WhiteType::WarmWhite);
    check(low.hue == min.hue && low.saturation == min.saturation,
          "conversion clamps as well");
}

void recognisesItsOwnColor() {
    const HueSat c = kelvinToHueSat(4700, true, WhiteType::WarmWhite);
    check(matchesKelvin(c.hue / 360.0f, c.saturation / 100.0f, 4700, true,
                        WhiteType::WarmWhite),
          "own color is recognised");
    check(!matchesKelvin(fmodf(c.hue + 90, 360) / 360.0f,
                         c.saturation / 100.0f, 4700, true,
                         WhiteType::WarmWhite),
          "another hue is not");
    check(!matchesKelvin(c.hue / 360.0f, 1.0f, 4700, true,
                         WhiteType::WarmWhite),
          "another saturation is not");
    check(!matchesKelvin(c.hue / 360.0f, c.saturation / 100.0f, 4700, false,
                         WhiteType::WarmWhite) ||
              fabsf(kelvinToHueSat(4700, false, WhiteType::WarmWhite)
                        .saturation -
                    c.saturation) < 1.0f,
          "another strip type is another color");
}

} // namespace

int main() {
    emitsTheRequestedWhite();
    warmWhiteStripUsesItsWhiteLed();
    coolerIsBluer();
    clampsToRange();
    recognisesItsOwnColor();
    return report("color temperature");
}
