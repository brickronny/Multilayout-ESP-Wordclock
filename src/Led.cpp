#include "Led.h"
#include <math.h>

#include "Config.h"
#include "Font.h"
#include "LedStripInterface.h"
#include "NeoMultiFeature.hpp"
#include "RgbwConversion.h"
#include "Symbols.h"
#include "WordClockState.h"
#include "WordClockTypes/ClockType.hpp"
#include <Arduino.h>

// Led itself addresses the front through the global usedClockType.
extern ClockType *usedClockType;

#include "Render/ColorStage.h"
#include "Render/RenderPipeline.h"

extern Led led;
extern RenderPipeline renderPipeline;
extern LedStripInterface *activeLedStrip;


//------------------------------------------------------------------------------
// Helper Functions
//------------------------------------------------------------------------------

/* Based on https://graphics.stanford.edu/~seander/bithacks.html */

uint8_t Led::reverse8BitOrder(uint8_t x) {
    x = ((x >> 1) & 0x55) | ((x << 1) & 0xAA);
    x = ((x >> 2) & 0x33) | ((x << 2) & 0xCC);
    return (x >> 4) | (x << 4);
}

//------------------------------------------------------------------------------

/* Based on https://graphics.stanford.edu/~seander/bithacks.html */

uint32_t Led::reverse32BitOrder(uint32_t x) {
    x = (((x & 0xaaaaaaaa) >> 1) | ((x & 0x55555555) << 1));
    x = (((x & 0xcccccccc) >> 2) | ((x & 0x33333333) << 2));
    x = (((x & 0xf0f0f0f0) >> 4) | ((x & 0x0f0f0f0f) << 4));
    x = (((x & 0xff00ff00) >> 8) | ((x & 0x00ff00ff) << 8));
    return ((x >> 16) | (x << 16));
}

//------------------------------------------------------------------------------

void Led::checkIfHueIsOutOfBound(uint16_t &hue) {
    if (hue >= 360) {
        hue = 0;
    }
}

//------------------------------------------------------------------------------

bool Led::getCharCol(fontSize font, uint8_t col, uint8_t row,
                     unsigned char uChar) {
    switch (font) {
    case normalSizeASCII:
        return pgm_read_byte(&(font_7x5[uChar][col])) & (1u << row);
        break;

    case smallSizeNumbers:
        return pgm_read_byte(&(font_5x3[uChar][col])) & (1u << row);
        break;

    default:
        return false;
        break;
    }
}

//------------------------------------------------------------------------------

void Led::applyMirroringAndReverseIfDefined() {
    if (G.layoutVariant[ReverseMinDirection]) {
        mirrorMinuteArrayVertical();
    }
    if (G.layoutVariant[MirrorVertical]) {
        mirrorFrontMatrixVertical();
    }
    if (G.layoutVariant[MirrorHorizontal]) {
        mirrorFrontMatrixHorizontal();
    }
}

//------------------------------------------------------------------------------

void Led::resetFrontMatrixBuffer() {
    for (uint8_t i = 0; i < usedClockType->rowsWordMatrix(); i++) {
        frontMatrix[i] = 0;
    }
    ClockType::resetWordIds();
}

//------------------------------------------------------------------------------
// Brightness Functions
//------------------------------------------------------------------------------

float Led::setBrightnessAuto(float val) {
    // G.hh contains time-dependent brightness values in %.
    return (val * ledGain) / 100.f;
}

//------------------------------------------------------------------------------

uint8_t Led::getCurrentManualBrightnessSetting() {
    // Set Brighness hour dependent
    if (_hour < 6) {
        return G.h24;
    } else if (_hour < 8) {
        return G.h6;
    } else if (_hour < 12) {
        return G.h8;
    } else if (_hour < 16) {
        return G.h12;
    } else if (_hour < 18) {
        return G.h16;
    } else if (_hour < 20) {
        return G.h18;
    } else if (_hour < 22) {
        return G.h20;
    } else {
        return G.h22;
    }
}

//------------------------------------------------------------------------------

HsbColor Led::getColorbyPositionWithAppliedBrightness(ColorPosition position) {
    HsbColor color = G.color[position];

    if (G.autoBrightEnabled == 1) {
        color.B = setBrightnessAuto(color.B);
    } else {
        color.B *= getCurrentManualBrightnessSetting() / 100.f;
    }
    return color;
}

