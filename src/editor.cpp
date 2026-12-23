#include "editor.h"

#include <stdio.h>

#include "textfmt.h"

void Editor::begin() {
  docs_.begin();
  text_.setLines(docs_.loadWorking());
  doc_ = docs_.loadCurrentName();
  resetNav();
  mode_ = Mode::Edit;
  startSession(docs_.loadTimes(doc_));
}

// A new session starts every time a file is opened (or the device starts): the session
// clock restarts, and the file's earlier total is what the new session adds to.
void Editor::startSession(const DocStore::WriteTime &earlier) {
  baseTimes_ = earlier;
  sessionStartMs_ = nowMs_();
  sessionActiveMs_ = 0;
  haveLastKey_ = false;
}

DocStore::WriteTime Editor::currentTimes() const {
  DocStore::WriteTime t;
  t.totalSecs = baseTimes_.totalSecs + sessionSecs();
  t.activeSecs = activeSeconds();
  return t;
}

// Count the time between two keystrokes as typing time, unless the pause was long.
void Editor::noteTyping() {
  uint32_t now = nowMs_();
  if (haveLastKey_ && now - lastKeyMs_ <= ACTIVE_GAP_MS) sessionActiveMs_ += now - lastKeyMs_;
  lastKeyMs_ = now;
  haveLastKey_ = true;
}

int Editor::currentPage() const {
  int p = totalPages() - scroll_ + 1;
  return p < 1 ? 1 : p;
}

static std::string hms(uint32_t secs) {
  char buf[16];
  snprintf(buf, sizeof buf, "%02u:%02u:%02u", (unsigned)(secs / 3600), (unsigned)(secs % 3600 / 60), (unsigned)(secs % 60));
  return buf;
}

std::string Editor::sessionTime() const { return hms(sessionSecs()); }
std::string Editor::totalTime() const { return hms(baseTimes_.totalSecs + sessionSecs()); }

void Editor::currentInput(std::string &text, size_t &cursor) const {
  if (mode_ == Mode::Prompt) {
    text = promptLabel_ + promptText_;
    cursor = text.size();
  } else {
    text = text_.input();
    cursor = text_.cursor();
  }
}

// --- documents -------------------------------------------------------------

void Editor::saveCurrent() {
  docs_.saveWorking(text_.lines());
  if (!doc_.empty()) docs_.saveDoc(doc_, text_.docLines());
  docs_.saveTimes(doc_, currentTimes());  // "" = text with no name yet
}

void Editor::setCurrent(const std::string &name) {
  doc_ = name;
  docs_.rememberCurrent(name);
}

// Save the current text before replacing it. Unnamed text gets a made-up name.
void Editor::archiveCurrent() {
  if (!doc_.empty()) {
    saveCurrent();
  } else {
    if (!text_.lines().empty() || !text_.input().empty()) {
      std::string name = docs_.newArchiveName();
      docs_.saveDoc(name, text_.docLines());
      docs_.saveTimes(name, currentTimes());
    }
    docs_.forgetTimes("");
  }
}

Redraw Editor::endModal(const char *msg) {
  mode_ = Mode::Edit;
  console_ = msg;
  return Redraw::Display;
}

Redraw Editor::openDocument(const std::string &name) {
  archiveCurrent();
  text_.setLines(docs_.loadDoc(name));
  resetNav();
  setCurrent(name);
  docs_.saveWorking(text_.lines());
  startSession(docs_.loadTimes(name));
  mode_ = Mode::Edit;
  console_ = "[Opened]";
  return Redraw::DisplayFull;
}

void Editor::startPrompt(bool rename, const std::string &label, const std::string &initial) {
  mode_ = Mode::Prompt;
  promptRename_ = rename;
  promptLabel_ = label;
  promptText_ = initial;
}

void Editor::startBrowser() {
  browse_.clear();
  for (auto &n : docs_.listDocuments()) {
    DocStore::Info info = docs_.docInfo(n);
    uint32_t secs = (n == doc_) ? currentTimes().totalSecs : docs_.loadTimes(n).totalSecs;
    browse_.push_back({n, info.date, info.words, secs});
  }
  browseIndex_ = 0;
  confirmDelete_ = false;
  for (size_t i = 0; i < browse_.size(); i++)
    if (browse_[i].name == doc_) browseIndex_ = (int)i;
  mode_ = Mode::Browse;
}

