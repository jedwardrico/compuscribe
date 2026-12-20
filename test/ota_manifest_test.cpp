#include "ota_manifest.h"
#include <stdio.h>

static int fails = 0;
#define CHECK(c) do { if (!(c)) { printf("FAIL line %d: %s\n", __LINE__, #c); fails++; } } while (0)

static const char *HASH = "0123456789abcdef0123456789ABCDEF0123456789abcdef0123456789abcdef";
static const char *SIG = "3045022100ABCDEF";  // a placeholder: the fake verifier below decides

static std::string manifest(const char *version, const char *url, const char *size = "1000", const char *sig = SIG) {
  return std::string("version=") + version + "\nurl=" + url + "\nsha256=" + HASH + "\nsize=" + size + "\nsignature=" + sig + "\n";
}

// stand-in for the real ECDSA check: accepts one exact message and signature
static std::string lastMessage;
static UpdateContext ctx(int current, bool battery = true, int pct = 80, bool charging = false) {
  UpdateContext c;
  c.currentVersion = current;
  c.batteryPresent = battery;
  c.batteryPercent = pct;
  c.charging = charging;
  c.hasKey = true;
  c.verify = [](const std::string &msg, const std::string &sig) {
    lastMessage = msg;
    return sig == "3045022100abcdef";  // parse lower-cases it
  };
  return c;
}

int main() {
  UpdateManifest m;
  // parses; hash and signature are lower-cased; CRLF and comments are fine
  CHECK(parseManifest("# release\r\nVersion = 7\r\nurl=https://x/y.bin\r\nsha256=" + std::string(HASH) + "\r\nsize=42\r\nsignature=ABCD", m));
  CHECK(m.version == 7 && m.size == 42 && m.url == "https://x/y.bin" && m.signature == "abcd");
  CHECK(m.sha256 == "0123456789abcdef0123456789abcdef0123456789abcdef0123456789abcdef");
  // the signed message is fixed text, so tools/make_release.py can build the same bytes
  CHECK(signedMessage(m) == "compuscribe-firmware-v1\nversion=7\nsize=42\nsha256=0123456789abcdef0123456789abcdef0123456789abcdef0123456789abcdef\n");

  // incomplete or malformed manifests are refused (e.g. an HTML error page)
  CHECK(!parseManifest("", m));
  CHECK(!parseManifest("<html>404</html>", m));
  CHECK(!parseManifest("version=2\nurl=https://x\nsize=5\nsignature=ab\n", m));            // no hash
  CHECK(!parseManifest("version=2\nurl=https://x\nsha256=abc\nsize=5\nsignature=ab\n", m)); // short hash
  CHECK(!parseManifest("version=two\nurl=https://x\nsha256=" + std::string(HASH) + "\nsize=5\nsignature=ab\n", m));
  CHECK(!parseManifest(manifest("2", "https://x", "0"), m));                  // empty image
  CHECK(!parseManifest("version=2\nsha256=" + std::string(HASH) + "\nsize=5\nsignature=ab\n", m));  // no url
  CHECK(!parseManifest(manifest("2", "https://x") + "sha256=zz\n", m));       // last hash wins: bad
  CHECK(!parseManifest("version=2\nurl=https://x\nsha256=" + std::string(HASH) + "\nsize=5\n", m));  // unsigned
  CHECK(!parseManifest(manifest("2", "https://x", "5", "abc"), m));           // odd-length signature
  CHECK(!parseManifest(manifest("2", "https://x", "5", "zz"), m));            // not hex

  // decisions
  UpdateDecision d;
  d = decideUpdate(manifest("2", "https://x/f.bin"), ctx(1), m);
  CHECK(d == UpdateDecision::Install && m.version == 2);
  CHECK(lastMessage == signedMessage(m));                                     // verified over exactly the signed text
  d = decideUpdate(manifest("1", "https://x/f.bin"), ctx(1), m);
  CHECK(d == UpdateDecision::UpToDate);                                       // same build
  d = decideUpdate(manifest("1", "https://x/f.bin"), ctx(5), m);
  CHECK(d == UpdateDecision::UpToDate);                                       // never downgrade
  d = decideUpdate("garbage", ctx(1), m);
  CHECK(d == UpdateDecision::BadManifest);
  d = decideUpdate(manifest("2", "http://x/f.bin"), ctx(1), m);
  CHECK(d == UpdateDecision::InsecureUrl);                                    // plain http refused
  d = decideUpdate(manifest("2", "https://x/f.bin"), ctx(1, true, 29), m);
  CHECK(d == UpdateDecision::LowBattery);
  d = decideUpdate(manifest("2", "https://x/f.bin"), ctx(1, true, 30), m);
  CHECK(d == UpdateDecision::Install);                                        // at the limit
  d = decideUpdate(manifest("2", "https://x/f.bin"), ctx(1, true, 10, true), m);
  CHECK(d == UpdateDecision::Install);                                        // charging is fine
  d = decideUpdate(manifest("2", "https://x/f.bin"), ctx(1, false, 0), m);
  CHECK(d == UpdateDecision::Install);                                        // no battery: USB powered

  // signing: a wrong signature is refused before anything else, even a newer, well-formed release
  d = decideUpdate(manifest("2", "https://x/f.bin", "1000", "deadbeef"), ctx(1), m);
  CHECK(d == UpdateDecision::BadSignature);
  d = decideUpdate(manifest("1", "https://x/f.bin", "1000", "deadbeef"), ctx(1), m);
  CHECK(d == UpdateDecision::BadSignature);                                   // checked before "up to date"
  UpdateContext nokey = ctx(1);
  nokey.hasKey = false;
  d = decideUpdate(manifest("2", "https://x/f.bin"), nokey, m);
  CHECK(d == UpdateDecision::NoKey);                                          // no key built in: trust nothing
  UpdateContext noverify = ctx(1);
  noverify.verify = nullptr;
  d = decideUpdate(manifest("2", "https://x/f.bin"), noverify, m);
  CHECK(d == UpdateDecision::BadSignature);

  // a build that was rolled back is not offered again, but a newer one is
  UpdateContext bad = ctx(1);
  bad.badVersion = 3;
  CHECK(decideUpdate(manifest("3", "https://x/f.bin"), bad, m) == UpdateDecision::KnownBad);
  CHECK(decideUpdate(manifest("2", "https://x/f.bin"), bad, m) == UpdateDecision::KnownBad);
  CHECK(decideUpdate(manifest("4", "https://x/f.bin"), bad, m) == UpdateDecision::Install);

  if (fails) { printf("ota_manifest: %d FAILED\n", fails); return 1; }
  printf("ota_manifest: OK\n");
  return 0;
}