//------------------------------------------------------------------------------
// Manipulate Functions
//------------------------------------------------------------------------------

void Led::mirrorMinuteArrayVertical() {
    minuteArray = reverse8BitOrder(minuteArray);
    minuteArray >>= 4;
}

//------------------------------------------------------------------------------

void Led::mirrorFrontMatrixVertical() {
    const uint8_t cols = usedClockType->colsWordMatrix();
    for (uint8_t row = 0; row < usedClockType->rowsWordMatrix(); row++) {
        frontMatrix[row] = reverse32BitOrder(frontMatrix[row]);
        frontMatrix[row] >>= (32 - cols);

        // Keep the word tags aligned with the cells they describe.
        if (cols <= MAX_COL_SIZE) {
            for (uint8_t col = 0; col < cols / 2; col++) {
                const uint8_t tmp = frontWordId[row][col];
                frontWordId[row][col] = frontWordId[row][cols - 1 - col];
                frontWordId[row][cols - 1 - col] = tmp;
            }
        }
    }
}

//------------------------------------------------------------------------------

void Led::mirrorFrontMatrixHorizontal() {
    const uint8_t rows = usedClockType->rowsWordMatrix();
    uint32_t tempMatrix[MAX_ROW_SIZE] = {0};
    memcpy(&tempMatrix, &frontMatrix, sizeof tempMatrix);
    for (uint8_t row = 0; row < rows; row++) {
        frontMatrix[row] = tempMatrix[rows - row - 1];
    }

    // Keep the word tags aligned with the cells they describe.
    for (uint8_t row = 0; row < rows / 2; row++) {
        for (uint8_t col = 0; col < MAX_COL_SIZE; col++) {
            const uint8_t tmp = frontWordId[row][col];
            frontWordId[row][col] = frontWordId[rows - 1 - row][col];
            frontWordId[rows - 1 - row][col] = tmp;
        }
    }
}

//------------------------------------------------------------------------------

void Led::shiftColumnToRight() {
    for (uint8_t row = 0; row < MAX_ROW_SIZE; row++) {
        frontMatrix[row] <<= 1;
    }
}

//------------------------------------------------------------------------------
// Pixel set Functions
//------------------------------------------------------------------------------

/* What the output stage was last told: faded in or out. */
static bool outputOn = true;

void Led::tick() {
    if (activeLedStrip == nullptr) {
        return;
    }
    const uint32_t now = millis();
    // Brightness set from 0 to more (or back) without setState(): the output
    // follows, so a dark clock never stays dark because of a fade.
    const bool on = getState();
    if (on != outputOn) {
        outputOn = on;
        activeLedStrip->setOutputLevel(on ? 1.f : 0.f,
                                       on ? LED_FADE_ON_MS : LED_FADE_OFF_MS,
                                       now);
    }
    activeLedStrip->tick(now);
}

//------------------------------------------------------------------------------

void Led::setState(const bool newState) {
    static float storedBrightness[ColorPositionCount];
    static bool hasStoredBrightness = false;

    if (newState == getState()) {
        return;
    }

    // First, so a fade-out holds the frame the clock shows right now.
    if (activeLedStrip != nullptr) {
        activeLedStrip->setOutputLevel(
            newState ? 1.f : 0.f, newState ? LED_FADE_ON_MS : LED_FADE_OFF_MS,
            millis());
    }
    outputOn = newState;

    if (newState) {
        for (uint8_t i = 0; i < ColorPositionCount; i++) {
            G.color[i].B = hasStoredBrightness ? storedBrightness[i] : 1.f;
        }
    } else {
        for (uint8_t i = 0; i < ColorPositionCount; i++) {
            storedBrightness[i] = G.color[i].B;
            G.color[i].B = 0.f;
        }
        hasStoredBrightness = true;

        clear();
        show();
    }

    parametersChanged = true;
}

//------------------------------------------------------------------------------

void Led::setPixel(uint16_t ledIndex, HsbColor color) {
    if (G.Colortype == Grbw) {
        // Float all the way to the LED levels: dimming before the white
        // channel is split off would decide the mix by rounding.
        activeLedStrip->setRgbwPixelF(
            ledIndex, rgbw::convertF(color, G.wType, RGBW_MAXIMIZE_OUTPUT));
    } else {
        activeLedStrip->setRgbPixel(ledIndex, color);
    }
}

