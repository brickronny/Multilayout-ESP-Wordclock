#include "Render/RenderPipeline.h"
#include "Transitions/Transition.h"
#include "WordClockState.h"
#include <Arduino.h>
#include <new>
#include <string.h>

//------------------------------------------------------------------------------
// Special event dates
//------------------------------------------------------------------------------

static bool isBirthday(struct tm &tm) {
    // tm_mday=1..31, tm.tm_mon=0=Jan..11=Dec, tm_year=0=1900..n=1900+n
    for (uint8_t i = 0; i < MAX_BIRTHDAY_COUNT; i++) {
        if ((G.birthday[i].month == tm.tm_mon + 1) &&
            (G.birthday[i].day == tm.tm_mday)) {
            return true;
        }
    }
    return false;
}

//------------------------------------------------------------------------------

static bool isNewYear(struct tm &tm) {
    return (tm.tm_mon == 11) && (tm.tm_mday == 31) && (tm.tm_hour == 23) &&
           (tm.tm_min == 59);
}

//------------------------------------------------------------------------------

RenderPipeline::~RenderPipeline() {
    delete m_transition;
    delete[] m_bgPicture;
}

//------------------------------------------------------------------------------
// Geometry
//------------------------------------------------------------------------------

void RenderPipeline::resize(uint8_t rows, uint8_t cols) {
    m_rows = rows;
    m_cols = cols;

    if (m_face.rows() != 0) {
        m_face.resize(rows, cols);
    }
    if (m_transition != nullptr) {
        m_transition->resize(rows, cols);
        if (!m_transition->valid()) {
            releaseTransition();
            m_allocationFailed = true;
        }
    }
    init();
}

//------------------------------------------------------------------------------

void RenderPipeline::init() { m_matrixChanged = true; }

//------------------------------------------------------------------------------

bool RenderPipeline::geometryMatchesClockType() const {
    return (m_rows == usedClockType->rowsWordMatrix()) &&
           (m_cols == usedClockType->colsWordMatrix());
}

//------------------------------------------------------------------------------

void RenderPipeline::ensureFace() { m_face.resize(m_rows, m_cols); }

//------------------------------------------------------------------------------

void RenderPipeline::releaseFace() { m_face.release(); }

//------------------------------------------------------------------------------
// Scheduling
//------------------------------------------------------------------------------

bool RenderPipeline::animates() const {
    return (G.transitionType != NO_TRANSITION) || m_events.running();
}

//------------------------------------------------------------------------------

bool RenderPipeline::ownsDisplay() const {
    // Before the first face there is nothing to own: Led::set() has to push it
    // itself, which is also what opens the gate below. A background needs
    // every frame to come from here, or Led::set() would wipe it.
    return m_faceCalculated &&
           (animates() || colorStage.isColorizing() || hasBackground());
}

//------------------------------------------------------------------------------

Transition_t RenderPipeline::configuredType() {
    if (G.transitionType != RANDOM) {
        return static_cast<Transition_t>(G.transitionType);
    }

    if (m_matrixChanged) {
        m_randomPick = static_cast<Transition_t>(
            random(Transition::transitionTypeFirst,
                   Transition::transitionTypeLast + 1));
    }
    return m_randomPick;
}

//------------------------------------------------------------------------------

void RenderPipeline::scheduleType(struct tm &tm) {
    m_minuteChanged = (m_lastMinute != _minute);
    m_lastMinute = _minute;

    SpecialEventInput input;
    input.newYear = isNewYear(tm);
    input.birthday = isBirthday(tm);
    input.minute = tm.tm_min;
    input.minuteChanged = m_minuteChanged;

    const Transition_t event = m_events.update(input);
    if (event != NO_TRANSITION) {
        // Birthday and New Year win; the background waits meanwhile.
        m_type = event;
        return;
    }
    m_type = configuredType();
    if (hasBackground() && (m_type != NO_TRANSITION)) {
        // The other effects draw on the empty letters, which the background
        // occupies; a cross fade is the closest to "there is a transition".
        m_type = FADE;
    }
}

//------------------------------------------------------------------------------

bool RenderPipeline::transitionSettingsChanged() {
    if ((m_type == m_lastType) && (G.transitionDuration == m_lastDuration) &&
        (G.transitionDemo == m_lastDemo)) {
        return false;
    }
    m_lastType = m_type;
    m_lastDuration = G.transitionDuration;
    m_lastDemo = G.transitionDemo;
    return true;
}

//------------------------------------------------------------------------------
// The optional transition stage
//------------------------------------------------------------------------------

bool RenderPipeline::ensureTransition() {
    if (m_transition != nullptr) {
        return true;
    }
    if ((m_rows == 0) || (m_cols == 0)) {
        return false;
    }

    if (m_allocationFailed && !m_matrixChanged) {
        // Out of heap last time: try again once per clock face change, not on
        // every loop pass, so a low heap is not churned further.
        return false;
    }

    Transition *created = new Transition(m_rows, m_cols);
    if ((created == nullptr) || !created->valid()) {
        // Out of heap: keep showing the clock face without an animation
        // rather than writing into buffers that were never allocated.
        delete created;
        m_allocationFailed = true;
        return false;
    }
    m_allocationFailed = false;

    // Start from what is on the strip right now, so the first change animates
    // out of the current face instead of out of an empty buffer.
    ensureFace();
    renderFace();
    created->seed(m_face, m_foreground, m_background);
    m_transition = created;
    return true;
}

