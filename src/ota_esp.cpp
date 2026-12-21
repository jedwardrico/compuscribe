#include "ota_esp.h"

#include <HTTPClient.h>
#include <memory>
#include <WiFiClientSecure.h>
#include <esp_ota_ops.h>
#include <mbedtls/sha256.h>

#include "boot_guard_esp.h"
#include "ota_manifest.h"
#include "update_key.h"
#include "update_verify.h"
#include "version.h"

extern const uint8_t rootca_crt_bundle_start[] asm("_binary_x509_crt_bundle_start");
extern const uint8_t rootca_crt_bundle_end[] asm("_binary_x509_crt_bundle_end");

static const uint32_t DOWNLOAD_STALL_MS = 20000;  // give up if no bytes arrive for this long

static UpdateResult fail(const char *message, const std::string &detail) {
  UpdateResult r;
  r.message = message;
  r.detail = detail;
  return r;
}

static std::string hex(const unsigned char *d, size_t n) {
  static const char *H = "0123456789abcdef";
  std::string s;
  for (size_t i = 0; i < n; i++) {
    s += H[d[i] >> 4];
    s += H[d[i] & 15];
  }
  return s;
}

// Stream the image into the next OTA slot. Does not change the boot slot.
static UpdateResult download(const UpdateManifest &m, const esp_partition_t *part, const UpdateProgress &progress) {
  // Follow redirects by hand, with a fresh TLS client per hop (see cloud_http_esp.cpp).
  std::unique_ptr<WiFiClientSecure> client;
  HTTPClient http;
  std::string url = m.url;
  int code = -1;
  for (int hop = 0; hop < 6; hop++) {
    http.end();
    client.reset(new WiFiClientSecure);
    client->setCACertBundle(rootca_crt_bundle_start, rootca_crt_bundle_end - rootca_crt_bundle_start);
    if (!http.begin(*client, url.c_str())) return fail("[Update failed]", "bad firmware URL");
    http.setFollowRedirects(HTTPC_DISABLE_FOLLOW_REDIRECTS);
    const char *keys[] = {"Location"};
    http.collectHeaders(keys, 1);
    http.setConnectTimeout(20000);
    http.setTimeout(DOWNLOAD_STALL_MS);
    code = http.GET();
    if (code == 301 || code == 302 || code == 303 || code == 307 || code == 308) {
      url = http.header("Location").c_str();
      if (url.compare(0, 8, "https://") != 0) {
        http.end();
        return fail("[Update failed]", "firmware redirect is not https");
      }
      continue;
    }
    break;
  }
  if (code != 200) {
    http.end();
    return fail("[Update failed]", "firmware download: HTTP " + std::to_string(code));
  }
  int len = http.getSize();
  if (len > 0 && (size_t)len != m.size) {
    http.end();
    return fail("[Update failed]", "firmware size does not match the manifest");
  }

  esp_ota_handle_t handle = 0;
  if (esp_ota_begin(part, m.size, &handle) != ESP_OK) {
    http.end();
    return fail("[Update failed]", "could not start writing the update slot");
  }
  mbedtls_sha256_context sha;
  mbedtls_sha256_init(&sha);
  mbedtls_sha256_starts(&sha, 0);

  auto *stream = http.getStreamPtr();  // NetworkClient* in Arduino-ESP32 3.x, WiFiClient* in 2.x
  uint8_t buf[1024];
  size_t total = 0;
  int shownQuarter = 0;
  uint32_t lastData = millis();
  std::string error;
  while (total < m.size && error.empty()) {
    size_t avail = stream->available();
    if (avail == 0) {
      if (!http.connected() || millis() - lastData > DOWNLOAD_STALL_MS) error = "download stalled after " + std::to_string(total) + " of " + std::to_string(m.size) + " bytes";
      delay(5);
      continue;
    }
    size_t want = avail < sizeof(buf) ? avail : sizeof(buf);
    if (want > m.size - total) want = m.size - total;
    int n = stream->readBytes(buf, want);
    if (n <= 0) continue;
    lastData = millis();
    mbedtls_sha256_update(&sha, buf, n);
    if (esp_ota_write(handle, buf, n) != ESP_OK) error = "flash write failed";
    total += n;
    int quarter = (int)(total * 4 / m.size);  // 0..4: refresh the screen at 25 / 50 / 75 %
    if (quarter > shownQuarter && quarter < 4) {
      shownQuarter = quarter;
      if (progress) progress("[Downloading " + std::to_string(quarter * 25) + "%]");
    }
    if ((total - n) / (32 * 1024) != total / (32 * 1024)) Serial.printf("Update: %u / %u bytes\n", (unsigned)total, (unsigned)m.size);
  }
  http.end();

  unsigned char digest[32];
  mbedtls_sha256_finish(&sha, digest);
  mbedtls_sha256_free(&sha);

  if (!error.empty()) {
    esp_ota_abort(handle);
    return fail("[Update failed]", error);
  }
  if (progress) progress("[Verifying]");
  if (hex(digest, 32) != m.sha256) {
    esp_ota_abort(handle);
    return fail("[Update failed]", "checksum mismatch: download is corrupt or not the release in the manifest");
  }
  // esp_ota_end also checks that the image is a well-formed ESP32 app.
  if (esp_ota_end(handle) != ESP_OK) return fail("[Update failed]", "image failed validation");
  UpdateResult ok;
  ok.installed = true;
  return ok;
}

