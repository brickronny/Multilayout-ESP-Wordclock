#pragma once

#include "Render/ColorMatrix.h"
#include <NeoPixelBus.h> // RgbColor
#include <stdint.h>

/*
 * The background layer: a picture or animation sent with "layer": "behind"
 * (image/set) is shown dimmed on the letters that are not part of the time,
 * while the clock keeps running in front of it.
 *
 * Pure functions without an Arduino dependency, so the host tests can check
 * them. RenderPipeline decides when they apply.
 */
namespace background {

/* Intensity in percent when image/set does not name one. */
const uint8_t DEFAULT_INTENSITY = 50;

/* Letters next to the time get this share of the level ("halo"). */
const uint8_t HALO_DIVISOR = 3;

inline uint8_t brightestChannel(const RgbColor &color) {
    const uint8_t rg = color.R > color.G ? color.R : color.G;
    return rg > color.B ? rg : color.B;
}

/*
 * 0..255: the intensity relative to the brightness of the time, so the
 * background follows the automatic brightness and never outshines the time.
 */
inline uint8_t level(uint8_t intensityPercent, const RgbColor &foreground) {
    if (intensityPercent > 100) {
        intensityPercent = 100;
    }
    return static_cast<uint8_t>(
        (static_cast<uint16_t>(brightestChannel(foreground)) *
             intensityPercent +
         50) /
        100);
}

inline uint8_t scaleChannel(uint8_t value, uint8_t level) {
    return static_cast<uint8_t>((static_cast<uint16_t>(value) * level + 127) /
                                255);
}

inline RgbColor scaled(const RgbColor &color, uint8_t level) {
    return RgbColor(scaleChannel(color.R, level), scaleChannel(color.G, level),
                    scaleChannel(color.B, level));
}

inline uint8_t blendChannel(uint8_t from, uint8_t to, float progress) {
    const float value = from + (static_cast<float>(to) - from) * progress;
    return static_cast<uint8_t>(value + .5f);
}

/* True when a letter around (row, col), not the letter itself, is lit. */
inline bool nextToTime(const ColorMatrix &face, uint8_t row, uint8_t col) {
    for (int8_t dr = -1; dr <= 1; dr++) {
        for (int8_t dc = -1; dc <= 1; dc++) {
            if (dr == 0 && dc == 0) {
                continue;
            }
            const int16_t r = row + dr;
            const int16_t c = col + dc;
            if (r < 0 || c < 0 || r >= face.rows() || c >= face.cols()) {
                continue;
            }
            if (face[r][c].isForeground()) {
                return true;
            }
        }
    }
    return false;
}

/* How one letter of `face` looks: the time in its colour, else the picture. */
inline RgbColor letter(const ColorMatrix &face, uint8_t row, uint8_t col,
                       const RgbColor &picture, uint8_t level, bool halo) {
    const RgbfColor &cell = face[row][col];
    if (cell.isForeground()) {
        return RgbColor(cell.R, cell.G, cell.B);
    }
    if (halo && nextToTime(face, row, col)) {
        level /= HALO_DIVISOR;
    }
    return scaled(picture, level);
}

/*
 * Compose the front into `out`.
 *
 * from/to are the faces before and after a change of the time and progress
 * (0..1) how far the cross fade has got; while the time stands, pass the same
 * face twice and 0. Each letter blends from how it looks in `from` to how it
 * looks in `to`: a word that goes fades into the running picture, a new one
 * rises out of it, and the halo moves along with the words instead of jumping.
 *
 * picture holds rows * cols letters row by row from the top left. All three
 * matrices must have the same geometry; otherwise nothing is written.
 */
inline void compose(const ColorMatrix &from, const ColorMatrix &to,
                    float progress, const RgbColor *picture, uint8_t level,
                    bool halo, ColorMatrix &out) {
    const uint8_t rows = out.rows();
    const uint8_t cols = out.cols();
    if (picture == nullptr || rows == 0 || from.rows() != rows ||
        from.cols() != cols || to.rows() != rows || to.cols() != cols) {
        return;
    }
    if (progress < 0.f) {
        progress = 0.f;
    } else if (progress > 1.f) {
        progress = 1.f;
    }

    for (uint8_t row = 0; row < rows; row++) {
        for (uint8_t col = 0; col < cols; col++) {
            const RgbColor &pixel = picture[row * cols + col];
            const RgbColor a = letter(from, row, col, pixel, level, halo);
            const RgbColor b = letter(to, row, col, pixel, level, halo);
            out[row][col] =
                RgbfColor(RgbColor(blendChannel(a.R, b.R, progress),
                                   blendChannel(a.G, b.G, progress),
                                   blendChannel(a.B, b.B, progress)),
                          to[row][col].getFlags());
        }
    }
}

/*
 * The picture's minute LEDs 1..4, which follow its letters, at `level`; off
 * when the picture has none. Lit minutes are drawn over them afterwards.
 */
inline void corners(const RgbColor *picture, uint16_t cells, uint16_t pixels,
                    uint8_t level, RgbColor out[4]) {
    for (uint8_t i = 0; i < 4; i++) {
        const uint16_t index = cells + i;
        out[i] = (picture != nullptr && index < pixels)
                     ? scaled(picture[index], level)
                     : RgbColor(0, 0, 0);
    }
}

} // namespace background
