#include "ota_manifest.h"
#include <stdio.h>

static int fails = 0;
#define CHECK(c) do { if (!(c)) { printf("FAIL line %d: %s\n", __LINE__, #c); fails++; } } while (0)

static const char *HASH = "0123456789abcdef0123456789ABCDEF0123456789abcdef0123456789abcdef";

static std::string manifest(const char *version, const char *url, const char *size = "1000") {
  return std::string("version=") + version + "\nurl=" + url + "\nsha256=" + HASH + "\nsize=" + size + "\n";
}

int main() {
  UpdateManifest m;
  // parses; hash is lower-cased; CRLF and comments are fine
  CHECK(parseManifest("# release\r\nVersion = 7\r\nurl=https://x/y.bin\r\nsha256=" + std::string(HASH) + "\r\nsize=42", m));
  CHECK(m.version == 7 && m.size == 42 && m.url == "https://x/y.bin");
  CHECK(m.sha256 == "0123456789abcdef0123456789abcdef0123456789abcdef0123456789abcdef");

  // incomplete or malformed manifests are refused (e.g. an HTML error page)
  CHECK(!parseManifest("", m));
  CHECK(!parseManifest("<html>404</html>", m));
  CHECK(!parseManifest("version=2\nurl=https://x\nsize=5\n", m));            // no hash
  CHECK(!parseManifest("version=2\nurl=https://x\nsha256=abc\nsize=5\n", m)); // short hash
  CHECK(!parseManifest("version=two\nurl=https://x\nsha256=" + std::string(HASH) + "\nsize=5\n", m));
  CHECK(!parseManifest(manifest("2", "https://x", "0"), m));                  // empty image
  CHECK(!parseManifest("version=2\nsha256=" + std::string(HASH) + "\nsize=5\n", m));  // no url
  CHECK(!parseManifest(manifest("2", "https://x") + "sha256=zz\n", m));  // last hash wins: bad

  // decisions
  UpdateDecision d;
  d = decideUpdate(manifest("2", "https://x/f.bin"), 1, true, 80, false, m);
  CHECK(d == UpdateDecision::Install && m.version == 2);
  d = decideUpdate(manifest("1", "https://x/f.bin"), 1, true, 80, false, m);
  CHECK(d == UpdateDecision::UpToDate);                                       // same build
  d = decideUpdate(manifest("1", "https://x/f.bin"), 5, true, 80, false, m);
  CHECK(d == UpdateDecision::UpToDate);                                       // never downgrade
  d = decideUpdate("garbage", 1, true, 80, false, m);
  CHECK(d == UpdateDecision::BadManifest);
  d = decideUpdate(manifest("2", "http://x/f.bin"), 1, true, 80, false, m);
  CHECK(d == UpdateDecision::InsecureUrl);                                    // plain http refused
  d = decideUpdate(manifest("2", "https://x/f.bin"), 1, true, 29, false, m);
  CHECK(d == UpdateDecision::LowBattery);
  d = decideUpdate(manifest("2", "https://x/f.bin"), 1, true, 30, false, m);
  CHECK(d == UpdateDecision::Install);                                        // at the limit
  d = decideUpdate(manifest("2", "https://x/f.bin"), 1, true, 10, true, m);
  CHECK(d == UpdateDecision::Install);                                        // charging is fine
  d = decideUpdate(manifest("2", "https://x/f.bin"), 1, false, 0, false, m);
  CHECK(d == UpdateDecision::Install);                                        // no battery: USB powered

  if (fails) { printf("ota_manifest: %d FAILED\n", fails); return 1; }
  printf("ota_manifest: OK\n");
  return 0;
}
