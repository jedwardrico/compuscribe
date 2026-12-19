#include "cloud_util.h"

#include <stdint.h>

namespace cloudutil {

std::string urlEncode(const std::string &s) {
  static const char *hex = "0123456789ABCDEF";
  std::string out;
  for (unsigned char c : s) {
    bool plain = (c >= '0' && c <= '9') || (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || c == '-' || c == '_' ||
                 c == '.' || c == '~';
    if (plain) {
      out += (char)c;
    } else {
      out += '%';
      out += hex[c >> 4];
      out += hex[c & 15];
    }
  }
  return out;
}

Form &Form::add(const std::string &key, const std::string &value) {
  if (!body_.empty()) body_ += '&';
  body_ += urlEncode(key) + "=" + urlEncode(value);
  return *this;
}

static void appendU(std::string &out, uint32_t u) {
  static const char *hex = "0123456789abcdef";
  out += "\\u";
  for (int shift = 12; shift >= 0; shift -= 4) out += hex[(u >> shift) & 15];
}

std::string jsonEscape(const std::string &s) {
  std::string out;
  for (size_t i = 0; i < s.size();) {
    unsigned char c = s[i];
    if (c == '"') { out += "\\\""; i++; }
    else if (c == '\\') { out += "\\\\"; i++; }
    else if (c == '\n') { out += "\\n"; i++; }
    else if (c == '\r') { out += "\\r"; i++; }
    else if (c == '\t') { out += "\\t"; i++; }
    else if (c < 0x20 || c == 0x7f) { appendU(out, c); i++; }
    else if (c < 0x80) { out += (char)c; i++; }
    else {
      // decode one UTF-8 sequence; anything malformed becomes U+FFFD
      int len = (c >= 0xf0 && c < 0xf8) ? 4 : (c >= 0xe0) ? 3 : (c >= 0xc0) ? 2 : 0;
      uint32_t u = 0xfffd;
      if (len > 0 && i + len <= s.size()) {
        u = c & (0x3f >> (len - 1));
        bool ok = true;
        for (int k = 1; k < len; k++) {
          unsigned char d = s[i + k];
          if ((d & 0xc0) != 0x80) { ok = false; break; }
          u = (u << 6) | (d & 0x3f);
        }
        if (!ok) { u = 0xfffd; len = 1; }
      } else {
        len = 1;
      }
      i += len;
      if (u >= 0x10000 && u <= 0x10ffff) {
        u -= 0x10000;
        appendU(out, 0xd800 + (u >> 10));
        appendU(out, 0xdc00 + (u & 0x3ff));
      } else {
        appendU(out, u > 0x10ffff ? 0xfffd : u);
      }
    }
  }
  return out;
}

static void appendUtf8(std::string &out, uint32_t u) {
  if (u < 0x80) out += (char)u;
  else if (u < 0x800) { out += (char)(0xc0 | (u >> 6)); out += (char)(0x80 | (u & 0x3f)); }
  else if (u < 0x10000) {
    out += (char)(0xe0 | (u >> 12)); out += (char)(0x80 | ((u >> 6) & 0x3f)); out += (char)(0x80 | (u & 0x3f));
  } else {
    out += (char)(0xf0 | (u >> 18)); out += (char)(0x80 | ((u >> 12) & 0x3f));
    out += (char)(0x80 | ((u >> 6) & 0x3f)); out += (char)(0x80 | (u & 0x3f));
  }
}

static bool hex4(const std::string &s, size_t at, uint32_t &v) {
  if (at + 4 > s.size()) return false;
  v = 0;
  for (size_t i = at; i < at + 4; i++) {
    char c = s[i];
    v <<= 4;
    if (c >= '0' && c <= '9') v |= c - '0';
    else if (c >= 'a' && c <= 'f') v |= c - 'a' + 10;
    else if (c >= 'A' && c <= 'F') v |= c - 'A' + 10;
    else return false;
  }
  return true;
}

std::string jsonString(const std::string &json, const std::string &key) {
  std::string needle = "\"" + key + "\"";
  size_t pos = 0;
  while ((pos = json.find(needle, pos)) != std::string::npos) {
    size_t p = pos + needle.size();
    pos = p;
    while (p < json.size() && (json[p] == ' ' || json[p] == '\n' || json[p] == '\r' || json[p] == '\t')) p++;
    if (p >= json.size() || json[p] != ':') continue;  // it was a value, not a key
    p++;
    while (p < json.size() && (json[p] == ' ' || json[p] == '\n' || json[p] == '\r' || json[p] == '\t')) p++;
    if (p >= json.size() || json[p] != '"') return "";
    p++;
    std::string out;
    while (p < json.size() && json[p] != '"') {
      char c = json[p++];
      if (c != '\\') { out += c; continue; }
      if (p >= json.size()) break;
      char e = json[p++];
      switch (e) {
        case 'n': out += '\n'; break;
        case 't': out += '\t'; break;
        case 'r': out += '\r'; break;
        case 'b': out += '\b'; break;
        case 'f': out += '\f'; break;
        case 'u': {
          uint32_t u;
          if (!hex4(json, p, u)) { out += '?'; break; }
          p += 4;
          uint32_t lo;
          if (u >= 0xd800 && u < 0xdc00 && p + 6 <= json.size() && json[p] == '\\' && json[p + 1] == 'u' &&
              hex4(json, p + 2, lo) && lo >= 0xdc00 && lo < 0xe000) {
            u = 0x10000 + ((u - 0xd800) << 10) + (lo - 0xdc00);
            p += 6;
          }
          appendUtf8(out, u);
          break;
        }
        default: out += e;  // \" \\ \/
      }
    }
    return out;
  }
  return "";
}

std::string driveQuote(const std::string &s) {
  std::string out;
  for (char c : s) {
    if (c == '\'' || c == '\\') out += '\\';
    out += c;
  }
  return out;
}

std::string driveMultipart(const std::string &boundary, const std::string &metadataJson, const std::string &mime,
                           const std::string &content) {
  std::string b = "--" + boundary + "\r\n";
  b += "Content-Type: application/json; charset=UTF-8\r\n\r\n" + metadataJson + "\r\n";
  b += b.substr(0, b.find("\r\n") + 2);  // second boundary line
  b += "Content-Type: " + mime + "\r\n\r\n" + content + "\r\n--" + boundary + "--";
  return b;
}

}  // namespace cloudutil
