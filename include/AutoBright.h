#pragma once

#include <math.h>
#include <stdint.h>

/*
 * Automatic brightness: ambient light -> LED gain, without the hardware.
 *
 * The light comes from the clock's own sensor (BH1750 or LDR) or, with
 * AutoBrightInput::Mqtt, from outside (<prefix>/lux/set, e.g. a motion
 * detector in Home Assistant). Either way the gain is derived the same way:
 *
 * - gainForLux(): linear from min (0 lx) to max (peak lx), clamped.
 * - acceptTarget(): a dead band, so sensor noise around a value does not make
 *   the clock hunt; the limits are always reached.
 * - nextGain(): the shown gain follows the target in small relative steps once
 *   per second (the word clock redraws once per second), so a light switched
 *   on or off fades the clock over a few seconds instead of a jump.
 */

enum class AutoBrightInput : uint8_t {
    Sensor = 0, // BH1750 if found, otherwise LDR
    Mqtt = 1,   // lux value received on <prefix>/lux/set
};

inline bool autoBrightInputIsValid(uint32_t value) {
    return value <= static_cast<uint32_t>(AutoBrightInput::Mqtt);
}

namespace autobright {

// Gain changes smaller than this (percentage points) are ignored.
constexpr float DEAD_BAND = 2.0f;
// Per step the gain changes by at most this factor ...
constexpr float STEP_RATIO = 1.12f;
// ... and at least this many percentage points (so it also leaves 0 %).
constexpr float MIN_STEP = 0.5f;

inline float gainForLux(float lux, float minGain, float maxGain, float peak) {
    const float lower = fminf(minGain, maxGain);
    const float upper = fmaxf(minGain, maxGain);
    if (peak <= 0.0f) {
        return upper;
    }
    if (lux < 0.0f) {
        lux = 0.0f;
    }
    float gain = minGain + (maxGain - minGain) * (lux / peak);
    if (gain < lower) {
        gain = lower;
    }
    if (gain > upper) {
        gain = upper;
    }
    return gain;
}

// Whether a newly measured gain replaces the current target.
inline bool acceptTarget(float target, float candidate, float minGain,
                         float maxGain) {
    if (fabsf(candidate - target) >= DEAD_BAND) {
        return true;
    }
    const float lower = fminf(minGain, maxGain);
    const float upper = fmaxf(minGain, maxGain);
    // Always settle exactly on a limit once the light is past it.
    return candidate != target && (candidate <= lower || candidate >= upper);
}

// One step of the shown gain towards the target.
inline float nextGain(float current, float target) {
    const float diff = target - current;
    if (fabsf(diff) <= MIN_STEP) {
        return target;
    }
    float step = current * (STEP_RATIO - 1.0f);
    if (step < MIN_STEP) {
        step = MIN_STEP;
    }
    if (fabsf(diff) <= step) {
        return target;
    }
    return diff > 0 ? current + step : current - step;
}

} // namespace autobright
