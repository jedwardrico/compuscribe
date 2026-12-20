// usage: update_verify_test <public.pem> <message file> <signature hex file>
// The signature was made by OpenSSL; this checks the firmware's mbedTLS verifier accepts it.
#include "update_verify.h"
#include <fstream>
#include <iostream>
#include <sstream>
#include <stdio.h>

static std::string slurp(const char *path) {
  std::ifstream f(path, std::ios::binary);
  std::stringstream ss;
  ss << f.rdbuf();
  return ss.str();
}

static int fails = 0;
#define CHECK(c) do { if (!(c)) { printf("FAIL line %d: %s\n", __LINE__, #c); fails++; } } while (0)

int main(int argc, char **argv) {
  if (argc != 4) return 2;
  std::string pem = slurp(argv[1]), msg = slurp(argv[2]), sig = slurp(argv[3]);
  while (!sig.empty() && (sig.back() == '\n' || sig.back() == '\r')) sig.pop_back();
  CHECK(!pem.empty() && !msg.empty() && !sig.empty());

  CHECK(verifyUpdateSignature(pem, msg, sig));
  std::string upper = sig;
  for (char &c : upper) c = toupper((unsigned char)c);
  CHECK(verifyUpdateSignature(pem, msg, upper));                    // hex case does not matter

  CHECK(!verifyUpdateSignature(pem, msg + "x", sig));               // message changed
  std::string bad = msg;
  bad[bad.find("version=") + 8] = '9';
  CHECK(!verifyUpdateSignature(pem, bad, sig));                     // e.g. version bumped
  std::string flipped = sig;
  flipped[20] = flipped[20] == '0' ? '1' : '0';
  CHECK(!verifyUpdateSignature(pem, msg, flipped));                 // signature damaged
  CHECK(!verifyUpdateSignature(pem, msg, sig.substr(0, sig.size() - 2)));  // truncated
  CHECK(!verifyUpdateSignature(pem, msg, ""));
  CHECK(!verifyUpdateSignature(pem, msg, "zz" + sig));              // not hex
  CHECK(!verifyUpdateSignature("", msg, sig));                      // no key
  CHECK(!verifyUpdateSignature("not a key", msg, sig));
  if (argc == 4) {
    FILE *p = popen("openssl ecparam -name prime256v1 -genkey -noout 2>/dev/null | openssl ec -pubout 2>/dev/null", "r");
    std::string k;
    char buf[256];
    while (p && fgets(buf, sizeof buf, p)) k += buf;
    if (p) pclose(p);
    CHECK(!k.empty());
    CHECK(!verifyUpdateSignature(k, msg, sig));
  }
  if (fails) { printf("update verify: %d FAILED\n", fails); return 1; }
  printf("update verify: OK\n");
  return 0;
}
