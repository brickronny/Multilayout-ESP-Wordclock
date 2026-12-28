/*
 * Automatic brightness: lux -> gain mapping, dead band and the gradual
 * approach of the shown gain (AutoBright.h).
 */

#include "AutoBright.h"

#include "support/check.h"

namespace {

using namespace autobright;

void mappingIsLinearAndClamped() {
    check(gainForLux(0, 10, 80, 750) == 10, "0 lx gives the minimum");
    check(gainForLux(750, 10, 80, 750) == 80, "peak gives the maximum");
    check(fabsf(gainForLux(375, 10, 80, 750) - 45) < 0.01f, "half way is linear");
    check(gainForLux(5000, 10, 80, 750) == 80, "above the peak stays at max");
    check(gainForLux(-3, 10, 80, 750) == 10, "negative lux counts as dark");
    check(gainForLux(100, 50, 50, 750) == 50, "min == max is constant");
    check(gainForLux(0, 80, 10, 750) == 80, "inverted range is respected");
    check(gainForLux(750, 80, 10, 750) == 10, "inverted range, bright end");
    check(gainForLux(100, 10, 80, 0) == 80, "a zero peak cannot divide by zero");
}

void deadBandIgnoresNoise() {
    check(!acceptTarget(40, 41.5f, 10, 80), "1.5 points of noise are ignored");
    check(acceptTarget(40, 42, 10, 80), "2 points are a real change");
    check(acceptTarget(40, 37.9f, 10, 80), "also downwards");
    check(acceptTarget(11, 10, 10, 80), "the minimum is always reached");
    check(acceptTarget(79, 80, 10, 80), "the maximum is always reached");
    check(!acceptTarget(10, 10, 10, 80), "no change, nothing to accept");
}

int stepsUntil(float from, float to) {
    float gain = from;
    int steps = 0;
    while (gain != to && steps < 1000) {
        const float next = nextGain(gain, to);
        if (gain > 0 && fabsf(next - gain) > gain * (STEP_RATIO - 1.0f) + MIN_STEP) {
            check(false, "a step is never larger than the allowed ratio");
        }
        gain = next;
        steps++;
    }
    return steps;
}

void gainApproachesGradually() {
    check(nextGain(40, 40) == 40, "at the target nothing moves");
    check(nextGain(40, 40.3f) == 40.3f, "tiny differences are taken at once");
    check(nextGain(40, 80) > 40 && nextGain(40, 80) < 46, "one step up is small");
    check(nextGain(80, 10) < 80 && nextGain(80, 10) > 70, "one step down is small");
    check(nextGain(0, 50) == MIN_STEP, "from 0 % it still starts moving");

    const int up = stepsUntil(10, 80);
    const int down = stepsUntil(80, 10);
    check(up >= 10 && up <= 30, "10 -> 80 % takes between 10 and 30 s");
    check(down >= 10 && down <= 30, "80 -> 10 % takes between 10 and 30 s");
    check(stepsUntil(0, 100) < 1000, "0 -> 100 % arrives");
    check(stepsUntil(100, 0) < 1000, "100 -> 0 % arrives");
}

void inputValidation() {
    check(autoBrightInputIsValid(0), "sensor is valid");
    check(autoBrightInputIsValid(1), "mqtt is valid");
    check(!autoBrightInputIsValid(2), "2 is not");
    check(!autoBrightInputIsValid(255), "erased flash (0xFF) is not");
}

void offsetCorrectsTheGain() {
    check(withOffset(26, 0) == 26, "no offset changes nothing");
    check(fabsf(withOffset(26, 1) - 29.9f) < .01f, "one step up is 15 %");
    check(fabsf(withOffset(withOffset(26, 3), -3) - 26) < .01f,
          "steps down undo steps up");
    check(withOffset(80, 10) == 100, "never above 100 %");
    check(withOffset(2, -10) == 1, "never dark");
    bool same = true;
    for (int i = -OFFSET_MAX; i <= OFFSET_MAX; i++) {
        same = same && decodeOffset(encodeOffset(i)) == i;
    }
    check(same, "stored and read back");
    check(decodeOffset(0) == 0 && decodeOffset(255) == 0,
          "settings from an older build have no offset");
    check(decodeOffset(encodeOffset(50)) == 10 &&
              decodeOffset(encodeOffset(-50)) == -10,
          "limited to the range");
}

} // namespace

int main() {
    offsetCorrectsTheGain();
    mappingIsLinearAndClamped();
    deadBandIgnoresNoise();
    gainApproachesGradually();
    inputValidation();
    return report("auto bright");
}
