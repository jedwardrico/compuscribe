#include "ui.h"

#include <math.h>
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
  if (bat.charging) return "Bat " + std::to_string(bat.percent) + "%+";
  return (bat.percent <= LOW_BATTERY_WARN ? "LOW " : "Bat ") + std::to_string(bat.percent) + "%";
}

static void drawStatus(uint8_t *f, const Editor &ed, const BatteryInfo &bat) {
  fillRect(f, 0, PANEL_Y, SCREEN_W - 1, SCREEN_H - 1, false);
  int page = ed.currentPage(), pages = ed.totalPages();

  // page progress bar: "Pg 2 ------[=]------ of 5"
  int rowY = PANEL_Y + 2;
  drawText(f, F_SMALL, 10, rowY, "Pg " + std::to_string(page), STATUS_BOLD);
  drawRightAligned(f, F_SMALL, SCREEN_W - 10, rowY, "of " + std::to_string(pages), STATUS_BOLD);
  int x0 = 90, x1 = SCREEN_W - 90, mid = rowY + 10, markerW = 40;
  hline(f, x0, x1, mid);
  double frac = pages > 1 ? (page - 1.0) / (pages - 1) : 0;
  int mx = (int)(x0 + (x1 - x0 - markerW) * frac);
  fillRect(f, mx, mid - 2, mx + markerW, mid + 2, STATUS_BOLD);

  // the divider between the text and the stats
  int divY = PANEL_Y + 28;
  hline(f, 10, SCREEN_W - 10, divY, 2);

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
  if (!label.empty()) drawRightAligned(f, F_SMALL, SCREEN_W - 10, nameY + F_NAME.ascent - F_SMALL.ascent, label, LABEL_BOLD);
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
      drawText(f, F_TEXT, 10, y, marker + " " + it.name);
      std::string w = thousands(it.words) + (it.words == 1 ? " word" : " words");
      drawText(f, F_STATUS, 580, y + 5, it.date);
      drawRightAligned(f, F_STATUS, SCREEN_W - 10, y + 5, w);
    }
  }
  if ((int)items.size() > visible) {
    int pages = ((int)items.size() + visible - 1) / visible;
    drawRightAligned(f, F_SMALL, SCREEN_W - 10, INPUT_Y + 8, std::to_string(idx / visible + 1) + "/" + std::to_string(pages));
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
  drawRun(f, F_TEXT, x, INPUT_Y, "|", 1);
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
  }
  if (showsInputLine(ed)) drawInputLine(f, ed);
  drawStatus(f, ed, bat);

  std::string msg = ed.takeConsole();
  if (!msg.empty()) {
    // right-aligned on the input line's row; clear only its own box so the
    // status panel below is left alone
    int w = textWidth(F_TEXT, msg.size());
    fillRect(f, SCREEN_W - 10 - w, INPUT_Y, SCREEN_W - 1, INPUT_Y + F_TEXT.h - 1, false);
    drawText(f, F_TEXT, SCREEN_W - 10 - w, INPUT_Y, msg);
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

// A solid triangle, apex at (cx, top), flat base at `bottom`, half-width `half` there.
static void fillTriangle(uint8_t *f, int cx, int top, int bottom, int half) {
  for (int y = top; y <= bottom; y++) {
    int w = (int)((long)half * (y - top) / (bottom - top));
    fillRect(f, cx - w, y, cx + w, y, true);
  }
}

void renderSplash(uint8_t *f, const char *line) {
  clear(f);
  const int cx = SCREEN_W / 2;
  // star on top: a four-point sparkle
  const int starY = 52;
  for (int i = 0; i <= 26; i++) {
    int w = (26 - i) / 4;
    fillRect(f, cx - w, starY - i, cx + w, starY - i, true);
    fillRect(f, cx - w, starY + i, cx + w, starY + i, true);
  }
  for (int i = 0; i <= 26; i++) {
    int w = (26 - i) / 4;
    fillRect(f, cx - i, starY - w, cx - i, starY + w, true);
    fillRect(f, cx + i, starY - w, cx + i, starY + w, true);
  }
  // three tiers of branches, each overlapping the one above
  fillTriangle(f, cx, 80, 220, 90);
  fillTriangle(f, cx, 160, 330, 140);
  fillTriangle(f, cx, 250, 450, 195);
  // trunk and ground
  fillRect(f, cx - 22, 451, cx + 22, 485, true);
  hline(f, cx - 230, cx + 230, 486, 3);
  // white gaps between tiers so they read as separate boughs
  for (int t = 0; t < 3; t++) {
    int y = (t == 0 ? 220 : t == 1 ? 330 : 450);
    int half = (t == 0 ? 90 : t == 1 ? 140 : 195);
    for (int x = -half; x <= half; x += 14) fillDisc(f, cx + x, y + 3, 4, false);
  }
  // ornaments (white discs with a black centre) and a garland of dots
  static const int orn[][2] = {{-30, 190}, {35, 140}, {-70, 300}, {10, 285}, {75, 320},
                               {-120, 420}, {-50, 395}, {40, 410}, {110, 430}, {-5, 350}};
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
  drawCentered(f, F_SMALL, cx, 600, line);
}

}  // namespace ui