//------------------------------------------------------------------------------

void Led::setPixel(uint8_t row, uint8_t col, HsbColor color) {
    const uint8_t numLEDsPerLetter = getLedsPerLetter(G.buildTypeDef);
    uint16_t ledIndex = usedClockType->getFrontMatrixIndex(row, col);
    for (int i = 0; i < numLEDsPerLetter; i++) {
        setPixel(ledIndex * numLEDsPerLetter + i, color);
    }
}

//------------------------------------------------------------------------------

/*
 * Every mode except the two rainbows paints its lit pixels here - the seconds,
 * the digital clock, the scrolling text, the plain colour - so this is where
 * they pick up the gradient. The word clock reaches the strip through the
 * render pipeline instead and is coloured there.
 *
 * Only the foreground ramps: the background is one colour by definition, and
 * inverting the ramp behind the letters would be noise, not a gradient.
 */

void Led::setbyFrontMatrix(ColorPosition colorPosition,
                           bool applyMirrorAndReverse) {
    if (applyMirrorAndReverse) {
        applyMirroringAndReverseIfDefined();
    }
    const HsbColor displayedColor =
        getColorbyPositionWithAppliedBrightness(colorPosition);
    const bool ramp =
        (colorPosition == Foreground) && colorStage.foregroundIsGradient();
    const HsbColor rampEnd =
        ramp ? getColorbyPositionWithAppliedBrightness(GradientEnd)
             : displayedColor;

    const uint8_t rows = usedClockType->rowsWordMatrix();
    for (uint8_t row = 0; row < rows; row++) {
        const HsbColor rowColor =
            ramp ? gradientColorAt(displayedColor, rampEnd, row, rows)
                 : displayedColor;

        for (uint8_t col = 0; col < usedClockType->colsWordMatrix(); col++) {
            bool boolSetPixel = usedClockType->getFrontMatrixPixel(row, col);
            if (colorPosition == Background) {
                boolSetPixel = !boolSetPixel;
            }

            if (boolSetPixel) {
                setPixel(row, col, rowColor);
            } else if (colorPosition != Background) {
                clearPixel(row, col);
            }
        }
    }
}

//------------------------------------------------------------------------------

/*
 * Callers that bring their own colours rather than reading them from the
 * configuration - the symbol mode dims to effectBri, the firework picks a hue
 * per rocket. Passing the same colour twice paints it flat.
 */

void Led::setbyFrontMatrixGradient(HsbColor from, HsbColor to,
                                   bool applyMirrorAndReverse) {
    if (applyMirrorAndReverse) {
        applyMirroringAndReverseIfDefined();
    }
    const bool ramp = (from.H != to.H) || (from.S != to.S) || (from.B != to.B);

    const uint8_t rows = usedClockType->rowsWordMatrix();
    for (uint8_t row = 0; row < rows; row++) {
        const HsbColor rowColor =
            ramp ? gradientColorAt(from, to, row, rows) : from;

        for (uint8_t col = 0; col < usedClockType->colsWordMatrix(); col++) {
            if (usedClockType->getFrontMatrixPixel(row, col)) {
                setPixel(row, col, rowColor);
            }
        }
    }
}

//------------------------------------------------------------------------------

void Led::setbyColorMatrix(const ColorMatrix &matrix) {
    for (uint8_t row = 0; row < matrix.rows(); row++) {
        for (uint8_t col = 0; col < matrix.cols(); col++) {
            const RgbfColor &cell = matrix[row][col];
            setPixel(mirroredRow(row, matrix.rows()),
                     mirroredCol(col, matrix.cols()),
                     cellColor(RgbColor(cell.R, cell.G, cell.B)));
        }
    }
}

//------------------------------------------------------------------------------

/*
 * The face holds 8-bit colours with the brightness already applied. A dim warm
 * white is then something like (7, 3, 0): the hue is lost, and converted as it
 * stands the white LED would drop out. A cell that is the foreground or
 * background colour at some level - within the rounding of 8 bits, which
 * covers the letters and every fade between a colour and black - is drawn as
 * that exact colour at the level of its largest channel. Anything else
 * (gradients, effects, pictures) is taken as it is.
 */
