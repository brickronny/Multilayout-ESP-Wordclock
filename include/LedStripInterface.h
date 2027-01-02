#pragma once

#include "RgbwConversion.h"
#include "WordClockState.h"
#include <Arduino.h>
#include <NeoPixelBus.h>

class LedStripInterface {
public:
    virtual ~LedStripInterface() = default;
    virtual void setRgbPixel(uint16_t index, HsbColor color) = 0;
    virtual void setRgbwPixel(uint16_t index, RgbwColor color) = 0;
    virtual void clearPixel(uint16_t index) = 0;
    virtual void show() = 0;

    /* Unrounded levels; strips that keep no float buffer round right away. */
    virtual void setRgbwPixelF(uint16_t index, const rgbw::RgbwF &color) {
        setRgbwPixel(index, rgbw::toRgbw(color));
    }

    /*
     * Fade the whole output towards `target` (0..1) over rampMs. Only the
     * output stage implements it; a bare strip switches at once.
     */
    virtual void setOutputLevel(float target, uint16_t rampMs,
                                uint32_t nowMs) {}

    /* Advances a running fade; call every loop pass. */
    virtual void tick(uint32_t nowMs) {}
};
