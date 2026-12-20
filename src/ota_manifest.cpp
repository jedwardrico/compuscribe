#include "ota_manifest.h"

#include <ctype.h>
#include <stdlib.h>

static std::string trim(const std::string &s) {
  size_t a = 0, b = s.size();
  while (a < b && isspace((unsigned char)s[a])) a++;
  while (b > a && isspace((unsigned char)s[b - 1])) b--;
  return s.substr(a, b - a);
}

static bool allDigits(const std::string &s) {
  if (s.empty() || s.size() > 9) return false;
  for (char c : s) if (!isdigit((unsigned char)c)) return false;
  return true;
}

std::string signedMessage(const UpdateManifest &m) {
  return "compuscribe-firmware-v1\nversion=" + std::to_string(m.version) + "\nsize=" + std::to_string(m.size) +
         "\nsha256=" + m.sha256 + "\n";
}

bool parseManifest(const std::string &text, UpdateManifest &out) {
  UpdateManifest m;
  bool haveVersion = false, haveSize = false;
  size_t pos = 0;
  while (pos <= text.size()) {
    size_t nl = text.find('\n', pos);
    std::string line = trim(text.substr(pos, nl == std::string::npos ? std::string::npos : nl - pos));
    pos = nl == std::string::npos ? text.size() + 1 : nl + 1;
    size_t eq = line.find('=');
    if (line.empty() || line[0] == '#' || eq == std::string::npos) continue;
    std::string key = trim(line.substr(0, eq));
    for (char &c : key) c = tolower((unsigned char)c);
    std::string val = trim(line.substr(eq + 1));
    if (key == "version") {
      if (!allDigits(val)) return false;
      m.version = atoi(val.c_str());
      haveVersion = true;
    } else if (key == "size") {
      if (!allDigits(val)) return false;
      m.size = (size_t)atol(val.c_str());
      haveSize = true;
    } else if (key == "url") {
      m.url = val;
    } else if (key == "signature") {
      for (char &c : val) c = tolower((unsigned char)c);
      m.signature = val;
    } else if (key == "sha256") {
      for (char &c : val) c = tolower((unsigned char)c);
      m.sha256 = val;
    }
  }
  if (!haveVersion || !haveSize || m.size == 0 || m.url.empty()) return false;
  if (m.sha256.size() != 64) return false;
  for (char c : m.sha256) if (!isxdigit((unsigned char)c)) return false;
  if (m.signature.empty() || m.signature.size() % 2 != 0) return false;
  for (char c : m.signature) if (!isxdigit((unsigned char)c)) return false;
  out = m;
  return true;
}

UpdateDecision decideUpdate(const std::string &manifestText, const UpdateContext &ctx, UpdateManifest &manifest) {
  if (!parseManifest(manifestText, manifest)) return UpdateDecision::BadManifest;
  if (!ctx.hasKey) return UpdateDecision::NoKey;
  // Check the signature first, so nothing else in an unsigned manifest is trusted.
  if (!ctx.verify || !ctx.verify(signedMessage(manifest), manifest.signature)) return UpdateDecision::BadSignature;
  if (manifest.version <= ctx.currentVersion) return UpdateDecision::UpToDate;
  if (manifest.version <= ctx.badVersion) return UpdateDecision::KnownBad;
  if (manifest.url.compare(0, 8, "https://") != 0) return UpdateDecision::InsecureUrl;
  if (ctx.batteryPresent && !ctx.charging && ctx.batteryPercent < UPDATE_MIN_BATTERY) return UpdateDecision::LowBattery;
  return UpdateDecision::Install;
}
