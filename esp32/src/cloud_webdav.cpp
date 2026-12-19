#include "cloud_webdav.h"

#include <ctype.h>

#include <HTTPClient.h>
#include <WiFi.h>
#include <WiFiClientSecure.h>

// ESP-IDF embeds its list of root certificates (the Mozilla set) in the firmware.
extern const uint8_t rootca_crt_bundle_start[] asm("_binary_x509_crt_bundle_start");
extern const uint8_t rootca_crt_bundle_end[] asm("_binary_x509_crt_bundle_end");

static const uint32_t WIFI_TIMEOUT_MS = 15000;
static const uint32_t HTTP_TIMEOUT_MS = 20000;

std::string WebDavUploader::encodeName(const std::string &name) {
  static const char *hex = "0123456789ABCDEF";
  std::string out;
  for (unsigned char c : name) {
    if (isalnum(c) || c == '-' || c == '_' || c == '.' || c == '~') {
      out += (char)c;
    } else {
      out += '%';
      out += hex[c >> 4];
      out += hex[c & 15];
    }
  }
  return out;
}

// One request. HTTPS goes through a secure client that checks the server's
// certificate against the bundled root certificates; plain http:// (a server on
// your home network) is allowed but sends the password unencrypted.
static int request(const char *method, const std::string &url, const Settings &s, const std::string *body,
                   std::string &error) {
  bool https = url.compare(0, 8, "https://") == 0;
  WiFiClientSecure secure;
  WiFiClient plain;
  HTTPClient http;
  if (https) {
    // Verify the server with the root certificates built into the firmware.
    secure.setCACertBundle(rootca_crt_bundle_start, rootca_crt_bundle_end - rootca_crt_bundle_start);
    if (!http.begin(secure, url.c_str())) { error = "bad URL"; return -1; }
  } else {
    if (!http.begin(plain, url.c_str())) { error = "bad URL"; return -1; }
  }
  http.setTimeout(HTTP_TIMEOUT_MS);
  http.setConnectTimeout(HTTP_TIMEOUT_MS);
  http.setReuse(false);
  if (!s.cloudUser.empty()) http.setAuthorization(s.cloudUser.c_str(), s.cloudPassword.c_str());
  int code;
  if (body) {
    http.addHeader("Content-Type", "text/markdown; charset=utf-8");
    code = http.sendRequest(method, (uint8_t *)body->data(), body->size());
  } else {
    code = http.sendRequest(method);
  }
  if (code < 0) error = HTTPClient::errorToString(code).c_str();
  http.end();
  return code;
}

bool WebDavUploader::begin(std::string &error) {
  base_ = s_.cloudUrl;
  if (base_.compare(0, 7, "http://") != 0 && base_.compare(0, 8, "https://") != 0) {
    error = "cloud_url must start with https://";
    return false;
  }
  if (base_.back() != '/') base_ += '/';

  Serial.printf("Cloud: joining Wi-Fi '%s'...\n", s_.wifiSsid.c_str());
  uint32_t start = millis();
  WiFi.mode(WIFI_STA);
  WiFi.begin(s_.wifiSsid.c_str(), s_.wifiPassword.c_str());
  while (WiFi.status() != WL_CONNECTED) {
    if (millis() - start > WIFI_TIMEOUT_MS) {
      error = "could not join Wi-Fi";
      WiFi.disconnect(true);
      WiFi.mode(WIFI_OFF);
      return false;
    }
    delay(100);
  }

  // Make sure the folder exists. 201 = created; 405 (or 301/302/200) = already there.
  // A missing parent folder (409) or a bad login (401) shows up on the first upload.
  std::string err;
  int code = request("MKCOL", base_, s_, nullptr, err);
  if (code < 0) {
    error = "server unreachable: " + err;
    end();
    return false;
  }
  if (code == 401 || code == 403) {
    error = "login refused (HTTP " + std::to_string(code) + "), check cloud_user / cloud_password";
    end();
    return false;
  }
  return true;
}

bool WebDavUploader::put(const std::string &name, const std::string &data, std::string &error) {
  std::string err;
  int code = request("PUT", base_ + encodeName(name), s_, &data, err);
  if (code == 200 || code == 201 || code == 204) return true;
  error = code < 0 ? err : "HTTP " + std::to_string(code);
  return false;
}

void WebDavUploader::end() {
  WiFi.disconnect(true);
  WiFi.mode(WIFI_OFF);
}
