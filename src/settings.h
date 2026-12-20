// User settings read from /config.txt on the board (see config.example.txt).
// Pure C++ so the parser can be tested on a PC.
#pragma once

#include <string>

struct Settings {
  std::string wifiSsid;
  std::string wifiPassword;
  std::string timezone = "UTC0";  // POSIX TZ string, e.g. "EST5EDT,M3.2.0,M11.1.0"
  // Cloud backup (Ctrl+E). cloudProvider is "webdav", "dropbox" or "gdrive".
  std::string cloudProvider;     // if empty: webdav when cloud_url is set, else off
  std::string cloudFolder = "CompuScribe";  // dropbox / gdrive: folder name
  std::string cloudUrl;          // webdav: the folder URL to copy into
  std::string cloudUser;         // webdav
  std::string cloudPassword;     // webdav (use an app password)
  std::string cloudClientId;     // dropbox / gdrive: your OAuth app
  std::string cloudClientSecret; // gdrive only
  std::string cloudRefreshToken; // dropbox / gdrive: from tools/cloud_auth.py
  // Firmware updates (Ctrl+G): the manifest published with each release.
  std::string updateUrl = "https://github.com/jedwardrico/compuscribe/releases/latest/download/manifest.txt";
  bool hasWifi() const { return !wifiSsid.empty(); }
  // The provider in use: "webdav", "dropbox", "gdrive", or "" if none is set up.
  std::string provider() const;
  bool hasCloud() const;
};

// One "key=value" per line; blank lines and lines starting with # are ignored;
// keys are case-insensitive; the value may be wrapped in double quotes (to keep
// leading/trailing spaces) and may itself contain '='. Unknown keys are ignored.
// Keys: wifi_ssid, wifi_password, timezone, cloud_provider, cloud_folder,
// cloud_url, cloud_user, cloud_password, cloud_client_id, cloud_client_secret,
// cloud_refresh_token, update_url.
Settings parseSettings(const std::string &text);
