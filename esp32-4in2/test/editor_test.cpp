// Scenario tests for Editor + DocStore on a real folder.
#include "doc_store.h"
#include "editor.h"
#include "textfmt.h"
#include "host_storage.h"
#include <stdio.h>
#include <string>

static int fails = 0;
#define CHECK(c) do { if (!(c)) { printf("FAIL line %d: %s\n", __LINE__, #c); fails++; } } while (0)
static std::string hx(const std::string &s) { std::string r; char b[4]; for (unsigned char c : s) { snprintf(b, 4, c < 32 ? "<%d>" : "%c", c); r += b; } return r; }
#define CHECK_EQ(a, b) do { std::string _a = (a), _b = (b); if (_a != _b) { printf("FAIL line %d: %s\n  got      [%s]\n  expected [%s]\n", __LINE__, #a, hx(_a).c_str(), hx(_b).c_str()); fails++; } } while (0)

static uint32_t nowMs = 0;
static KeyEvent K(KeyType t, char c = 0, uint8_t m = 0) { return KeyEvent{t, c, m}; }
static Redraw typeStr(Editor &ed, const char *s) {
  Redraw r = Redraw::None;
  for (; *s; s++) r = ed.onKey(K(KeyType::Char, *s));
  return r;
}
static Redraw ctrl(Editor &ed, char c) { return ed.onKey(K(KeyType::Char, c, MOD_CTRL)); }
static Redraw press(Editor &ed, KeyType t, uint8_t m = 0) { return ed.onKey(K(t, 0, m)); }
static std::string rd(Storage &fs, const char *path) { std::string s; return fs.readFile(path, s) ? s : "<missing>"; }

