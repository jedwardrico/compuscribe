// Uploads documents to a WebDAV folder over HTTPS (Nextcloud, ownCloud, Synology,
// Box, pCloud, Fastmail, or any server with WebDAV). Plain HTTP PUT with Basic
// auth: no OAuth, so it fits on a microcontroller. Google Drive and Dropbox do not
// offer WebDAV; use a WebDAV service, or a small relay in front of them.
//
// UNTESTED on hardware: written against the Arduino-ESP32 3.x WiFi/HTTPClient API.
#pragma once

#include <Arduino.h>

#include "cloud_sync.h"
#include "settings.h"

class WebDavUploader : public Uploader {
 public:
  explicit WebDavUploader(const Settings &s) : s_(s) {}
  bool begin(std::string &error) override;
  bool put(const std::string &name, const std::string &data, std::string &error) override;
  void end() override;

  // Percent-encodes a file name for use in a URL path ("a b.md" -> "a%20b.md").
  static std::string encodeName(const std::string &name);

 private:
  const Settings &s_;
  std::string base_;  // folder URL, always ending in '/'
};
