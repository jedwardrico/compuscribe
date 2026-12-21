#include "cloud_http_esp.h"

#include <HTTPClient.h>
#include <WiFi.h>
#include <WiFiClientSecure.h>

// ESP-IDF embeds its list of root certificates (the Mozilla set) in the firmware.
extern const uint8_t rootca_crt_bundle_start[] asm("_binary_x509_crt_bundle_start");
extern const uint8_t rootca_crt_bundle_end[] asm("_binary_x509_crt_bundle_end");

static const uint32_t WIFI_TIMEOUT_MS = 15000;
static const uint32_t HTTP_TIMEOUT_MS = 20000;

// The router's DNS sometimes fails right after joining (DNS error -54). Pin public
// resolvers behind the router's, keeping the DHCP address, so a retry can succeed.
static void useFallbackDns() {
  IPAddress gw = WiFi.gatewayIP();
  WiFi.config(WiFi.localIP(), gw, WiFi.subnetMask(), IPAddress(1, 1, 1, 1), IPAddress(8, 8, 8, 8));
  Serial.println("Cloud: using fallback DNS 1.1.1.1 / 8.8.8.8");
  delay(300);
}

bool EspHttp::connect(std::string &error) {
  for (int attempt = 0; attempt < 2; attempt++) {  // the first join after re-enabling the radio can time out
    Serial.printf("Cloud: joining Wi-Fi '%s'...\n", s_.wifiSsid.c_str());
    uint32_t start = millis();
    WiFi.mode(WIFI_STA);
    WiFi.setSleep(false);  // power-save adds latency and drops on a marginal link; transfers are short
    WiFi.begin(s_.wifiSsid.c_str(), s_.wifiPassword.c_str());
    while (WiFi.status() != WL_CONNECTED && millis() - start <= WIFI_TIMEOUT_MS) delay(100);
    if (WiFi.status() == WL_CONNECTED) {
      // Check name lookup now rather than discovering a dead DNS in the middle of a TLS
      // connect (which only fails after ~18 s). If the router's DNS does not answer, use
      // public resolvers from the start.
      IPAddress ip;
      if (WiFi.hostByName("github.com", ip) != 1) {
        delay(500);
        if (WiFi.hostByName("github.com", ip) != 1) {
          Serial.println("Cloud: DNS lookup failed after joining");
          useFallbackDns();
        }
      }
      return true;
    }
    disconnect();
    delay(500);
  }
  error = "could not join Wi-Fi";
  return false;
}

void EspHttp::disconnect() {
  WiFi.disconnect(true);
  WiFi.mode(WIFI_OFF);
}

HttpResponse EspHttp::send(const HttpRequest &req) {
  HttpResponse res = sendOnce(req);
  if (res.code < 0) {  // network-level failure (DNS, TLS connect): retry once on public DNS
    useFallbackDns();
    res = sendOnce(req);
  }
  return res;
}

static bool isRedirect(int code) { return code == 301 || code == 302 || code == 303 || code == 307 || code == 308; }

// Redirects are followed by hand with a brand-new TLS client per hop: letting HTTPClient
// reconnect on the same WiFiClientSecure loses the certificate bundle ("No CA Chain").
HttpResponse EspHttp::sendOnce(const HttpRequest &req) {
  HttpResponse res;
  std::string url = req.url;
  bool wantHttps = url.compare(0, 8, "https://") == 0;
  for (int hop = 0; hop < 6; hop++) {
    bool https = url.compare(0, 8, "https://") == 0;
    WiFiClientSecure secure;
    WiFiClient plain;
    HTTPClient http;
    bool began;
    if (https) {
      secure.setCACertBundle(rootca_crt_bundle_start, rootca_crt_bundle_end - rootca_crt_bundle_start);
      began = http.begin(secure, url.c_str());
    } else {
      began = http.begin(plain, url.c_str());
    }
    if (!began) {
      res.error = "bad URL";
      return res;
    }
    http.setTimeout(HTTP_TIMEOUT_MS);
    http.setConnectTimeout(HTTP_TIMEOUT_MS);
    http.setReuse(false);
    http.setFollowRedirects(HTTPC_DISABLE_FOLLOW_REDIRECTS);
    const char *keys[] = {"Location"};
    http.collectHeaders(keys, 1);
    if (!req.basicUser.empty()) http.setAuthorization(req.basicUser.c_str(), req.basicPassword.c_str());
    for (const auto &h : req.headers) http.addHeader(h.first.c_str(), h.second.c_str());

    int code = req.body.empty() && req.method != "POST" && req.method != "PUT" && req.method != "PATCH"
                   ? http.sendRequest(req.method.c_str())
                   : http.sendRequest(req.method.c_str(), (uint8_t *)req.body.data(), req.body.size());
    if (req.method == "GET" && isRedirect(code)) {  // GET only: other methods keep the redirect response
      std::string loc = http.header("Location").c_str();
      http.end();
      if (loc.empty() || (wantHttps && loc.compare(0, 8, "https://") != 0)) {
        res.code = -1;
        res.error = "bad redirect";
        return res;
      }
      url = loc;
      continue;
    }
    res.code = code;
    if (code < 0) res.error = HTTPClient::errorToString(code).c_str();
    else res.body = http.getString().c_str();
    http.end();
    return res;
  }
  res.code = -1;
  res.error = "too many redirects";
  return res;
}
