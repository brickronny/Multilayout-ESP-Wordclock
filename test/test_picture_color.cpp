/*
 * picture::toLed(): screen colours of pictures -> LED levels.
 */

#include "PictureColor.h"
#include "TimerOverlay.h"

#include "support/check.h"

#include <initializer_list>
#include <stdlib.h>

namespace {

char message[160];

RgbColor hex(uint32_t rgb) {
    return RgbColor((rgb >> 16) & 0xFF, (rgb >> 8) & 0xFF, rgb & 0xFF);
}

RgbColor warm(uint32_t rgb) {
    return picture::toLed(hex(rgb), WhiteType::WarmWhite);
}

void unchanged(uint32_t rgb, const char *what) {
    const RgbColor in = hex(rgb);
    const RgbColor out = warm(rgb);
    snprintf(message, sizeof(message), "%s stays %06X, got %02X%02X%02X", what,
             static_cast<unsigned>(rgb), out.R, out.G, out.B);
    check(in.R == out.R && in.G == out.G && in.B == out.B, message);
}

void whitesAndPureColoursStay() {
    unchanged(0x000000, "black");
    unchanged(0xFFFFFF, "white");
    unchanged(0x808080, "grey");
    unchanged(0xFFB46B, "the warm white LED");
    unchanged(0x805A36, "the warm white LED at half");
    unchanged(0xFF0000, "red");
    unchanged(0x00FF00, "green");
    unchanged(0x0000FF, "blue");
    unchanged(0xFF00FF, "magenta");
}

/* What the clock showed: pink instead of red, and a white flash. */
void redsStayRed() {
    for (const uint32_t rgb : {0xFF3B3Bu, 0xFF565Bu, 0xFF5257u}) {
        const RgbwColor before =
            rgbw::convert(hex(rgb), WhiteType::WarmWhite, true);
        const RgbwColor after =
            rgbw::convert(warm(rgb), WhiteType::WarmWhite, true);
        snprintf(message, sizeof(message), "%06X: white %d -> %d, red %d",
                 static_cast<unsigned>(rgb), before.W, after.W, after.R);
        check(before.W > 100 && after.W < 45 && after.R == 255, message);
    }
}

void brightnessIsKept() {
    bool ok = true;
    for (int i = 0; i < 20000; i++) {
        const RgbColor in(rand() % 256, rand() % 256, rand() % 256);
        for (uint8_t w = 0; w < 3; w++) {
            const RgbColor out = picture::toLed(in, static_cast<WhiteType>(w));
            ok = ok && rgbw::max3(in.R, in.G, in.B) ==
                           rgbw::max3(out.R, out.G, out.B);
            ok = ok && out.R <= in.R && out.G <= in.G && out.B <= in.B;
        }
    }
    check(ok, "largest channel kept, no channel gets brighter");
}

/* From red to warm white in single steps: no jump in any channel. */
void noStepInGradients() {
    int largestStep = 0;
    RgbColor last = warm(0xFF0000);
    for (int i = 1; i <= 1000; i++) {
        const RgbColor in(255, (180 * i + 500) / 1000, (107 * i + 500) / 1000);
        const RgbColor out = picture::toLed(in, WhiteType::WarmWhite);
        largestStep = fmax(largestStep, abs(out.G - last.G));
        largestStep = fmax(largestStep, abs(out.B - last.B));
        last = out;
    }
    snprintf(message, sizeof(message), "largest step in a gradient is %d",
             largestStep);
    check(largestStep <= 4, message);
}

void whiteIsBalanced() {
    const float share = .375f;
    const RgbColor wall = picture::balanceWhite(
        warm(0xFFB46B), WhiteType::WarmWhite, share);
    snprintf(message, sizeof(message), "warm white -> %02X%02X%02X", wall.R,
             wall.G, wall.B);
    check(wall.R == 0x60 && wall.G == 0x44 && wall.B == 0x28, message);

    for (const uint32_t rgb : {0xFF3B3Bu, 0x3D8BFFu, 0xA0622Du, 0x3CCF4Eu}) {
        const RgbColor in = warm(rgb);
        const RgbColor out =
            picture::balanceWhite(in, WhiteType::WarmWhite, share);
        snprintf(message, sizeof(message), "%06X stays as it is",
                 static_cast<unsigned>(rgb));
        check(in.R == out.R && in.G == out.G && in.B == out.B, message);
    }

    // Red to warm white: the white channel rises to its limit and stays.
    int highest = 0;
    int lowestAfter = 255;
    for (int i = 0; i <= 1000; i++) {
        const RgbColor c = picture::balanceWhite(
            picture::toLed(RgbColor(255, 180 * i / 1000, 107 * i / 1000),
                           WhiteType::WarmWhite),
            WhiteType::WarmWhite, share);
        const int w = rgbw::convert(c, WhiteType::WarmWhite, true).W;
        highest = fmax(highest, w);
        if (highest > 90) {
            lowestAfter = fmin(lowestAfter, w);
        }
    }
    snprintf(message, sizeof(message), "white in the gradient: %d, then >= %d",
             highest, lowestAfter);
    check(highest <= 99 && lowestAfter >= 88, message);
}

void levelUsesTheWholeRange() {
    const float share = .375f;
    check(picture::balancedLevel(0.f, share) == 0.f &&
              picture::balancedLevel(1.f, share) == 1.f,
          "0 and 100 % stay");
    check(picture::balancedLevel(.4f, 1.f) == .4f, "share 1 changes nothing");
    bool rising = true;
    bool bounded = true;
    for (int i = 1; i <= 100; i++) {
        const float b = i / 100.f;
        const float level = picture::balancedLevel(b, share);
        rising = rising && level > picture::balancedLevel(b - .01f, share);
        // Colours never darker than before, white never above the time.
        bounded = bounded && level >= b && level * share <= b + .0001f;
    }
    check(rising, "every step of the brightness shows");
    check(bounded, "colours not darker, white not brighter than the clock");
}

/* The countdown is drawn with the same steps as a picture. */
void timerColours() {
    auto led = [](RgbColor c) {
        return picture::balanceWhite(picture::toLed(c, WhiteType::WarmWhite),
                                     WhiteType::WarmWhite, .375f);
    };
    const RgbColor red = led(timer::ALERT);
    check(red.R == 255 && red.G < 16 && red.B < 16, "timer: red, not pink");
    const RgbColor orange = led(timer::SECONDS);
    check(orange.R == 255 && orange.G > 45 && orange.G < 90 && orange.B < 8,
          "timer: orange, not yellow");
    const RgbwColor minutes =
        rgbw::convert(led(timer::MINUTES), WhiteType::WarmWhite, true);
    check(minutes.W >= 90 && minutes.W <= 97 && minutes.R < 4 &&
              minutes.G < 4 && minutes.B < 4,
          "timer: minutes on the white LED only, balanced");
    const RgbwColor dim =
        rgbw::convert(led(timer::DIM), WhiteType::WarmWhite, true);
    check(dim.W > 10 && dim.W < minutes.W / 3, "timer: ring stays dim");
}

} // namespace

int main() {
    timerColours();
    whiteIsBalanced();
    levelUsesTheWholeRange();
    whitesAndPureColoursStay();
    redsStayRed();
    brightnessIsKept();
    noStepInGradients();
    return report("picture color");
}
