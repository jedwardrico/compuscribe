// A minimal HTTP client interface, so the cloud uploaders (pure C++) can be tested
// on a PC with a fake server. The ESP32 implementation is in cloud_http_esp.h.
#pragma once

#include <string>
#include <utility>
#include <vector>

struct HttpRequest {
  std::string method;  // "GET", "POST", "PUT", "PATCH", "MKCOL"
  std::string url;     // http:// or https://
  std::vector<std::pair<std::string, std::string>> headers;
  std::string body;
  std::string basicUser, basicPassword;  // sent as Basic auth if basicUser is not empty
};

struct HttpResponse {
  int code = -1;       // HTTP status, or -1 if no reply
  std::string body;
  std::string error;   // transport error text when code == -1
};

class Http {
 public:
  virtual ~Http() {}
  // Join Wi-Fi. `probeUrl` is the service about to be used; its host is the one whose
  // name lookup is checked after joining.
  virtual bool connect(const std::string &probeUrl, std::string &error) = 0;
  virtual HttpResponse send(const HttpRequest &req) = 0;
  virtual void disconnect() = 0;                 // Wi-Fi off
};
