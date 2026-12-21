// USB file transfer: the protocol the board speaks over its USB serial port while
// "USB transfer" mode is on (Ctrl+T). Pure C++ (no Arduino calls): the app feeds it
// the bytes that arrive and writes out what it returns, and tests drive it directly.
// The PC side is tools/usb_transfer.py.
//
// Only /documents/*.md can be reached. Commands end with a newline:
//   HELLO                 -> CSCRIBE 1
//   LIST                  -> OK <n>, then n lines "<size><TAB><name>"
//   GET <name>            -> OK <size>, then <size> raw bytes
//   PUT <size> <name>     -> GO; the PC then sends <size> raw bytes in blocks of
//                            BLOCK bytes. The board answers each full block with a
//                            single '+' (so its small USB buffer never overflows) and
//                            the whole file with OK or ERR <reason>.
//   DEL <name>            -> OK
//   BYE                   -> OK, and the transfer ends
// Errors are "ERR <reason>". <name> is the file name with its .md, e.g. "Chapter 1.md".
#pragma once

#include <stddef.h>
#include <stdint.h>

#include <string>

#include "doc_store.h"
#include "storage.h"

class UsbTransfer {
 public:
  static constexpr size_t BLOCK = 256;
  static constexpr size_t MAX_FILE = 512 * 1024;

  UsbTransfer(Storage &fs, DocStore &docs) : fs_(fs), docs_(docs) {}

  // Handle bytes that arrived; replies are appended to `out`.
  void feed(const uint8_t *data, size_t n, std::string &out);
  bool finished() const { return finished_; }   // BYE was received
  bool changed() const { return changed_; }     // a document was added, replaced or deleted

  // A name the board accepts: "<clean name>.md" (see DocStore::sanitizeName).
  static bool validName(const std::string &name);

 private:
  void command(const std::string &line, std::string &out);
  void finishPut(std::string &out);

  Storage &fs_;
  DocStore &docs_;
  std::string line_;
  bool skipLine_ = false;     // discarding the rest of an over-long line
  bool inPut_ = false;
  size_t putSize_ = 0;
  std::string putName_, putData_;
  bool finished_ = false;
  bool changed_ = false;
};