//------------------------------------------------------------------------------

void RenderPipeline::releaseTransition() {
    delete m_transition;
    m_transition = nullptr;
}

//------------------------------------------------------------------------------
// Colour and output
//------------------------------------------------------------------------------

void RenderPipeline::renderFace() {
    ensureFace();
    colorStage.displayColors(m_foreground, m_background);
    colorStage.render(m_face, m_foreground, m_background);
}

//------------------------------------------------------------------------------

void RenderPipeline::present(const ColorMatrix &matrix, bool withMinutes,
                             bool withFrame) {
    m_bgDirty = false;
    if (backgroundShown(matrix)) {
        presentBackground(matrix);
    } else {
        led.setbyColorMatrix(matrix);
        if (m_bgCornersShown) {
            const RgbColor off[4] = {RgbColor(0, 0, 0), RgbColor(0, 0, 0),
                                     RgbColor(0, 0, 0), RgbColor(0, 0, 0)};
            led.setMinutePixels(off);
            m_bgCornersShown = false;
        }
    }

    if (withMinutes && G.minuteVariant != MinuteVariant::Off) {
        led.setbyMinuteArray(colorStage.minutePosition());
    }
    if (withFrame && G.secondVariant != SecondVariant::Off) {
        led.setbySecondArray(Frame);
    }

    led.show();
}

//------------------------------------------------------------------------------
// Background layer
//------------------------------------------------------------------------------

void RenderPipeline::setBackground(const RgbColor *picture, uint16_t cells,
                                   uint16_t pixels, uint8_t intensity,
                                   bool halo) {
    if (picture == nullptr || pixels < cells || cells == 0) {
        clearBackground();
        return;
    }
    if (!hasBackground() || m_bgPixels != pixels) {
        const bool had = hasBackground();
        delete[] m_bgPicture;
        m_bgPicture = new (std::nothrow) RgbColor[pixels];
        if (m_bgPicture == nullptr) {
            m_bgPixels = 0;
            m_bgCells = 0;
            m_composed.release();
            m_bgDirty = true;
            m_bgToggled = had;
            return;
        }
        m_bgToggled = !had;
    }
    memcpy(m_bgPicture, picture, pixels * sizeof(RgbColor));
    m_bgCells = cells;
    m_bgPixels = pixels;
    m_bgIntensity = intensity;
    m_bgHalo = halo;
    m_bgDirty = true;
}

//------------------------------------------------------------------------------

void RenderPipeline::clearBackground(bool redraw) {
    if (!hasBackground()) {
        return;
    }
    delete[] m_bgPicture;
    m_bgPicture = nullptr;
    m_bgCells = 0;
    m_bgPixels = 0;
    m_composed.release();
    m_bgToggled = true;
    m_bgDirty = redraw;
}

//------------------------------------------------------------------------------

bool RenderPipeline::backgroundShown(const ColorMatrix &matrix) const {
    return hasBackground() && !m_events.running() &&
           (m_bgCells == matrix.cellCount());
}

//------------------------------------------------------------------------------

void RenderPipeline::presentBackground(const ColorMatrix &matrix) {
    m_composed.resize(matrix.rows(), matrix.cols());
    if (m_composed.rows() == 0) {
        // Out of memory: the time without its background is the fallback.
        led.setbyColorMatrix(matrix);
        return;
    }

    RgbfColor foreground, backgroundColor;
    colorStage.displayColors(foreground, backgroundColor);
    const uint8_t level = background::level(m_bgIntensity, foreground);

    const ColorMatrix *from = &matrix;
    const ColorMatrix *to = &matrix;
    float progress = 0.f;
    if (m_transition != nullptr) {
        m_transition->fadeState(from, to, progress);
    }
    background::compose(*from, *to, progress, m_bgPicture, level, m_bgHalo,
                        m_composed);
    led.setbyColorMatrix(m_composed);

    RgbColor corners[4];
    background::corners(m_bgPicture, m_bgCells, m_bgPixels, level, corners);
    led.setMinutePixels(corners);
    m_bgCornersShown = true;
}

//------------------------------------------------------------------------------
// Loop helpers
//------------------------------------------------------------------------------

bool RenderPipeline::hasMinuteChanged() const { return m_minuteChanged; }

//------------------------------------------------------------------------------

