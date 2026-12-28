#pragma once

/*
 * Brightness of a picture or message on top of the clock.
 *
 * Unless the message brought its own brightness, it follows the clock's: also
 * while it is shown, so dimming the light or the automatic brightness takes
 * effect at once. Then a still picture has to be redrawn, too.
 */
class OverlayLevel {
public:
    /*
     * changed: the overlay has a new frame. follows: use the clock's
     * brightness (0-1), otherwise the colours are already scaled. Returns
     * whether to draw, with level().
     */
    bool update(bool changed, bool follows, float clockBrightness) {
        const float level = follows ? clockBrightness : 1.f;
        const bool redraw = changed || level != m_level;
        m_level = level;
        return redraw;
    }

    float level() const { return m_level; }

private:
    float m_level = 1.f;
};
