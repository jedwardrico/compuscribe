#include "update_verify.h"

#include <mbedtls/md.h>
#include <mbedtls/pk.h>

#include <stdint.h>
#include <vector>

static int hexVal(char c) {
  if (c >= '0' && c <= '9') return c - '0';
  if (c >= 'a' && c <= 'f') return c - 'a' + 10;
  if (c >= 'A' && c <= 'F') return c - 'A' + 10;
  return -1;
}

bool verifyUpdateSignature(const std::string &pubKeyPem, const std::string &message, const std::string &sigHex) {
  if (pubKeyPem.empty() || sigHex.empty() || sigHex.size() % 2 != 0) return false;
  std::vector<unsigned char> sig;
  for (size_t i = 0; i < sigHex.size(); i += 2) {
    int a = hexVal(sigHex[i]), b = hexVal(sigHex[i + 1]);
    if (a < 0 || b < 0) return false;
    sig.push_back((unsigned char)(a * 16 + b));
  }

  unsigned char hash[32];
  const mbedtls_md_info_t *md = mbedtls_md_info_from_type(MBEDTLS_MD_SHA256);
  if (!md || mbedtls_md(md, (const unsigned char *)message.data(), message.size(), hash) != 0) return false;

  mbedtls_pk_context pk;
  mbedtls_pk_init(&pk);
  // the length passed to the PEM parser includes the terminating NUL
  bool ok = mbedtls_pk_parse_public_key(&pk, (const unsigned char *)pubKeyPem.c_str(), pubKeyPem.size() + 1) == 0 &&
            mbedtls_pk_can_do(&pk, MBEDTLS_PK_ECDSA) &&
            mbedtls_pk_verify(&pk, MBEDTLS_MD_SHA256, hash, sizeof hash, sig.data(), sig.size()) == 0;
  mbedtls_pk_free(&pk);
  return ok;
}