int main() {
  std::string root = std::string(getenv("TMPDIR") ? getenv("TMPDIR") : "/tmp") + "/compuscribe_editor_test";
  std::filesystem::remove_all(root);
  HostStorage fs(root);
  DocStore docs(fs);
  Editor ed(docs, [] { return nowMs; });
  ed.begin();

  // typing: Input redraw; Enter does not save (only Ctrl+S and the failsafes do)
  CHECK(typeStr(ed, "hello world") == Redraw::Input);
  CHECK(press(ed, KeyType::Enter) == Redraw::Display);
  CHECK(!fs.exists("/cache.txt"));
  ed.saveNow();
  CHECK_EQ(rd(fs, "/cache.txt"), "hello world\n");
  typeStr(ed, "second");
  CHECK(ed.text().lines().size() == 1 && ed.text().input() == "second");

  // first Ctrl+S asks for a name; the name is cleaned up; the open line is included
  CHECK(ctrl(ed, 's') == Redraw::Display && ed.mode() == Mode::Prompt);
  std::string t; size_t c;
  ed.currentInput(t, c);
  CHECK_EQ(t, "Save as: ");
  typeStr(ed, "My Doc!");
  CHECK(press(ed, KeyType::Backspace) == Redraw::Input);  // delete the '!'
  typeStr(ed, "?");
  CHECK(press(ed, KeyType::Enter) == Redraw::Display);
  CHECK(ed.mode() == Mode::Edit);
  CHECK_EQ(ed.takeConsole(), "[Saved]");
  CHECK_EQ(ed.docName(), "My Doc_");
  CHECK_EQ(rd(fs, "/documents/My Doc_.md"), "hello world\nsecond\n");
  CHECK_EQ(rd(fs, "/current_doc.txt"), "My Doc_");

  // Ctrl+E saves the open document and asks the app to run the backup
  typeStr(ed, "unsaved tail");
  CHECK(!ed.takeBackupRequest());
  CHECK(ctrl(ed, 'e') == Redraw::Display);
  CHECK_EQ(ed.takeConsole(), "[Syncing]");
  CHECK(ed.takeBackupRequest() && !ed.takeBackupRequest());
  CHECK_EQ(rd(fs, "/documents/My Doc_.md"), "hello world\nsecondunsaved tail\n");
  ed.showMessage("[Synced]");
  CHECK_EQ(ed.takeConsole(), "[Synced]");

  for (int i = 0; i < 12; i++) press(ed, KeyType::Backspace);

  // formatting is stored as Markdown
  ctrl(ed, 'b'); typeStr(ed, " bold"); ctrl(ed, 'b'); typeStr(ed, " x"); ctrl(ed, 'i'); typeStr(ed, "it");
  press(ed, KeyType::Enter);
  ctrl(ed, 's'); ed.takeConsole();
  CHECK_EQ(rd(fs, "/documents/My Doc_.md"), "hello world\nsecond **bold** x*it*\n");

  // Ctrl+S on a saved document: message, then a redraw a second later removes it
  nowMs = 5000;
  CHECK(ctrl(ed, 's') == Redraw::Display);
  CHECK_EQ(ed.takeConsole(), "[Saved]");
  CHECK(ed.tick() == Redraw::None);
  nowMs = 6001;
  CHECK(ed.tick() == Redraw::Display);
  CHECK(ed.tick() == Redraw::None);

  // rename removes the old file
  ctrl(ed, 'r');
  ed.currentInput(t, c);
  CHECK_EQ(t, "Rename to: My Doc_");
  for (int i = 0; i < 6; i++) press(ed, KeyType::Backspace);  // "My Doc_" -> "M" ... then type
  typeStr(ed, "ew name");
  press(ed, KeyType::Enter);
  CHECK_EQ(ed.docName(), "Mew name");
  CHECK(!docs.docExists("My Doc_") && docs.docExists("Mew name"));
  ed.takeConsole();

  // a second document, then "name taken" and cancelling
  ctrl(ed, 'n');
  CHECK_EQ(ed.takeConsole(), "[New]");
  CHECK(ed.docName().empty() && ed.text().lines().empty());
  typeStr(ed, "other"); press(ed, KeyType::Enter);
  ctrl(ed, 's'); typeStr(ed, "Mew name");
  CHECK(press(ed, KeyType::Enter) == Redraw::Display);
  CHECK(ed.mode() == Mode::Prompt);
  CHECK_EQ(ed.takeConsole(), "[Name taken]");
  press(ed, KeyType::Escape);
  CHECK(ed.mode() == Mode::Edit);
  CHECK_EQ(ed.takeConsole(), "[Cancelled]");
  ctrl(ed, 's'); typeStr(ed, "...");  // sanitises to an empty name
  press(ed, KeyType::Enter);
  CHECK_EQ(ed.takeConsole(), "[Cancelled]");
  ctrl(ed, 's'); typeStr(ed, "Second"); press(ed, KeyType::Enter); ed.takeConsole();
  CHECK(docs.docExists("Second"));

  // browser: most recently saved first, open with Enter
  CHECK(ctrl(ed, 'o') == Redraw::Display && ed.mode() == Mode::Browse);
  CHECK(ed.browseItems().size() == 2);
  CHECK_EQ(ed.browseItems()[0].name, "Second");
  CHECK_EQ(ed.browseItems()[1].name, "Mew name");
  CHECK(ed.browseItems()[1].words == 5);  // hello world / second bold xit = 5 words
  CHECK(ed.browseIndex() == 0);  // current doc is selected
  CHECK(press(ed, KeyType::Down) == Redraw::Display && ed.browseIndex() == 1);
  CHECK(press(ed, KeyType::Down) == Redraw::Display && ed.browseIndex() == 1);  // clamped
  CHECK(press(ed, KeyType::Enter) == Redraw::DisplayFull);
  CHECK(ed.mode() == Mode::Edit && ed.docName() == "Mew name");
  CHECK_EQ(ed.takeConsole(), "[Opened]");
  CHECK(ed.text().lines().size() == 2);
  CHECK_EQ(ed.text().lines()[1], std::string("second \x01") + "bold\x01 x\x02" + "it\x02");

  // delete from the browser: confirm with y, cancel with anything else
  ctrl(ed, 'o');
  CHECK(press(ed, KeyType::Delete) == Redraw::Display && ed.browseConfirmDelete());
  ed.onKey(K(KeyType::Char, 'n'));
  CHECK(!ed.browseConfirmDelete() && ed.browseItems().size() == 2);
  press(ed, KeyType::Delete); ed.onKey(K(KeyType::Char, 'y'));
  CHECK(ed.browseItems().size() == 1 && !docs.docExists("Mew name"));
  CHECK(ed.docName().empty());  // deleting the open doc makes the text unsaved again
  press(ed, KeyType::Escape);
  CHECK(ed.mode() == Mode::Edit);

  // new on unsaved text archives it under a made-up name
  ctrl(ed, 'n');
  CHECK(docs.docExists("untitled_1"));

  // Ctrl+N inside the browser also starts a new file (and works with an empty list)
  typeStr(ed, "abc");
  ctrl(ed, 'o');
  CHECK(ed.mode() == Mode::Browse);
  CHECK(ctrl(ed, 'n') == Redraw::DisplayFull);
  CHECK(ed.mode() == Mode::Edit && ed.docName().empty() && ed.text().lines().empty());
  CHECK_EQ(ed.takeConsole(), "[New]");

  // pages: 30 lines = 3 pages; the cursor moves a line at a time, Shift+arrow a page
  for (int i = 0; i < 30; i++) { typeStr(ed, "line"); press(ed, KeyType::Enter); }
  CHECK(ed.totalPages() == 3 && ed.currentPage() == 3 && ed.scroll() == 1);
  CHECK(press(ed, KeyType::Up) == Redraw::Display && ed.navRow() == 29 && ed.scroll() == 1);
  CHECK(ed.navCol() == 0);
  press(ed, KeyType::Left);  // start of a line: wraps to the end of the one above
  CHECK(ed.navRow() == 28 && ed.navCol() == 4);
  press(ed, KeyType::Left);
  CHECK(ed.navRow() == 28 && ed.navCol() == 3);
  press(ed, KeyType::Right); press(ed, KeyType::Right);  // end of line: on to the next
  CHECK(ed.navRow() == 29 && ed.navCol() == 0);
  press(ed, KeyType::Down);  // back on the input line
  CHECK(ed.navRow() == -1);
  CHECK(press(ed, KeyType::Down) == Redraw::None);
  CHECK(press(ed, KeyType::Up, MOD_SHIFT) == Redraw::Display && ed.navRow() == 30 - TextBuffer::LINES_ON_SCREEN && ed.scroll() == 1);
  press(ed, KeyType::Up, MOD_SHIFT);
  CHECK(ed.navRow() == 30 - 2 * TextBuffer::LINES_ON_SCREEN && ed.scroll() == 2);
  press(ed, KeyType::Up, MOD_SHIFT);
  CHECK(ed.navRow() == 0 && ed.scroll() == 3 && ed.currentPage() == 1);  // capped at the first line
  CHECK(press(ed, KeyType::Up) == Redraw::None);
  // typing and Backspace edit the line under the cursor
  CHECK(typeStr(ed, "x") == Redraw::Display && ed.text().lines()[0] == "xline" && ed.navCol() == 1);
  press(ed, KeyType::Backspace);
  CHECK(ed.text().lines()[0] == "line" && ed.navCol() == 0);
  press(ed, KeyType::Right); press(ed, KeyType::Right);
  press(ed, KeyType::Enter);  // splits the line at the cursor
  CHECK(ed.text().lines().size() == 31 && ed.text().lines()[0] == "li" && ed.text().lines()[1] == "ne");
  CHECK(ed.navRow() == 1 && ed.navCol() == 0);
  press(ed, KeyType::Backspace);  // joins it back
  CHECK(ed.text().lines().size() == 30 && ed.text().lines()[0] == "line" && ed.navRow() == 0 && ed.navCol() == 2);
  for (int i = 0; i < 15; i++) typeStr(ed, "wxyz ");  // overflow wraps at a space and flows down
  bool fits = true;
  for (auto &l : ed.text().lines()) fits = fits && textfmt::visLen(l) <= TextBuffer::COLS;
  CHECK(fits && ed.navRow() >= 1 && ed.text().lines()[0].substr(0, 7) == "liwxyz ");
  for (int i = 0; i < 75; i++) press(ed, KeyType::Backspace);
  CHECK(ed.text().lines()[0].substr(0, 2) == "li" && ed.navRow() == 0 && ed.navCol() == 2);
  // Ctrl+Left/Right move by word, Ctrl+Up/Down by paragraph
  {
    std::filesystem::remove_all(root + "_nav");
    HostStorage nfs(root + "_nav");
    DocStore nd(nfs);
    Editor ne(nd, [] { return nowMs; });
    ne.begin();
    typeStr(ne, "one two  three"); press(ne, KeyType::Enter);
    typeStr(ne, "second para"); press(ne, KeyType::Enter);
    press(ne, KeyType::Enter);
    typeStr(ne, "third"); press(ne, KeyType::Enter);
    press(ne, KeyType::Up);  // row 3 ("third"), col 0
    press(ne, KeyType::Left);  // end of the blank line (row 2)
    CHECK(ne.navRow() == 2);
    press(ne, KeyType::Up); press(ne, KeyType::Up);
    CHECK(ne.navRow() == 0 && ne.navCol() == 0);
    press(ne, KeyType::Right, MOD_CTRL); CHECK(ne.navCol() == 4);
    press(ne, KeyType::Right, MOD_CTRL); CHECK(ne.navCol() == 9);
    press(ne, KeyType::Right, MOD_CTRL); CHECK(ne.navCol() == 14);
    press(ne, KeyType::Right, MOD_CTRL); CHECK(ne.navRow() == 1 && ne.navCol() == 0);
    press(ne, KeyType::Left, MOD_CTRL); CHECK(ne.navRow() == 0 && ne.navCol() == 14);
    press(ne, KeyType::Left, MOD_CTRL); CHECK(ne.navCol() == 9);
    press(ne, KeyType::Left, MOD_CTRL); CHECK(ne.navCol() == 4);
    press(ne, KeyType::Down, MOD_CTRL); CHECK(ne.navRow() == 1 && ne.navCol() == 0);
    press(ne, KeyType::Down, MOD_CTRL); CHECK(ne.navRow() == 2);
    press(ne, KeyType::Down, MOD_CTRL); CHECK(ne.navRow() == 3);
    press(ne, KeyType::Down, MOD_CTRL); CHECK(ne.navRow() == -1);
    press(ne, KeyType::Up, MOD_CTRL); CHECK(ne.navRow() == 3);
    press(ne, KeyType::Up, MOD_CTRL); CHECK(ne.navRow() == 2);
    press(ne, KeyType::Up, MOD_CTRL); CHECK(ne.navRow() == 1);
    // Ctrl+A / Ctrl+L: start / end of the line
    press(ne, KeyType::Right); press(ne, KeyType::Right);
    ctrl(ne, 'l'); CHECK(ne.navRow() == 1 && ne.navCol() == 11);
    ctrl(ne, 'a'); CHECK(ne.navRow() == 1 && ne.navCol() == 0);
    // Ctrl+Shift+Up/Down: the next line after a blank line (row 3, "third")
    press(ne, KeyType::Up, MOD_CTRL | MOD_SHIFT); CHECK(ne.navRow() == 0);
    press(ne, KeyType::Down, MOD_CTRL | MOD_SHIFT); CHECK(ne.navRow() == 3 && ne.navCol() == 0);
    press(ne, KeyType::Down, MOD_CTRL | MOD_SHIFT); CHECK(ne.navRow() == -1);
    press(ne, KeyType::Up, MOD_CTRL | MOD_SHIFT); CHECK(ne.navRow() == 3);
    press(ne, KeyType::Up, MOD_CTRL | MOD_SHIFT); CHECK(ne.navRow() == 0);
  }

  press(ed, KeyType::Down, MOD_SHIFT); press(ed, KeyType::Down, MOD_SHIFT); press(ed, KeyType::Down, MOD_SHIFT);
  CHECK(ed.navRow() == -1);
  press(ed, KeyType::Down, MOD_SHIFT);
  CHECK(ed.scroll() == 1);

  // everything comes back after a restart
  ed.saveNow();
  Editor ed2(docs, [] { return nowMs; });
  ed2.begin();
  CHECK(ed2.text().lines() == ed.text().lines());

  // session time and power down
  nowMs = 100000; Editor ed3(docs, [] { return nowMs; }); ed3.begin();
  nowMs = 100000 + 3723000;
  CHECK_EQ(ed3.sessionTime(), "01:02:03");
  CHECK(!ed3.powerDownRequested());
  press(ed3, KeyType::Escape, MOD_CTRL);
  CHECK(ed3.powerDownRequested());

  // writing time: sessions add up per file, reopening restarts the session clock, and
  // typing time (pauses over 10 s excluded) is kept separately
  {
    std::filesystem::remove_all(root + "_times");
    HostStorage tfs(root + "_times");
    DocStore td(tfs);
    nowMs = 0;
    Editor te(td, [] { return nowMs; });
    te.begin();
    typeStr(te, "a"); nowMs += 3000; typeStr(te, "b"); nowMs += 20000; typeStr(te, "c"); nowMs += 2000; typeStr(te, "d");
    nowMs += 75000;  // 100 s in the file, 5 s of it typing
    CHECK_EQ(te.sessionTime(), "00:01:40");
    CHECK_EQ(te.totalTime(), "00:01:40");
    CHECK(te.activeSeconds() == 5);
    ctrl(te, 's'); typeStr(te, "tdoc"); press(te, KeyType::Enter);
    CHECK(td.loadTimes("tdoc").totalSecs == 100 && td.loadTimes("tdoc").activeSecs == 5);
    CHECK(td.loadTimes("").totalSecs == 0);
    // power cycle: the session clock restarts, the total carries on
    nowMs += 500000;
    Editor te2(td, [] { return nowMs; });
    te2.begin();
    CHECK_EQ(te2.sessionTime(), "00:00:00");
    CHECK_EQ(te2.totalTime(), "00:01:40");
    nowMs += 60000; typeStr(te2, "x"); nowMs += 4000; typeStr(te2, "y");
    CHECK_EQ(te2.sessionTime(), "00:01:04");
    CHECK_EQ(te2.totalTime(), "00:02:44");
    CHECK(te2.activeSeconds() == 9);
    ctrl(te2, 's');
    CHECK(td.loadTimes("tdoc").totalSecs == 164 && td.loadTimes("tdoc").activeSecs == 9);
    // a new file starts at zero; reopening the old one restores its total
    ctrl(te2, 'n');
    CHECK_EQ(te2.totalTime(), "00:00:00");
    ctrl(te2, 'o'); press(te2, KeyType::Enter);
    CHECK_EQ(te2.docName(), "tdoc");
    nowMs += 3600000;
    ctrl(te2, 'o');  // the list shows total time, live for the open file
    CHECK(te2.browseItems().size() == 1 && te2.browseItems()[0].totalSecs == 164 + 3600);
    press(te2, KeyType::Escape);
    nowMs -= 3600000;
    CHECK_EQ(te2.sessionTime(), "00:00:00");
    CHECK_EQ(te2.totalTime(), "00:02:44");
    // rename moves the time; delete removes it
    ctrl(te2, 'r'); for (int i = 0; i < 4; i++) press(te2, KeyType::Backspace); typeStr(te2, "renamed"); press(te2, KeyType::Enter);
    CHECK(td.loadTimes("renamed").totalSecs == 164 && td.loadTimes("tdoc").totalSecs == 0);
    td.removeDoc("renamed");
    CHECK(td.loadTimes("renamed").totalSecs == 0);
  }

  // archived text is named by date once the clock is set
  setenv("TZ", "UTC0", 1); tzset();
  DocStore clocked(fs);
  clocked.setClock([] { return (time_t)1762955101; });  // 2025-11-12 13:45:01 UTC
  CHECK_EQ(clocked.newArchiveName(), "untitled_20251112_134501");
  docs.saveDoc("untitled_20251112_134501", {"x"});
  CHECK_EQ(clocked.newArchiveName(), "untitled_20251112_134501_2");
  clocked.setClock([] { return (time_t)0; });  // clock not set: counter names again
  CHECK(clocked.newArchiveName().rfind("untitled_", 0) == 0 && clocked.newArchiveName().find('_', 9) == std::string::npos);
  // a file's date appears only when its time is real, and follows the timezone
  setenv("TZ", "JST-9", 1); tzset();
  struct FsWithTime : HostStorage {
    using HostStorage::HostStorage;
    std::vector<FileEntry> listDir(const std::string &d) override {
      auto v = HostStorage::listDir(d);
      for (auto &e : v) e.mtime = (e.name == "Second.md") ? 1762955101u : 5u;  // Second.md: real, others: unset clock
      return v;
    }
  } timed(root);
  DocStore td(timed);
  CHECK_EQ(td.docInfo("Second").date, "2025-11-12");  // 13:45 UTC is 22:45 in Japan, still the 12th
  CHECK_EQ(td.docInfo("untitled_1").date, "");
  setenv("TZ", "UTC0", 1); tzset();

  // Ctrl+T asks the app to run the USB transfer; afterwards the open document is reloaded
  fs.writeFileAtomic("/documents/Xfer.md", "old\n");
  ed.begin();
  docs.rememberCurrent("Xfer");
  ed.begin();  // restore the working copy and the current name
  CHECK_EQ(ed.docName(), "Xfer");
  std::string dp = "/documents/Xfer.md";
  CHECK(!ed.takeTransferRequest());
  CHECK(ctrl(ed, 't') == Redraw::Display);
  CHECK_EQ(ed.takeConsole(), "[USB]");
  CHECK(ed.takeTransferRequest() && !ed.takeTransferRequest());
  fs.writeFileAtomic(dp, "from the pc\n");  // the PC replaced it
  ed.reloadAfterTransfer();
  CHECK(ed.text().lines().size() == 1);
  CHECK_EQ(ed.text().lines()[0], "from the pc");
  fs.removeFile(dp);                       // the PC deleted it
  ed.reloadAfterTransfer();
  CHECK_EQ(ed.docName(), "");
  CHECK_EQ(ed.text().lines()[0], "from the pc");                // text kept

  if (fails) { printf("%d failure(s)\n", fails); return 1; }
  printf("editor: OK\n");
  return 0;
}
