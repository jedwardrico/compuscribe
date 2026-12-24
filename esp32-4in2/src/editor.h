// The typewriter's behaviour: editing, the file-name prompt, the file browser,
// saving and loading. Port of the key handling in src/main.py. Pure C++ (no
// Arduino calls): feed it key events and it tells you what to redraw.
//
// Keys, as on the Pi:
//   typing        text; Enter ends a line; Backspace deletes
//   Arrow keys    move the cursor a line / character (Shift+arrow = a page); typing, Backspace and Enter edit at the cursor
//                 Ctrl+Left/Right = a word, Ctrl+Up/Down = a paragraph
//                 Ctrl+Shift+Up/Down = the next line after a blank line
//                 Ctrl+A / Ctrl+L = start / end of the line
//   Ctrl+B/I/U    bold / italic / underline
//   Ctrl+S        save (asks for a name the first time)
//   Ctrl+R        rename / save as        Ctrl+O  open a saved file
//   Ctrl+N        new file                Ctrl+Esc  power down
//   Ctrl+T        USB file transfer (the app runs it)
//   Ctrl+E        back up saved files to the cloud (the app does the upload)
// In the file browser: Up/Down choose (Shift = a page), Enter open, Delete
// delete (then y/n), Esc cancel.
#pragma once

#include <stdint.h>

#include <functional>
#include <string>
#include <vector>

#include "doc_store.h"
#include "hid_keys.h"
#include "text_buffer.h"

enum class Redraw : uint8_t {
  None,         // nothing changed on screen
  Input,        // only the input line / status strip at the bottom
  Display,      // the whole screen
  DisplayFull,  // the whole screen with a full (flashing) refresh to clear ghosting
};

enum class Mode : uint8_t { Edit, Prompt, Browse };

class Editor {
 public:
  static constexpr int BROWSE_ROWS = TextBuffer::LINES_ON_SCREEN - 2;

  struct BrowseItem {
    std::string name, date;
    size_t words;
    uint32_t totalSecs;  // total writing time (including this session, for the open file)
  };

  Editor(DocStore &docs, std::function<uint32_t()> nowMs) : docs_(docs), nowMs_(nowMs) {}

  void begin();                      // restore the working copy and current document
  Redraw onKey(const KeyEvent &e);
  Redraw tick();                     // call regularly: clears the "[Saved]" message after a second
  void saveNow() { saveCurrent(); }  // before power-off

  // --- state for drawing ---
  Mode mode() const { return mode_; }
  const TextBuffer &text() const { return text_; }
  int scroll() const { return scroll_; }
  // Cursor in a finished line while reviewing (row, visible column); row -1 = on the input line.
  int navRow() const { return navRow_; }
  int navCol() const { return navCol_; }
  int totalPages() const { return text_.totalPages(); }
  int currentPage() const;
  const std::string &docName() const { return doc_; }   // "" = untitled
  std::string sessionTime() const;                      // HH:MM:SS since the file was opened
  std::string totalTime() const;                        // HH:MM:SS: earlier sessions + this one
  // Seconds spent typing (gaps over ACTIVE_GAP_MS do not count), all sessions + this one.
  // Stored with the document but never shown.
  uint32_t activeSeconds() const { return baseTimes_.activeSecs + (uint32_t)(sessionActiveMs_ / 1000); }
  static constexpr uint32_t ACTIVE_GAP_MS = 10000;
  // text and cursor for the input line in the current mode
  void currentInput(std::string &text, size_t &cursor) const;
  const std::vector<BrowseItem> &browseItems() const { return browse_; }
  int browseIndex() const { return browseIndex_; }
  bool browseConfirmDelete() const { return confirmDelete_; }
  // The one-shot message ("[Saved]") to draw once; cleared by this call.
  std::string takeConsole() { std::string m = console_; console_.clear(); return m; }
  bool powerDownRequested() const { return powerDown_; }
  // True once after Ctrl+E: the app should run the cloud backup. The open document
  // has already been saved, and "[Syncing]" is queued as the message.
  bool takeBackupRequest() { bool r = backup_; backup_ = false; return r; }
  // True once after Ctrl+T: the app should run the USB transfer. The open document
  // has already been saved.
  bool takeTransferRequest() { bool r = transfer_; transfer_ = false; return r; }
  // After a transfer changed documents: reload the open document from disk (the PC may
  // have replaced it), or carry on as unnamed text if the PC deleted it.
  void reloadAfterTransfer();
  // Show a message (e.g. the backup result) at the next redraw. It stays on screen
  // until the user presses a key.
  void showMessage(const std::string &msg) { console_ = msg; clearArmed_ = false; stickyMessage_ = true; }

 private:
  Redraw editKey(const KeyEvent &e);
  Redraw promptKey(const KeyEvent &e);
  Redraw browseKey(const KeyEvent &e);
  Redraw ctrlKey(const KeyEvent &e);
  Redraw moveCursor(const KeyEvent &e);
  void resetNav();
  Redraw newDocument();
  Redraw endModal(const char *msg);
  Redraw finishPrompt();
  Redraw openDocument(const std::string &name);
  void startPrompt(bool rename, const std::string &label, const std::string &initial);
  void startBrowser();
  void saveCurrent();
  uint32_t sessionSecs() const { return (nowMs_() - sessionStartMs_) / 1000; }
  DocStore::WriteTime currentTimes() const;  // earlier sessions + this one
  void startSession(const DocStore::WriteTime &earlier);
  void noteTyping();
  void archiveCurrent();
  void setCurrent(const std::string &name);
  void armMessageClear() { clearAtMs_ = nowMs_() + 1000; clearArmed_ = true; }

  DocStore &docs_;
  std::function<uint32_t()> nowMs_;
  TextBuffer text_;
  std::string doc_;
  Mode mode_ = Mode::Edit;
  int scroll_ = 1;
  int navRow_ = -1, navCol_ = 0, navDesired_ = 0;
  std::string console_;
  uint32_t sessionStartMs_ = 0;
  DocStore::WriteTime baseTimes_;  // time from earlier sessions of the open document
  uint64_t sessionActiveMs_ = 0;   // typing time this session
  uint32_t lastKeyMs_ = 0;
  bool haveLastKey_ = false;
  uint32_t clearAtMs_ = 0;
  bool clearArmed_ = false;
  bool stickyMessage_ = false;
  bool powerDown_ = false;
  bool backup_ = false;
  bool transfer_ = false;
  // prompt
  bool promptRename_ = false;
  std::string promptLabel_, promptText_;
  // browser
  std::vector<BrowseItem> browse_;
  int browseIndex_ = 0;
  bool confirmDelete_ = false;
};