Redraw Editor::finishPrompt() {
  std::string name = DocStore::sanitizeName(promptText_);
  if (name.empty()) return endModal("[Cancelled]");
  if (name != doc_ && docs_.docExists(name)) {
    console_ = "[Name taken]";
    return Redraw::Display;
  }
  std::string old = doc_;
  setCurrent(name);
  saveCurrent();
  if (!old.empty() && old != name && promptRename_) docs_.removeDoc(old);
  if (old.empty()) docs_.forgetTimes("");  // the unnamed text's time now belongs to `name`
  return endModal("[Saved]");
}

// --- keys ------------------------------------------------------------------

Redraw Editor::onKey(const KeyEvent &e) {
  // A sticky message (the sync result) stays until the next key press; that key
  // press redraws the whole display so the message disappears.
  bool hadSticky = stickyMessage_;
  stickyMessage_ = false;
  Redraw r;
  switch (mode_) {
    case Mode::Prompt: r = promptKey(e); break;
    case Mode::Browse: r = browseKey(e); break;
    default: r = editKey(e); break;
  }
  if (hadSticky && (r == Redraw::None || r == Redraw::Input)) return Redraw::Display;
  return r;
}

Redraw Editor::promptKey(const KeyEvent &e) {
  switch (e.type) {
    case KeyType::Enter: return finishPrompt();
    case KeyType::Escape: return endModal("[Cancelled]");
    case KeyType::Backspace:
      if (!promptText_.empty()) promptText_.pop_back();
      return Redraw::Input;
    case KeyType::Char:
      if ((e.mods & (MOD_CTRL | MOD_ALT | MOD_GUI)) == 0 && promptText_.size() < DocStore::MAX_NAME_LEN)
        promptText_ += e.ch;
      return Redraw::Input;
    default: return Redraw::None;
  }
}

Redraw Editor::browseKey(const KeyEvent &e) {
  int last = browse_.empty() ? 0 : (int)browse_.size() - 1;
  if (confirmDelete_) {
    if (e.type == KeyType::Char && e.ch == 'y' && !browse_.empty()) {
      std::string name = browse_[browseIndex_].name;
      browse_.erase(browse_.begin() + browseIndex_);
      docs_.removeDoc(name);
      if (name == doc_) setCurrent("");  // text stays on screen, but is unsaved again
      last = browse_.empty() ? 0 : (int)browse_.size() - 1;
      browseIndex_ = browseIndex_ > last ? last : browseIndex_;
      if (browseIndex_ < 0) browseIndex_ = 0;
    }
    confirmDelete_ = false;
    return Redraw::Display;
  }
  if ((e.mods & MOD_CTRL) && e.type == KeyType::Char && e.ch == 'n') return newDocument();
  int step = (e.mods & MOD_SHIFT) ? BROWSE_ROWS : 1;  // shift = a page at a time
  switch (e.type) {
    case KeyType::Up:
      browseIndex_ = browseIndex_ - step < 0 ? 0 : browseIndex_ - step;
      return Redraw::Display;
    case KeyType::Down:
      browseIndex_ = browseIndex_ + step > last ? last : browseIndex_ + step;
      return Redraw::Display;
    case KeyType::Delete:
      if (browse_.empty()) return Redraw::None;
      confirmDelete_ = true;
      return Redraw::Display;
    case KeyType::Enter:
      if (browse_.empty()) return Redraw::None;
      return openDocument(browse_[browseIndex_].name);
    case KeyType::Escape:
      mode_ = Mode::Edit;
      return Redraw::Display;
    default: return Redraw::None;
  }
}

Redraw Editor::ctrlKey(const KeyEvent &e) {
  if (e.type == KeyType::Escape) {
    powerDown_ = true;
    return Redraw::None;
  }
  if (e.type != KeyType::Char) return Redraw::None;
  switch (e.ch) {
    case 's':
      if (!doc_.empty()) {
        saveCurrent();
        console_ = "[Saved]";
        armMessageClear();
      } else {
        startPrompt(false, "Save as: ", "");
      }
      return Redraw::Display;
    case 'r':
      startPrompt(true, "Rename to: ", doc_);
      return Redraw::Display;
    case 'o':
      startBrowser();
      return Redraw::Display;
    case 'b': text_.toggleFormat(textfmt::BOLD); return Redraw::Input;
    case 'i': text_.toggleFormat(textfmt::ITALIC); return Redraw::Input;
    case 'u': text_.toggleFormat(textfmt::UNDERLINE); return Redraw::Input;
    case 'n': return newDocument();
    case 'a':  // start of the line (only on a finished line; the input line is typed at its end)
    case 'l': {  // end of the line
      if (navRow_ < 0) return Redraw::None;
      int col = e.ch == 'a' ? 0 : (int)textfmt::visLen(text_.lines()[navRow_]);
      if (col == navCol_) return Redraw::None;
      navCol_ = navDesired_ = col;
      return Redraw::Display;
    }
    case 'e':
      if (!doc_.empty()) saveCurrent();  // text that was never named is not uploaded, as on the Pi
      backup_ = true;
      console_ = "[Syncing]";
      return Redraw::Display;
    case 't':  // transfer files over USB
      if (!doc_.empty()) saveCurrent();
      transfer_ = true;
      console_ = "[USB]";
      return Redraw::Display;
    default: return Redraw::None;
  }
}