void RenderPipeline::applyDisplayAction(const DisplayAction &action,
                                        uint8_t minute) {
    // Led::set() only ever runs for the word clock, so reaching here means the
    // front matrix holds a calculated clock face.
    m_faceCalculated = true;

    if (action.rebuildMatrix) {
        m_matrixChanged = true;
    }

    if (!action.redrawFromTransition) {
        return;
    }

    m_redrawPending = true;

    if (action.startTransition) {
        // The object may not exist yet; loop() starts the animation as soon as
        // it does.
        m_startPending = true;
        if (m_transition != nullptr) {
            m_transition->start();
            m_startPending = false;
        }
    }

    if (action.refreshBrightness) {
        if (m_transition != nullptr) {
            if (m_transition->refreshColors()) {
                led.setbyColorMatrix(m_transition->output());
            }
        } else if (m_face.rows() != 0) {
            ColorMatrix *matrices[1] = {&m_face};
            colorStage.applyColorChange(matrices, 1, m_foreground,
                                        m_background);
        }
    } else {
        m_lastMinute = minute;
    }
}

//------------------------------------------------------------------------------

void RenderPipeline::demoMode(uint8_t &_hour, uint8_t &_minute,
                              uint8_t _second) {
    static uint8_t test_second = _second;
    static uint8_t test_minute = _minute;
    static uint8_t test_hour = _hour;

    if (!G.transitionDemo) {
        return;
    }

    // Increment every other second, but only once the animation is done.
    const bool idle = (m_transition == nullptr) || m_transition->isIdle();
    if (idle && ((_second % 2) == 0) && (test_second != _second)) {
        if (usedClockType != nullptr) {
            if (usedClockType->hasOnlyQuarterLayout()) {
                test_minute += 15;
            } else if (usedClockType->has60MinuteLayout()) {
                test_minute += 1;
            } else {
                test_minute += 5;
            }
        }
        if (test_minute >= 60) {
            test_minute %= 60;
            test_hour = (test_hour + 1) % 24;
        }
        Serial.printf("Demo time: %02d:%02d\n", test_hour, test_minute);
    }

    _hour = test_hour;
    _minute = test_minute;
    test_second = _second;
}

//------------------------------------------------------------------------------
// Loop
//------------------------------------------------------------------------------

void RenderPipeline::loop(struct tm &tm) {
    if (!isWordClockMode(G.prog)) {
        // Another mode owns the front matrix now; what it draws there is not a
        // clock face, and it will not be one again until the clock work says
        // so.
        m_faceCalculated = false;
        releaseFace();
        return;
    }
    if (!pipelineMayRender(G.prog, m_faceCalculated)) {
        return;
    }

    if (!geometryMatchesClockType()) {
        static bool alreadyReported = false;
        if (!alreadyReported) {
            alreadyReported = true;
            Serial.println(F("[ERROR] RenderPipeline: geometry mismatch"));
        }
        return;
    }

    scheduleType(tm);

    if ((m_type == NO_TRANSITION) || !ensureTransition()) {
        releaseTransition();
        plainStep();
        return;
    }

    transitionStep(tm);
}

//------------------------------------------------------------------------------

void RenderPipeline::plainStep() {
    bool rebuild = m_matrixChanged || (m_face.rows() == 0);
    m_matrixChanged = false;
    m_startPending = false;

    bool redraw = false;
    if (m_redrawPending) {
        // Led::set() stepped aside, so this pipeline owes the update.
        m_redrawPending = false;
        redraw = true;
    }
    if (transitionSettingsChanged()) {
        // Among other things this is how the clock face comes back after a
        // special event has finished.
        redraw = true;
        rebuild = true;
    }
    if (colorStage.modeChanged()) {
        redraw = true;
        rebuild = true;
    }
    m_bgToggled = false;
    if (m_bgDirty) {
        // A new frame of the background, or the background has gone.
        redraw = true;
        if (m_face.rows() == 0) {
            rebuild = true;
        }
    }

    if (redraw) {
        if (rebuild) {
            renderFace();
        }
        present(m_face, true, true);
    }

    // Keep the buffer while a transition is configured but could not be
    // allocated, so a low heap is not churned further. A background redraws
    // the face with every frame.
    if (!animates() && !colorStage.isColorizing() && !hasBackground()) {
        releaseFace();
    }
}

//------------------------------------------------------------------------------

void RenderPipeline::transitionStep(struct tm &tm) {
    bool changed = m_redrawPending || m_bgDirty;
    m_redrawPending = false;

    // When only the background came or went, the type switched between the
    // configured one and FADE; starting would replay the last change of the
    // time.
    const bool settingsChanged = transitionSettingsChanged() && !m_bgToggled;
    m_bgToggled = false;
    if (settingsChanged || m_startPending) {
        m_startPending = false;
        m_transition->start();
        changed = true;
    }

    if (m_matrixChanged) {
        m_matrixChanged = false;
        renderFace();
        m_transition->advanceTo(m_face, m_foreground, m_background);
        changed = true;
    }

    if (colorStage.modeChanged()) {
        m_transition->recolor(m_foreground, m_background);
        changed = true;
    }

    if (m_transition->step(tm, m_type)) {
        changed = true;
    }

    if (changed) {
        present(m_transition->output(), !m_events.running(), true);
    }
}
