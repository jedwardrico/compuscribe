// String helpers for the cloud uploaders. Pure C++ (no Arduino calls) so they can
// be tested on a PC. No JSON library: the few replies we read are simple.
#pragma once

#include <string>

namespace cloudutil {

// Percent-encodes everything except letters, digits and - _ . ~ ("a b.md" -> "a%20b.md").
std::string urlEncode(const std::string &s);

// "key=value&key=value" body for OAuth token requests (values percent-encoded).
class Form {
 public:
  Form &add(const std::string &key, const std::string &value);
  const std::string &str() const { return body_; }
 private:
  std::string body_;
};

// Escapes for use inside a JSON string. Non-ASCII UTF-8 becomes \uXXXX (surrogate
// pairs where needed), which is what the Dropbox-API-Arg header requires.
std::string jsonEscape(const std::string &s);

// The string value of the first "key": "value" in a JSON text, "" if absent or not a
// string. Understands \" \\ \/ \n \t and \uXXXX (as UTF-8). Does not look inside
// nesting, so use it for keys that appear once or where the first one is wanted.
std::string jsonString(const std::string &json, const std::string &key);

// Escapes ' and \ for a Google Drive query string value ('...').
std::string driveQuote(const std::string &s);

// multipart/related body for a Drive upload: JSON metadata part, then the content.
std::string driveMultipart(const std::string &boundary, const std::string &metadataJson, const std::string &mime,
                           const std::string &content);

}  // namespace cloudutil