HsbColor Led::cellColor(const RgbColor &cell) const {
    const uint8_t largest = rgbw::max3(cell.R, cell.G, cell.B);
    if (largest == 0) {
        return HsbColor(0.f, 0.f, 0.f);
    }
    const float level = largest / 255.f;
    const ColorPosition candidates[2] = {Foreground, Background};
    for (ColorPosition position : candidates) {
        HsbColor reference = G.color[position];
        reference.B = level;
        float r, g, b;
        rgbw::hsbToRgb(reference, r, g, b);
        // The face colour is truncated to 8 bits and a fade then rounds its
        // scaled copy: up to 1.5 steps apart. Checked on fades from 2200 to
        // 4000 K down to 4/255: every cell is recognised.
        if (fabsf(cell.R - r * 255.f) <= 1.5f &&
            fabsf(cell.G - g * 255.f) <= 1.5f &&
            fabsf(cell.B - b * 255.f) <= 1.5f) {
            return reference;
        }
    }
    return HsbColor(RgbColor(cell.R, cell.G, cell.B));
}

//------------------------------------------------------------------------------

void Led::setbyMinuteArray(ColorPosition colorPosition) {
    if (!usedClockType->hasMinuteLeds()) {
        return;
    }

    HsbColor displayedColor =
        getColorbyPositionWithAppliedBrightness(colorPosition);

    /* Set minutes According to minute byte */
    for (uint8_t i = 0; i < 4; i++) {
        /* Bitwise check whether Pixel bit is set */
        if ((minuteArray >> i) & 1U) {
            setPixel(minutePixelArray[i], displayedColor);
        }
    }
}

//------------------------------------------------------------------------------

void Led::setMinutePixels(const RgbColor colors[4]) {
    if (!usedClockType->hasMinuteLeds()) {
        return;
    }
    // Same order as ClockWork::drawOverlayFrame(), whatever minute display is
    // configured: the pixels must exist even with the minutes switched off.
    uint16_t pixels[4] = {0};
    usedClockType->getMinuteArray(
        pixels, G.minuteVariant == MinuteVariant::LED7x ? MinuteVariant::LED7x
                                                        : MinuteVariant::LED4x);
    for (uint8_t i = 0; i < 4; i++) {
        setPixel(pixels[i], HsbColor(colors[i]));
    }
}

//------------------------------------------------------------------------------

void Led::setbySecondArray(ColorPosition colorPosition) {

    HsbColor displayedColor =
        getColorbyPositionWithAppliedBrightness(colorPosition);

    const uint8_t offesetSecondsFrame =
        (usedClockType->numPixelsFrameMatrix() / 8);

    for (uint8_t i = 0; i < usedClockType->numPixelsFrameMatrix(); i++) {
        if (frameArray[i]) {
            if (i <
                usedClockType->numPixelsFrameMatrix() - offesetSecondsFrame) {
                setPixel(usedClockType->getFrameMatrixIndex(i) +
                             offesetSecondsFrame,
                         displayedColor);
            } else {
                setPixel(usedClockType->getFrameMatrixIndex(i) -
                             usedClockType->numPixelsFrameMatrix() +
                             offesetSecondsFrame,
                         displayedColor);
            }
        }
    }
}

//------------------------------------------------------------------------------

void Led::drawBitmapSymbol(BitmapSymbol symbolNum) {
    resetFrontMatrixBuffer();
    if (usedClockType->colsWordMatrix() < 11 ||
        usedClockType->rowsWordMatrix() < 10) {
        uint8_t offsetCol =
            (usedClockType->colsWordMatrix() - SYMBOL_8X8_COLS) / 2;

        for (uint8_t row = 0; row < SYMBOL_8X8_ROWS; row++) {

            uint16_t rowData = pgm_read_word(&(symbol_8x8[symbolNum][row]));

            for (uint8_t col = 0; col < SYMBOL_8X8_COLS; col++) {
                usedClockType->setFrontMatrixPixel(
                    row, col + offsetCol,
                    (rowData & (1 << (SYMBOL_8X8_COLS - col - 1))));
            }
        }
    } else {
        uint8_t offsetCol =
            (usedClockType->colsWordMatrix() - SYMBOL_11X10_COLS) / 2;

        for (uint8_t row = 0; row < SYMBOL_11X10_ROWS; row++) {

            uint16_t rowData = pgm_read_word(&(symbol_11x10[symbolNum][row]));

            for (uint8_t col = 0; col < SYMBOL_11X10_COLS; col++) {
                usedClockType->setFrontMatrixPixel(
                    row, col + offsetCol,
                    (rowData & (1 << (SYMBOL_11X10_COLS - col - 1))));
            }
        }
    }
}

