#pragma once

#include "Render/BackgroundLayer.h"
#include "Render/ColorMatrix.h"
#include "Render/DisplayPolicy.h"
#include "Render/SpecialEvents.h"
#include "Transitions/TransitionType.h"

class Transition;

class RenderPipeline {
public:
    ~RenderPipeline();

    void resize(uint8_t rows, uint8_t cols);
    void init();

    //--------------------------------------------------------------------------
    // What Led::set() asks
    //--------------------------------------------------------------------------

    bool ownsDisplay() const;
    bool animates() const;
    bool hasMinuteChanged() const;
    void applyDisplayAction(const DisplayAction &action, uint8_t minute);

    //--------------------------------------------------------------------------
    // Main loop
    //--------------------------------------------------------------------------

    void loop(struct tm &tm);
    void demoMode(uint8_t &hour, uint8_t &minute, uint8_t second);

    //--------------------------------------------------------------------------
    // Background layer (image/set with "layer": "behind")
    //--------------------------------------------------------------------------

    /*
     * Show `picture` dimmed behind the time: `cells` letters row by row, then
     * up to four minute LEDs (`pixels` in all). The picture is copied, so the
     * caller may release it. intensity in percent of the time's brightness.
     */
    void setBackground(const RgbColor *picture, uint16_t cells, uint16_t pixels,
                       uint8_t intensity, bool halo);

    /*
     * Drop the background. With `redraw` the time is shown again without it
     * at once; without, the next owner of the display draws over it.
     */
    void clearBackground(bool redraw = true);

    bool hasBackground() const { return m_bgPicture != nullptr; }

private:
    bool geometryMatchesClockType() const;
    void scheduleType(struct tm &tm);
    Transition_t configuredType();
    bool transitionSettingsChanged();

    bool ensureTransition();
    void releaseTransition();
    void ensureFace();
    void releaseFace();

    void renderFace();
    void present(const ColorMatrix &matrix, bool withMinutes, bool withFrame);
    bool backgroundShown(const ColorMatrix &matrix) const;
    void presentBackground(const ColorMatrix &matrix);

    void plainStep();
    void transitionStep(struct tm &tm);

    ColorMatrix m_face;
    RgbfColor m_foreground = RgbfColor(0, F_FOREGROUND);
    RgbfColor m_background = RgbfColor(100, F_NULL);

    uint8_t m_rows = 0, m_cols = 0;

    SpecialEvents m_events;
    Transition *m_transition = nullptr;
    Transition_t m_type = NO_TRANSITION;
    Transition_t m_randomPick = ROLL_UP;

    // The clock work has put a clock face into the front matrix. Until then
    // the buffer holds whatever the boot sequence or another mode left there.
    bool m_faceCalculated = false;
    bool m_matrixChanged = false;
    bool m_redrawPending = false;
    bool m_startPending = false;
    bool m_allocationFailed = false;

    // Background layer. m_composed is only allocated while one is shown.
    RgbColor *m_bgPicture = nullptr;
    uint16_t m_bgCells = 0;
    uint16_t m_bgPixels = 0;
    uint8_t m_bgIntensity = background::DEFAULT_INTENSITY;
    bool m_bgHalo = true;
    // A new picture, or none any more: present() owes a frame.
    bool m_bgDirty = false;
    // The picture came or went: the transition settings changed only for
    // that, which must not replay the last change of the time.
    bool m_bgToggled = false;
    // The minute LEDs may still show the picture's corners.
    bool m_bgCornersShown = false;
    ColorMatrix m_composed;

    uint8_t m_lastMinute = 100;
    bool m_minuteChanged = false;
    Transition_t m_lastType = NO_TRANSITION;
    uint8_t m_lastDemo = 0;
    uint8_t m_lastDuration = 0;
};

extern RenderPipeline renderPipeline;
