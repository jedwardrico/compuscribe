#include "cloud_http_esp.h"

#include <HTTPClient.h>
#include <WiFi.h>
#include <WiFiClientSecure.h>

// ESP-IDF embeds its list of root certificates (the Mozilla set) in the firmware.
extern const uint8_t rootca_crt_bundle_start[] asm("_binary_x509_crt_bundle_start");
extern const uint8_t rootca_crt_bundle_end[] asm("_binary_x509_crt_bundle_end");

static const uint32_t WIFI_TIMEOUT_MS = 15000;
static const uint32_t HTTP_TIMEOUT_MS = 20000;

bool EspHttp::connect(std::string &error) {
  Serial.printf("Cloud: joining Wi-Fi '%s'...\n", s_.wifiSsid.c_str());
  uint32_t start = millis();
  WiFi.mode(WIFI_STA);
  WiFi.begin(s_.wifiSsid.c_str(), s_.wifiPassword.c_str());
  while (WiFi.status() != WL_CONNECTED) {
    if (millis() - start > WIFI_TIMEOUT_MS) {
      error = "could not join Wi-Fi";
      disconnect();
      return false;
    }
    delay(100);
  }
  return true;
}

void EspHttp::disconnect() {
  WiFi.disconnect(true);
  WiFi.mode(WIFI_OFF);
}

// The router's DNS sometimes fails right after joining (DNS error -54). Pin public
// resolvers behind the router's, keeping the DHCP address, so a retry can succeed.
static void useFallbackDns() {
  IPAddress gw = WiFi.gatewayIP();
  WiFi.config(WiFi.localIP(), gw, WiFi.subnetMask(), IPAddress(1, 1, 1, 1), IPAddress(8, 8, 8, 8));
  Serial.println("Cloud: using fallback DNS 1.1.1.1 / 8.8.8.8");
  delay(300);
}

HttpResponse EspHttp::send(const HttpRequest &req) {
  HttpResponse res = sendOnce(req);
  if (res.code < 0) {  // network-level failure (DNS, TLS connect): retry once on public DNS
    useFallbackDns();
    res = sendOnce(req);
  }
  return res;
}

HttpResponse EspHttp::sendOnce(const HttpRequest &req) {
  HttpResponse res;
  bool https = req.url.compare(0, 8, "https://") == 0;
  WiFiClientSecure secure;
  WiFiClient plain;
  HTTPClient http;
  bool began;
  if (https) {
    secure.setCACertBundle(rootca_crt_bundle_start, rootca_crt_bundle_end - rootca_crt_bundle_start);
    began = http.begin(secure, req.url.c_str());
  } else {
    began = http.begin(plain, req.url.c_str());
  }
  if (!began) {
    res.error = "bad URL";
    return res;
  }
  http.setTimeout(HTTP_TIMEOUT_MS);
  http.setConnectTimeout(HTTP_TIMEOUT_MS);
  http.setReuse(false);
  http.setFollowRedirects(HTTPC_STRICT_FOLLOW_REDIRECTS);  // GitHub release links redirect (GET only)
  if (!req.basicUser.empty()) http.setAuthorization(req.basicUser.c_str(), req.basicPassword.c_str());
  for (const auto &h : req.headers) http.addHeader(h.first.c_str(), h.second.c_str());

  int code = req.body.empty() && req.method != "POST" && req.method != "PUT" && req.method != "PATCH"
                 ? http.sendRequest(req.method.c_str())
                 : http.sendRequest(req.method.c_str(), (uint8_t *)req.body.data(), req.body.size());
  res.code = code;
  if (code < 0) res.error = HTTPClient::errorToString(code).c_str();
  else res.body = http.getString().c_str();
  http.end();
  return res;
}
