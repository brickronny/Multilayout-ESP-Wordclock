/*
 * Color temperature -> hue/saturation (ColorTemperature.h). The expected
 * values come from the web interface's slider (kelvinToHex + hexToHsv in
 * webpage/script.js), so Home Assistant and the slider give the same color.
 */

#include "ColorTemperature.h"

#include "support/check.h"

namespace {

using namespace colortemp;

void matchesWebInterface() {
    // node -e with kelvinToHex/hexToHsv from script.js:
    // 2200 K -> #ff9227 -> 30°/85 %, 3000 K -> #ffb16e -> 28°/57 %,
    // 4000 K -> #ffcea6 -> 27°/35 %, 6600 K -> #fffffd -> 60°/1 %,
    // 10000 K -> #cadaff -> 222°/21 %
    HueSat c = kelvinToHueSat(2200);
    check(c.hue == 30 && c.saturation == 85, "2200 K like the slider");
    c = kelvinToHueSat(3000);
    check(c.hue == 28 && c.saturation == 57, "3000 K like the slider");
    c = kelvinToHueSat(4000);
    check(c.hue == 27 && c.saturation == 35, "4000 K like the slider");
    c = kelvinToHueSat(6600);
    check(c.saturation == 1, "6600 K is (almost) neutral white");
    c = kelvinToHueSat(10000);
    check(c.hue == 222 && c.saturation == 21, "10000 K is bluish");
}

void clampsToRange() {
    check(clampKelvin(1000) == MIN_KELVIN, "too warm is clamped");
    check(clampKelvin(50000) == MAX_KELVIN, "too cold is clamped");
    check(clampKelvin(3000) == 3000, "inside the range unchanged");
    const HueSat low = kelvinToHueSat(500);
    const HueSat min = kelvinToHueSat(MIN_KELVIN);
    check(low.hue == min.hue && low.saturation == min.saturation,
          "conversion clamps as well");
}

void recognisesItsOwnColor() {
    const HueSat c = kelvinToHueSat(3000);
    check(matchesKelvin(c.hue / 360.0f, c.saturation / 100.0f, 3000),
          "own color is recognised");
    check(!matchesKelvin(0.5f, c.saturation / 100.0f, 3000),
          "another hue is not");
    check(!matchesKelvin(c.hue / 360.0f, 1.0f, 3000),
          "another saturation is not");
}

} // namespace

int main() {
    matchesWebInterface();
    clampsToRange();
    recognisesItsOwnColor();
    return report("color temperature");
}