//------------------------------------------------------------------------------

void Led::setBitmapSymbol(BitmapSymbol symbolNum, HsbColor color) {
    setBitmapSymbol(symbolNum, color, color);
}

//------------------------------------------------------------------------------

void Led::setBitmapSymbol(BitmapSymbol symbolNum, HsbColor from, HsbColor to) {
    drawBitmapSymbol(symbolNum);
    mirrorFrontMatrixVertical(); // Needed for correct displaying of symbols
    setbyFrontMatrixGradient(from, to);
    show();
}

//------------------------------------------------------------------------------

void Led::setSingle(uint8_t wait) {
    uint16_t hue;
    uint16_t counterLed = 0;
    uint16_t numPixelsWordMatrix =
        usedClockType->rowsWordMatrix() * usedClockType->colsWordMatrix();

    for (uint8_t row = 0; row < usedClockType->rowsWordMatrix(); row++) {
        for (uint8_t col = 0; col < usedClockType->colsWordMatrix(); col++) {
            hue = 360.f * counterLed / numPixelsWordMatrix;
            checkIfHueIsOutOfBound(hue);

            clear();
            if (row % 2 != 0) {
                setPixel(row, usedClockType->colsWordMatrix() - 1 - col,
                         HsbColor(hue / 360.f, 1.f, G.effectBri / 100.f));
            } else {
                setPixel(row, col,
                         HsbColor(hue / 360.f, 1.f, G.effectBri / 100.f));
            }
            show();
            delay(wait);
            counterLed++;
        }
    }
}

//------------------------------------------------------------------------------

void Led::setPixelForChar(uint8_t col, uint8_t row, uint8_t offsetCol,
                          uint8_t offsetRow, unsigned char unsigned_d1,
                          fontSize font) {

    if (getCharCol(font, col, row, unsigned_d1)) {
        usedClockType->setFrontMatrixPixel(row + offsetRow, col + offsetCol);
    }
}

//------------------------------------------------------------------------------

void Led::set(WordclockChanges changed) {
    setbyFrontMatrix(Foreground);
    setbyFrontMatrix(Background, false);

    const bool owns = renderPipeline.ownsDisplay();
    const bool minuteChanged = owns ? false : renderPipeline.hasMinuteChanged();
    const DisplayAction action = decideDisplayAction(
        changed, owns, renderPipeline.animates(), minuteChanged);

    if (action.drawMinutesAndFrame) {
        if (G.minuteVariant != MinuteVariant::Off) {
            setbyMinuteArray(colorStage.minutePosition());
        }

        if (G.secondVariant != SecondVariant::Off) {
            setbySecondArray(Frame);
        }
    }

    renderPipeline.applyDisplayAction(action, _minute);

    if (action.showFromLed) {
        show();
    }
}

//------------------------------------------------------------------------------
// Pixel get Functions
//------------------------------------------------------------------------------

bool Led::getState() {
    for (uint8_t i = 0; i < ColorPositionCount; i++) {
        if (G.color[i].B > 0) {
            return true;
        }
    }
    return false;
}

//------------------------------------------------------------------------------
// Pixel Clear Functions
//------------------------------------------------------------------------------

void Led::clearPixel(uint8_t row, uint8_t col) {
    const uint8_t numLEDsPerLetter = getLedsPerLetter(G.buildTypeDef);
    uint16_t ledIndex = usedClockType->getFrontMatrixIndex(row, col);
    for (int i = 0; i < numLEDsPerLetter; i++) {
        clearPixel(ledIndex * numLEDsPerLetter + i);
    }
}

//------------------------------------------------------------------------------

void Led::clearPixel(uint16_t i) { activeLedStrip->clearPixel(i); }

//------------------------------------------------------------------------------

void Led::clearClock() {
    for (uint8_t row = 0; row < usedClockType->rowsWordMatrix(); row++) {
        for (uint8_t col = 0; col < usedClockType->colsWordMatrix(); col++) {
            usedClockType->setFrontMatrixPixel(row, col, false);
            clearPixel(row, col);
        }
    }
}

//------------------------------------------------------------------------------

