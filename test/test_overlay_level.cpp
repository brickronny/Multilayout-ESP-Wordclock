/*
 * OverlayLevel: pictures and messages follow the clock's brightness.
 */

#include "OverlayLevel.h"
#include "TextOverlay.h"

#include "support/check.h"

int main() {
    OverlayLevel level;
    check(level.update(true, true, .5f) && level.level() == .5f,
          "a new frame is drawn with the clock's brightness");
    check(!level.update(false, true, .5f), "nothing changed: no redraw");
    check(level.update(false, true, .8f) && level.level() == .8f,
          "a still picture is redrawn when the clock is dimmed");
    check(level.update(true, false, .8f) && level.level() == 1.f,
          "own brightness: colours are already scaled");
    check(!level.update(false, false, .2f) && level.level() == 1.f,
          "own brightness: dimming the clock changes nothing");

    TextOverlay text;
    text.start("HI", 10, 11, RgbColor(255, 0, 0), 100, 1, 0, 0, true);
    check(text.followsClock(), "a message follows the clock");
    text.start("HI", 10, 11, RgbColor(99, 0, 0), 100, 1, 0, 0);
    check(!text.followsClock(), "a message with its own brightness does not");
    return report("overlay level");
}