void Editor::reloadAfterTransfer() {
  if (doc_.empty()) return;
  if (docs_.docExists(doc_)) {
    text_.setLines(docs_.loadDoc(doc_));
    resetNav();
    docs_.saveWorking(text_.lines());
  } else {
    setCurrent("");  // deleted from the PC: the text stays, unnamed
  }
}

// Save the current text and start an empty, unnamed document.
Redraw Editor::newDocument() {
  mode_ = Mode::Edit;
  archiveCurrent();
  text_.clear();
  resetNav();
  setCurrent("");
  docs_.saveWorking(text_.lines());
  startSession(DocStore::WriteTime());
  console_ = "[New]";
  armMessageClear();
  return Redraw::DisplayFull;  // clean slate: a full refresh clears the old page
}

Redraw Editor::editKey(const KeyEvent &e) {
  if (e.mods & (MOD_ALT | MOD_GUI)) return Redraw::None;
  if ((e.mods & MOD_CTRL) && (e.type == KeyType::Up || e.type == KeyType::Down || e.type == KeyType::Left ||
                              e.type == KeyType::Right))
    return moveCursor(e);
  if (e.mods & MOD_CTRL) return ctrlKey(e);
  if (e.type == KeyType::Char || e.type == KeyType::Tab || e.type == KeyType::Backspace || e.type == KeyType::Enter)
    noteTyping();
  if (navRow_ >= 0) {  // editing inside the text
    bool edited = true;
    switch (e.type) {
      case KeyType::Char: text_.insertAt(navRow_, navCol_, e.ch); break;
      case KeyType::Tab: text_.insertAt(navRow_, navCol_, ' '); text_.insertAt(navRow_, navCol_, ' '); break;
      case KeyType::Backspace: text_.backspaceAt(navRow_, navCol_); break;
      case KeyType::Enter: text_.splitAt(navRow_, navCol_); break;
      default: edited = false; break;
    }
    if (edited) {
      navDesired_ = navCol_;
      scroll_ = (int)(text_.lines().size() - navRow_ + TextBuffer::LINES_ON_SCREEN - 1) / TextBuffer::LINES_ON_SCREEN;
      return Redraw::Display;
    }
  }
  bool linesChanged = false;
  switch (e.type) {
    case KeyType::Char: linesChanged = text_.typeChar(e.ch); break;
    case KeyType::Tab: linesChanged = text_.typeTab(); break;
    case KeyType::Backspace: text_.backspace(); break;
    case KeyType::Enter:
      text_.enter();
      return Redraw::Display;
    case KeyType::Up:
    case KeyType::Down:
    case KeyType::Left:
    case KeyType::Right: return moveCursor(e);
    default: return Redraw::None;
  }
  if (linesChanged) return Redraw::Display;
  return scroll_ == 1 ? Redraw::Input : Redraw::None;  // no input line while reviewing older pages
}

void Editor::resetNav() {
  navRow_ = -1;
  navCol_ = navDesired_ = 0;
  scroll_ = 1;
}

