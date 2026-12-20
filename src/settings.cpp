#include "settings.h"

#include <ctype.h>

static std::string trim(const std::string &s) {
  size_t a = 0, b = s.size();
  while (a < b && (s[a] == ' ' || s[a] == '\t' || s[a] == '\r')) a++;
  while (b > a && (s[b - 1] == ' ' || s[b - 1] == '\t' || s[b - 1] == '\r')) b--;
  return s.substr(a, b - a);
}

Settings parseSettings(const std::string &text) {
  Settings st;
  size_t pos = 0;
  while (pos <= text.size()) {
    size_t nl = text.find('\n', pos);
    std::string line = trim(text.substr(pos, nl == std::string::npos ? std::string::npos : nl - pos));
    pos = nl == std::string::npos ? text.size() + 1 : nl + 1;
    if (line.empty() || line[0] == '#') continue;
    size_t eq = line.find('=');
    if (eq == std::string::npos) continue;
    std::string key = trim(line.substr(0, eq));
    for (char &c : key) c = tolower((unsigned char)c);
    std::string val = trim(line.substr(eq + 1));
    if (val.size() >= 2 && val.front() == '"' && val.back() == '"') val = val.substr(1, val.size() - 2);
    if (key == "wifi_ssid") st.wifiSsid = val;
    else if (key == "wifi_password") st.wifiPassword = val;
    else if (key == "timezone") st.timezone = val.empty() ? "UTC0" : val;
    else if (key == "update_url") { if (!val.empty()) st.updateUrl = val; }
    else if (key == "cloud_provider") st.cloudProvider = val;
    else if (key == "cloud_folder") st.cloudFolder = val.empty() ? "CompuScribe" : val;
    else if (key == "cloud_client_id") st.cloudClientId = val;
    else if (key == "cloud_client_secret") st.cloudClientSecret = val;
    else if (key == "cloud_refresh_token") st.cloudRefreshToken = val;
    else if (key == "cloud_url") st.cloudUrl = val;
    else if (key == "cloud_user") st.cloudUser = val;
    else if (key == "cloud_password") st.cloudPassword = val;
  }
  return st;
}

std::string Settings::provider() const {
  std::string p;
  for (char c : cloudProvider) p += tolower((unsigned char)c);
  if (p.empty()) return cloudUrl.empty() ? "" : "webdav";
  if (p == "webdav" || p == "nextcloud") return "webdav";
  if (p == "dropbox") return "dropbox";
  if (p == "gdrive" || p == "google" || p == "googledrive" || p == "drive") return "gdrive";
  return "";
}

bool Settings::hasCloud() const {
  if (!hasWifi()) return false;
  std::string p = provider();
  if (p == "webdav") return !cloudUrl.empty();
  if (p == "dropbox") return !cloudClientId.empty() && !cloudRefreshToken.empty();
  if (p == "gdrive") return !cloudClientId.empty() && !cloudClientSecret.empty() && !cloudRefreshToken.empty();
  return false;
}
