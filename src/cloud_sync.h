// Cloud backup: decides which saved documents need uploading and uploads them.
// Port of the idea in src/cloud.py (a one-way copy that never deletes anything),
// but without rclone: the ESP32 talks WebDAV directly (see cloud_webdav.h).
//
// Pure C++ (no Arduino calls) so the logic can be tested on a PC with a fake uploader.
//
// The board has no trustworthy clock, so "changed" is decided by content, not by
// file times: /cloud_synced.txt remembers a hash of each document as last uploaded,
// and only documents whose hash differs are sent.
#pragma once

#include <string>
#include <vector>

#include "storage.h"

// Where the files go. Implemented over WebDAV on the device and by a fake in tests.
class Uploader {
 public:
  virtual ~Uploader() {}
  // Get ready (join Wi-Fi, make sure the remote folder exists). On failure, fill
  // `error` with a short reason for the log.
  virtual bool begin(std::string &error) = 0;
  // Upload one file (a bare name like "Chapter 1.md"). Overwrites the remote copy.
  virtual bool put(const std::string &name, const std::string &data, std::string &error) = 0;
  // Release the connection (turn Wi-Fi off). Always called after a successful begin().
  virtual void end() = 0;
};

struct CloudResult {
  bool ok = false;
  int uploaded = 0;
  int unchanged = 0;
  int failed = 0;
  std::string message;  // short enough for the status corner: "[Synced]", "[Failed]", ...
  std::string detail;   // one line for the serial log
};

// Uploads every /documents/*.md whose content differs from what was last uploaded.
// Nothing is ever deleted or overwritten with older data: a document deleted on the
// board stays in the cloud. Documents that fail are retried next time.
CloudResult cloudBackup(Storage &fs, Uploader &up);

// 64-bit FNV-1a of the content, as 16 hex digits.
std::string contentHash(const std::string &data);