// Move the cursor around the text. Rows are the finished lines, then the input line
// (row n, where typing happens). Up/Down move a line, Left/Right a character and wrap
// to the neighbouring line; holding Shift moves a whole page.
Redraw Editor::moveCursor(const KeyEvent &e) {
  const auto &lines = text_.lines();
  int n = (int)lines.size();
  if (n == 0) return Redraw::None;
  bool page = (e.mods & MOD_SHIFT) != 0;
  bool ctrl = (e.mods & MOD_CTRL) != 0;
  int pos = navRow_ < 0 ? n : navRow_;
  int col = navRow_ < 0 ? 0 : navCol_;
  int len = pos < n ? (int)textfmt::visLen(lines[pos]) : 0;
  int newPos = pos, newCol = col;
  bool vertical = false;
  if (ctrl) {
    if (e.type == KeyType::Left || e.type == KeyType::Right) {
      // by word, on the text without style markers
      std::string t = pos < n ? textfmt::stripMarkers(lines[pos]) : "";
      if (e.type == KeyType::Left) {
        if (col == 0) {
          if (pos > 0) { newPos = pos - 1; newCol = (int)textfmt::visLen(lines[newPos]); }
        } else {
          int c = col;
          while (c > 0 && t[c - 1] == ' ') c--;
          while (c > 0 && t[c - 1] != ' ') c--;
          newCol = c;
        }
      } else if (pos < n) {
        int c = col;
        if (c >= len) { newPos = pos + 1; newCol = 0; }
        else {
          while (c < len && t[c] != ' ') c++;
          while (c < len && t[c] == ' ') c++;
          newCol = c;
        }
      }
      navDesired_ = newCol;
    } else if (page) {
      // Ctrl+Shift+Up/Down: to the next line that follows a completely blank line
      auto afterBlank = [&](int r) {
        return r > 0 && textfmt::stripMarkers(lines[r - 1]).empty() && !textfmt::stripMarkers(lines[r]).empty();
      };
      vertical = true;
      if (e.type == KeyType::Up) {
        newPos = pos - 1;
        while (newPos > 0 && !afterBlank(newPos)) newPos--;
      } else {
        newPos = pos + 1;
        while (newPos < n && !afterBlank(newPos)) newPos++;
      }
      newCol = 0;
      navDesired_ = 0;
    } else {
      // by paragraph: to its first line; a paragraph ends at a blank line, or where the
      // next line's first word would have fitted (so the line was ended with Enter)
      auto startsPara = [&](int r) {
        if (r <= 0) return true;
        const std::string a = textfmt::stripMarkers(lines[r - 1]);
        if (a.empty() || lines[r].empty()) return true;
        std::string b = textfmt::stripMarkers(lines[r]);
        size_t w = b.find(' ');
        if (w == std::string::npos) w = b.size();
        return a.size() + 1 + w <= TextBuffer::COLS;
      };
      vertical = true;
      if (e.type == KeyType::Up) {
        newPos = pos - 1;
        if (pos < n && col > 0 && startsPara(pos)) newPos = pos;
        else while (newPos > 0 && !startsPara(newPos)) newPos--;
        if (pos == n && n > 0 && newPos == pos - 1 && newPos < 0) newPos = 0;
      } else {
        newPos = pos + 1;
        while (newPos < n && !startsPara(newPos)) newPos++;
      }
      newCol = 0;
      navDesired_ = 0;
    }
  } else if (page) {
    int step = TextBuffer::LINES_ON_SCREEN;
    bool back = e.type == KeyType::Up || e.type == KeyType::Left;
    newPos = back ? pos - step : pos + step;
    vertical = true;
  } else {
    switch (e.type) {
      case KeyType::Up: newPos = pos - 1; vertical = true; break;
      case KeyType::Down: newPos = pos + 1; vertical = true; break;
      case KeyType::Left:
        if (pos == n) { newPos = n - 1; newCol = (int)textfmt::visLen(lines[newPos]); }
        else if (col > 0) newCol = col - 1;
        else if (pos > 0) { newPos = pos - 1; newCol = (int)textfmt::visLen(lines[newPos]); }
        break;
      case KeyType::Right:
        if (pos == n) break;
        if (col < len) newCol = col + 1;
        else { newPos = pos + 1; newCol = 0; }
        break;
      default: break;
    }
    if (!vertical) navDesired_ = newCol;
  }
  if (newPos < 0) newPos = 0;
  if (newPos > n) newPos = n;
  if (vertical && !ctrl) newCol = navDesired_;
  if (newPos == pos && (newPos == n || newCol == col)) return Redraw::None;
  if (newPos >= n) {
    resetNav();
  } else {
    int l = (int)textfmt::visLen(lines[newPos]);
    if (newCol > l) newCol = l;
    navRow_ = newPos;
    navCol_ = newCol;
    scroll_ = (n - newPos + TextBuffer::LINES_ON_SCREEN - 1) / TextBuffer::LINES_ON_SCREEN;
  }
  return Redraw::Display;
}

Redraw Editor::tick() {
  if (clearArmed_ && (int32_t)(nowMs_() - clearAtMs_) >= 0) {
    clearArmed_ = false;
    return Redraw::Display;  // redraw without the message
  }
  return Redraw::None;
}
