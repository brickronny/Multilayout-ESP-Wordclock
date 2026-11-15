/*
 * Background layer: a picture shown dimmed behind the time (image/set with
 * "layer": "behind"). Checks the composition on its own, without the pipeline.
 */

#include "Render/BackgroundLayer.h"

#include "support/check.h"

#include <stdio.h>

namespace {

const uint8_t ROWS = 10;
const uint8_t COLS = 11;
const uint16_t CELLS = ROWS * COLS;

char message[200];

const RgbColor TIME(255, 200, 100);

/* A face with the given letters lit in TIME, all others off. */
void face(ColorMatrix &m, const uint16_t *lit, uint8_t count) {
    m.resize(ROWS, COLS);
    m.fill(RgbfColor(0, F_NULL));
    for (uint8_t i = 0; i < count; i++) {
        m[lit[i] / COLS][lit[i] % COLS] = RgbfColor(TIME, F_FOREGROUND);
    }
}

void picture(RgbColor *p, uint16_t count, RgbColor color) {
    for (uint16_t i = 0; i < count; i++) {
        p[i] = color;
    }
}

bool same(const RgbColor &a, uint8_t r, uint8_t g, uint8_t b) {
    return a.R == r && a.G == g && a.B == b;
}

void levelFollowsTheTime() {
    check(background::level(50, RgbColor(200, 40, 0)) == 100,
          "50 % of the brightest channel");
    check(background::level(100, RgbColor(10, 20, 255)) == 255,
          "100 % of full brightness is full");
    check(background::level(20, RgbColor(0, 0, 0)) == 0,
          "a dark clock darkens the background too");
    check(background::level(180, RgbColor(100, 0, 0)) == 100,
          "more than 100 % counts as 100 %");
}

void theTimeStaysAndTheRestShowsThePicture() {
    // "ES" in the top left corner.
    const uint16_t lit[] = {0, 1};
    ColorMatrix f, out;
    face(f, lit, 2);
    out.resize(ROWS, COLS);
    RgbColor p[CELLS];
    picture(p, CELLS, RgbColor(0, 255, 0));

    background::compose(f, f, 0.f, p, 128, false, out);
    check(same(out[0][0], 255, 200, 100) && same(out[0][1], 255, 200, 100),
          "letters of the time keep their colour");
    check(out[0][0].isForeground() && !out[5][5].isForeground(),
          "the foreground flags are kept");
    snprintf(message, sizeof message,
             "every other letter shows the picture at the level, got G=%u",
             out[5][5].G);
    check(same(out[5][5], 0, 128, 0) && same(out[0][2], 0, 128, 0), message);
}

void theHaloDimsTheNeighbours() {
    const uint16_t lit[] = {5 * COLS + 5}; // one letter in the middle
    ColorMatrix f, out;
    face(f, lit, 1);
    out.resize(ROWS, COLS);
    RgbColor p[CELLS];
    picture(p, CELLS, RgbColor(255, 255, 255));

    background::compose(f, f, 0.f, p, 90, true, out);
    const uint8_t halo = 90 / background::HALO_DIVISOR;
    int neighbours = 0;
    for (int dr = -1; dr <= 1; dr++) {
        for (int dc = -1; dc <= 1; dc++) {
            if ((dr != 0 || dc != 0) &&
                same(out[5 + dr][5 + dc], halo, halo, halo)) {
                neighbours++;
            }
        }
    }
    check(neighbours == 8, "all eight neighbours get a third of the level");
    check(same(out[5][7], 90, 90, 90) && same(out[3][3], 90, 90, 90),
          "two letters away the full level applies");

    const uint16_t corner[] = {0};
    face(f, corner, 1);
    background::compose(f, f, 0.f, p, 90, true, out);
    check(same(out[0][1], halo, halo, halo) &&
              same(out[1][1], halo, halo, halo),
          "at the edge only the existing neighbours count");
}

void aCrossFadeBlendsThroughThePicture() {
    const uint16_t before[] = {0};
    const uint16_t after[] = {2};
    ColorMatrix from, to, out;
    face(from, before, 1);
    face(to, after, 1);
    out.resize(ROWS, COLS);
    RgbColor p[CELLS];
    picture(p, CELLS, RgbColor(0, 0, 200));

    background::compose(from, to, 0.f, p, 255, false, out);
    check(same(out[0][0], 255, 200, 100) && same(out[0][2], 0, 0, 200),
          "at 0 the old time is shown over the picture");

    background::compose(from, to, .5f, p, 255, false, out);
    snprintf(message, sizeof message,
             "half way the old word is half picture: %u %u %u", out[0][0].R,
             out[0][0].G, out[0][0].B);
    check(same(out[0][0], 128, 100, 150), message);
    check(same(out[0][2], 128, 100, 150),
          "half way the new word is half picture");

    background::compose(from, to, 1.f, p, 255, false, out);
    check(same(out[0][0], 0, 0, 200) && same(out[0][2], 255, 200, 100),
          "at 1 only the new time is left");
    check(!out[0][0].isForeground() && out[0][2].isForeground(),
          "the flags are those of the new face");
}

void theHaloMovesWithTheWords() {
    const uint16_t before[] = {0};
    const uint16_t after[] = {5 * COLS + 5};
    ColorMatrix from, to, out;
    face(from, before, 1);
    face(to, after, 1);
    out.resize(ROWS, COLS);
    RgbColor p[CELLS];
    picture(p, CELLS, RgbColor(0, 255, 0));

    // Neighbour of the old letter: from a third to full.
    background::compose(from, to, .5f, p, 240, true, out);
    check(out[0][1].G == 160, "a neighbour of the leaving word brightens");
    // Neighbour of the new letter: from full to a third.
    check(out[5][6].G == 160, "a neighbour of the new word darkens");
}

void cornersComeFromThePicture() {
    RgbColor p[CELLS + 4];
    picture(p, CELLS + 4, RgbColor(0, 0, 0));
    p[CELLS] = RgbColor(255, 0, 0);
    p[CELLS + 3] = RgbColor(0, 0, 255);
    RgbColor out[4];

    background::corners(p, CELLS, CELLS + 4, 51, out);
    check(same(out[0], 51, 0, 0) && same(out[3], 0, 0, 51),
          "the picture's minute LEDs at the level");

    background::corners(p, CELLS, CELLS, 51, out);
    check(same(out[0], 0, 0, 0) && same(out[3], 0, 0, 0),
          "a picture without minute LEDs leaves them off");
}

void aMismatchWritesNothing() {
    const uint16_t lit[] = {0};
    ColorMatrix f, out;
    face(f, lit, 1);
    out.resize(ROWS - 1, COLS);
    out.fill(RgbfColor(RgbColor(7, 7, 7), F_NULL));
    RgbColor p[CELLS];
    picture(p, CELLS, RgbColor(255, 255, 255));

    background::compose(f, f, 0.f, p, 255, false, out);
    check(same(out[0][0], 7, 7, 7), "different geometry: out stays untouched");
    background::compose(f, f, 0.f, nullptr, 255, false, out);
    check(same(out[0][0], 7, 7, 7), "no picture: out stays untouched");
}

} // namespace

int main() {
    levelFollowsTheTime();
    theTimeStaysAndTheRestShowsThePicture();
    theHaloDimsTheNeighbours();
    aCrossFadeBlendsThroughThePicture();
    theHaloMovesWithTheWords();
    cornersComeFromThePicture();
    aMismatchWritesNothing();
    return report("background layer");
}