UpdateResult checkAndInstallUpdate(EspHttp &http, const Settings &s, bool batteryPresent, int batteryPercent, bool charging,
                                   const UpdateProgress &progress) {
  if (!s.hasWifi()) return fail("[Setup?]", "no wifi_ssid in /config.txt");
  if (progress) progress("[Connecting]");
  std::string error;
  if (!http.connect(error)) return fail("[No Wi-Fi]", error);
  if (progress) progress("[Checking]");

  HttpRequest req;
  req.method = "GET";
  req.url = s.updateUrl;
  HttpResponse res = http.send(req);
  if (res.code != 200) {
    http.disconnect();
    return fail("[No update info]", "manifest: " + (res.code < 0 ? res.error : "HTTP " + std::to_string(res.code)));
  }

  UpdateManifest m;
  UpdateContext ctx;
  ctx.currentVersion = FIRMWARE_VERSION;
  ctx.badVersion = bootGuardBadVersion();
  ctx.batteryPresent = batteryPresent;
  ctx.batteryPercent = batteryPercent;
  ctx.charging = charging;
  ctx.hasKey = UPDATE_PUBLIC_KEY_PEM[0] != '\0';
  ctx.verify = [](const std::string &msg, const std::string &sig) { return verifyUpdateSignature(UPDATE_PUBLIC_KEY_PEM, msg, sig); };
  UpdateDecision d = decideUpdate(res.body, ctx, m);
  UpdateResult out;
  switch (d) {
    case UpdateDecision::UpToDate:
      out = fail("[Up to date]", "running build " + std::to_string(FIRMWARE_VERSION));
      break;
    case UpdateDecision::BadManifest: out = fail("[No update info]", "manifest is incomplete or malformed"); break;
    case UpdateDecision::NoKey:
      out = fail("[No signing key]", "this firmware has no public key (run tools/make_release.py keygen and flash once over USB)");
      break;
    case UpdateDecision::BadSignature: out = fail("[Bad signature]", "manifest is not signed by the release key"); break;
    case UpdateDecision::KnownBad:
      out = fail("[Update skipped]", "build " + std::to_string(m.version) + " failed to start here and was rolled back");
      break;
    case UpdateDecision::InsecureUrl: out = fail("[Update refused]", "firmware URL is not https"); break;
    case UpdateDecision::LowBattery:
      out = fail("[Charge first]", "battery below " + std::to_string(UPDATE_MIN_BATTERY) + "%");
      break;
    case UpdateDecision::Install: {
      const esp_partition_t *part = esp_ota_get_next_update_partition(nullptr);
      if (!part) out = fail("[Update failed]", "no OTA slot (partition table has no second app slot)");
      else if (m.size > part->size) out = fail("[Update failed]", "firmware is larger than the update slot");
      else {
        Serial.printf("Update: build %d -> %d, %u bytes\n", FIRMWARE_VERSION, m.version, (unsigned)m.size);
        if (progress) progress("[Downloading 0%]");
        out = download(m, part, progress);
        if (out.installed) {
          // Start the trial before switching: if power fails in between, the old build
          // notices the update never took effect and clears it.
          bootGuardMarkPending(m.version);
          if (esp_ota_set_boot_partition(part) != ESP_OK) out = fail("[Update failed]", "could not switch boot slot");
          else out.newVersion = m.version;
        }
      }
      break;
    }
  }
  http.disconnect();
  return out;
}
