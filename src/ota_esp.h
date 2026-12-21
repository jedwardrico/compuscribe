// Firmware update over Wi-Fi (Ctrl+G): reads the release manifest, and if it names a
// newer build, checks the manifest's signature, downloads firmware.bin over HTTPS
// into the idle app slot, checks its SHA-256, and only then switches the boot slot.
// If the new build then fails to start, boot_guard rolls back to this one. The running firmware and your
// documents (a separate LittleFS partition) are not touched until that last step.
//
// UNTESTED on hardware: written against ESP-IDF's esp_ota_* API as used by the
// Arduino-ESP32 3.x core.
#pragma once

#include <functional>
#include <string>

#include "cloud_http_esp.h"
#include "settings.h"

struct UpdateResult {
  std::string message;    // short, for the status corner: "[Up to date]"
  std::string detail;     // longer, for the serial log
  bool installed = false; // new firmware is in place: restart to run it
  int newVersion = 0;
};

// Called at milestones ("[Checking]", "[Downloading 50%]"...) so the caller can show them.
// Each call may block for a screen refresh, so it is only made a handful of times.
using UpdateProgress = std::function<void(const std::string &)>;

UpdateResult checkAndInstallUpdate(EspHttp &http, const Settings &s, bool batteryPresent, int batteryPercent, bool charging,
                                   const UpdateProgress &progress = nullptr);
