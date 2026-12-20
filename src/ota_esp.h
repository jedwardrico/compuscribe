// Firmware update over Wi-Fi (Ctrl+G): reads the release manifest, and if it names a
// newer build downloads firmware.bin over HTTPS into the idle app slot, checks its
// SHA-256, and only then switches the boot slot. The running firmware and your
// documents (a separate LittleFS partition) are not touched until that last step.
//
// UNTESTED on hardware: written against ESP-IDF's esp_ota_* API as used by the
// Arduino-ESP32 3.x core.
#pragma once

#include <string>

#include "cloud_http_esp.h"
#include "settings.h"

struct UpdateResult {
  std::string message;    // short, for the status corner: "[Up to date]"
  std::string detail;     // longer, for the serial log
  bool installed = false; // new firmware is in place: restart to run it
  int newVersion = 0;
};

UpdateResult checkAndInstallUpdate(EspHttp &http, const Settings &s, bool batteryPresent, int batteryPercent, bool charging);
