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
//   signature=<hex>    ECDSA P-256 signature (DER, hex) over signedMessage() below
// The signature covers version, size and SHA-256, so a release cannot be forged,
// re-pointed at another image or replayed under a different build number.
#pragma once

#include <stddef.h>
#include <functional>
#include <string>

struct UpdateManifest {
  int version = 0;
  std::string url;
  std::string sha256;  // lower-case hex
  size_t size = 0;
  std::string signature;  // lower-case hex
};

// The exact bytes that are signed (tools/make_release.py builds the same string).
std::string signedMessage(const UpdateManifest &m);

bool parseManifest(const std::string &text, UpdateManifest &out);  // false if incomplete or malformed

enum class UpdateDecision {
  Install,
  UpToDate,
  BadManifest,
  NoKey,         // this firmware has no signing key built in, so it cannot trust any update
  BadSignature,  // not signed by the release key
  KnownBad,      // this build was installed before and rolled back after failing to start
  InsecureUrl,   // firmware must come over https
  LowBattery,    // battery too low to risk a flash that loses power
};

// Do not start an update on battery below this (unless charging).
static const int UPDATE_MIN_BATTERY = 30;

struct UpdateContext {
  int currentVersion = 0;
  int badVersion = 0;          // highest build that was rolled back (0 = none): never offered again
  bool batteryPresent = false; // as reported by the fuel gauge; with no battery (USB only) the check is skipped
  int batteryPercent = 0;
  bool charging = false;
  bool hasKey = false;         // a public key is built into the firmware
  // Checks a signature (hex) over a message with that key.
  std::function<bool(const std::string &message, const std::string &sigHex)> verify;
};

UpdateDecision decideUpdate(const std::string &manifestText, const UpdateContext &ctx, UpdateManifest &manifest);
