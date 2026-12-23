#include "ui.h"

#include <math.h>
#include <stdio.h>
#include <string.h>

#include "gfx.h"

namespace ui {
using namespace gfx;

static const Font &F_TEXT = FONT_28;    // text, input line, browser names
static const Font &F_STATUS = FONT_20;
static const Font &F_SMALL = FONT_18;
static const int STATUS_BOLD = 2;  // heavy double-strike for the status numbers
static const int LABEL_BOLD = 1;   // same as body-text bold: the status labels, one stroke lighter
static const Font &F_BIG = FONT_32;
static const Font &F_NAME = FONT_26;

static std::string thousands(size_t n) {
  std::string s = std::to_string(n), out;
  for (size_t i = 0; i < s.size(); i++) {
    if (i && (s.size() - i) % 3 == 0) out += ',';
    out += s[i];
  }
  return out;
}

std::string batteryLabel(const BatteryInfo &bat) {
  if (!bat.present) return "";
  if (bat.charging) return "Charging " + std::to_string(bat.percent) + "%";
  return (bat.percent <= LOW_BATTERY_WARN ? "LOW " : "Bat ") + std::to_string(bat.percent) + "%";
}

static void drawStatus(uint8_t *f, const Editor &ed, const BatteryInfo &bat) {
  fillRect(f, 0, PANEL_Y, SCREEN_W - 1, SCREEN_H - 1, false);
  int page = ed.currentPage(), pages = ed.totalPages();

  // page progress bar: "Pg 2 ------[=]------ of 5"
  int rowY = PANEL_Y + 2;
  drawText(f, F_SMALL, 10, rowY, "Pg " + std::to_string(page), STATUS_BOLD);
  drawRightAligned(f, F_SMALL, SCREEN_W - 22, rowY, "of " + std::to_string(pages), STATUS_BOLD);
  int x0 = 90, x1 = SCREEN_W - 90, mid = rowY + 10, markerW = 40;
  hline(f, x0, x1, mid);
  double frac = pages > 1 ? (page - 1.0) / (pages - 1) : 0;
  int mx = (int)(x0 + (x1 - x0 - markerW) * frac);
  fillRect(f, mx, mid - 2, mx + markerW, mid + 2, STATUS_BOLD);

  // the divider between the text and the stats
  int divY = PANEL_Y + 28;
  hline(f, 10, SCREEN_W - 22, divY, 2);

  // stats row
  int valY = divY + 8, labelY = divY + 44;
  int sideY = valY + F_BIG.ascent - F_STATUS.ascent;  // put the side values on the same baseline as "Words:"
  float leftX = SCREEN_W * 0.17f, rightX = SCREEN_W * 0.83f;
  drawCentered(f, F_STATUS, leftX, sideY, ed.sessionTime(), STATUS_BOLD);
  drawCentered(f, F_SMALL, leftX, labelY, "Session Time", LABEL_BOLD);
  drawCentered(f, F_BIG, SCREEN_W / 2.0f, valY, "Words: " + thousands(ed.text().wordCount()), STATUS_BOLD);
  drawCentered(f, F_STATUS, rightX, sideY, thousands(ed.text().charCount()), STATUS_BOLD);
  drawCentered(f, F_SMALL, rightX, labelY, "Characters", LABEL_BOLD);

  // file name
  int nameY = labelY + 20;
  std::string name = ed.docName().empty() ? "untitled" : ed.docName();
  if (name.size() > DocStore::MAX_NAME_LEN) name = name.substr(0, DocStore::MAX_NAME_LEN - 1) + "~";
  drawCentered(f, F_NAME, SCREEN_W / 2.0f, nameY, name, STATUS_BOLD);

  // battery, bottom right
  std::string label = batteryLabel(bat);
  if (!label.empty()) drawRightAligned(f, F_SMALL, SCREEN_W - 22, nameY + F_NAME.ascent - F_SMALL.ascent, label, LABEL_BOLD);
}

// Writing time for the file list: "12h34m", or "34m" under an hour.
static std::string shortDuration(uint32_t secs) {
  uint32_t h = secs / 3600, m = secs % 3600 / 60;
  char buf[24];
  if (h) snprintf(buf, sizeof buf, "%uh%02um", (unsigned)h, (unsigned)m);
  else snprintf(buf, sizeof buf, "%um", (unsigned)m);
  return buf;
}

static void drawBrowser(uint8_t *f, const Editor &ed) {
  const int visible = Editor::BROWSE_ROWS;
  drawCentered(f, F_SMALL, SCREEN_W / 2.0f, TEXT_TOP,
               "Up/Down: choose  Shift: page  Enter: open  Del: delete  Ctrl+N: new  Esc: cancel");
  const auto &items = ed.browseItems();
  if (items.empty()) {
    drawText(f, F_TEXT, 10, LINE_H * 2, "(no saved files - Ctrl+N: new file)");
    return;
  }
  int idx = ed.browseIndex();
  int top = (idx / visible) * visible;  // the window moves a page at a time
  int y = TEXT_TOP + LINE_H;
  for (int i = top; i < (int)items.size() && i < top + visible; i++, y += LINE_H) {
    const auto &it = items[i];
    std::string marker = i == idx ? ">" : " ";
    if (i == idx && ed.browseConfirmDelete()) {
      drawText(f, F_TEXT, 10, y, marker + " " + it.name + "   delete? (y/n)");
    } else {
      // columns right to left: words, writing time, date; long names are cut to leave room
      std::string name = it.name.size() > 29 ? it.name.substr(0, 28) + "~" : it.name;
      drawText(f, F_TEXT, 10, y, marker + " " + name);
      std::string w = thousands(it.words) + (it.words == 1 ? " word" : " words");
      drawText(f, F_STATUS, 535, y + 5, it.date);
      drawRightAligned(f, F_STATUS, SCREEN_W - 22 - 150, y + 5, shortDuration(it.totalSecs));
      drawRightAligned(f, F_STATUS, SCREEN_W - 22, y + 5, w);
    }
  }
  if ((int)items.size() > visible) {
    int pages = ((int)items.size() + visible - 1) / visible;
    drawRightAligned(f, F_SMALL, SCREEN_W - 22, INPUT_Y + 8, std::to_string(idx / visible + 1) + "/" + std::to_string(pages));
  }
}

// The input line with styles; the cursor itself is always drawn plain.
static void drawInputLine(uint8_t *f, const Editor &ed) {
  std::string text;
  size_t cur;
  ed.currentInput(text, cur);
  if (cur > text.size()) cur = text.size();
  textfmt::State st;
  int x = drawFormatted(f, F_TEXT, MARGIN_X, INPUT_Y, text.substr(0, cur), st);
  if (ed.navRow() < 0) {  // the cursor is elsewhere while reviewing older lines
    drawRun(f, F_TEXT, x, INPUT_Y, "|", 1);
  }
  x += F_TEXT.w;
  drawFormatted(f, F_TEXT, x, INPUT_Y, text.substr(cur), st);
}

static bool showsInputLine(const Editor &ed) {
  return ed.mode() == Mode::Prompt || (ed.mode() == Mode::Edit && ed.scroll() == 1);
}

void renderDisplay(uint8_t *f, Editor &ed, const BatteryInfo &bat) {
  clear(f);
  if (ed.mode() == Mode::Browse) {
    drawBrowser(f, ed);
  } else {
    // newest visible line sits just above the input line
    auto vis = ed.text().visibleLines(ed.scroll());
    int y = INPUT_Y - LINE_H;
    for (auto it = vis.rbegin(); it != vis.rend(); ++it, y -= LINE_H) {
      textfmt::State st;
      drawFormatted(f, F_TEXT, MARGIN_X, y, it->substr(0, textfmt::rawIndex(*it, TextBuffer::COLS)), st);
    }
    if (ed.navRow() >= 0) {  // cursor bar between characters of a finished line
      int n = (int)ed.text().lines().size();
      int page = ed.scroll();
      int start = n - TextBuffer::LINES_ON_SCREEN * page;
      if (start < 0) start = 0;
      int shown = (int)vis.size();
      int idx = ed.navRow() - start;
      if (idx >= 0 && idx < shown) {
        int cy = INPUT_Y - LINE_H * (shown - idx);
        int cx = MARGIN_X + ed.navCol() * F_TEXT.w;
        fillRect(f, cx, cy, cx + 1, cy + F_TEXT.h - 1, true);
      }
    }
  }
  if (showsInputLine(ed)) drawInputLine(f, ed);
  drawStatus(f, ed, bat);

  std::string msg = ed.takeConsole();
  if (!msg.empty()) {
    // right-aligned on the input line's row; clear only its own box so the
    // status panel below is left alone
    int w = textWidth(F_TEXT, msg.size());
    fillRect(f, SCREEN_W - 22 - w, INPUT_Y, SCREEN_W - 1, INPUT_Y + F_TEXT.h - 1, false);
    drawText(f, F_TEXT, SCREEN_W - 22 - w, INPUT_Y, msg);
  }
}

void renderInput(uint8_t *f, Editor &ed, const BatteryInfo &bat) {
  fillRect(f, 0, INPUT_Y, SCREEN_W - 1, SCREEN_H - 1, false);
  drawInputLine(f, ed);
  drawStatus(f, ed, bat);  // the word count changes as you type
}

void renderMessage(uint8_t *f, const char *msg) {
  clear(f);
  std::string m = msg;
  drawText(f, F_TEXT, (SCREEN_W - textWidth(F_TEXT, m.size())) / 2, SCREEN_H / 2, m);
}

static void fillDisc(uint8_t *f, int cx, int cy, int r, bool black) {
  for (int y = -r; y <= r; y++)
    for (int x = -r; x <= r; x++)
      if (x * x + y * y <= r * r) setPixel(f, cx + x, cy + y, black);
}

// One bough: apex at (cx, top), widest at `bottom` where the half-width is `half`.
// The sides curve gently with ragged needles and the lower edge hangs in drooping
// scallops, so it reads as a branch rather than a triangle. `grow` fattens the
// shape (used for a white halo that separates it from the bough below).
static void fillBough(uint8_t *f, int cx, int top, int bottom, int half, float phase, bool black,
                      int grow) {
  const float PI_F = 3.14159265f;
  for (int y = top - grow; y <= bottom + 10 + grow; y++) {
    float t = (float)(y - top) / (float)(bottom - top);
    if (t < 0) t = 0;
    float tt = t > 1 ? 1.0f : t;
    float edge = half * powf(tt, 0.85f);
    if (tt > 0.15f && tt < 1.0f) edge += 3.0f * sinf(tt * 22.0f + phase);
    if (t >= 1.0f) edge = (float)half;
    for (int x = -half - grow; x <= half + grow; x++) {
      float ax = fabsf((float)x);
      float u = ax / (float)half;
      float scallop = fabsf(sinf(ax * PI_F / 30.0f + phase)) * (6.0f - 2.0f * u);
      float lower = bottom + scallop - 4.0f * u * u;  // tips curl up at the outer ends
      if (y > lower + grow) continue;
      if (ax <= edge + grow) setPixel(f, cx + x, y, black);
    }
  }
}

// A boxy present with a ribbon and bow. `dark` boxes are solid with a white ribbon,
// light ones are outlined with a black ribbon. A white halo keeps it clear of the tree.
static void drawPresent(uint8_t *f, int x0, int y0, int x1, int y1, bool dark) {
  fillRect(f, x0 - 4, y0 - 4, x1 + 4, y1 + 2, false);  // halo
  fillDisc(f, (x0 + x1) / 2 - 9, y0 - 8, 11, false);   // halos for the bow
  fillDisc(f, (x0 + x1) / 2 + 9, y0 - 8, 11, false);
  fillRect(f, x0, y0, x1, y1, true);
  if (!dark) fillRect(f, x0 + 3, y0 + 3, x1 - 3, y1 - 3, false);
  bool rib = !dark;  // ribbon colour: black on light boxes, white on dark ones
  int mx = (x0 + x1) / 2;
  fillRect(f, mx - 3, y0, mx + 3, y1, rib);                          // vertical ribbon
  int my = y0 + (y1 - y0) / 3;
  fillRect(f, x0, my - 3, x1, my + 3, rib);                          // horizontal band
  if (dark) fillRect(f, x0, y0, x1, y0 + 2, true);                   // keep the lid edge solid
  // bow: two loops and a knot above the lid
  for (int s = -1; s <= 1; s += 2) {
    fillDisc(f, mx + s * 9, y0 - 8, 8, true);
    fillDisc(f, mx + s * 9, y0 - 8, 3, false);
  }
  fillDisc(f, mx, y0 - 4, 5, true);
}

void renderSplash(uint8_t *f, const char *line) {
  clear(f);
  const int cx = SCREEN_W / 2;
  // trunk, slightly flared at the foot
  for (int y = 440; y <= 490; y++) {
    int w = 20 + (y > 470 ? (y - 470) / 2 : 0);
    fillRect(f, cx - w, y, cx + w, y, true);
  }
  // five boughs, bottom first so each upper one overlaps the one below, with a white halo
  struct Tier { int top, bottom, half; float phase; };
  static const Tier tiers[] = {{300, 440, 200, 0.6f}, {235, 360, 165, 1.9f}, {170, 290, 130, 0.3f},
                               {112, 215, 95, 2.4f},  {72, 150, 62, 1.1f}};
  for (const Tier &t : tiers) {
    fillBough(f, cx, t.top, t.bottom, t.half, t.phase, false, 5);
    fillBough(f, cx, t.top, t.bottom, t.half, t.phase, true, 0);
  }
  // star on top: a four-point sparkle
  const int starY = 42;
  for (int i = 0; i <= 28; i++) {
    int w = (28 - i) * 2 / 5;
    fillRect(f, cx - w, starY - i, cx + w, starY - i, true);
    fillRect(f, cx - w, starY + i, cx + w, starY + i, true);
    fillRect(f, cx - i, starY - w, cx - i, starY + w, true);
    fillRect(f, cx + i, starY - w, cx + i, starY + w, true);
  }
  // presents under the tree
  drawPresent(f, cx - 170, 438, cx - 90, 488, false);
  drawPresent(f, cx - 82, 458, cx - 40, 488, true);
  drawPresent(f, cx + 40, 436, cx + 118, 488, true);
  drawPresent(f, cx + 128, 456, cx + 176, 488, false);
  // ground: a gently curved drift of snow
  for (int x = -260; x <= 260; x++) {
    int y = 486 + (int)(8.0f * (float)(x * x) / (260.0f * 260.0f));
    fillRect(f, cx + x, y, cx + x, y + 2, true);
  }
  // ornaments (white discs with a black centre), tucked inside the boughs
  static const int orn[][2] = {{-20, 130}, {28, 190}, {-60, 262}, {45, 318}, {-100, 345},
                               {-20, 335}, {105, 395}, {-140, 405}, {-30, 400}, {70, 375}};
  for (const auto &o : orn) {
    fillDisc(f, cx + o[0], o[1], 9, false);
    fillDisc(f, cx + o[0], o[1], 3, true);
  }
  // snow
  static const int snow[][2] = {{90, 60},  {170, 120}, {260, 40},  {120, 250}, {60, 380},
                                {200, 450}, {330, 90},  {380, 300}, {700, 70},  {790, 150},
                                {640, 40},  {740, 280}, {850, 380}, {680, 420}, {560, 120},
                                {800, 470}, {150, 540}, {770, 540}, {880, 60},  {30, 200}};
  for (const auto &p : snow) fillDisc(f, p[0], p[1], 3, true);

  drawCentered(f, F_BIG, cx, 510, "Merry Christmas Tracy!", 2);
  drawCentered(f, F_TEXT, cx, 552, "Love, Jacob");
  drawCentered(f, F_SMALL, cx, 600, line);
}

}  // namespace ui
