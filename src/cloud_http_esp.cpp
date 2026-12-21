#include "cloud_http_esp.h"

#include "wifi_radio.h"

#include <HTTPClient.h>
#include <WiFi.h>
#include <WiFiClientSecure.h>

// ESP-IDF embeds its list of root certificates (the Mozilla set) in the firmware.
extern const uint8_t rootca_crt_bundle_start[] asm("_binary_x509_crt_bundle_start");
extern const uint8_t rootca_crt_bundle_end[] asm("_binary_x509_crt_bundle_end");

static const uint32_t WIFI_TIMEOUT_MS = 15000;
static const uint32_t HTTP_TIMEOUT_MS = 20000;     // waiting for a reply once connected
static const uint32_t CONNECT_TIMEOUT_MS = 8000;   // TCP connect and TLS handshake; normally a few seconds

// The router's DNS often fails right after joining (DNS error -54), and a lookup that fails
// or a connection that hangs costs ~18 s. So use a public resolver first and the router's
// own as the second choice (for a network that blocks outside DNS), keeping the DHCP address.
static void usePublicDns() {
  IPAddress routerDns = WiFi.dnsIP(0);
  IPAddress cloudflare(1, 1, 1, 1);
  IPAddress second = (routerDns == IPAddress(0, 0, 0, 0) || routerDns == cloudflare) ? IPAddress(8, 8, 8, 8) : routerDns;
  WiFi.config(WiFi.localIP(), WiFi.gatewayIP(), WiFi.subnetMask(), cloudflare, second);
  Serial.printf("Cloud: DNS 1.1.1.1, then %s\n", second.toString().c_str());
  delay(300);
}

// Print what the radio and resolver look like, so a failed upload says why.
static void logLink() {
  Serial.printf("Cloud: link RSSI %d dBm, channel %d, BSSID %s, IP %s, gateway %s, DNS %s / %s\n", WiFi.RSSI(),
                WiFi.channel(), WiFi.BSSIDstr().c_str(), WiFi.localIP().toString().c_str(),
                WiFi.gatewayIP().toString().c_str(), WiFi.dnsIP(0).toString().c_str(), WiFi.dnsIP(1).toString().c_str());
}

static std::string hostOf(const std::string &url) {
  size_t s = url.find("://");
  std::string rest = url.substr(s == std::string::npos ? 0 : s + 3);
  return rest.substr(0, rest.find_first_of("/:?"));
}

// After a network-level failure: separate DNS, TCP and TLS problems for the host in `url`.
static void diagnose(const std::string &url) {
  bool https = url.compare(0, 8, "https://") == 0;
  std::string host = hostOf(url);
  logLink();
  IPAddress ip;
  uint32_t t = millis();
  int r = WiFi.hostByName(host.c_str(), ip);
  Serial.printf("Cloud: diag DNS '%s': %s %s (%lu ms)\n", host.c_str(), r == 1 ? "ok" : "FAILED",
                r == 1 ? ip.toString().c_str() : "", (unsigned long)(millis() - t));
  if (r != 1) return;
  WiFiClient tcp;
  t = millis();
  bool ok = tcp.connect(ip, https ? 443 : 80, 8000);
  Serial.printf("Cloud: diag TCP %s:%d: %s (%lu ms)\n", ip.toString().c_str(), https ? 443 : 80, ok ? "ok" : "FAILED",
                (unsigned long)(millis() - t));
  tcp.stop();
}

bool EspHttp::connect(const std::string &probeUrl, std::string &error) {
  std::string probeHost = hostOf(probeUrl);
  for (int attempt = 0; attempt < 2; attempt++) {  // the first join after re-enabling the radio can time out
    Serial.printf("Cloud: joining Wi-Fi '%s'...\n", s_.wifiSsid.c_str());
    uint32_t start = millis();
    WiFi.mode(WIFI_STA);
    wifiRadioSetup();
    WiFi.begin(s_.wifiSsid.c_str(), s_.wifiPassword.c_str());
    while (WiFi.status() != WL_CONNECTED && millis() - start <= WIFI_TIMEOUT_MS) delay(100);
    if (WiFi.status() == WL_CONNECTED) {
      logLink();
      usePublicDns();
      // Check name lookup now rather than discovering a dead DNS in the middle of a TLS
      // connect. A failure here is only logged: the request retries once.
      IPAddress ip;
      if (WiFi.hostByName(probeHost.c_str(), ip) != 1) {
        delay(500);
        if (WiFi.hostByName(probeHost.c_str(), ip) != 1) Serial.printf("Cloud: DNS lookup of %s failed after joining\n", probeHost.c_str());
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
  if (res.code < 0) {  // network-level failure (DNS, TLS connect): retry once
    delay(500);
    res = sendOnce(req);
    if (res.code < 0) diagnose(req.url);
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
      secure.setHandshakeTimeout(CONNECT_TIMEOUT_MS / 1000);  // seconds
      began = http.begin(secure, url.c_str());
    } else {
      began = http.begin(plain, url.c_str());
    }
    if (!began) {
      res.error = "bad URL";
      return res;
    }
    http.setTimeout(HTTP_TIMEOUT_MS);
    http.setConnectTimeout(CONNECT_TIMEOUT_MS);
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
