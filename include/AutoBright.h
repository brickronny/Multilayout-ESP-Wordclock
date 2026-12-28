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
 * - withOffset(): the user's correction in steps, each 15 % brighter or
 *   darker, so a step looks the same in a dark and in a bright room.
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

// The user's offset in steps, and what one step multiplies the gain with.
constexpr int8_t OFFSET_MAX = 10;
constexpr float OFFSET_RATIO = 1.15f;

/*
 * Stored as 1..21, so both erased flash (0xFF) and a zeroed byte from an older
 * build mean "no offset".
 */
inline uint8_t encodeOffset(int offset) {
    if (offset > OFFSET_MAX) {
        offset = OFFSET_MAX;
    } else if (offset < -OFFSET_MAX) {
        offset = -OFFSET_MAX;
    }
    return static_cast<uint8_t>(offset + OFFSET_MAX + 1);
}

inline int8_t decodeOffset(uint8_t stored) {
    if (stored == 0 || stored > 2 * OFFSET_MAX + 1) {
        return 0;
    }
    return static_cast<int8_t>(stored - OFFSET_MAX - 1);
}

// The gain to show: may leave min..max, but stays visible and within 100 %.
inline float withOffset(float gain, int8_t offset) {
    if (offset == 0) {
        return gain;
    }
    const float shown = gain * powf(OFFSET_RATIO, offset);
    return shown < 1.0f ? 1.0f : (shown > 100.0f ? 100.0f : shown);
}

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