void Led::clearRow(uint8_t row) {
    for (uint8_t col = 0; col < usedClockType->colsWordMatrix(); col++) {
        usedClockType->setFrontMatrixPixel(row, col, false);
        clearPixel(row, col);
    }
}

//------------------------------------------------------------------------------

void Led::clearMinArray() {
    if (usedClockType->hasMinuteLeds()) {
        // Clear the four minute LEDs themselves, not the span between the
        // first and the last one: layouts that splice the corner LEDs into
        // the letter chain (e.g. Ger10x11Clt3) would lose letters otherwise.
        // Gaps of a contiguous block (the unlit LEDs of LED7x) are still
        // cleared, as before.
        for (uint8_t i = 0; i < 4; i++) {
            clearPixel(minutePixelArray[i]);
            if (i < 3 && minutePixelArray[i + 1] > minutePixelArray[i] &&
                minutePixelArray[i + 1] - minutePixelArray[i] <= 2) {
                for (uint16_t gap = minutePixelArray[i] + 1;
                     gap < minutePixelArray[i + 1]; gap++) {
                    clearPixel(gap);
                }
            }
        }
    }
    minuteArray = 0;
}

//------------------------------------------------------------------------------

void Led::clearFrontExeptofFontspace(uint8_t offsetRow) {
    for (uint8_t i = 0; i < offsetRow; i++) {
        clearRow(i);
    }

    uint8_t height = pgm_read_byte(&(fontHeight[normalSizeASCII]));

    for (uint8_t i = usedClockType->rowsWordMatrix(); i > offsetRow + height;
         i--) {
        clearRow(i - 1);
    }
}

//------------------------------------------------------------------------------

void Led::clearFrame() {
    for (uint16_t i = 0; i < usedClockType->numPixelsFrameMatrix(); i++) {
        clearPixel(usedClockType->getFrameMatrixIndex(i));
    }
}

//------------------------------------------------------------------------------

void Led::clear() {
    clearClock();
    clearFrame();
    clearMinArray();
}

//------------------------------------------------------------------------------
// Show Functions
//------------------------------------------------------------------------------

void Led::showNumbers(const char d1, const char d2) {
    clearClock();

    const NumberFont numberFont = numberFontFor(
        usedClockType->colsWordMatrix(), usedClockType->rowsWordMatrix());
    const unsigned char unsigned_d1 = numberFont.glyph(d1);
    const unsigned char unsigned_d2 = numberFont.glyph(d2);

    uint8_t offsetRow =
        (usedClockType->rowsWordMatrix() - numberFont.height) / 2;
    bool isSingleDigit = (d1 == ' ' || d1 == '0');
    uint8_t offsetLetter0, offsetLetter1, offsetCenter;

    if (isSingleDigit) {
        offsetCenter = (usedClockType->colsWordMatrix() - numberFont.width) / 2;
    } else {
        offsetLetter0 = usedClockType->colsWordMatrix() / 2 - numberFont.width;
        offsetLetter1 = usedClockType->colsWordMatrix() / 2 + 1;

        if (usedClockType->has24HourLayout()) {
            offsetLetter0 = 3;
            offsetLetter1 = numberFont.width + 4;
        }
    }

    for (uint8_t col = 0; col < numberFont.width; col++) {
        for (uint8_t row = 0; row < numberFont.height; row++) {

            if (isSingleDigit) {
                setPixelForChar(col, row, offsetCenter, offsetRow, unsigned_d2,
                                numberFont.font);
            } else {
                setPixelForChar(col, row, offsetLetter0, offsetRow, unsigned_d1,
                                numberFont.font);
                setPixelForChar(col, row, offsetLetter1, offsetRow, unsigned_d2,
                                numberFont.font);
            }
        }
    }

    mirrorFrontMatrixVertical(); // Needed for correct displaying of Chars
    setbyFrontMatrix(Foreground);
    show();
}

//------------------------------------------------------------------------------

