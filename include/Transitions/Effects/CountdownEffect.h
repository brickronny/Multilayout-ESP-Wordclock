#pragma once

#include "Led.h"
#include "Render/ColorStage.h"
#include "Transitions/TransitionEffect.h"
#include <Arduino.h>

/*
 * The last minute of the year: 59 down to 0, each number in its own hue. The
 * number comes from the wall clock (59 - second), not from counting steps: the
 * animation can be restarted during the minute (a redraw of the clock face
 * does that), which used to put the count back to 59 and, with a restart every
 * second, froze it there. The fireworks take over with the next minute.
 */
class CountdownEffect : public ITransitionEffect {
public:
    uint16_t step(TransitionContext &context) override {
        if (context.time == nullptr) {
            return 0;
        }
        if (context.phase == 1) {
            context.delayMs = 50;
            m_shown = -1;
        }

        const int8_t second = static_cast<int8_t>(context.time->tm_sec);
        const int8_t number = second >= 59 ? 0 : 59 - second;
        if (number != m_shown) {
            m_shown = number;
            m_countDown = number;
            context.out.fill(context.background);
            drawNumber(context);
        }
        // Never 0 (done): the schedule ends the countdown with the minute.
        return context.phase < 60000 ? context.phase + 1 : context.phase;
    }

private:
    void drawNumber(TransitionContext &context) {
        HsbColor color1 = HsbColor(context.foreground);
        HsbColor color2 = HsbColor(context.foreground);
        color1.H = colorStage.nextHue();
        color2.H = colorStage.nextHue();

        char seconds[8];
        snprintf(seconds, sizeof(seconds), "%d", m_countDown);

        const NumberFont numberFont =
            numberFontFor(context.out.cols(), context.out.rows());
        const unsigned char digit0 = numberFont.glyph(seconds[0]);
        const unsigned char digit1 = numberFont.glyph(seconds[1]);

        const bool isSingleDigit = m_countDown < 10;
        const uint8_t usedWidth =
            isSingleDigit ? numberFont.width : numberFont.width * 2 + 1;
        const uint8_t offsetRow =
            context.out.rows() > numberFont.height
                ? (context.out.rows() - numberFont.height) / 2
                : 0;
        const uint8_t offsetLetter0 = context.out.cols() > usedWidth
                                          ? (context.out.cols() - usedWidth) / 2
                                          : 0;
        const uint8_t offsetLetter1 = offsetLetter0 + numberFont.width + 1;

        for (uint8_t row = 0; row < numberFont.height; row++) {
            for (uint8_t col = 0; col < numberFont.width; col++) {
                if (isSingleDigit) {
                    setPixelForChar(context, col, row, offsetLetter0, offsetRow,
                                    digit0, color1, numberFont.font);
                } else {
                    setPixelForChar(context, col, row, offsetLetter0, offsetRow,
                                    digit0, color1, numberFont.font);
                    setPixelForChar(context, col, row, offsetLetter1, offsetRow,
                                    digit1, color2, numberFont.font);
                }
            }
        }
    }

    static void setPixelForChar(TransitionContext &context, uint8_t col,
                                uint8_t row, uint8_t offsetCol,
                                uint8_t offsetRow, unsigned char character,
                                HsbColor color, fontSize font) {
        if (!led.getCharCol(font, col, row, character)) {
            return;
        }
        if ((row + offsetRow < context.out.rows()) &&
            (col + offsetCol < context.out.cols())) {
            context.out[row + offsetRow][col + offsetCol].changeRgb(color);
        }
    }

    int8_t m_shown = -1;
    int8_t m_countDown = 59;
};
