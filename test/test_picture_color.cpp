/*
 * picture::toLed(): screen colours of pictures -> LED levels.
 */

#include "PictureColor.h"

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

} // namespace

int main() {
    whitesAndPureColoursStay();
    redsStayRed();
    brightnessIsKept();
    noStepInGradients();
    return report("picture color");
}
