/*
 * screencolor: colours from Home Assistant are screen colours; on the linear
 * LEDs their small channels must shrink (gamma 2.2), or a panel's "red"
 * (204/0/30) shows purple. Whites stay, and the requested colour is what is
 * reported back.
 */

#include "ScreenColor.h"

#include "support/check.h"

#include <initializer_list>
#include <math.h>

namespace {

screencolor::HueSat fromRgb(float r, float g, float b) {
    const HsbColor hsb(RgbColor(static_cast<uint8_t>(r), static_cast<uint8_t>(g),
                                static_cast<uint8_t>(b)));
    return {hsb.H, hsb.S};
}

void channels(screencolor::HueSat c, float &r, float &g, float &b) {
    rgbw::hsbToRgb(HsbColor(c.h, c.s, 1.f), r, g, b);
}

void panelRedBecomesRed() {
    // What the GVS wheel sent for red (02.01.2027).
    const screencolor::HueSat in = fromRgb(204, 0, 30);
    float r, g, b;
    channels(in, r, g, b);
    check(b / r > .14f, "as sent: about 15 % blue on linear LEDs");
    channels(screencolor::toLed(in.h, in.s, WhiteType::WarmWhite), r, g, b);
    check(b / r < .02f, "corrected: blue below 2 % - red, not purple");
    check(r > .99f, "the largest channel stays");
}

void pureColoursStay() {
    for (float hue : {0.f, 1.f / 3, 2.f / 3}) {
        const screencolor::HueSat out =
            screencolor::toLed(hue, 1.f, WhiteType::WarmWhite);
        check(fabsf(out.h - hue) < .001f && fabsf(out.s - 1.f) < .001f,
              "pure red, green, blue unchanged");
    }
}

void whitesStay() {
    // The white LED's own colour and white itself are meant literally.
    const screencolor::HueSat warm = fromRgb(255, 180, 107);
    const screencolor::HueSat out =
        screencolor::toLed(warm.h, warm.s, WhiteType::WarmWhite);
    check(fabsf(out.s - warm.s) < .01f, "warm white keeps its saturation");
    const screencolor::HueSat white =
        screencolor::toLed(0.f, 0.f, WhiteType::WarmWhite);
    check(white.s == 0.f, "white stays white");
}

void reportsWhatWasAsked() {
    screencolor::Memory memory;
    const screencolor::HueSat asked = fromRgb(204, 0, 30);
    const screencolor::HueSat shown =
        screencolor::toLed(asked.h, asked.s, WhiteType::WarmWhite);
    memory.remember(asked, shown);
    const screencolor::HueSat r1 = memory.report(shown.h, shown.s);
    check(r1.h == asked.h && r1.s == asked.s,
          "while shown: the requested colour is reported");
    const screencolor::HueSat r2 = memory.report(.5f, .5f);
    check(r2.h == .5f && r2.s == .5f,
          "another colour (web interface, colour temperature): reported as is");
}

} // namespace

int main() {
    panelRedBecomesRed();
    pureColoursStay();
    whitesStay();
    reportsWhatWasAsked();
    return report("screen color");
}
