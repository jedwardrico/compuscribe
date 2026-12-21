// HTTP over the ESP32's Wi-Fi, for the cloud uploaders. HTTPS is checked against
// the root certificates built into the firmware (a self-signed certificate is
// refused). Plain http:// is allowed (a server on your home network) but sends
// everything unencrypted.
//
// UNTESTED on hardware: written against the Arduino-ESP32 3.x WiFi/HTTPClient API.
#pragma once

#include <Arduino.h>

#include "cloud_http.h"
#include "settings.h"

class EspHttp : public Http {
 public:
  explicit EspHttp(const Settings &s) : s_(s) {}
  bool connect(const std::string &probeUrl, std::string &error) override;
  HttpResponse send(const HttpRequest &req) override;
  HttpResponse sendOnce(const HttpRequest &req);
  void disconnect() override;
 private:
  const Settings &s_;
};
