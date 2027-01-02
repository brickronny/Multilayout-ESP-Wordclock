#pragma once

#include "LedStripInterface.h"
#include <math.h>

/*
 * Keeps the LED strip within a current budget (issue #625).
 *
 * Wraps the real strip and remembers the colour every pixel was asked for.
 * On show() it estimates the frame's current from those values - each channel
 * draws milliAmpsPerChannel at 255, linearly - and, if the estimate exceeds
 * the limit, scales every channel of every pixel by the same factor before
 * handing the frame to the real strip. Colours keep their ratios; frames below
 * the limit pass through unchanged.
 *
 * The requested values are kept unscaled, so a frame that is shown again
 * (scrolling text, idle loops) is not dimmed a second time, and a lighter
 * frame after a heavy one is at full brightness again.
 *
 * The estimate covers the LED channels only. Leave headroom for the
 * controller and the LEDs' idle current when choosing the limit, e.g. 4000 mA
 * on a 5 A supply.
 *
 * It is also the output stage of the clock, so it is always in place (a limit
 * of 0 turns the limiting off):
 * - It keeps the requested levels as floats. Dimming and fading scale these
 *   and round once, so a colour keeps its mix down to the lowest levels.
 * - setOutputLevel() fades the whole output in or out, like a smart bulb.
 *   While fading out it holds the last frame: the clock has already drawn
 *   the dark one, which would otherwise cut the fade short.
 */
class PowerLimitedLedStrip : public LedStripInterface {
public:
    /* Share of the output level as seen by the eye; the LEDs get level^2.2. */
    static constexpr float PERCEPTUAL_GAMMA = 2.2f;
    /* Shortest time between two frames of a fade, in ms. */
    static const uint32_t FADE_FRAME_MS = 10;

    PowerLimitedLedStrip(LedStripInterface *inner, uint16_t pixelCount,
                         uint32_t limitMilliAmps, uint16_t milliAmpsPerChannel)
        : m_inner(inner), m_pixelCount(pixelCount),
          m_limitMilliAmps(limitMilliAmps),
          m_milliAmpsPerChannel(milliAmpsPerChannel),
          m_requested(new rgbw::RgbwF[pixelCount]) {
        clearAll();
    }

    ~PowerLimitedLedStrip() override {
        delete[] m_requested;
        delete m_inner;
    }

    PowerLimitedLedStrip(const PowerLimitedLedStrip &) = delete;
    PowerLimitedLedStrip &operator=(const PowerLimitedLedStrip &) = delete;

    void setRgbPixel(uint16_t index, HsbColor color) override {
        if (index >= m_pixelCount || m_hold) {
            return;
        }
        float r, g, b;
        rgbw::hsbToRgb(color, r, g, b);
        m_requested[index].R = r * 255.f;
        m_requested[index].G = g * 255.f;
        m_requested[index].B = b * 255.f;
        m_requested[index].W = 0.f;
    }

    void setRgbwPixel(uint16_t index, RgbwColor color) override {
        if (index < m_pixelCount && !m_hold) {
            m_requested[index].R = color.R;
            m_requested[index].G = color.G;
            m_requested[index].B = color.B;
            m_requested[index].W = color.W;
        }
    }

    void setRgbwPixelF(uint16_t index, const rgbw::RgbwF &color) override {
        if (index < m_pixelCount && !m_hold) {
            m_requested[index] = color;
        }
    }

    void clearPixel(uint16_t index) override {
        if (index < m_pixelCount && !m_hold) {
            m_requested[index] = rgbw::RgbwF();
        }
    }

    void show() override {
        const float gain = outputGain();
        float channelSum = 0.f;
        for (uint16_t i = 0; i < m_pixelCount; i++) {
            const rgbw::RgbwF &c = m_requested[i];
            channelSum += (c.R + c.G + c.B + c.W) * gain;
        }

        // mA = channelSum / 255 * milliAmpsPerChannel
        const float demand = channelSum * m_milliAmpsPerChannel;
        const float budget = static_cast<float>(m_limitMilliAmps) * 255.f;
        m_lastEstimateMilliAmps = static_cast<uint32_t>(demand / 255.f + .5f);

        const bool limit = m_limitMilliAmps > 0 && demand > budget;
        // Limited frames round down, so they never exceed the budget.
        const float factor = limit ? gain * budget / demand : gain;
        for (uint16_t i = 0; i < m_pixelCount; i++) {
            const rgbw::RgbwF &c = m_requested[i];
            RgbwColor out;
            out.R = level(c.R * factor, limit);
            out.G = level(c.G * factor, limit);
            out.B = level(c.B * factor, limit);
            out.W = level(c.W * factor, limit);
            m_inner->setRgbwPixel(i, out);
        }
        m_inner->show();
    }

    void setOutputLevel(float target, uint16_t rampMs,
                        uint32_t nowMs) override {
        target = target < 0.f ? 0.f : (target > 1.f ? 1.f : target);
        m_from = currentLevel(nowMs);
        m_to = target;
        m_startMs = nowMs;
        m_rampMs = rampMs;
        m_hold = m_to < m_from;
        if (rampMs == 0 || m_from == m_to) {
            finishFade();
            show();
            return;
        }
        m_fading = true;
    }

    void tick(uint32_t nowMs) override {
        if (!m_fading || nowMs - m_lastFrameMs < FADE_FRAME_MS) {
            return;
        }
        m_lastFrameMs = nowMs;
        m_level = currentLevel(nowMs);
        if (nowMs - m_startMs >= m_rampMs) {
            finishFade();
        }
        show();
    }

    /* Perceived output level 0..1, 1 when no fade has dimmed it. */
    float outputLevel() const { return m_level; }
    bool fading() const { return m_fading; }

    /* Estimated current of the last frame before limiting, in mA. */
    uint32_t lastEstimateMilliAmps() const { return m_lastEstimateMilliAmps; }

private:
    static uint8_t level(float value, bool roundDown) {
        if (value <= 0.f) {
            return 0;
        }
        if (value >= 255.f) {
            return 255;
        }
        return static_cast<uint8_t>(roundDown ? value : value + .5f);
    }

    float outputGain() const {
        if (m_level >= 1.f) {
            return 1.f;
        }
        return powf(m_level, PERCEPTUAL_GAMMA);
    }

    float currentLevel(uint32_t nowMs) const {
        if (!m_fading || m_rampMs == 0) {
            return m_level;
        }
        const uint32_t elapsed = nowMs - m_startMs;
        if (elapsed >= m_rampMs) {
            return m_to;
        }
        return m_from + (m_to - m_from) * elapsed / m_rampMs;
    }

    void finishFade() {
        m_fading = false;
        m_level = m_to;
        if (m_hold) {
            // Faded out: the held frame is gone, what comes next is drawn.
            m_hold = false;
            clearAll();
        }
    }

    void clearAll() {
        for (uint16_t i = 0; i < m_pixelCount; i++) {
            m_requested[i] = rgbw::RgbwF();
        }
    }

    LedStripInterface *m_inner;
    uint16_t m_pixelCount;
    uint32_t m_limitMilliAmps;
    uint16_t m_milliAmpsPerChannel;
    rgbw::RgbwF *m_requested;
    uint32_t m_lastEstimateMilliAmps = 0;

    float m_level = 1.f;
    float m_from = 1.f;
    float m_to = 1.f;
    uint32_t m_startMs = 0;
    uint32_t m_rampMs = 0;
    uint32_t m_lastFrameMs = 0;
    bool m_fading = false;
    bool m_hold = false;
};
