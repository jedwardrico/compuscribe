#include "ui.h"

#include <algorithm>
#include <math.h>
#include <stdio.h>
#include <string.h>

#include "gfx.h"

namespace ui {
using namespace gfx;

static const Font &F_TEXT = FONT_18;    // text, input line, browser names
static const Font &F_SMALL = FONT_14;   // status row, hints, file list columns
static const Font &F_BIG = FONT_22;     // splash greeting
static const int STATUS_BOLD = 1;       // status row: same weight as body bold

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

// The status panel, two rows:
//   Session 01:02        Words: 1,234        Chars: 5,678
//   Pg 2/5                 file name                Bat 87%
static std::string shortDuration(uint32_t secs);

// `browseSecs` >= 0 (file browser only): show the highlighted file's total writing
// time in place of the character count.
static void drawStatus(uint8_t *f, const Editor &ed, const BatteryInfo &bat, int64_t browseSecs = -1) {
  fillRect(f, 0, PANEL_Y, SCREEN_W - 1, SCREEN_H - 1, false);
  hline(f, MARGIN_X, SCREEN_W - MARGIN_X, PANEL_Y + 1, 1);

  // stats row: session time left, words centre, characters right
  int statY = PANEL_Y + 6;
  drawText(f, F_SMALL, MARGIN_X, statY, "Session " + ed.sessionTime().substr(0, 5), STATUS_BOLD);
  drawCentered(f, F_SMALL, SCREEN_W / 2.0f, statY, "Words: " + thousands(ed.text().wordCount()), STATUS_BOLD);
  drawRightAligned(f, F_SMALL, SCREEN_W - MARGIN_X, statY,
                   browseSecs >= 0 ? "Total: " + shortDuration((uint32_t)browseSecs)
                                   : "Chars: " + thousands(ed.text().charCount()),
                   STATUS_BOLD);

  // bottom row: page left, file name centred, battery right
  int rowY = statY + F_SMALL.h + 4;
  std::string pg = "Pg " + std::to_string(ed.currentPage()) + "/" + std::to_string(ed.totalPages());
  std::string label = batteryLabel(bat);
  drawText(f, F_SMALL, MARGIN_X, rowY, pg, STATUS_BOLD);
  if (!label.empty()) drawRightAligned(f, F_SMALL, SCREEN_W - MARGIN_X, rowY, label, STATUS_BOLD);
  // The name is centred on the screen, so it can use half the width left of the
  // nearer neighbour on either side (plus a gap); longer names are cut with "~".
  int leftEnd = MARGIN_X + textWidth(F_SMALL, pg.size());
  int rightStart = label.empty() ? SCREEN_W : SCREEN_W - MARGIN_X - textWidth(F_SMALL, label.size());
  int half = std::min(SCREEN_W / 2 - leftEnd, rightStart - SCREEN_W / 2) - F_SMALL.w;
  int free = 2 * half / F_SMALL.w;
  std::string name = ed.docName().empty() ? "untitled" : ed.docName();
  if ((int)name.size() > free) name = free > 1 ? name.substr(0, free - 1) + "~" : "";
  if (!name.empty()) drawCentered(f, F_SMALL, SCREEN_W / 2.0f, rowY, name, STATUS_BOLD);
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
  drawCentered(f, F_SMALL, SCREEN_W / 2.0f, TEXT_TOP, "Enter open  Del delete  Ctrl + N new");
  const auto &items = ed.browseItems();
  if (items.empty()) {
    drawText(f, F_TEXT, MARGIN_X, LINE_H * 2, "(no saved files)");
    drawText(f, F_TEXT, MARGIN_X, LINE_H * 3, "Ctrl + N: new file");
    return;
  }
  int idx = ed.browseIndex();
  int top = (idx / visible) * visible;  // the window moves a page at a time
  int y = TEXT_TOP + LINE_H;
  for (int i = top; i < (int)items.size() && i < top + visible; i++, y += LINE_H) {
    const auto &it = items[i];
    std::string marker = i == idx ? ">" : " ";
    if (i == idx && ed.browseConfirmDelete()) {
      drawText(f, F_TEXT, MARGIN_X, y, marker + " " + it.name.substr(0, 12) + " delete? (y/n)");
    } else {
      // name on the left, then fixed right-aligned columns: date and words (a file with
      // no real date leaves that column blank). Long names are cut to fit. The writing
      // time is in the status panel, for the highlighted file.
      std::string name = it.name.size() > 17 ? it.name.substr(0, 16) + "~" : it.name;
      drawText(f, F_TEXT, MARGIN_X, y, marker + " " + name);
      int right = SCREEN_W - MARGIN_X;
      drawRightAligned(f, F_SMALL, right, y + 2, thousands(it.words) + "w");
      right -= textWidth(F_SMALL, 7 + 2);
      drawRightAligned(f, F_SMALL, right, y + 2, it.date);
    }
  }
  if ((int)items.size() > visible) {
    int pages = ((int)items.size() + visible - 1) / visible;
    drawRightAligned(f, F_SMALL, SCREEN_W - MARGIN_X, INPUT_Y + 2, std::to_string(idx / visible + 1) + "/" + std::to_string(pages));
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
  int64_t browseSecs = -1;
  if (ed.mode() == Mode::Browse) {
    const auto &items = ed.browseItems();
    browseSecs = items.empty() ? 0 : items[ed.browseIndex()].totalSecs;
  }
  drawStatus(f, ed, bat, browseSecs);

  std::string msg = ed.takeConsole();
  if (!msg.empty()) {
    // right-aligned on the input line's row; clear only its own box so the
    // status panel below is left alone
    int w = textWidth(F_TEXT, msg.size());
    fillRect(f, SCREEN_W - MARGIN_X - w, INPUT_Y, SCREEN_W - 1, INPUT_Y + F_TEXT.h - 1, false);
    drawText(f, F_TEXT, SCREEN_W - MARGIN_X - w, INPUT_Y, msg);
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

// The Christmas splash is drawn from the 920x680 design scaled by K.
static const float K = 0.42f;
static int S(float v) { return (int)(v * K + 0.5f); }
static int Sr(float v) { int r = S(v); return r < 1 ? 1 : r; }  // radii and thicknesses stay visible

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
  for (int y = top - grow; y <= bottom + Sr(10) + grow; y++) {
    float t = (float)(y - top) / (float)(bottom - top);
    if (t < 0) t = 0;
    float tt = t > 1 ? 1.0f : t;
    float edge = half * powf(tt, 0.85f);
    if (tt > 0.15f && tt < 1.0f) edge += 3.0f * K * sinf(tt * 22.0f + phase);
    if (t >= 1.0f) edge = (float)half;
    for (int x = -half - grow; x <= half + grow; x++) {
      float ax = fabsf((float)x);
      float u = ax / (float)half;
      float scallop = fabsf(sinf(ax * PI_F / (30.0f * K) + phase)) * (6.0f - 2.0f * u) * K;
      float lower = bottom + scallop - 4.0f * K * u * u;  // tips curl up at the outer ends
      if (y > lower + grow) continue;
      if (ax <= edge + grow) setPixel(f, cx + x, y, black);
    }
  }
}

// A boxy present with a ribbon and bow. `dark` boxes are solid with a white ribbon,
// light ones are outlined with a black ribbon. A white halo keeps it clear of the tree.
static void drawPresent(uint8_t *f, int x0, int y0, int x1, int y1, bool dark) {
  int halo = Sr(4), bowR = Sr(8), bowDx = Sr(9), ribbon = Sr(3);
  fillRect(f, x0 - halo, y0 - halo, x1 + halo, y1 + 1, false);
  fillDisc(f, (x0 + x1) / 2 - bowDx, y0 - bowR, bowR + Sr(3), false);
  fillDisc(f, (x0 + x1) / 2 + bowDx, y0 - bowR, bowR + Sr(3), false);
  fillRect(f, x0, y0, x1, y1, true);
  if (!dark) fillRect(f, x0 + ribbon, y0 + ribbon, x1 - ribbon, y1 - ribbon, false);
  bool rib = !dark;  // ribbon colour: black on light boxes, white on dark ones
  int mx = (x0 + x1) / 2;
  fillRect(f, mx - ribbon / 2, y0, mx + ribbon / 2, y1, rib);              // vertical ribbon
  int my = y0 + (y1 - y0) / 3;
  fillRect(f, x0, my - ribbon / 2, x1, my + ribbon / 2, rib);              // horizontal band
  if (dark) fillRect(f, x0, y0, x1, y0 + 1, true);                         // keep the lid edge solid
  for (int s = -1; s <= 1; s += 2) {                                       // bow: two loops and a knot
    fillDisc(f, mx + s * bowDx, y0 - bowR, bowR, true);
    if (bowR > 4) fillDisc(f, mx + s * bowDx, y0 - bowR, bowR / 3, false);
  }
  fillDisc(f, mx, y0 - bowR / 2, Sr(5), true);
}

// Draw `s` word-wrapped onto at most two lines of F_SMALL, centred, starting at y.
static void drawWrappedSmall(uint8_t *f, int y, const std::string &s) {
  size_t maxCols = (SCREEN_W - 2 * MARGIN_X) / F_SMALL.w;
  std::string a = s, b;
  if (s.size() > maxCols) {
    size_t cut = s.rfind(' ', maxCols);
    if (cut == std::string::npos) cut = maxCols;
    a = s.substr(0, cut);
    b = s.substr(cut + (s[cut] == ' ' ? 1 : 0));
    if (b.size() > maxCols) b = b.substr(0, maxCols);
  }
  drawCentered(f, F_SMALL, SCREEN_W / 2.0f, y, a);
  if (!b.empty()) drawCentered(f, F_SMALL, SCREEN_W / 2.0f, y + F_SMALL.h, b);
}

void renderSplash(uint8_t *f, const char *line) {
  clear(f);
  const int cx = SCREEN_W / 2;
  // trunk, slightly flared at the foot
  for (int y = S(440); y <= S(490); y++) {
    int w = S(20) + (y > S(470) ? (y - S(470)) / 2 : 0);
    fillRect(f, cx - w, y, cx + w, y, true);
  }
  // five boughs, bottom first so each upper one overlaps the one below, with a white halo
  struct Tier { int top, bottom, half; float phase; };
  static const Tier tiers[] = {{300, 440, 200, 0.6f}, {235, 360, 165, 1.9f}, {170, 290, 130, 0.3f},
                               {112, 215, 95, 2.4f},  {72, 150, 62, 1.1f}};
  for (const Tier &t : tiers) {
    fillBough(f, cx, S(t.top), S(t.bottom), S(t.half), t.phase, false, Sr(5));
    fillBough(f, cx, S(t.top), S(t.bottom), S(t.half), t.phase, true, 0);
  }
  // star on top: a four-point sparkle
  const int starY = S(42), starR = Sr(28);
  for (int i = 0; i <= starR; i++) {
    int w = (starR - i) * 2 / 5;
    fillRect(f, cx - w, starY - i, cx + w, starY - i, true);
    fillRect(f, cx - w, starY + i, cx + w, starY + i, true);
    fillRect(f, cx - i, starY - w, cx - i, starY + w, true);
    fillRect(f, cx + i, starY - w, cx + i, starY + w, true);
  }
  // presents under the tree
  drawPresent(f, cx - S(170), S(438), cx - S(90), S(488), false);
  drawPresent(f, cx - S(82), S(458), cx - S(40), S(488), true);
  drawPresent(f, cx + S(40), S(436), cx + S(118), S(488), true);
  drawPresent(f, cx + S(128), S(456), cx + S(176), S(488), false);
  // ground: a gently curved drift of snow
  for (int x = -S(260); x <= S(260); x++) {
    int y = S(486) + (int)(8.0f * K * (float)(x * x) / (float)(S(260) * S(260)));
    fillRect(f, cx + x, y, cx + x, y + 1, true);
  }
  // ornaments (white discs with a black centre), tucked inside the boughs
  static const int orn[][2] = {{-20, 130}, {28, 190}, {-60, 262}, {45, 318}, {-100, 345},
                               {-20, 335}, {105, 395}, {-140, 405}, {-30, 400}, {70, 375}};
  for (const auto &o : orn) {
    fillDisc(f, cx + S(o[0]), S(o[1]), Sr(9), false);
    fillDisc(f, cx + S(o[0]), S(o[1]), 1, true);
  }
  // snow: positions are in the 400x300 frame (kept off the tree)
  static const int snow[][2] = {{40, 30},  {75, 55},  {110, 20}, {55, 120}, {30, 170},
                                {90, 190}, {150, 50}, {330, 30}, {365, 65}, {290, 20},
                                {345, 120}, {375, 175}, {310, 185}, {255, 55}, {20, 90}, {385, 110}};
  for (const auto &p : snow) fillDisc(f, p[0], p[1], 1, true);

  drawCentered(f, F_BIG, cx, S(510), "Merry Christmas Tracy!", 2);
  drawCentered(f, F_TEXT, cx, S(510) + F_BIG.h + 2, "Love, Jacob");
  drawWrappedSmall(f, S(510) + F_BIG.h + 2 + F_TEXT.h + 4, line);
}

}  // namespace ui