void Led::setupDigitalClock(const NumberFont &numberFont,
                            uint8_t &offsetLetterH0, uint8_t &offsetLetterH1,
                            uint8_t &offsetLetterMin0,
                            uint8_t &offsetLetterMin1, uint8_t &offsetRow0,
                            uint8_t &offsetRow1) {

    uint8_t letterSpacing = 1;
    if (usedClockType->rowsWordMatrix() >= numberFont.height * 2 &&
        usedClockType->colsWordMatrix() >= numberFont.width * 2 + 2) {
        letterSpacing++;
    }

    // 1st Row of letters vertical Offset
    offsetLetterH0 = 0;
    offsetLetterH1 = offsetLetterH0 + numberFont.width + letterSpacing;

    // 2nd Row of letters vertical Offset
    offsetLetterMin1 = usedClockType->colsWordMatrix() - numberFont.width;
    offsetLetterMin0 = offsetLetterMin1 - numberFont.width - letterSpacing;

    // 1st Row of letters horizontal Offset
    offsetRow0 = 0;
    // 2nd Row of letters horizontal Offset
    offsetRow1 = usedClockType->rowsWordMatrix() - numberFont.height;
}

//------------------------------------------------------------------------------

void Led::toggleDigitalClockSecond(const NumberFont &numberFont,
                                   const uint8_t &offsetRow1,
                                   const uint8_t &offsetMin0) {
    if (!(_second % 2)) {
        return;
    }

    // The separator sits in the gap left of the minutes block. On narrow
    // layouts (e.g. 8 columns) there is no such gap, so the column would
    // become negative -- skip the separator instead of drawing out of bounds.
    const int8_t distanceToMinutes =
        (numberFont.font == normalSizeASCII) ? 3 : 2;
    const int column = static_cast<int>(offsetMin0) - distanceToMinutes;
    if (column < 0) {
        return;
    }

    const int8_t upperRowOffset = (numberFont.font == normalSizeASCII) ? 2 : 1;
    const int8_t lowerRowOffset = (numberFont.font == normalSizeASCII) ? 4 : 3;
    usedClockType->setFrontMatrixPixel(offsetRow1 + upperRowOffset, column);
    usedClockType->setFrontMatrixPixel(offsetRow1 + lowerRowOffset, column);
}

//------------------------------------------------------------------------------

void Led::showDigitalClock(const char min1, const char min0, const char h1,
                           const char h0) {

    uint8_t offsetLetterH0, offsetLetterH1, offsetLetterMin0, offsetLetterMin1,
        offsetRow0, offsetRow1;

    resetFrontMatrixBuffer();

    const NumberFont numberFont = numberFontFor(
        usedClockType->colsWordMatrix(), usedClockType->rowsWordMatrix(), 2);

    // The offsets only depend on the layout and the font size, so recomputing
    // them on every call is cheap. Caching them in static variables used to
    // leave them at zero (or at values of a previously selected layout)
    // whenever the first call came in without parametersChanged being set.
    setupDigitalClock(numberFont, offsetLetterH0, offsetLetterH1,
                      offsetLetterMin0, offsetLetterMin1, offsetRow0,
                      offsetRow1);

    toggleDigitalClockSecond(numberFont, offsetRow1, offsetLetterMin0);

    bool showHours = true;
    bool showMinutes = true;
    // toogle hours and minutes if clock is not high enough
    if (usedClockType->rowsWordMatrix() < numberFont.height * 2) {
        if (_second % 4 < 2) { // show hours every 2 seconds
            showHours = true;
            showMinutes = false;
        } else { // show minutes
            showHours = false;
            showMinutes = true;
        }
    }

    for (uint8_t col = 0; col < numberFont.width; col++) {
        for (uint8_t row = 0; row < numberFont.height; row++) {
            // 1st Row: Hours
            if (showHours) {
                setPixelForChar(col, row, offsetLetterH1, offsetRow0,
                                static_cast<unsigned char>(h1),
                                numberFont.font);
                setPixelForChar(col, row, offsetLetterH0, offsetRow0,
                                static_cast<unsigned char>(h0),
                                numberFont.font);
            }
            // 2nd Row: Minutes
            if (showMinutes) {
                setPixelForChar(col, row, offsetLetterMin1, offsetRow1,
                                static_cast<unsigned char>(min1),
                                numberFont.font);
                setPixelForChar(col, row, offsetLetterMin0, offsetRow1,
                                static_cast<unsigned char>(min0),
                                numberFont.font);
            }
        }
    }

    mirrorFrontMatrixVertical(); // Needed for correct displaying of Chars
    setbyFrontMatrix(Foreground);
    show();
}

//------------------------------------------------------------------------------

void Led::show() { activeLedStrip->show(); }
