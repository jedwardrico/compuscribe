// Over-the-air update: reading the release manifest and deciding whether to
// install. Pure C++ so it can be tested on a PC; the download itself is in
// ota_esp.cpp.
//
// The manifest is a small text file published next to firmware.bin in a GitHub
// release (made by tools/make_release.py), "key=value" per line:
//   version=2          build number, compared with FIRMWARE_VERSION
//   url=https://...    where firmware.bin is (must be https)
//   sha256=<64 hex>    SHA-256 of firmware.bin
//   size=1234567       bytes in firmware.bin
#pragma once

#include <stddef.h>
#include <string>

struct UpdateManifest {
  int version = 0;
  std::string url;
  std::string sha256;  // lower-case hex
  size_t size = 0;
};

bool parseManifest(const std::string &text, UpdateManifest &out);  // false if incomplete or malformed

enum class UpdateDecision {
  Install,
  UpToDate,
  BadManifest,
  InsecureUrl,   // firmware must come over https
  LowBattery,    // battery too low to risk a flash that loses power
};

// Do not start an update on battery below this (unless charging).
static const int UPDATE_MIN_BATTERY = 30;

// batteryPresent/percent/charging as reported by the fuel gauge. With no battery
// (board powered by USB only) the check is skipped.
UpdateDecision decideUpdate(const std::string &manifestText, int currentVersion, bool batteryPresent, int batteryPercent,
                            bool charging, UpdateManifest &manifest);
