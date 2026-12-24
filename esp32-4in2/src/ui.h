// Draws the Editor's state into a frame, laid out for the 400x300 panel: 10 text
// lines, the input line, then the status panel (page bar, session time, word and
// character counts, file name, battery). Pure drawing: no Arduino calls.
#pragma once

#include <stdint.h>

#include "editor.h"

struct BatteryInfo {
  bool present = false;
  int percent = 0;
  bool charging = false;
};

namespace ui {
constexpr int LOW_BATTERY_WARN = 15;  // percent; below this the panel shows "LOW"
constexpr int MARGIN_X = 10;
constexpr int LINE_H = 22;
constexpr int TEXT_TOP = 1;
constexpr int INPUT_Y = TEXT_TOP + TextBuffer::LINES_ON_SCREEN * LINE_H;  // top of the input line
constexpr int PANEL_Y = INPUT_Y + 22;                                      // top of the status panel

// Redraw the whole screen (clears the frame first). Also draws and clears the
// editor's one-shot console message.
void renderDisplay(uint8_t *frame, Editor &ed, const BatteryInfo &bat);
// Redraw only the bottom part: the input line and the status panel.
void renderInput(uint8_t *frame, Editor &ed, const BatteryInfo &bat);
// A centred one-line message on an otherwise white screen (shutdown notice).
void renderMessage(uint8_t *frame, const char *msg);
// The power-down splash: a Christmas tree, a greeting and a small notice line.
void renderSplash(uint8_t *frame, const char *line);
std::string batteryLabel(const BatteryInfo &bat);  // "Bat 87%", "Charging 87%", "LOW 12%" or ""
}  // namespace ui
